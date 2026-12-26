/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - tests for flac_meta.c.
 */
#include "flac_fixture.h"
#include "flac_meta.h"
#include "test.h"

static void plain(void)
{
    FlacFixture f;
    FlacStreamInfo info;
    fixture_build(&f, 44100, 2, 16, 10584000, 0, 0);

    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_OK);
    CHECK_EQ(info.sample_rate, 44100);
    CHECK_EQ(info.channels, 2);
    CHECK_EQ(info.bits_per_sample, 16);
    CHECK_EQ(info.total_samples, 10584000);
    CHECK_EQ(info.stream_offset, 0);
    CHECK_EQ(f.reads, 1);
}

static void extreme_fields(void)
{
    FlacFixture f;
    FlacStreamInfo info;

    /* Every bit of every field set: 20-bit rate, 8 channels, 32 bits,
     * 36-bit sample count. */
    fixture_build(&f, 0xFFFFF, 8, 32, 0xFFFFFFFFFULL, 0, 0);
    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_OK);
    CHECK_EQ(info.sample_rate, 0xFFFFF);
    CHECK_EQ(info.channels, 8);
    CHECK_EQ(info.bits_per_sample, 32);
    CHECK_EQ(info.total_samples, 0xFFFFFFFFFULL);

    fixture_build(&f, 96000, 1, 24, 0, 0, 0);
    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_OK);
    CHECK_EQ(info.sample_rate, 96000);
    CHECK_EQ(info.channels, 1);
    CHECK_EQ(info.bits_per_sample, 24);
    CHECK_EQ(info.total_samples, 0);
}

static void id3v2(void)
{
    FlacFixture f;
    FlacStreamInfo info;

    fixture_build(&f, 48000, 2, 16, 1000, 300, 0);
    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_OK);
    CHECK_EQ(info.stream_offset, 310);
    CHECK_EQ(info.sample_rate, 48000);
    CHECK_EQ(f.reads, 2);

    fixture_build(&f, 48000, 2, 16, 1000, 300, 1);
    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_OK);
    CHECK_EQ(info.stream_offset, 320);
}

static void invalid(void)
{
    FlacFixture f;
    FlacStreamInfo info;

    fixture_build(&f, 44100, 2, 16, 1000, 0, 0);
    memcpy(f.data, "RIFF", 4);
    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_ERR_NOT_FLAC);

    fixture_build(&f, 44100, 2, 16, 1000, 0, 0);
    f.data[4] = 0x84;                           /* first block is not STREAMINFO */
    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_ERR_BAD_STREAMINFO);

    fixture_build(&f, 44100, 2, 16, 1000, 0, 0);
    f.data[7] = 33;                             /* wrong STREAMINFO length */
    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_ERR_BAD_STREAMINFO);

    fixture_build(&f, 0, 2, 16, 1000, 0, 0);    /* sample rate 0 */
    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_ERR_BAD_STREAMINFO);

    fixture_build(&f, 44100, 2, 16, 1000, 0, 0);
    f.size = 41;                                /* truncated */
    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_ERR_IO);

    fixture_build(&f, 44100, 2, 16, 1000, 300, 0);
    f.data[6] = 0x80;                           /* ID3 size not synchsafe */
    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_ERR_NOT_FLAC);
}

/* ------------------------------------------------------------------ tags */

#define PADDING_TYPE 1
#define PICTURE_TYPE 6
#define VORBIS_TYPE  4

/* Builds a file with the given comments and reads its tags through a
 * window of `window_size` bytes. */
static FlacStatus tags_of(FlacFixture *f, const char *const *comments, uint32_t window_size,
                          FlacTags *tags)
{
    uint8_t body[12000];
    FlacStreamInfo info;
    uint8_t window[4096];

    if (f->size == 0)
        fixture_build(f, 44100, 2, 16, 1000, 0, 0);
    if (comments)
        fixture_add_block(f, VORBIS_TYPE, body, vorbis_comment(body, comments));
    CHECK_EQ(flac_read_streaminfo(fixture_read, f, &info), FLAC_OK);
    return flac_read_metadata(fixture_read, f, &info, window, window_size, tags, NULL);
}

