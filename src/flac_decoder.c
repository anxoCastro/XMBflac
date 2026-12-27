/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - FLAC decoder (see flac_decoder.h). Compiled with -O2.
 */
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "drflac_config.h"
#include "flac_decoder.h"
#include "mem.h"

/* dr_flac reads its 8 KiB buffer directly, but parses metadata and frame
 * headers with many tiny reads; those are served from this window. */
#define WINDOW_SIZE   4096

/* Frames decoded aside for reads that start mid-frame or into an odd
 * address (dr_flac writes int16_t, which must be 2-byte aligned). */
#define BOUNCE_FRAMES 256

struct FlacDecoder {
    FlacReadFn read;
    void *ctx;
    uint32_t file_size;
    uint32_t pos;                   /* dr_flac's position in the file */
    uint32_t window_offset;
    uint32_t window_len;
    drflac *flac;
    uint32_t block_align;           /* bytes per PCM frame */
    uint64_t next_frame;            /* where the previous read ended */
    FlacDecoderStats stats;
    uint8_t window[WINDOW_SIZE];
    int16_t bounce[BOUNCE_FRAMES * 2];
};

/* ------------------------------------------------------ dr_flac callbacks */

static void *on_malloc(size_t size, void *user)
{
    (void)user;
    return mem_alloc(size);
}

static void *on_realloc(void *p, size_t size, void *user)
{
    (void)user;
    return mem_realloc(p, size);
}

static void on_free(void *p, void *user)
{
    (void)user;
    mem_free(p);
}

static const drflac_allocation_callbacks k_alloc = { NULL, on_malloc, on_realloc, on_free };

static int read_file(FlacDecoder *d, uint32_t offset, void *buf, uint32_t len)
{
    d->stats.io_reads++;
    return d->read(d->ctx, offset, buf, len);
}

static size_t on_read(void *user, void *buf, size_t len)
{
    FlacDecoder *d = user;
    uint8_t *out = buf;
    size_t done = 0;

    while (done < len && d->pos < d->file_size) {
        uint32_t want = len - done;

        if (d->pos >= d->window_offset && d->pos < d->window_offset + d->window_len) {
            uint32_t at = d->pos - d->window_offset;
            uint32_t n = d->window_len - at;
            if (n > want)
                n = want;
            memcpy(out + done, d->window + at, n);
            done += n;
            d->pos += n;
            continue;
        }

        if (want >= WINDOW_SIZE) {
            int r = read_file(d, d->pos, out + done, want);
            if (r <= 0)
                break;
            done += r;
            d->pos += r;
            continue;
        }

        int r = read_file(d, d->pos, d->window, WINDOW_SIZE);
        if (r <= 0) {
            d->window_len = 0;
            break;
        }
        d->window_offset = d->pos;
        d->window_len = r;
    }
    return done;
}

static drflac_bool32 on_seek(void *user, int offset, drflac_seek_origin origin)
{
    FlacDecoder *d = user;
    int64_t base = origin == DRFLAC_SEEK_SET ? 0
                 : origin == DRFLAC_SEEK_CUR ? (int64_t)d->pos
                                             : (int64_t)d->file_size;
    int64_t target = base + offset;
    if (target < 0 || target > d->file_size)
        return DRFLAC_FALSE;
    d->pos = (uint32_t)target;
    return DRFLAC_TRUE;
}

static drflac_bool32 on_tell(void *user, drflac_int64 *cursor)
{
    *cursor = ((FlacDecoder *)user)->pos;
    return DRFLAC_TRUE;
}

/* ------------------------------------------------------------------- API */

FlacDecoder *flac_decoder_open(FlacReadFn read, void *ctx, uint32_t file_size)
{
    FlacDecoder *d = mem_alloc(sizeof(*d));
    if (!d)
        return NULL;
    memset(d, 0, offsetof(FlacDecoder, window));
    d->read = read;
    d->ctx = ctx;
    d->file_size = file_size;

    d->flac = drflac_open(on_read, on_seek, on_tell, d, &k_alloc);
    if (!d->flac || d->flac->channels < 1 || d->flac->channels > 2) {
        drflac_close(d->flac);
        mem_free(d);
        return NULL;
    }
    d->block_align = d->flac->channels * sizeof(int16_t);

    /*
     * Ignore the file's seek table and always use dr_flac's binary search
     * (available because CRC checks are on). Tables usually have a point
     * every 10 s, and dr_flac decodes forward from the point before the
     * target: up to 10 s of audio, ~0.5 s on the PSP. Binary search has the
     * same average cost and a worst case about 5x lower. It also makes
     * broken tables harmless. It needs the total length, which every file
     * we serve has (wav_layout_for rejects the others).
     */
    d->flac->seekpointCount = 0;
    return d;
}

void flac_decoder_close(FlacDecoder *d)
{
    if (!d)
        return;
    drflac_close(d->flac);
    mem_free(d);
}

/* Decodes up to `frames` frames starting at `frame`. Returns how many. */
static uint32_t decode(FlacDecoder *d, uint64_t frame, int16_t *out, uint32_t frames)
{
    drflac *flac = d->flac;
    if (frame >= flac->totalPCMFrameCount)
        return 0;
    if (frame != d->next_frame)
        d->stats.seeks++;
    if (flac->currentPCMFrame != frame && !drflac_seek_to_pcm_frame(flac, frame)) {
        d->next_frame = ~(uint64_t)0;
        return 0;
    }
    uint32_t got = (uint32_t)drflac_read_pcm_frames_s16(flac, frames, out);
    d->next_frame = frame + got;
    return got;
}

void flac_decoder_read_pcm(FlacDecoder *d, uint32_t offset, void *dst, uint32_t len)
{
    uint8_t *out = dst;
    uint32_t ba = d->block_align;
    uint64_t frame = offset / ba;
    uint32_t skip = offset % ba;

    while (len > 0) {
        uint32_t frames, got, n;

        if (skip == 0 && len >= ba && ((uintptr_t)out & 1) == 0) {
            /* Whole frames straight into the caller's buffer. */
            frames = len / ba;
            got = decode(d, frame, (int16_t *)out, frames);
            n = frames * ba;
            memset(out + got * ba, 0, n - got * ba);
        } else {
            /* A partial frame or a misaligned buffer: through the bounce
             * buffer (a single frame if it is the first, partial one). */
            frames = skip ? 1 : (len + ba - 1) / ba;
            if (frames > BOUNCE_FRAMES)
                frames = BOUNCE_FRAMES;
            got = decode(d, frame, d->bounce, frames);
            memset((uint8_t *)d->bounce + got * ba, 0, (frames - got) * ba);
            n = frames * ba - skip;
            if (n > len)
                n = len;
            memcpy(out, (uint8_t *)d->bounce + skip, n);
            skip = 0;
        }

        out += n;
        len -= n;
        frame += frames;
        if (got == 0) {             /* end of stream or decode error */
            memset(out, 0, len);
            break;
        }
    }
}

void flac_decoder_stats(const FlacDecoder *d, FlacDecoderStats *stats)
{
    *stats = d->stats;
}
