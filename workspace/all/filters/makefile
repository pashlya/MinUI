###########################################################

ifeq (,$(PLATFORM))
PLATFORM=$(UNION_PLATFORM)
endif

ifeq (,$(PLATFORM))
	$(error please specify PLATFORM, eg. PLATFORM=miyoomini make)
endif

ifeq (,$(CROSS_COMPILE))
	$(error missing CROSS_COMPILE for this toolchain)
endif

###########################################################

include ../../$(PLATFORM)/platform/makefile.env

CC = $(CROSS_COMPILE)gcc
OUTDIR = build/$(PLATFORM)

CFLAGS  = $(ARCH) -fPIC -O3 -std=c99 -fomit-frame-pointer
CFLAGS += -I. -I../minarch/libretro-common/include
LDFLAGS = -shared -Wl,--version-script=link.T -lm

FILTERS = \
	blargg_ntsc_snes \
	dedither \
	phosphor2x \
	epx \
	lq2x \
	2xsai \
	super2xsai \
	supereagle \
	2xbr \
	darken \
	scale2x \
	normal2x \
	normal2x_width \
	normal2x_height \
	normal4x \
	pixel_art_aa \
	scanline2x \
	grid2x \
	grid3x \
	grid4x \
	gameboy3x \
	gameboy4x \
	dot_matrix_3x \
	dot_matrix_4x \
	upscale_1_5x \
	upscale_1_66x_fast \
	upscale_256x_320x240 \
	picoscale_256x_320x240 \
	upscale_240x160_320x240 \
	upscale_mix_240x160_320x240 \
	crop_borders \
	ntsc

PRODUCTS = $(patsubst %,$(OUTDIR)/%.so,$(FILTERS))

all: $(OUTDIR) $(PRODUCTS)

$(OUTDIR):
	mkdir -p $(OUTDIR)

$(OUTDIR)/%.so: %.c
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

clean:
	rm -rf $(OUTDIR)