static void tags_basic(void)
{
    static const char *const c[] = {
        "TITLE=Su Ley", "artist=Mafalda", "Album=Palabras Mayores", "DATE=2016-02-17",
        "GENRE=Ska", "TRACKNUMBER=7", "TITLE=Second title", NULL,
    };
    FlacFixture f = { .size = 0 };
    FlacTags t;

    CHECK_EQ(tags_of(&f, c, 4096, &t), FLAC_OK);
    CHECK_STR(t.value[FLAC_TAG_TITLE], "Su Ley");               /* first value wins */
    CHECK_STR(t.value[FLAC_TAG_ARTIST], "Mafalda");             /* keys ignore case */
    CHECK_STR(t.value[FLAC_TAG_ALBUM], "Palabras Mayores");
    CHECK_STR(t.value[FLAC_TAG_DATE], "2016-02-17");
    CHECK_STR(t.value[FLAC_TAG_GENRE], "Ska");
}

static void tags_year(void)
{
    static const char *const only_year[] = { "YEAR=1999", NULL };
    static const char *const year_then_date[] = { "YEAR=1999", "DATE=2001", NULL };
    FlacFixture f = { .size = 0 };
    FlacTags t;

    CHECK_EQ(tags_of(&f, only_year, 4096, &t), FLAC_OK);
    CHECK_STR(t.value[FLAC_TAG_DATE], "1999");
    f.size = 0;
    CHECK_EQ(tags_of(&f, year_then_date, 4096, &t), FLAC_OK);
    CHECK_STR(t.value[FLAC_TAG_DATE], "2001");                  /* DATE beats YEAR */
}

static void tags_layout(void)
{
    static char lyrics[6000];
    memset(lyrics, 'x', sizeof(lyrics) - 1);
    memcpy(lyrics, "LYRICS=", 7);
    const char *const c[] = { "ARTIST=A", lyrics, "TITLE=After the lyrics", NULL };
    uint8_t pad[3000] = { 0 };
    FlacFixture f = { .size = 0 };
    FlacTags t;

    /* Other blocks first, and a comment far larger than the window. */
    fixture_build(&f, 44100, 2, 16, 1000, 0, 0);
    fixture_add_block(&f, PADDING_TYPE, pad, sizeof(pad));
    fixture_add_block(&f, PICTURE_TYPE, pad, 1000);
    CHECK_EQ(tags_of(&f, c, 256, &t), FLAC_OK);
    CHECK_STR(t.value[FLAC_TAG_ARTIST], "A");
    CHECK_STR(t.value[FLAC_TAG_TITLE], "After the lyrics");

    /* After an ID3v2 tag. */
    static const char *const d[] = { "TITLE=Tagged", NULL };
    fixture_build(&f, 44100, 2, 16, 1000, 200, 0);
    CHECK_EQ(tags_of(&f, d, 4096, &t), FLAC_OK);
    CHECK_STR(t.value[FLAC_TAG_TITLE], "Tagged");

    /* No VORBIS_COMMENT block. */
    fixture_build(&f, 44100, 2, 16, 1000, 0, 0);
    fixture_add_block(&f, PADDING_TYPE, pad, 100);
    CHECK_EQ(tags_of(&f, NULL, 4096, &t), FLAC_OK);
    CHECK_STR(t.value[FLAC_TAG_TITLE], "");
}

static void tags_values(void)
{
    /* FLAC_TAG_MAX - 1 ASCII bytes, then a 2-byte character that does not fit. */
    char title[FLAC_TAG_MAX + 64] = "TITLE=";
    memset(title + 6, 'a', FLAC_TAG_MAX - 1);
    strcpy(title + 6 + FLAC_TAG_MAX - 1, "\xC3\xA9tail");
    static const char *const odd[] = {
        "NOEQUALSSIGN", "GENRE=", "ARTIST=Bj\xC3\xB6rk", "ALBUM=a\0b", NULL,
    };
    FlacFixture f = { .size = 0 };
    FlacTags t;

    const char *const c[] = { title, NULL };
    CHECK_EQ(tags_of(&f, c, 4096, &t), FLAC_OK);
    CHECK_EQ(strlen(t.value[FLAC_TAG_TITLE]), FLAC_TAG_MAX - 1); /* cut before the character */

    f.size = 0;
    CHECK_EQ(tags_of(&f, odd, 4096, &t), FLAC_OK);
    CHECK_STR(t.value[FLAC_TAG_GENRE], "");
    CHECK_STR(t.value[FLAC_TAG_ARTIST], "Bj\xC3\xB6rk");
}

