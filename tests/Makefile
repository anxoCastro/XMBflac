# SPDX-License-Identifier: GPL-3.0-or-later
# XMBflac host tests: the pure modules (no PSP calls), built with the host
# compiler and sanitizers.
#
#   make -C tests          build and run

CC      ?= cc
BUILD   := ../build/tests
SRCDIR  := ../src

UNIT_SRCS := test_main.c test_path.c test_flac_meta.c test_wav.c test_cover.c test_xmb.c \
             test_clock.c mips_sim.c $(SRCDIR)/path.c $(SRCDIR)/flac_meta.c $(SRCDIR)/wav.c \
             $(SRCDIR)/cpu_clock.c $(SRCDIR)/jpeg.c $(SRCDIR)/cover.c $(SRCDIR)/xmb_tramp.c \
             $(SRCDIR)/flac_names.c $(SRCDIR)/rco_icon.c $(SRCDIR)/flac_icon_data.c

# Round trip through ffmpeg; skipped without it (see test_decoder.c).
DECODER_SRCS := test_decoder.c host_mem.c $(SRCDIR)/flac_decoder.c \
                $(SRCDIR)/drflac_impl.c $(SRCDIR)/flac_meta.c $(SRCDIR)/cover.c $(SRCDIR)/jpeg.c

CFLAGS  := -std=gnu11 -O1 -g -Wall -Wextra -Werror -I$(SRCDIR) -Ipsp \
           -isystem ../third_party/dr_flac \
           -fsanitize=address,undefined -fno-sanitize-recover=all

HEADERS := $(wildcard *.h) $(wildcard psp/*.h) $(wildcard $(SRCDIR)/*.h)

.PHONY: all run clean

all: run

run: $(BUILD)/run_tests $(BUILD)/run_decoder_tests
	$(BUILD)/run_tests
	$(BUILD)/run_decoder_tests $(BUILD)

$(BUILD)/run_tests: $(UNIT_SRCS) $(HEADERS)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(UNIT_SRCS) -o $@

$(BUILD)/run_decoder_tests: $(DECODER_SRCS) $(HEADERS)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(DECODER_SRCS) -o $@

clean:
	rm -rf $(BUILD)
