/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - the iofilemgr functions the plugin hooks.
 *
 * io_hooks.c owns the table: before a function is hooked its entry is the
 * real function, afterwards its trampoline. Either way, calling through the
 * table always reaches the original iofilemgr code and never a hook.
 */
#ifndef XMBFLAC_IO_FUNCS_H
#define XMBFLAC_IO_FUNCS_H

#include <pspiofilemgr.h>

typedef struct {
    SceUID (*open)(const char *path, int flags, SceMode mode);
    int    (*close)(SceUID fd);
    int    (*read)(SceUID fd, void *buf, SceSize len);
    SceOff (*lseek)(SceUID fd, SceOff offset, int whence);
    int    (*lseek32)(SceUID fd, int offset, int whence);
    SceUID (*dopen)(const char *path);
    int    (*dread)(SceUID fd, SceIoDirent *entry);
    int    (*dclose)(SceUID fd);
    int    (*getstat)(const char *path, SceIoStat *stat);
    int    (*remove)(const char *path);
} IoFuncs;

#endif /* XMBFLAC_IO_FUNCS_H */
