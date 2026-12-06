#include "video_filter.h"
#include "softfilter.h"
#include "defines.h"
#include "api.h"
#include "utils.h"

#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_FILTERS 128
#define MAX_FILTER_CFG 64

typedef struct {
	char key[128];
	char val[256];
} FilterKV;

typedef struct {
	FilterKV items[MAX_FILTER_CFG];
	int count;
} FilterConfig;

typedef struct {
	char* name; // display name (filename without .filt)
	char* path; // full path to .filt
	char* dir;  // directory containing .filt
} FilterEntry;

static FilterEntry filter_entries[MAX_FILTERS];
static char* filter_labels[MAX_FILTERS + 2]; // "None" + entries + NULL
static int filter_count = 0; // number of discovered .filt files (excluding "None")
static int filter_initialized = 0;

// Active filter state
static void* filt_dl = NULL;
static const struct softfilter_implementation* filt_impl = NULL;
static void* filt_data = NULL;
static FilterConfig filt_cfg;
static unsigned filt_max_w = 0;
static unsigned filt_max_h = 0;
static unsigned filt_threads = 1;
static struct softfilter_work_packet* filt_packets = NULL;

static void* filt_out_buf = NULL;
static size_t filt_out_size = 0;

// Persistent worker thread for 2-thread parallel softfilter execution
static pthread_t wf_thread;
static pthread_mutex_t wf_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wf_start = PTHREAD_COND_INITIALIZER;
static pthread_cond_t wf_done = PTHREAD_COND_INITIALIZER;
static int wf_running = 0;
static int wf_quit = 0;
static int wf_busy = 0;
static softfilter_work_t wf_fn = NULL;
static void* wf_data = NULL;
static void* wf_tdata = NULL;

static void* wf_loop(void* arg) {
	(void)arg;
	pthread_mutex_lock(&wf_mx);
	while (!wf_quit) {
		while (!wf_busy && !wf_quit) {
			pthread_cond_wait(&wf_start, &wf_mx);
		}
		if (wf_quit) break;
		softfilter_work_t fn = wf_fn;
		void* d = wf_data;
		void* td = wf_tdata;
		pthread_mutex_unlock(&wf_mx);

		if (fn) fn(d, td);

		pthread_mutex_lock(&wf_mx);
		wf_busy = 0;
		pthread_cond_signal(&wf_done);
	}
	pthread_mutex_unlock(&wf_mx);
	return NULL;
}

static void wf_init(void) {
	if (wf_running) return;
	wf_quit = 0;
	wf_busy = 0;
	if (pthread_create(&wf_thread, NULL, wf_loop, NULL) == 0) {
		wf_running = 1;
	}
}

static void wf_shutdown(void) {
	if (!wf_running) return;
	pthread_mutex_lock(&wf_mx);
	wf_quit = 1;
	pthread_cond_signal(&wf_start);
	pthread_mutex_unlock(&wf_mx);
	pthread_join(wf_thread, NULL);
	wf_running = 0;
}

///////////////////////////////
// .filt config parser & callbacks

static char* trim_inplace(char* s) {
	while (*s && isspace((unsigned char)*s)) s++;
	char* end = s + strlen(s);
	while (end > s && isspace((unsigned char)end[-1])) end--;
	*end = '\0';
	return s;
}

static int parse_filt_file(const char* path, FilterConfig* cfg) {
	cfg->count = 0;
	FILE* f = fopen(path, "r");
	if (!f) return 0;

	char line[512];
	while (fgets(line, sizeof(line), f)) {
		// Strip comments outside quotes
		int in_quote = 0;
		for (char* p = line; *p; p++) {
			if (*p == '"') in_quote = !in_quote;
			else if (*p == '#' && !in_quote) {
				*p = '\0';
				break;
			}
		}

		char* eq = strchr(line, '=');
		if (!eq) continue;
		*eq = '\0';

		char* key = trim_inplace(line);
		char* val = trim_inplace(eq + 1);
		if (!key[0] || !val[0]) continue;

		// Strip surrounding quotes if present
		size_t vlen = strlen(val);
		if (vlen >= 2 && val[0] == '"' && val[vlen - 1] == '"') {
			val[vlen - 1] = '\0';
			val++;
		}

		if (cfg->count < MAX_FILTER_CFG) {
			strncpy(cfg->items[cfg->count].key, key, sizeof(cfg->items[0].key) - 1);
			cfg->items[cfg->count].key[sizeof(cfg->items[0].key) - 1] = '\0';
			strncpy(cfg->items[cfg->count].val, val, sizeof(cfg->items[0].val) - 1);
			cfg->items[cfg->count].val[sizeof(cfg->items[0].val) - 1] = '\0';
			cfg->count++;
		}
	}

	fclose(f);
	return 1;
}

