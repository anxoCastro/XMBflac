# SPDX-License-Identifier: GPL-3.0-or-later
# XMBflac build.
#
#   make                      debug build    -> build/debug/xmbflac.prx
#   make VARIANT=release      release build  -> build/release/xmbflac.prx
#   make variants             both of the above
#   make dist [VARIANT=...]   installable zip -> build/dist/
#   make test                 host unit tests (no PSP toolchain needed)
#   make clean
#
# Variants:
#   debug    defines XMBFLAC_DEBUG: compiles the logger, which writes
#            <device>:/xmbflac_log.txt. For development and bug reports.
#   release  no logger code at all: nothing is ever logged or written.
#
# Each variant builds out of tree in its own directory, so both can coexist.
# Requires the PSP toolchain (pspdev) with psp-config on PATH.

VARIANT ?= debug
ifeq ($(filter $(VARIANT),debug release),)
$(error VARIANT must be "debug" or "release", not "$(VARIANT)")
endif

# Goals that do not need the PSP toolchain.
HOST_GOALS := test clean

PSPDEV := $(shell psp-config --pspdev-path 2>/dev/null)
PSPSDK := $(shell psp-config --pspsdk-path 2>/dev/null)
ifneq ($(filter-out $(HOST_GOALS),$(or $(MAKECMDGOALS),all)),)
ifeq ($(PSPSDK),)
$(error psp-config not found: install pspdev and add $$PSPDEV/bin to PATH)
endif
endif

# Version shown in the log and in package names: the closest tag, e.g.
# "v0.1.0" or "v0.1.0-3-gabc1234-dirty". Can be overridden from the command line.
VERSION ?= $(shell git describe --tags --always --dirty 2>/dev/null || echo 0.0.0-dev)

TARGET := xmbflac
BUILD  := build/$(VARIANT)
DIST   := build/dist

# ------------------------------------------------------------------ sources

SRCS_common  := src/main.c src/io_hooks.c src/vfile.c src/cpu_clock.c src/hook.c src/kstack.c \
                src/mem.c src/meta_cache.c src/flac_meta.c src/flac_decoder.c src/drflac_impl.c \
                src/hrir.c src/vfpu_worker.c \
                src/wav.c src/path.c src/jpeg.c src/cover.c src/xmb_patch.c src/xmb_cover.c \
                src/xmb_tramp.c src/xmb_codec.c src/xmb_utf8.c src/flac_names.c \
                src/rco_icon.c src/flac_icon_data.c
SRCS_debug   := src/log.c
SRCS_release :=
SRCS := $(SRCS_common) $(SRCS_$(VARIANT))

ASM  := src/sysctrl_imports.S

OBJS := $(SRCS:src/%.c=$(BUILD)/%.o) $(ASM:src/%.S=$(BUILD)/%.o) $(BUILD)/exports.o
DEPS := $(OBJS:.o=.d)

# -------------------------------------------------------------------- flags

CC := psp-gcc

# dr_flac is a system include: its own warnings are not ours to fix.
CPPFLAGS := -Isrc -isystem third_party/dr_flac -I$(PSPSDK)/include -I$(PSPDEV)/psp/include \
            -D_PSP_FW_VERSION=660 \
            -DXMBFLAC_VERSION='"$(VERSION)"' -DXMBFLAC_VARIANT='"$(VARIANT)"'
CPPFLAGS_debug   := -DXMBFLAC_DEBUG
CPPFLAGS_release := -DNDEBUG
CPPFLAGS += $(CPPFLAGS_$(VARIANT))

# -G0 and -fno-pic: required for kernel PRX modules.
CFLAGS := -std=gnu11 -Os -g -G0 -fno-pic -mno-check-zero-division \
          -Wall -Wextra -Werror

# The hot loops. dr_flac stays at -O2: -O3 makes it 10 KB bigger, and the PSP's
# instruction cache only has 16. Everything else is at -Os.
$(BUILD)/drflac_impl.o: CFLAGS += -O2
$(BUILD)/flac_decoder.o: CFLAGS += -O3
$(BUILD)/hrir.o: CFLAGS += -O3

