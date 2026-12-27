/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - round-trip tests for flac_decoder.c.
 *
 * Generates PCM, encodes it to FLAC with ffmpeg and checks that the decoder
 * returns exactly the original samples (FLAC is lossless; 24-bit input is
 * expected truncated to 16 bits), for sequential reads, reads at arbitrary
 * offsets and alignments, and with a broken seek table (which must be
 * ignored). Random reads must also stay cheap in file reads: seeking by
 * binary search, not by decoding from the start.
 *
 *   run_decoder_tests <work dir>
 *
 * Without ffmpeg the tests are skipped, unless XMBFLAC_REQUIRE_FFMPEG is set.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cover.h"
#include "flac_decoder.h"
#include "flac_meta.h"
#include "test.h"
#include "wav.h"

int g_test_failures;

typedef struct {
    const char *name;
    uint32_t rate;
    unsigned channels;
    unsigned bits;              /* 16 or 24 */
    uint32_t frames;
    int compression;            /* ffmpeg -compression_level */
} Case;

static const Case k_cases[] = {
    { "stereo16", 44100, 2, 16, 44100 * 25 + 123, 5 },
    { "mono16",   48000, 1, 16, 48000 * 12 + 7,   8 },
    { "stereo24", 44100, 2, 24, 44100 * 12 + 31,  5 },
    { "fast16",   32000, 2, 16, 32000 * 12 + 1,   0 },
};

/* ----------------------------------------------------------- test signal */

static uint32_t g_seed;

static int32_t noise(int32_t amplitude)
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return (int32_t)(g_seed >> 8) % amplitude;
}

/* A sweep plus noise, so every block exercises real prediction residuals. */
static int32_t sample(const Case *c, uint32_t frame, unsigned ch)
{
    int32_t full = c->bits == 24 ? 8388607 : 32767;
    uint32_t period = 50 + (frame / 4000) % 400 + ch * 13;
    int32_t tri = (int32_t)(frame % period) * 4 * (full / 4) / (int32_t)period - full / 2;
    return tri / 2 + noise(full / 8);
}

/* ------------------------------------------------------------- fixtures */

typedef struct {
    uint8_t *data;
    uint32_t size;
    uint32_t reads;             /* memory_read() calls */
} Buffer;

/* Most file reads one random 64 KiB read may cost. Binary search needs
 * a few dozen; decoding from the start of the file needs thousands. */
#define MAX_READS_PER_SEEK 128

static int memory_read(void *ctx, uint32_t offset, void *buf, uint32_t len)
{
    Buffer *b = ctx;
    b->reads++;
    if (offset >= b->size)
        return 0;
    uint32_t n = b->size - offset < len ? b->size - offset : len;
    memcpy(buf, b->data + offset, n);
    return (int)n;
}

