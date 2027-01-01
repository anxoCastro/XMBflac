/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - virtual WAV files.
 *
 * A virtual file serves the WAV header, the cover and the decoded audio of a
 * FLAC file, which is only opened when one of these has to be read from it. Its
 * fd is not one of the kernel's.
 *
 * Every function may be called from any thread, on behalf of user or kernel
 * callers. Buffers passed in must already be validated for the caller.
 */
#ifndef XMBFLAC_VFILE_H
#define XMBFLAC_VFILE_H

#include <pspiofilemgr.h>
#include <psptypes.h>
#include <stdbool.h>

#include "io_funcs.h"
#include "wav.h"

/* `io` must stay valid; its entries may change (see io_funcs.h). */
int vfile_init(const IoFuncs *io);

/* Layout of the virtual WAV for a FLAC file, without keeping it open, and
 * its STREAMINFO in `info` (may be NULL). `stat` is the file's own: while it
 * is the same, the file is only read once. Returns 0, or a negative value if
 * the file is not a FLAC we can serve. */
int vfile_probe(const char *flac_path, const SceIoStat *stat, WavLayout *layout,
                FlacStreamInfo *info);

/* Whether `flac_path` is to be served as `wav_path` going by what listings have
 * shown since vfile_doubt(), without looking for either file. Fills in `stat`,
 * unless NULL. */
bool vfile_known(const char *wav_path, const char *flac_path, SceIoStat *stat);

/* A listing has shown a real WAV file: it goes before a FLAC of that name. */
void vfile_saw_wav(const char *wav_path);

/* Files may have been changed or deleted: what is known of each one does not count
 * until vfile_probe() is given its stat again, and it is the same. */
void vfile_doubt(void);

/* Opens a FLAC file as a virtual WAV. Returns its fd or a negative error. */
SceUID vfile_open(const char *flac_path);

/* Whether `fd` is a virtual file. Lock-free: a true result is re-checked
 * by the functions below, which fail with SCE_KERNEL_ERROR_BADF if the fd
 * was closed in the meantime. */
bool vfile_owns(SceUID fd);

int vfile_read(SceUID fd, void *buf, u32 len);
SceOff vfile_lseek(SceUID fd, SceOff offset, int whence);
int vfile_close(SceUID fd);

#endif /* XMBFLAC_VFILE_H */