static const char* cfg_find(const FilterConfig* cfg, const char* key) {
	if (!cfg || !key) return NULL;
	for (int i = 0; i < cfg->count; i++) {
		if (strcmp(cfg->items[i].key, key) == 0) {
			return cfg->items[i].val;
		}
	}
	return NULL;
}

static int sf_get_float(void* userdata, const char* key, float* value, float default_value) {
	const char* s = cfg_find((const FilterConfig*)userdata, key);
	if (!s) {
		*value = default_value;
		return 0;
	}
	char* end = NULL;
	float v = strtof(s, &end);
	if (end == s) {
		*value = default_value;
		return 0;
	}
	*value = v;
	return 1;
}

static int sf_get_int(void* userdata, const char* key, int* value, int default_value) {
	const char* s = cfg_find((const FilterConfig*)userdata, key);
	if (!s) {
		*value = default_value;
		return 0;
	}
	char* end = NULL;
	long v = strtol(s, &end, 0);
	if (end == s) {
		*value = default_value;
		return 0;
	}
	*value = (int)v;
	return 1;
}

static int sf_get_hex(void* userdata, const char* key, unsigned* value, unsigned default_value) {
	const char* s = cfg_find((const FilterConfig*)userdata, key);
	if (!s) {
		*value = default_value;
		return 0;
	}
	char* end = NULL;
	unsigned long v = strtoul(s, &end, 16);
	if (end == s) {
		*value = default_value;
		return 0;
	}
	*value = (unsigned)v;
	return 1;
}

static int sf_get_float_array(void* userdata, const char* key,
	float** values, unsigned* out_num_values,
	const float* default_values, unsigned num_default_values) {
	const char* s = cfg_find((const FilterConfig*)userdata, key);
	if (s) {
		// Count tokens
		unsigned n = 0;
		const char* p = s;
		while (*p) {
			while (*p && isspace((unsigned char)*p)) p++;
			if (!*p) break;
			char* end = NULL;
			strtof(p, &end);
			if (end == p) break;
			n++;
			p = end;
		}
		if (n > 0) {
			float* arr = (float*)malloc(n * sizeof(float));
			if (arr) {
				unsigned i = 0;
				p = s;
				while (*p && i < n) {
					while (*p && isspace((unsigned char)*p)) p++;
					char* end = NULL;
					arr[i++] = strtof(p, &end);
					p = end;
				}
				*values = arr;
				*out_num_values = n;
				return 1;
			}
		}
	}
	if (default_values && num_default_values > 0) {
		float* arr = (float*)malloc(num_default_values * sizeof(float));
		if (arr) {
			memcpy(arr, default_values, num_default_values * sizeof(float));
			*values = arr;
			*out_num_values = num_default_values;
			return 0;
		}
	}
	*values = NULL;
	*out_num_values = 0;
	return 0;
}

