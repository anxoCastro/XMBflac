/* SPDX-License-Identifier: GPL-3.0-or-later */
/* XMBflac - what the tested code needs of the SDK's pspiofilemgr.h, for the host tests. */
#ifndef XMBFLAC_TEST_PSPIOFILEMGR_H
#define XMBFLAC_TEST_PSPIOFILEMGR_H

#include <psptypes.h>

typedef int SceUID;
typedef int SceMode;
typedef u32 SceSize;
typedef int64_t SceOff;

typedef struct {
    u16 year, month, day, hour, minute, second;
    u32 microsecond;
} ScePspDateTime;

typedef struct {
    SceMode st_mode;
    u32 st_attr;
    SceOff st_size;
    ScePspDateTime sce_st_ctime, sce_st_atime, sce_st_mtime;
} SceIoStat;

typedef struct SceIoDirent SceIoDirent;

#define PSP_O_RDONLY 1
enum { PSP_SEEK_SET, PSP_SEEK_CUR, PSP_SEEK_END };

#endif /* XMBFLAC_TEST_PSPIOFILEMGR_H */
