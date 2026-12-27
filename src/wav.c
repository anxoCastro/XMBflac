/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - virtual WAV layout (see wav.h).
 */
#include <string.h>

#include "wav.h"

#define WAVE_FORMAT_PCM 1
#define RIFF_CHUNK_HEADER 8             /* id + size */
#define FMT_CHUNK_SIZE 16

/* Rates the XMB accepted for 16-bit WAV in the research tests. */
bool wav_rate_supported(uint32_t rate)
{
    switch (rate) {
    case 11025:
    case 22050:
    case 32000:
    case 44100:
    case 48000:
        return true;
    default:
        return false;
    }
}

WavStatus wav_layout_for(const FlacStreamInfo *flac, WavLayout *layout)
{
    if (!wav_rate_supported(flac->sample_rate))
        return WAV_ERR_RATE;
    if (flac->channels > 2)
        return WAV_ERR_CHANNELS;
    if (flac->total_samples == 0)
        return WAV_ERR_LENGTH;

    uint32_t block_align = flac->channels * (WAV_BITS_PER_SAMPLE / 8);
    uint64_t data_size = flac->total_samples * block_align;
    if (data_size > UINT32_MAX - WAV_DATA_OFFSET)
        return WAV_ERR_TOO_LARGE;

    layout->sample_rate = flac->sample_rate;
    layout->channels = flac->channels;
    layout->frames = (uint32_t)flac->total_samples;
    layout->data_offset = WAV_DATA_OFFSET;
    layout->data_size = (uint32_t)data_size;
    layout->file_size = WAV_DATA_OFFSET + (uint32_t)data_size;
    return WAV_OK;
}

static uint8_t *put_tag(uint8_t *p, const char tag[4])
{
    p[0] = tag[0];
    p[1] = tag[1];
    p[2] = tag[2];
    p[3] = tag[3];
    return p + 4;
}

static uint8_t *put_le16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    return p + 2;
}

static uint8_t *put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
    return p + 4;
}

/* ------------------------------------------------------------- LIST/INFO */

/* Next code point of a UTF-8 string; U+FFFD for an invalid sequence. */
static uint32_t utf8_next(const uint8_t **s)
{
    const uint8_t *p = *s;
    uint32_t c = *p++;
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (c >= 0x80 && extra == 0) {
        *s = p;
        return 0xFFFD;                  /* stray continuation byte */
    }
    c &= 0x7F >> extra;
    for (; extra > 0; extra--, p++) {
        if ((*p & 0xC0) != 0x80) {
            *s = p;
            return 0xFFFD;              /* truncated sequence */
        }
        c = (c << 6) | (*p & 0x3F);
    }
    *s = p;
    return c;
}

/* ASCII look-alikes for common characters outside Latin-1. */
static const char *latin1_fallback(uint32_t c)
{
    switch (c) {
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2212:
        return "-";
    case 0x2018: case 0x2019: case 0x201A: case 0x2032:
        return "'";
    case 0x201C: case 0x201D: case 0x201E: case 0x2033:
        return "\"";
    case 0x2026:
        return "...";
    default:
        return "?";
    }
}

/* UTF-8 -> Latin-1, NUL-terminated, at most `max` bytes with the NUL.
 * Returns the length with the NUL. */
static uint32_t to_latin1(const char *utf8, uint8_t *out, uint32_t max)
{
    const uint8_t *s = (const uint8_t *)utf8;
    uint32_t n = 0;
    while (*s) {
        uint32_t c = utf8_next(&s);
        if (c <= 0xFF) {
            if (n + 2 > max)
                break;
            out[n++] = (uint8_t)c;
        } else {
            const char *alt = latin1_fallback(c);
            uint32_t len = strlen(alt);
            if (n + len + 1 > max)
                break;
            memcpy(out + n, alt, len);
            n += len;
        }
    }
    out[n++] = '\0';
    return n;
}

static bool is_cont(uint8_t b)
{
    return (b & 0xC0) == 0x80;
}

/* Copies valid UTF-8 (RFC 3629), replacing invalid bytes with '?',
 * NUL-terminated, at most `max` bytes with the NUL, cutting only on a
 * whole character boundary. Returns the length with the NUL. */
static uint32_t copy_utf8(const char *utf8, uint8_t *out, uint32_t max)
{
    const uint8_t *s = (const uint8_t *)utf8;
    uint32_t n = 0;

    while (*s) {
        uint8_t b0 = s[0];
        uint32_t len = 1;
        bool valid = false;

        if (b0 < 0x80) {
            len = 1;
            valid = true;
        } else if (b0 >= 0xC2 && b0 <= 0xDF && is_cont(s[1])) {
            len = 2;
            valid = true;
        } else if (b0 >= 0xE0 && b0 <= 0xEF && is_cont(s[1]) && is_cont(s[2]) &&
                   !(b0 == 0xE0 && s[1] < 0xA0) &&
                   !(b0 == 0xED && s[1] >= 0xA0)) {
            len = 3;
            valid = true;
        } else if (b0 >= 0xF0 && b0 <= 0xF4 && is_cont(s[1]) && is_cont(s[2]) &&
                   is_cont(s[3]) &&
                   !(b0 == 0xF0 && s[1] < 0x90) &&
                   !(b0 == 0xF4 && s[1] >= 0x90)) {
            len = 4;
            valid = true;
        }

        if (valid) {
            if (n + len + 1 > max)
                break;
            memcpy(out + n, s, len);
            n += len;
            s += len;
        } else {
            if (n + 2 > max)
                break;
            out[n++] = '?';
            s += 1;
        }
    }
    out[n++] = '\0';
    return n;
}

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* Neither encoding is ever longer than the UTF-8 input: invalid bytes
 * become a single '?', and ASCII fallbacks are never longer than the
 * character they replace. */