static int sf_get_int_array(void* userdata, const char* key,
	int** values, unsigned* out_num_values,
	const int* default_values, unsigned num_default_values) {
	const char* s = cfg_find((const FilterConfig*)userdata, key);
	if (s) {
		unsigned n = 0;
		const char* p = s;
		while (*p) {
			while (*p && isspace((unsigned char)*p)) p++;
			if (!*p) break;
			char* end = NULL;
			strtol(p, &end, 0);
			if (end == p) break;
			n++;
			p = end;
		}
		if (n > 0) {
			int* arr = (int*)malloc(n * sizeof(int));
			if (arr) {
				unsigned i = 0;
				p = s;
				while (*p && i < n) {
					while (*p && isspace((unsigned char)*p)) p++;
					char* end = NULL;
					arr[i++] = (int)strtol(p, &end, 0);
					p = end;
				}
				*values = arr;
				*out_num_values = n;
				return 1;
			}
		}
	}
	if (default_values && num_default_values > 0) {
		int* arr = (int*)malloc(num_default_values * sizeof(int));
		if (arr) {
			memcpy(arr, default_values, num_default_values * sizeof(int));
			*values = arr;
			*out_num_values = num_default_values;
			return 0;
		}
	}
	*values = NULL;
	*out_num_values = 0;
	return 0;
}

static int sf_get_string(void* userdata, const char* key, char** output, const char* default_output) {
	const char* s = cfg_find((const FilterConfig*)userdata, key);
	if (s) {
		*output = strdup(s);
		return 1;
	}
	*output = default_output ? strdup(default_output) : NULL;
	return 0;
}

static void sf_free(void* ptr) {
	free(ptr);
}

static const struct softfilter_config sf_config_cbs = {
	.get_float = sf_get_float,
	.get_int = sf_get_int,
	.get_hex = sf_get_hex,
	.get_float_array = sf_get_float_array,
	.get_int_array = sf_get_int_array,
	.get_string = sf_get_string,
	.free = sf_free,
};

///////////////////////////////
// Discovery

static int entry_cmp(const void* a, const void* b) {
	const FilterEntry* ea = (const FilterEntry*)a;
	const FilterEntry* eb = (const FilterEntry*)b;
	return strcasecmp(ea->name, eb->name);
}

static void scan_filter_dir(const char* dir_path) {
	DIR* dh = opendir(dir_path);
	if (!dh) return;

	struct dirent* dp;
	while ((dp = readdir(dh)) != NULL) {
		if (dp->d_name[0] == '.') continue;
		size_t len = strlen(dp->d_name);
		if (len <= 5 || strcasecmp(dp->d_name + len - 5, ".filt") != 0) continue;

		char name[256];
		size_t nlen = len - 5;
		if (nlen >= sizeof(name)) nlen = sizeof(name) - 1;
		memcpy(name, dp->d_name, nlen);
		name[nlen] = '\0';

		// Skip "NULL" preset (we already have "None")
		if (strcasecmp(name, "NULL") == 0 || strcasecmp(name, "None") == 0) continue;

		char full_path[MAX_PATH];
		snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, dp->d_name);

		// Replace existing entry if same name (later scan dir overrides earlier)
		int existing = -1;
		for (int i = 0; i < filter_count; i++) {
			if (strcasecmp(filter_entries[i].name, name) == 0) {
				existing = i;
				break;
			}
		}

		if (existing >= 0) {
			free(filter_entries[existing].path);
			free(filter_entries[existing].dir);
			filter_entries[existing].path = strdup(full_path);
			filter_entries[existing].dir = strdup(dir_path);
		}
		else if (filter_count < MAX_FILTERS) {
			filter_entries[filter_count].name = strdup(name);
			filter_entries[filter_count].path = strdup(full_path);
			filter_entries[filter_count].dir = strdup(dir_path);
			filter_count++;
		}
	}

	closedir(dh);
}

void VideoFilter_init(void) {
	if (filter_initialized) return;
	filter_initialized = 1;
	filter_count = 0;

	scan_filter_dir(SYSTEM_PATH "/filters");
	scan_filter_dir(SHARED_USERDATA_PATH "/filters");

	if (filter_count > 1) {
		qsort(filter_entries, filter_count, sizeof(FilterEntry), entry_cmp);
	}

	filter_labels[0] = "None";
	for (int i = 0; i < filter_count; i++) {
		filter_labels[i + 1] = filter_entries[i].name;
	}
	filter_labels[filter_count + 1] = NULL;

	LOG_info("VideoFilter_init: discovered %i filters\n", filter_count);
}

