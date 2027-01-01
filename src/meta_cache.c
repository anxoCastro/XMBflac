/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - what is known of the FLAC files seen (see meta_cache.h).
 */
#include <string.h>

#include "meta_cache.h"

_Static_assert(sizeof(FlacTags) <= META_CACHE_TAGS_SIZE, "the tags of any file fit");

/* 64-bit FNV-1a. */
uint64_t meta_cache_hash_path(const char *path)
{
    uint64_t h = 0xCBF29CE484222325u;
    for (; *path; path++) {
        uint8_t b = (uint8_t)*path;
        if (b >= 'A' && b <= 'Z')
            b += 'a' - 'A';
        h = (h ^ b) * 0x100000001B3u;
    }
    return h ? h : 1;
}

void meta_cache_doubt(MetaCache *c)
{
    c->round++;
}

/* In doubt or not. */
static MetaFile *find(MetaCache *c, uint64_t path_hash)
{
    for (int i = 0; i < META_CACHE_FILES; i++) {
        MetaFile *f = &c->files[i];
        if (f->path_hash == path_hash) {
            f->last_use = ++c->uses;
            return f;
        }
    }
    return NULL;
}

MetaFile *meta_cache_find_path(MetaCache *c, uint64_t path_hash)
{
    MetaFile *f = find(c, path_hash);
    return f && f->round == c->round ? f : NULL;
}

MetaFile *meta_cache_find(MetaCache *c, uint64_t path_hash, uint32_t file_size, uint32_t mtime)
{
    MetaFile *f = find(c, path_hash);
    if (!f || f->file_size != file_size || (mtime ? f->mtime != mtime : f->round != c->round))
        return NULL;
    f->round = c->round;
    return f;
}

MetaFile *meta_cache_add(MetaCache *c, uint64_t path_hash, uint32_t file_size, uint32_t mtime,
                         const FlacStreamInfo *info)
{
    MetaFile *place = &c->files[0];
    for (int i = 0; i < META_CACHE_FILES && place->path_hash != path_hash; i++) {
        MetaFile *f = &c->files[i];
        if (f->path_hash == path_hash || f->last_use < place->last_use)
            place = f;
    }
    *place = (MetaFile){
        .path_hash = path_hash, .file_size = file_size, .mtime = mtime,
        .last_use = ++c->uses, .round = c->round, .info = *info,
    };
    return place;
}

/* One after another, each with its NUL. Those of a file are not split in two by
 * the end of the ring. */
void meta_cache_set_opened(MetaCache *c, MetaFile *file, const Cover *cover, const FlacTags *tags)
{
    uint32_t len = 0;
    for (int t = 0; t < FLAC_TAG_COUNT; t++)
        len += strlen(tags->value[t]) + 1;
    uint32_t left = META_CACHE_TAGS_SIZE - c->tags_end % META_CACHE_TAGS_SIZE;
    if (len > left)
        c->tags_end += left;

    file->opened = true;
    file->cover = *cover;
    file->tags_at = c->tags_end;
    char *p = &c->tags[c->tags_end % META_CACHE_TAGS_SIZE];
    for (int t = 0; t < FLAC_TAG_COUNT; t++) {
        uint32_t size = strlen(tags->value[t]) + 1;
        memcpy(p, tags->value[t], size);
        p += size;
    }
    c->tags_end += len;
}

bool meta_cache_get_tags(const MetaCache *c, const MetaFile *file, FlacTags *tags)
{
    if (!file->opened || c->tags_end - file->tags_at > META_CACHE_TAGS_SIZE)
        return false;
    const char *p = &c->tags[file->tags_at % META_CACHE_TAGS_SIZE];
    for (int t = 0; t < FLAC_TAG_COUNT; t++) {
        uint32_t size = strlen(p) + 1;
        memcpy(tags->value[t], p, size);
        p += size;
    }
    return true;
}
