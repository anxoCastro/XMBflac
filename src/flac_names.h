/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - the set of virtual WAV names that are FLAC files, for the XMB
 * patches that label them (xmb_codec.c). Pure code.
 *
 * The XMB code that draws a track only knows its file name, in UTF-16.
 * The kernel side adds every FLAC it lists, by key, with its format (bits
 * per sample and channels, for the codec text); the trampolines look a
 * name up without calling into the kernel. The table is a cache: 2-way
 * sets of { key, info } entries, a collision forgets the oldest name (that
 * track then shows as PCM).
 *
 * key: FNV-1a over the name's UTF-16 code units, ASCII letters lowered,
 * at most FLAC_NAME_MAX units; 0 is never a key (empty slot).
 */
#ifndef XMBFLAC_FLAC_NAMES_H
#define XMBFLAC_FLAC_NAMES_H

#include <stdbool.h>
#include <stdint.h>

#define FLAC_NAMES_SETS     512
#define FLAC_NAMES_WAYS     2
#define FLAC_NAMES_ENTRY    2       /* words: key, info */
#define FLAC_NAMES_WORDS    (FLAC_NAMES_SETS * FLAC_NAMES_WAYS * FLAC_NAMES_ENTRY)
#define FLAC_NAME_MAX       256     /* UTF-16 units; longer names never match */

#define FLAC_NAME_FNV_BASIS 0x811C9DC5u
#define FLAC_NAME_FNV_PRIME 0x01000193u

/* Key of a UTF-8 name, as the trampolines compute it from UTF-16; 0 if it
 * is too long or not valid UTF-8. */
uint32_t flac_name_key(const char *utf8);

/* Key of a NUL-terminated UTF-16 name; 0 if too long. The reference for
 * the trampoline code. */
uint32_t flac_name_key16(const uint16_t *name);

/* The info of a name: bits per sample in the low byte, channels in the
 * next one. Never 0 for a real stream (bits >= 4). */
#define FLAC_NAME_INFO(bits, channels)  ((uint32_t)(bits) | ((uint32_t)(channels) << 8))
#define FLAC_NAME_INFO_BITS(info)       ((info) & 0xFF)
#define FLAC_NAME_INFO_CHANNELS(info)   (((info) >> 8) & 0xFF)

/* Adds `key` with `info`, or updates its info. */
void flac_names_add(uint32_t *table, uint32_t key, uint32_t info);

/* The info of `key`, or 0 if it is not in the table. */
uint32_t flac_names_get(const uint32_t *table, uint32_t key);

static inline bool flac_names_has(const uint32_t *table, uint32_t key)
{
    return flac_names_get(table, key) != 0;
}

#endif /* XMBFLAC_FLAC_NAMES_H */
