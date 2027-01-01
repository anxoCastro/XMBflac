/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - iofilemgr hooks that present every "X.flac" as "X.wav".
 *
 *   Dopen/Dread/Dclose  list X.flac as X.wav, with the virtual size
 *   Getstat             X.wav missing but X.flac present: the FLAC's stat,
 *                       with the virtual size
 *   Open                same condition: opens X.flac as a virtual file
 *   Remove              same condition, if X.flac is being shown: deletes it
 *   Read/Lseek/Close    served by vfile for virtual fds
 *
 * A real X.wav always wins over X.flac. FLAC files vfile cannot serve are
 * left untouched.
 */
#ifndef XMBFLAC_IO_HOOKS_H
#define XMBFLAC_IO_HOOKS_H

/* Installs all hooks. Returns 0, or a negative value if any is missing (the
 * ones already installed stay, and are harmless without the rest). */
int io_hooks_install(void);

#endif /* XMBFLAC_IO_HOOKS_H */
