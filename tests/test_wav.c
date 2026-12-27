/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - tests for wav.c.
 */
#include "test.h"
#include "wav.h"

static FlacStreamInfo flac(uint32_t rate, unsigned channels, unsigned bits, uint64_t total)
{
    FlacStreamInfo info = { rate, (uint8_t)channels, (uint8_t)bits, total, 0 };
    return info;
}

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t le16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static void layout(void)
{
    WavLayout l;
    FlacStreamInfo f = flac(44100, 2, 24, 10584000);  /* 4 min at 44.1 kHz */

    CHECK_EQ(wav_layout_for(&f, &l), WAV_OK);
    CHECK_EQ(l.sample_rate, 44100);
    CHECK_EQ(l.channels, 2);
    CHECK_EQ(l.frames, 10584000);
    CHECK_EQ(l.data_offset, WAV_DATA_OFFSET);
    CHECK_EQ(l.data_size, 10584000u * 4);
    CHECK_EQ(l.file_size, 10584000u * 4 + WAV_DATA_OFFSET);

    f = flac(22050, 1, 8, 100);
    CHECK_EQ(wav_layout_for(&f, &l), WAV_OK);
    CHECK_EQ(l.data_size, 200);
}

static void rejected(void)
{
    WavLayout l;
    FlacStreamInfo f;

    f = flac(96000, 2, 24, 1000);
    CHECK_EQ(wav_layout_for(&f, &l), WAV_ERR_RATE);
    f = flac(88200, 2, 16, 1000);
    CHECK_EQ(wav_layout_for(&f, &l), WAV_ERR_RATE);
    f = flac(48000, 6, 16, 1000);
    CHECK_EQ(wav_layout_for(&f, &l), WAV_ERR_CHANNELS);
    f = flac(48000, 2, 16, 0);
    CHECK_EQ(wav_layout_for(&f, &l), WAV_ERR_LENGTH);

    /* Largest stereo file that fits, and one frame more. */
    uint64_t max_frames = (UINT32_MAX - WAV_DATA_OFFSET) / 4;
    f = flac(48000, 2, 16, max_frames);
    CHECK_EQ(wav_layout_for(&f, &l), WAV_OK);
    f = flac(48000, 2, 16, max_frames + 1);
    CHECK_EQ(wav_layout_for(&f, &l), WAV_ERR_TOO_LARGE);
}

/* Finds chunk `id` after "RIFF" size "WAVE", checking on the way that the
 * chunks tile the header and that JUNK, the last one, ends exactly at the
 * "data" header after the cover slot. NULL if absent. */
static const uint8_t *find_chunk(const uint8_t *h, const char *id, uint32_t *size)
{
    const uint8_t *found = NULL;
    uint32_t p = 12;
    while (p + 8 <= WAV_HEADER_SIZE) {
        uint32_t len = le32(h + p + 4);
        if (memcmp(h + p, id, 4) == 0 && !found) {
            found = h + p + 8;
            *size = len;
        }
        if (memcmp(h + p, "JUNK", 4) == 0) {
            CHECK_EQ(p + 8 + len, WAV_DATA_HEADER_OFFSET);
            CHECK(p + 8 <= WAV_COVER_OFFSET);       /* the slot is inside JUNK */
            return found;
        }
        CHECK_EQ(len & 1, 0);                   /* chunks are even-sized */
        p += 8 + len;
    }
    CHECK(!"no JUNK chunk");
    return NULL;
}

/* The text of INFO subchunk `id`, or NULL. */
static const char *info_text(const uint8_t *h, const char *id)
{
    uint32_t list_size;
    const uint8_t *list = find_chunk(h, "LIST", &list_size);
    if (!list || memcmp(list, "INFO", 4) != 0)
        return NULL;
    for (uint32_t p = 4; p + 8 <= list_size; p += 8 + ((le32(list + p + 4) + 1) & ~1u))
        if (memcmp(list + p, id, 4) == 0)
            return (const char *)list + p + 8;
    return NULL;
}

static void header(void)
{
    WavLayout l;
    FlacStreamInfo f = flac(48000, 2, 16, 1000);
    uint8_t h[WAV_HEADER_SIZE];
    uint32_t size;

    CHECK_EQ(wav_layout_for(&f, &l), WAV_OK);
    CHECK_EQ(l.data_offset, WAV_DATA_OFFSET);
    memset(h, 0xAA, sizeof(h));
    wav_write_header(&l, NULL, WAV_TEXT_UTF8, h);

    CHECK(memcmp(h, "RIFF", 4) == 0);
    CHECK_EQ(le32(h + 4), l.file_size - 8);
    CHECK(memcmp(h + 8, "WAVEfmt ", 8) == 0);
    CHECK_EQ(le32(h + 16), 16);
    CHECK_EQ(le16(h + 20), 1);                  /* PCM */
    CHECK_EQ(le16(h + 22), 2);
    CHECK_EQ(le32(h + 24), 48000);
    CHECK_EQ(le32(h + 28), 48000 * 4);
    CHECK_EQ(le16(h + 32), 4);
    CHECK_EQ(le16(h + 34), 16);

    /* No tags: no LIST, JUNK right after fmt. */
    CHECK(find_chunk(h, "LIST", &size) == NULL);
    CHECK(find_chunk(h, "JUNK", &size) != NULL);
    CHECK_EQ(size, WAV_DATA_HEADER_OFFSET - 36 - 8);
    for (uint32_t i = 44; i < WAV_HEADER_SIZE; i++)
        if (h[i] != 0) {
            CHECK(!"JUNK not zeroed");
            break;
        }

    uint8_t d[WAV_DATA_HEADER_SIZE];
    wav_write_data_header(&l, d);
    CHECK(memcmp(d, "data", 4) == 0);
    CHECK_EQ(le32(d + 4), 4000);
}