#define INFO_TEXT_MAX (FLAC_TAG_MAX + 1)

/* One INFO subchunk: id, size, NUL-terminated text, padded to even. */
static uint8_t *put_info(uint8_t *p, const char id[4], const char *utf8, WavTextEncoding enc)
{
    uint8_t *text = p + RIFF_CHUNK_HEADER;
    uint32_t len = enc == WAV_TEXT_UTF8 ? copy_utf8(utf8, text, INFO_TEXT_MAX)
                                        : to_latin1(utf8, text, INFO_TEXT_MAX);
    put_tag(p, id);
    put_le32(p + 4, len);
    if (len & 1)
        p[RIFF_CHUNK_HEADER + len++] = 0;
    return p + RIFF_CHUNK_HEADER + len;
}

/* The LIST/INFO chunk at `p`; returns its end (p itself if no tags). */
static uint8_t *put_list(uint8_t *p, const FlacTags *tags, WavTextEncoding enc)
{
    static const char k_ids[FLAC_TAG_COUNT][5] = {
        [FLAC_TAG_TITLE] = "INAM", [FLAC_TAG_ARTIST] = "IART", [FLAC_TAG_ALBUM] = "IPRD",
        [FLAC_TAG_DATE] = "ICRD", [FLAC_TAG_GENRE] = "IGNR",
    };
    uint8_t *q = p + RIFF_CHUNK_HEADER + 4;     /* after "LIST" size "INFO" */

    for (int t = 0; tags && t < FLAC_TAG_COUNT; t++) {
        const char *v = tags->value[t];
        if (v[0] == '\0')
            continue;
        char year[5];
        if (t == FLAC_TAG_DATE && is_digit(v[0]) && is_digit(v[1]) && is_digit(v[2]) &&
            is_digit(v[3])) {
            memcpy(year, v, 4);         /* "2016-02-17" -> "2016" */
            year[4] = '\0';
            v = year;
        }
        q = put_info(q, k_ids[t], v, enc);
    }
    if (q == p + RIFF_CHUNK_HEADER + 4)
        return p;                       /* no tags: no LIST chunk */

    put_tag(p, "LIST");
    put_le32(p + 4, (uint32_t)(q - p) - RIFF_CHUNK_HEADER);
    put_tag(p + RIFF_CHUNK_HEADER, "INFO");
    return q;
}

/* RIFF and fmt headers, the largest possible LIST and the JUNK header. */
_Static_assert(12 + 24 + 12 + FLAC_TAG_COUNT * (RIFF_CHUNK_HEADER + INFO_TEXT_MAX + 1) +
               RIFF_CHUNK_HEADER <= WAV_HEADER_SIZE,
               "WAV_HEADER_SIZE too small for the tags");

void wav_write_header(const WavLayout *layout, const FlacTags *tags, WavTextEncoding enc,
                      uint8_t out[WAV_HEADER_SIZE])
{
    uint32_t block_align = layout->channels * (WAV_BITS_PER_SAMPLE / 8);
    uint8_t *p = out;

    p = put_tag(p, "RIFF");
    p = put_le32(p, layout->file_size - RIFF_CHUNK_HEADER);
    p = put_tag(p, "WAVE");

    p = put_tag(p, "fmt ");
    p = put_le32(p, FMT_CHUNK_SIZE);
    p = put_le16(p, WAVE_FORMAT_PCM);
    p = put_le16(p, layout->channels);
    p = put_le32(p, layout->sample_rate);
    p = put_le32(p, layout->sample_rate * block_align);    /* bytes per second */
    p = put_le16(p, block_align);
    p = put_le16(p, WAV_BITS_PER_SAMPLE);

    p = put_list(p, tags, enc);

    /* JUNK runs from here over the cover slot, up to the "data" header. */
    uint32_t junk_data = (uint32_t)(p - out) + RIFF_CHUNK_HEADER;
    put_tag(p, "JUNK");
    put_le32(p + 4, WAV_DATA_HEADER_OFFSET - junk_data);
    memset(out + junk_data, 0, WAV_HEADER_SIZE - junk_data);
}

void wav_write_data_header(const WavLayout *layout, uint8_t out[WAV_DATA_HEADER_SIZE])
{
    put_tag(out, "data");
    put_le32(out + 4, layout->data_size);
}