char** VideoFilter_getLabels(int* out_count) {
	if (!filter_initialized) VideoFilter_init();
	if (out_count) *out_count = filter_count + 1;
	return filter_labels;
}

///////////////////////////////
// Filter lifecycle

static void destroy_instance(void) {
	if (filt_data && filt_impl && filt_impl->destroy) {
		filt_impl->destroy(filt_data);
	}
	filt_data = NULL;
	free(filt_packets);
	filt_packets = NULL;
	filt_max_w = 0;
	filt_max_h = 0;
	filt_threads = 1;
}

static void unload_filter(void) {
	destroy_instance();
	filt_impl = NULL;
	if (filt_dl) {
		dlclose(filt_dl);
		filt_dl = NULL;
	}
}

static softfilter_simd_mask_t get_simd_mask(void) {
#if defined(HAS_NEON) || defined(__ARM_NEON) || defined(__aarch64__)
	return SOFTFILTER_SIMD_NEON;
#else
	return 0;
#endif
}

int VideoFilter_set(const char* name) {
	unload_filter();

	if (!name || !name[0] || strcasecmp(name, "None") == 0) {
		return 0;
	}

	if (!filter_initialized) VideoFilter_init();

	FilterEntry* entry = NULL;
	for (int i = 0; i < filter_count; i++) {
		if (strcasecmp(filter_entries[i].name, name) == 0) {
			entry = &filter_entries[i];
			break;
		}
	}
	if (!entry) {
		LOG_warn("VideoFilter_set: unknown filter '%s'\n", name);
		return 0;
	}

	if (!parse_filt_file(entry->path, &filt_cfg)) {
		LOG_warn("VideoFilter_set: failed to parse '%s'\n", entry->path);
		return 0;
	}

	const char* ident = cfg_find(&filt_cfg, "filter");
	if (!ident || !ident[0]) {
		LOG_warn("VideoFilter_set: missing 'filter =' in '%s'\n", entry->path);
		return 0;
	}

	// Try .so in the .filt's directory first, then fall back to SYSTEM_PATH/filters
	char so_path[MAX_PATH];
	snprintf(so_path, sizeof(so_path), "%s/%s.so", entry->dir, ident);
	if (!exists(so_path)) {
		snprintf(so_path, sizeof(so_path), SYSTEM_PATH "/filters/%s.so", ident);
	}

	filt_dl = dlopen(so_path, RTLD_LAZY | RTLD_LOCAL);
	if (!filt_dl) {
		LOG_warn("VideoFilter_set: dlopen('%s') failed: %s\n", so_path, dlerror());
		return 0;
	}

	softfilter_get_implementation_t get_impl =
		(softfilter_get_implementation_t)dlsym(filt_dl, "softfilter_get_implementation");
	if (!get_impl) {
		LOG_warn("VideoFilter_set: missing softfilter_get_implementation in '%s'\n", so_path);
		unload_filter();
		return 0;
	}

	const struct softfilter_implementation* impl = get_impl(get_simd_mask());
	if (!impl || impl->api_version != SOFTFILTER_API_VERSION) {
		LOG_warn("VideoFilter_set: incompatible softfilter API in '%s'\n", so_path);
		unload_filter();
		return 0;
	}

	unsigned in_fmts = impl->query_input_formats();
	unsigned out_fmts = impl->query_output_formats(SOFTFILTER_FMT_RGB565);
	if (!(in_fmts & SOFTFILTER_FMT_RGB565) || !(out_fmts & SOFTFILTER_FMT_RGB565)) {
		LOG_warn("VideoFilter_set: '%s' does not support RGB565\n", ident);
		unload_filter();
		return 0;
	}

	filt_impl = impl;
	LOG_info("VideoFilter_set: loaded '%s' (%s)\n", name, so_path);
	return 1;
}

int VideoFilter_isActive(void) {
	return filt_impl != NULL;
}

int VideoFilter_isOutputBuffer(const void* ptr) {
	return ptr != NULL && ptr == filt_out_buf;
}

