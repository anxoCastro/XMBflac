/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - tests for meta_cache.c.
 */
#include <stdlib.h>

#include "meta_cache.h"
#include "test.h"

static const FlacStreamInfo k_info = { 44100, 2, 16, 1000, 0 };
static const Cover k_cover = { 1234, 56789, 500, 400 };

static MetaCache *new_cache(void)
{
    MetaCache *c = calloc(1, sizeof(*c));
    if (!c)
        abort();
    return c;
}

/* Tags of `len` letters each. */
static FlacTags tags_of(char letter, uint32_t len)
{
    FlacTags tags = { 0 };
    for (int t = 0; t < FLAC_TAG_COUNT; t++)
        memset(tags.value[t], letter + t, len);
    return tags;
}

static void hash(void)
{
    uint64_t h = meta_cache_hash_path("ms0:/MUSIC/Album/Track.FLAC");
    CHECK(h != 0);
    CHECK(h == meta_cache_hash_path("MS0:/music/album/track.flac"));
    CHECK(h != meta_cache_hash_path("ms0:/MUSIC/Album/Other.flac"));
}

static void find(void)
{
    MetaCache *c = new_cache();
    CHECK(!meta_cache_find(c, 7, 5000, 1));
    meta_cache_add(c, 7, 5000, 1, &k_info);
    const MetaFile *f = meta_cache_find(c, 7, 5000, 1);
    CHECK(f && f->info.total_samples == 1000);
    CHECK(meta_cache_find(c, 7, 5000, 0) == f);
    CHECK(!meta_cache_find(c, 8, 5000, 1));

    /* Another size or date is another file, which takes its place. */
    CHECK(!meta_cache_find(c, 7, 5001, 1));
    CHECK(!meta_cache_find(c, 7, 5000, 2));
    CHECK(meta_cache_add(c, 7, 5001, 2, &k_info) == f);
    CHECK(!meta_cache_find(c, 7, 5000, 1));
    free(c);
}

static void find_path(void)
{
    MetaCache *c = new_cache();
    CHECK(!meta_cache_find_path(c, 7));
    const MetaFile *f = meta_cache_add(c, 7, 5000, 1, &k_info);
    CHECK(meta_cache_find_path(c, 7) == f);
    CHECK(!meta_cache_find_path(c, 8));
    free(c);
}

/* Until it is checked with its date, a file in doubt is not found any other way. */
static void doubt(void)
{
    MetaCache *c = new_cache();
    const MetaFile *f = meta_cache_add(c, 7, 5000, 1, &k_info);
    meta_cache_add(c, 8, 5000, 1, &k_info);
    meta_cache_doubt(c);
    CHECK(!meta_cache_find_path(c, 7));
    CHECK(!meta_cache_find(c, 7, 5000, 0));
    CHECK(!meta_cache_find(c, 7, 5000, 2));
    CHECK(!meta_cache_find_path(c, 7));
    CHECK(meta_cache_find(c, 7, 5000, 1) == f);
    CHECK(meta_cache_find_path(c, 7) == f);
    CHECK(meta_cache_find(c, 7, 5000, 0) == f);
    CHECK(!meta_cache_find_path(c, 8));
    CHECK(meta_cache_add(c, 9, 5000, 1, &k_info) == meta_cache_find_path(c, 9));
    free(c);
}

static void oldest_leaves(void)
{
    MetaCache *c = new_cache();
    for (uint64_t h = 1; h <= META_CACHE_FILES; h++)
        meta_cache_add(c, h, 100, 1, &k_info);
    CHECK(meta_cache_find(c, 1, 100, 1) != NULL);       /* 2 is the oldest now */
    meta_cache_add(c, 1000, 100, 1, &k_info);
    CHECK(!meta_cache_find(c, 2, 100, 1));
    CHECK(meta_cache_find(c, 1, 100, 1) != NULL);
    CHECK(meta_cache_find(c, 3, 100, 1) != NULL);
    CHECK(meta_cache_find(c, 1000, 100, 1) != NULL);
    free(c);
}

static void opened(void)
{
    MetaCache *c = new_cache();
    MetaFile *f = meta_cache_add(c, 7, 5000, 1, &k_info);
    FlacTags in = tags_of('a', FLAC_TAG_MAX), out;
    in.value[FLAC_TAG_ALBUM][0] = '\0';
    CHECK(!meta_cache_get_tags(c, f, &out));
    meta_cache_set_opened(c, f, &k_cover, &in);
    CHECK(meta_cache_get_tags(c, f, &out));
    for (int t = 0; t < FLAC_TAG_COUNT; t++)
        CHECK_STR(out.value[t], in.value[t]);
    CHECK_EQ(f->cover.offset, 1234);
    CHECK_EQ(f->cover.height, 400);
    free(c);
}

/* Going round the ring: each file has its own tags or none, and the last ones stay. */
static void tags_ring(void)
{
    MetaCache *c = new_cache();
    enum { FILES = 300, LEN = 60, KEPT = META_CACHE_TAGS_SIZE / (FLAC_TAG_COUNT * (LEN + 1)) };
    for (int i = 0; i < FILES; i++) {
        FlacTags in = tags_of((char)('0' + i % 70), LEN);
        meta_cache_set_opened(c, meta_cache_add(c, (uint64_t)i + 1, 100, 1, &k_info), &k_cover,
                              &in);
    }
    int kept = 0;
    for (int i = 0; i < FILES; i++) {
        FlacTags want = tags_of((char)('0' + i % 70), LEN), out;
        bool there = meta_cache_get_tags(c, meta_cache_find(c, (uint64_t)i + 1, 100, 1), &out);
        kept += there;
        for (int t = 0; there && t < FLAC_TAG_COUNT; t++)
            CHECK_STR(out.value[t], want.value[t]);
        if (i >= FILES - (KEPT - 1))
            CHECK(there);
    }
    CHECK(kept <= KEPT);
    free(c);
}

void test_meta_cache(void)
{
    hash();
    find();
    find_path();
    doubt();
    oldest_leaves();
    opened();
    tags_ring();
}