static void tags_damaged(void)
{
    static const char *const c[] = { "TITLE=Kept", "ARTIST=Lost", NULL };
    FlacFixture f = { .size = 0 };
    FlacTags t;

    fixture_build(&f, 44100, 2, 16, 1000, 0, 0);
    uint8_t body[256];
    uint32_t len = vorbis_comment(body, c);
    /* The second comment claims to run past the end of the block. */
    uint32_t second = len - 4 - (uint32_t)strlen("ARTIST=Lost");
    uint32_t huge = 100000;
    memcpy(body + second, &huge, 4);
    fixture_add_block(&f, VORBIS_TYPE, body, len);
    CHECK_EQ(tags_of(&f, NULL, 4096, &t), FLAC_OK);
    CHECK_STR(t.value[FLAC_TAG_TITLE], "Kept");
    CHECK_STR(t.value[FLAC_TAG_ARTIST], "");
}

/* --------------------------------------------------------------- picture */

/* A PICTURE block body; returns its length. The image data are `len`
 * bytes of 0xAB. */
static uint32_t picture_block(uint8_t *out, uint32_t type, const char *mime, uint32_t len)
{
    uint8_t *p = out;
    uint32_t ml = (uint32_t)strlen(mime);
    const uint32_t fields[] = { type, ml };
    for (int i = 0; i < 2; i++, p += 4)
        p[0] = fields[i] >> 24, p[1] = fields[i] >> 16, p[2] = fields[i] >> 8, p[3] = fields[i];
    memcpy(p, mime, ml);
    p += ml;
    memset(p, 0, 4 + 16);               /* empty description, 0x0 size */
    p += 4 + 16;
    p[0] = len >> 24, p[1] = len >> 16, p[2] = len >> 8, p[3] = len;
    p += 4;
    memset(p, 0xAB, len);
    return (uint32_t)(p + len - out);
}

static void pictures(void)
{
    FlacFixture f;
    FlacStreamInfo info;
    FlacTags t;
    FlacPicture pic;
    uint8_t body[4096], window[4096];

    /* A PNG, then a JPEG back cover, then the JPEG front cover: the front
     * cover wins, whatever the order. */
    fixture_build(&f, 44100, 2, 16, 1000, 0, 0);
    fixture_add_block(&f, 6, body, picture_block(body, 3, "image/png", 100));
    fixture_add_block(&f, 6, body, picture_block(body, 4, "image/jpeg", 200));
    uint32_t front_at = f.size;
    fixture_add_block(&f, 6, body, picture_block(body, 3, "IMAGE/JPG", 300));
    static const char *const c[] = { "TITLE=x", NULL };
    fixture_add_block(&f, 4, body, vorbis_comment(body, c));

    CHECK_EQ(flac_read_streaminfo(fixture_read, &f, &info), FLAC_OK);
    CHECK_EQ(flac_read_metadata(fixture_read, &f, &info, window, sizeof(window), &t, &pic),
             FLAC_OK);
    CHECK_EQ(pic.length, 300);
    CHECK_EQ(pic.type, 3);
    CHECK_EQ(pic.offset, front_at + 4 + 8 + 9 + 4 + 16 + 4);
    CHECK_EQ(f.data[pic.offset], 0xAB);
    CHECK_STR(t.value[FLAC_TAG_TITLE], "x");

    /* Only a back cover: taken. A data length past the block: ignored. */
    fixture_build(&f, 44100, 2, 16, 1000, 0, 0);
    fixture_add_block(&f, 6, body, picture_block(body, 4, "image/jpeg", 50));
    uint32_t len = picture_block(body, 3, "image/jpeg", 60);
    body[len - 60 - 1] = 0xFF;          /* data length -> 0x..FF, too big */
    fixture_add_block(&f, 6, body, len);
    CHECK_EQ(flac_read_metadata(fixture_read, &f, &info, window, sizeof(window), &t, &pic),
             FLAC_OK);
    CHECK_EQ(pic.length, 50);
    CHECK_EQ(pic.type, 4);
}

void test_flac_meta(void)
{
    plain();
    extreme_fields();
    id3v2();
    invalid();
    tags_basic();
    tags_year();
    tags_layout();
    tags_values();
    tags_damaged();
    pictures();
}