static void header_tags(void)
{
    WavLayout l;
    FlacStreamInfo f = flac(44100, 2, 16, 1000);
    FlacTags t = { 0 };
    uint8_t h[WAV_HEADER_SIZE];

    strcpy(t.value[FLAC_TAG_TITLE], "T\xC3\xADtulo \xC3\x91" "and\xC3\xBA N\xC2\xBA" "4");
    strcpy(t.value[FLAC_TAG_ARTIST], "\xE2\x80\x9CQ\xE2\x80\x9D \xE2\x80\x94 it\xE2\x80\x99s\xE2\x80\xA6");
    strcpy(t.value[FLAC_TAG_ALBUM], "Emoji \xF0\x9F\x8E\xB5 and bad \xFF byte");
    strcpy(t.value[FLAC_TAG_DATE], "2016-02-17");
    strcpy(t.value[FLAC_TAG_GENRE], "Ska");

    CHECK_EQ(wav_layout_for(&f, &l), WAV_OK);
    wav_write_header(&l, &t, WAV_TEXT_UTF8, h);

    CHECK_STR(info_text(h, "INAM"), "T\xC3\xADtulo \xC3\x91" "and\xC3\xBA N\xC2\xBA" "4");
    CHECK_STR(info_text(h, "IART"), "\xE2\x80\x9CQ\xE2\x80\x9D \xE2\x80\x94 it\xE2\x80\x99s\xE2\x80\xA6");
    CHECK_STR(info_text(h, "IPRD"), "Emoji \xF0\x9F\x8E\xB5 and bad ? byte");
    CHECK_STR(info_text(h, "ICRD"), "2016");
    CHECK_STR(info_text(h, "IGNR"), "Ska");

    /* Latin-1, for an XMB without the UTF-8 patch. */
    wav_write_header(&l, &t, WAV_TEXT_LATIN1, h);
    CHECK_STR(info_text(h, "INAM"), "T\xEDtulo \xD1" "and\xFA N\xBA" "4");
    CHECK_STR(info_text(h, "IART"), "\"Q\" - it's...");
    CHECK_STR(info_text(h, "IPRD"), "Emoji ? and bad ? byte");

    /* Chinese and Japanese UTF-8 preserved verbatim; malformed UTF-8 sanitized. */
    strcpy(t.value[FLAC_TAG_TITLE], "\xE6\x99\xB4\xE5\xA4\xA9 / \xE3\x81\x95\xE3\x81\x8F\xE3\x82\x89");
    strcpy(t.value[FLAC_TAG_ARTIST], "\xE5\x91\xA8\xE6\x9D\xB0\xE4\xBC\xA6");
    strcpy(t.value[FLAC_TAG_ALBUM], "\xE5\xAE\x87\xE5\xA4\x9A\xE7\x94\xB0\xE3\x83\x92\xE3\x82\xAB\xE3\x83\xAB");
    strcpy(t.value[FLAC_TAG_GENRE], "\xC0\xAF\xED\xA0\x80ok\xE6\x99");
    wav_write_header(&l, &t, WAV_TEXT_UTF8, h);
    CHECK_STR(info_text(h, "INAM"), "\xE6\x99\xB4\xE5\xA4\xA9 / \xE3\x81\x95\xE3\x81\x8F\xE3\x82\x89");
    CHECK_STR(info_text(h, "IART"), "\xE5\x91\xA8\xE6\x9D\xB0\xE4\xBC\xA6");
    CHECK_STR(info_text(h, "IPRD"), "\xE5\xAE\x87\xE5\xA4\x9A\xE7\x94\xB0\xE3\x83\x92\xE3\x82\xAB\xE3\x83\xAB");
    CHECK_STR(info_text(h, "IGNR"), "?????ok??");

    /* A date that does not start with a year is kept as it is. */
    strcpy(t.value[FLAC_TAG_DATE], "Spring 96");
    wav_write_header(&l, &t, WAV_TEXT_UTF8, h);
    CHECK_STR(info_text(h, "ICRD"), "Spring 96");

    /* The longest values still fit, including multi-byte UTF-8. */
    for (int i = 0; i < FLAC_TAG_COUNT; i++) {
        memset(t.value[i], 'x', FLAC_TAG_MAX);
        t.value[i][FLAC_TAG_MAX] = '\0';
    }
    uint32_t cjk_count = FLAC_TAG_MAX / 3;
    for (uint32_t i = 0; i < cjk_count; i++)
        memcpy(t.value[FLAC_TAG_TITLE] + i * 3, "\xE6\x99\xB4", 3);
    t.value[FLAC_TAG_TITLE][cjk_count * 3] = '\0';
    wav_write_header(&l, &t, WAV_TEXT_UTF8, h);
    CHECK_EQ(strlen(info_text(h, "INAM")), cjk_count * 3);
    CHECK_EQ(strlen(info_text(h, "IGNR")), FLAC_TAG_MAX);
}

void test_wav(void)
{
    layout();
    rejected();
    header();
    header_tags();
}
