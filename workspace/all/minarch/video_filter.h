#ifndef __VIDEO_FILTER_H__
#define __VIDEO_FILTER_H__

#include <stddef.h>
#include <stdint.h>

void VideoFilter_init(void);
void VideoFilter_quit(void);

// Returns NULL-terminated array of filter names (index 0 is always "None").
char** VideoFilter_getLabels(int* out_count);

// Load/activate filter by display name ("None" disables filtering).
// Returns 1 if a filter is active, 0 if disabled or failed to load.
int VideoFilter_set(const char* name);

// Returns 1 if a filter is currently active.
int VideoFilter_isActive(void);

// Returns 1 if ptr is the internal filter output buffer (used to avoid double-filtering on redraw).
int VideoFilter_isOutputBuffer(const void* ptr);

// Apply active filter to an RGB565 input frame.
// Returns 1 if filtered (outputs populated), 0 if bypassed (use original frame).
int VideoFilter_process(
	const void* in_buf, unsigned in_w, unsigned in_h, size_t in_pitch,
	void** out_buf, unsigned* out_w, unsigned* out_h, size_t* out_pitch
);

#endif
