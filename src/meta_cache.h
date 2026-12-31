/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - what is known of the FLAC files seen, in RAM. Pure code.
 *
 * A table of files, found by a hash of the path; when it is full, the one used
 * the longest ago makes room. The tags are apart, in a ring: new ones go over the
 * oldest, whose file then has to be read again.
 */
#ifndef XMBFLAC_META_CACHE_H
#define XMBFLAC_META_CACHE_H

#include <stdbool.h>
#include <stdint.h>

#include "cover.h"
#include "flac_meta.h"

#define META_CACHE_FILES     512
#define META_CACHE_TAGS_SIZE 32768u     /* most files need about 60 bytes */

typedef struct {
    uint64_t path_hash;             /* 0: unused */
    uint32_t file_size;
    uint32_t mtime, ctime, atime;   /* as FAT packs them; 0: not known */
    uint16_t mode, attributes;
    uint32_t last_use;
    FlacStreamInfo info;            /* all zeros if it is not a FLAC */
    bool opened;                    /* what follows is known too */
    Cover cover;
    uint32_t tags_at;               /* as tags_end */
} MetaFile;

typedef struct {
    MetaFile files[META_CACHE_FILES];
    char tags[META_CACHE_TAGS_SIZE];
    uint32_t tags_end;              /* counts on past the size: see get_tags */
    uint32_t uses;
} MetaCache;                        /* starts as zeros */

/* Of the path, ignoring the case of its letters. Never 0. */
uint64_t meta_cache_hash_path(const char *path);

/* Whatever its size and date are. NULL if it is not there. */
MetaFile *meta_cache_find_path(MetaCache *c, uint64_t path_hash);

/* NULL if the file is not there, or has changed. mtime 0: whatever its date is. */
MetaFile *meta_cache_find(MetaCache *c, uint64_t path_hash, uint32_t file_size, uint32_t mtime);

/* Adds a file, in place of what was known of it */
MetaFile *meta_cache_add(MetaCache *c, uint64_t path_hash, uint32_t file_size, uint32_t mtime,
                         const FlacStreamInfo *info);

/* Adds what only opening the file tells. */
void meta_cache_set_opened(MetaCache *c, MetaFile *file, const Cover *cover,
                           const FlacTags *tags);

/* False if the file has not been opened, or its tags are not there any more. */
bool meta_cache_get_tags(const MetaCache *c, const MetaFile *file, FlacTags *tags);

#endif /* XMBFLAC_META_CACHE_H */