static int ensure_instance(unsigned in_w, unsigned in_h) {
	if (!filt_impl) return 0;
	if (filt_data && in_w <= filt_max_w && in_h <= filt_max_h) return 1;

	destroy_instance();

	unsigned req_w = in_w < 512 ? 512 : in_w;
	unsigned req_h = in_h < 512 ? 512 : in_h;

	filt_data = filt_impl->create(
		&sf_config_cbs,
		SOFTFILTER_FMT_RGB565,
		SOFTFILTER_FMT_RGB565,
		req_w, req_h,
		2, // 2 threads: main + persistent worker for dual-core handhelds
		get_simd_mask(),
		&filt_cfg
	);
	if (!filt_data) {
		LOG_warn("VideoFilter: create() failed for %ux%u\n", req_w, req_h);
		return 0;
	}

	filt_threads = filt_impl->query_num_threads ? filt_impl->query_num_threads(filt_data) : 1;
	if (filt_threads < 1) filt_threads = 1;

	filt_packets = (struct softfilter_work_packet*)calloc(filt_threads, sizeof(struct softfilter_work_packet));
	if (!filt_packets) {
		destroy_instance();
		return 0;
	}

	filt_max_w = req_w;
	filt_max_h = req_h;
	return 1;
}

int VideoFilter_process(
	const void* in_buf, unsigned in_w, unsigned in_h, size_t in_pitch,
	void** out_buf, unsigned* out_w, unsigned* out_h, size_t* out_pitch
) {
	if (!filt_impl || !in_buf || in_w == 0 || in_h == 0) return 0;
	if (in_buf == filt_out_buf) return 0; // avoid double-filtering on menu redraw

	if (!ensure_instance(in_w, in_h)) return 0;

	unsigned ow = 0, oh = 0;
	filt_impl->query_output_size(filt_data, &ow, &oh, in_w, in_h);
	if (ow == 0 || oh == 0 || ow > PAGE_WIDTH || oh > PAGE_HEIGHT) {
		return 0;
	}

	size_t op = (size_t)ow * 2; // RGB565
	size_t needed = op * (size_t)oh;
	if (needed > filt_out_size) {
		void* nb = realloc(filt_out_buf, needed);
		if (!nb) return 0;
		filt_out_buf = nb;
		filt_out_size = needed;
	}

	filt_impl->get_work_packets(filt_data, filt_packets, filt_out_buf, op, in_buf, in_w, in_h, in_pitch);
	if (filt_threads == 2 && filt_packets[1].work) {
		if (!wf_running) wf_init();
		if (wf_running) {
			pthread_mutex_lock(&wf_mx);
			wf_fn = filt_packets[1].work;
			wf_data = filt_data;
			wf_tdata = filt_packets[1].thread_data;
			wf_busy = 1;
			pthread_cond_signal(&wf_start);
			pthread_mutex_unlock(&wf_mx);

			if (filt_packets[0].work) {
				filt_packets[0].work(filt_data, filt_packets[0].thread_data);
			}

			pthread_mutex_lock(&wf_mx);
			while (wf_busy) {
				pthread_cond_wait(&wf_done, &wf_mx);
			}
			pthread_mutex_unlock(&wf_mx);
		}
		else {
			for (unsigned i = 0; i < filt_threads; i++) {
				if (filt_packets[i].work) filt_packets[i].work(filt_data, filt_packets[i].thread_data);
			}
		}
	}
	else {
		for (unsigned i = 0; i < filt_threads; i++) {
			if (filt_packets[i].work) {
				filt_packets[i].work(filt_data, filt_packets[i].thread_data);
			}
		}
	}

	*out_buf = filt_out_buf;
	*out_w = ow;
	*out_h = oh;
	*out_pitch = op;
	return 1;
}

void VideoFilter_quit(void) {
	wf_shutdown();
	unload_filter();
	free(filt_out_buf);
	filt_out_buf = NULL;
	filt_out_size = 0;

	for (int i = 0; i < filter_count; i++) {
		free(filter_entries[i].name);
		free(filter_entries[i].path);
		free(filter_entries[i].dir);
	}
	filter_count = 0;
	filter_initialized = 0;
}
