/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - FLAC stream metadata. Pure code, no system calls: the caller
 * supplies a read callback.
 */
#ifndef XMBFLAC_FLAC_META_H
#define XMBFLAC_FLAC_META_H

#include <stdint.h>

typedef struct {
    uint32_t sample_rate;       /* Hz */
    uint8_t  channels;          /* 1..8 */
    uint8_t  bits_per_sample;   /* 4..32 */
    uint64_t total_samples;     /* per channel; 0 if unknown */
    uint32_t stream_offset;     /* offset of "fLaC", after any ID3v2 tag */
} FlacStreamInfo;

typedef enum {
    FLAC_OK = 0,
    FLAC_ERR_IO = -1,               /* short read or read error */
    FLAC_ERR_NOT_FLAC = -2,         /* no "fLaC" marker */
    FLAC_ERR_BAD_STREAMINFO = -3,   /* first block missing or invalid */
} FlacStatus;

/* Reads `len` bytes at `offset`. Returns the bytes read or a negative error. */
typedef int (*FlacReadFn)(void *ctx, uint32_t offset, void *buf, uint32_t len);

/*
 * Reads the STREAMINFO block, skipping a leading ID3v2 tag if present.
 * Costs one read, or two when there is an ID3v2 tag.
 */
FlacStatus flac_read_streaminfo(FlacReadFn read, void *ctx, FlacStreamInfo *info);

/* The Vorbis comment fields the XMB can show. */
typedef enum {
    FLAC_TAG_TITLE,
    FLAC_TAG_ARTIST,
    FLAC_TAG_ALBUM,
    FLAC_TAG_DATE,                  /* DATE, or YEAR if there is no DATE */
    FLAC_TAG_GENRE,
    FLAC_TAG_COUNT
} FlacTagId;

#define FLAC_TAG_MAX 255            /* bytes per value, NUL excluded */

/* UTF-8 values as found in the file, "" when absent. The first value of
 * each field wins; longer values are cut at a character boundary. */
typedef struct {
    char value[FLAC_TAG_COUNT][FLAC_TAG_MAX + 1];
} FlacTags;

/* An embedded JPEG picture (PICTURE block), as declared by the file. */
typedef struct {
    uint32_t offset;                /* of the image data in the file */
    uint32_t length;                /* 0: none */
    uint32_t type;                  /* 3 = front cover */
} FlacPicture;

/*
 * Reads the metadata blocks after STREAMINFO: the tags of the
 * VORBIS_COMMENT block and the best JPEG picture (the front cover if there
 * is one, else the first). `picture` may be NULL. `window` (at least
 * FLAC_TAG_MAX + 1 bytes; a few KiB keeps it to one or two reads) buffers
 * the reads, so blocks can be of any size. Missing blocks give empty
 * results; a damaged block gives what was read before the damage.
 */
FlacStatus flac_read_metadata(FlacReadFn read, void *ctx, const FlacStreamInfo *info,
                              uint8_t *window, uint32_t window_size, FlacTags *tags,
                              FlacPicture *picture);

#endif /* XMBFLAC_FLAC_META_H */