static Buffer load(const char *path)
{
    Buffer b = { NULL, 0, 0 };
    FILE *f = fopen(path, "rb");
    if (!f)
        return b;
    fseek(f, 0, SEEK_END);
    b.size = (uint32_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    b.data = malloc(b.size);
    if (fread(b.data, 1, b.size, f) != b.size)
        b.size = 0;
    fclose(f);
    return b;
}

/* Encodes the case's signal; returns the expected 16-bit PCM bytes. */
static int make_fixture(const Case *c, const char *dir, Buffer *flac, Buffer *pcm16)
{
    char raw[512], out[512], cmd[1600];
    snprintf(raw, sizeof(raw), "%s/%s.raw", dir, c->name);
    snprintf(out, sizeof(out), "%s/%s.flac", dir, c->name);

    unsigned in_bytes = c->bits / 8;
    pcm16->size = c->frames * c->channels * 2;
    pcm16->data = malloc(pcm16->size);
    FILE *f = fopen(raw, "wb");
    if (!f)
        return -1;
    g_seed = 12345;
    for (uint32_t i = 0; i < c->frames; i++) {
        for (unsigned ch = 0; ch < c->channels; ch++) {
            int32_t s = sample(c, i, ch);
            uint8_t le[3] = { (uint8_t)s, (uint8_t)(s >> 8), (uint8_t)(s >> 16) };
            fwrite(le, 1, in_bytes, f);
            int16_t s16 = (int16_t)(c->bits == 24 ? s >> 8 : s);
            memcpy(pcm16->data + (i * c->channels + ch) * 2, &s16, 2);
        }
    }
    fclose(f);

    snprintf(cmd, sizeof(cmd),
             "ffmpeg -v error -y -f %s -ar %u -ac %u -i '%s' -c:a flac %s "
             "-compression_level %d '%s'",
             c->bits == 24 ? "s24le" : "s16le", (unsigned)c->rate, c->channels, raw,
             c->bits == 24 ? "-sample_fmt s32 -bits_per_raw_sample 24" : "", c->compression, out);
    if (system(cmd) != 0)
        return -1;
    remove(raw);
    *flac = load(out);
    return flac->size ? 0 : -1;
}

static void put_be(uint8_t *p, uint64_t v, int bytes)
{
    for (int i = bytes - 1; i >= 0; i--, v >>= 8)
        p[i] = (uint8_t)v;
}

/*
 * Inserts a broken SEEKTABLE after STREAMINFO, as some taggers write: every
 * file offset 0, plus placeholder points. Followed blindly, it would make
 * every seek land on the first frame. Assumes no ID3v2 tag.
 */
static Buffer with_broken_seek_table(const Buffer *in, uint32_t rate)
{
    enum { POINTS = 12, POINT_SIZE = 18, STREAMINFO_END = 4 + 4 + 34 };
    uint32_t block = 4 + POINTS * POINT_SIZE;
    Buffer out = { malloc(in->size + block), in->size + block, 0 };

    memcpy(out.data, in->data, STREAMINFO_END);
    uint8_t *h = out.data + STREAMINFO_END;
    h[0] = 3 | (in->data[4] & 0x80);    /* SEEKTABLE, last if STREAMINFO was */
    out.data[4] &= 0x7F;                /* STREAMINFO is no longer last */
    put_be(h + 1, POINTS * POINT_SIZE, 3);
    for (int i = 0; i < POINTS; i++) {
        uint8_t *pt = h + 4 + i * POINT_SIZE;
        uint64_t frame = i < POINTS - 2 ? (uint64_t)i * rate * 2 : ~(uint64_t)0;
        put_be(pt, frame, 8);
        put_be(pt + 8, 0, 8);           /* the broken part */
        put_be(pt + 16, 4096, 2);
    }
    memcpy(h + block, in->data + STREAMINFO_END, in->size - STREAMINFO_END);
    return out;
}

/* ---------------------------------------------------------------- checks */

static void check_metadata(const Case *c, Buffer *flac)
{
    FlacStreamInfo info;
    CHECK_EQ(flac_read_streaminfo(memory_read, flac, &info), FLAC_OK);
    CHECK_EQ(info.sample_rate, c->rate);
    CHECK_EQ(info.channels, c->channels);
    CHECK_EQ(info.bits_per_sample, c->bits);
    CHECK_EQ(info.total_samples, c->frames);
}

/* Reads `len` bytes at `offset` into a buffer at `misalign` bytes past an
 * aligned address and compares with the expected PCM (zeros past the end). */
static int read_matches(FlacDecoder *d, const Buffer *pcm, uint32_t offset, uint32_t len,
                        unsigned misalign)
{
    uint8_t *raw = malloc(len + 16);
    uint8_t *got = raw + misalign;
    memset(got, 0xAA, len);
    flac_decoder_read_pcm(d, offset, got, len);

    int ok = 1;
    for (uint32_t i = 0; i < len && ok; i++) {
        uint32_t at = offset + i;
        uint8_t want = at < pcm->size ? pcm->data[at] : 0;
        if (got[i] != want) {
            fprintf(stderr, "  mismatch at PCM byte %u (read %u+%u, misalign %u)\n",
                    (unsigned)at, (unsigned)offset, (unsigned)len, misalign);
            ok = 0;
        }
    }
    free(raw);
    return ok;
}

static void check_sequential(Buffer *flac, const Buffer *pcm)
{
    FlacDecoder *d = flac_decoder_open(memory_read, flac, flac->size);
    CHECK(d != NULL);
    if (!d)
        return;
    for (uint32_t off = 0; off < pcm->size + 65536; off += 65536)
        CHECK(read_matches(d, pcm, off, 65536, 0));

    FlacDecoderStats st;
    flac_decoder_stats(d, &st);
    CHECK_EQ(st.seeks, 0);
    flac_decoder_close(d);
}

static void check_random(Buffer *flac, const Buffer *pcm)
{
    FlacDecoder *d = flac_decoder_open(memory_read, flac, flac->size);
    CHECK(d != NULL);
    if (!d)
        return;
    g_seed = 777;
    uint32_t worst = 0;
    for (int i = 0; i < 300; i++) {
        uint32_t offset = (uint32_t)noise(pcm->size + 4096) & 0x7FFFFFFF;
        uint32_t len = 1 + ((uint32_t)noise(70000) & 0x7FFFFFFF) % 70000;
        unsigned misalign = (unsigned)i % 4;
        uint32_t before = flac->reads;
        if (!read_matches(d, pcm, offset, len, misalign)) {
            g_test_failures++;
            break;
        }
        if (flac->reads - before > worst)
            worst = flac->reads - before;
    }
    flac_decoder_close(d);
    printf("  random reads: at most %u file reads each\n", (unsigned)worst);
    CHECK(worst <= MAX_READS_PER_SEEK);
}

static void run_case(const Case *c, const char *dir)
{
    Buffer flac = { 0 }, pcm = { 0 };
    printf("decoder: %s\n", c->name);
    if (make_fixture(c, dir, &flac, &pcm) != 0) {
        fprintf(stderr, "  cannot build fixture %s\n", c->name);
        g_test_failures++;
        return;
    }

    check_metadata(c, &flac);
    check_sequential(&flac, &pcm);
    check_random(&flac, &pcm);

    Buffer broken = with_broken_seek_table(&flac, c->rate);
    check_metadata(c, &broken);
    check_random(&broken, &pcm);
    free(broken.data);

    free(flac.data);
    free(pcm.data);
}

/* A real JPEG from ffmpeg, followed by the slot's zeros, must decode to
 * the same pixels as the original. */
static void check_cover(const char *dir)
{
    char jpg[512], slot_path[512], cmd[1600];
    snprintf(jpg, sizeof(jpg), "%s/cover.jpg", dir);
    snprintf(slot_path, sizeof(slot_path), "%s/cover_slot.jpg", dir);
    printf("cover: 1500x1500 JPEG in a %u-byte slot\n", (unsigned)WAV_COVER_SLOT);

    snprintf(cmd, sizeof(cmd),
             "ffmpeg -v error -y -f lavfi -i testsrc2=size=1500x1500 -frames:v 1 -q:v 3 '%s'", jpg);
    Buffer img = { NULL, 0, 0 };
    if (system(cmd) == 0)
        img = load(jpg);
    CHECK(img.size > 0);
    if (!img.size)
        return;

    FlacPicture pic = { 0, img.size, 3 };
    Cover cover;
    CHECK(cover_prepare(memory_read, &img, &pic, WAV_COVER_SLOT, &cover));
    CHECK_EQ(cover.width, 1500);
    uint8_t *slot = malloc(WAV_COVER_SLOT);
    cover_read(&cover, 0, slot, WAV_COVER_SLOT, memory_read, &img);
    FILE *f = fopen(slot_path, "wb");
    fwrite(slot, 1, WAV_COVER_SLOT, f);
    fclose(f);
    free(slot);
    free(img.data);

    /* Same decoded pixels (ffmpeg's md5 muxer), without errors. */
    char a[64] = "", b[64] = "";
    const char *paths[2] = { jpg, slot_path };
    char *sums[2] = { a, b };
    for (int i = 0; i < 2; i++) {
        snprintf(cmd, sizeof(cmd), "ffmpeg -v error -xerror -i '%s' -f md5 - 2>&1", paths[i]);
        FILE *p = popen(cmd, "r");
        if (p) {
            if (!fgets(sums[i], 64, p))
                sums[i][0] = '\0';
            pclose(p);
        }
    }
    CHECK(strncmp(a, "MD5=", 4) == 0);
    CHECK_STR(a, b);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <work dir>\n", argv[0]);
        return 2;
    }
    if (system("ffmpeg -version >/dev/null 2>&1") != 0) {
        if (getenv("XMBFLAC_REQUIRE_FFMPEG")) {
            fprintf(stderr, "ffmpeg not found\n");
            return 1;
        }
        printf("decoder tests skipped: ffmpeg not found\n");
        return 0;
    }

    for (size_t i = 0; i < sizeof(k_cases) / sizeof(k_cases[0]); i++)
        run_case(&k_cases[i], argv[1]);
    check_cover(argv[1]);

    if (g_test_failures) {
        fprintf(stderr, "%d check(s) failed\n", g_test_failures);
        return 1;
    }
    printf("all decoder tests passed\n");
    return 0;
}