# How much stack each function takes, to check the hooks' (see src/io_hooks.c).
$(BUILD)/io_hooks.o: CFLAGS += -fstack-usage
HOOK_STACK_MAX := 64

# Kernel module: no newlib. The C runtime functions (memcpy, prnt...) come
# from SysclibForKernel through libpspkernel; libgcc provides 64-bit helpers.
LDFLAGS := -L$(PSPSDK)/lib -L$(PSPDEV)/psp/lib -nostartfiles -nostdlib \
           -Wl,-q,-T$(PSPSDK)/lib/linkfile.prx -Wl,-zmax-page-size=128
LDLIBS  := -lpsppower_driver -lpspmodinfo -lpspsdk -lpspkernel -lgcc

# -------------------------------------------------------------------- rules

.PHONY: all variants dist test clean FORCE
.DELETE_ON_ERROR:

all: $(BUILD)/$(TARGET).prx

variants:
	$(MAKE) VARIANT=debug
	$(MAKE) VARIANT=release

$(BUILD):
	mkdir -p $@

# Rebuild everything when the flags (which include the version) change.
$(BUILD)/flags.stamp: FORCE | $(BUILD)
	@echo '$(CPPFLAGS) $(CFLAGS)' | cmp -s - $@ || echo '$(CPPFLAGS) $(CFLAGS)' > $@

$(BUILD)/%.o: src/%.c $(BUILD)/flags.stamp | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/%.o: src/%.S $(BUILD)/flags.stamp | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/exports.c: src/exports.exp | $(BUILD)
	psp-build-exports -b $< > $@

$(BUILD)/exports.o: $(BUILD)/exports.c $(BUILD)/flags.stamp
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

# psp-fixup-imports fails on a module that imports nothing, so it only runs
# when there is an import stub section.
$(BUILD)/$(TARGET).elf: $(OBJS)
	@awk -F'\t' '$$1 ~ /:hk_/ { n++; if ($$2 > $(HOOK_STACK_MAX)) { print $$1 ": " $$2 \
	    " bytes of stack, and a hook has $(HOOK_STACK_MAX)"; bad = 1 } } \
	    END { exit bad || !n }' $(BUILD)/io_hooks.su
	$(CC) $(LDFLAGS) $(OBJS) $(LDLIBS) -o $@
	if psp-size -A $@ | awk '$$1 == ".lib.stub" { f = 1 } END { exit !f }'; then \
	    psp-fixup-imports $@; \
	fi

$(BUILD)/$(TARGET).prx: $(BUILD)/$(TARGET).elf
	psp-prxgen $< $@

# Zip laid out like the root of the Memory Stick: extract it there, then add
# "vsh, ms0:/SEPLUGINS/xmbflac.prx, on" to SEPLUGINS/PLUGINS.TXT. The GPL
# and the Apache License (the virtual surround's data) require their texts to
# travel with the binary.
PKG := $(TARGET)-$(VERSION)-$(VARIANT)

dist: $(BUILD)/$(TARGET).prx
	rm -rf $(DIST)/$(PKG) $(DIST)/$(PKG).zip
	mkdir -p $(DIST)/$(PKG)/SEPLUGINS
	cp $< $(DIST)/$(PKG)/SEPLUGINS/
	cp LICENSE $(DIST)/$(PKG)/LICENSE.txt
	cat third_party/sadie_ii/README.md third_party/sadie_ii/LICENSE \
	    > $(DIST)/$(PKG)/LICENSE-SADIE-II.txt
	cd $(DIST)/$(PKG) && zip -qr ../$(PKG).zip SEPLUGINS LICENSE.txt LICENSE-SADIE-II.txt
	rm -rf $(DIST)/$(PKG)
	@echo "package: $(DIST)/$(PKG).zip"

test:
	$(MAKE) -C tests

clean:
	rm -rf build

-include $(DEPS)
