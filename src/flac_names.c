/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - set of FLAC names (see flac_names.h).
 */
#include <stddef.h>

#include "flac_names.h"

typedef struct {
    uint32_t hash;
    uint32_t units;
} KeyState;

static void key_unit(KeyState *k, uint32_t unit)
{
    if (unit >= 'A' && unit <= 'Z')
        unit += 'a' - 'A';
    k->hash = (k->hash ^ unit) * FLAC_NAME_FNV_PRIME;
    k->units++;
}

static uint32_t key_end(const KeyState *k)
{
    if (k->units > FLAC_NAME_MAX)
        return 0;
    return k->hash ? k->hash : 1;
}

uint32_t flac_name_key16(const uint16_t *name)
{
    KeyState k = { FLAC_NAME_FNV_BASIS, 0 };
    for (; *name && k.units <= FLAC_NAME_MAX; name++)
        key_unit(&k, *name);
    return key_end(&k);
}

uint32_t flac_name_key(const char *utf8)
{
    KeyState k = { FLAC_NAME_FNV_BASIS, 0 };
    const uint8_t *p = (const uint8_t *)utf8;
    while (*p && k.units <= FLAC_NAME_MAX) {
        uint32_t c = *p++, extra, min;
        if (c < 0x80) {
            extra = 0, min = 0;
        } else if ((c & 0xE0) == 0xC0) {
            extra = 1, min = 0x80, c &= 0x1F;
        } else if ((c & 0xF0) == 0xE0) {
            extra = 2, min = 0x800, c &= 0x0F;
        } else if ((c & 0xF8) == 0xF0) {
            extra = 3, min = 0x10000, c &= 0x07;
        } else {
            return 0;
        }
        for (; extra; extra--, p++) {
            if ((*p & 0xC0) != 0x80)
                return 0;
            c = (c << 6) | (*p & 0x3F);
        }
        if (c < min || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000))
            return 0;
        if (c >= 0x10000) {
            c -= 0x10000;
            key_unit(&k, 0xD800 | (c >> 10));
            key_unit(&k, 0xDC00 | (c & 0x3FF));
        } else {
            key_unit(&k, c);
        }
    }
    return key_end(&k);
}

static uint32_t *set_of(const uint32_t *table, uint32_t key)
{
    return (uint32_t *)table + (key % FLAC_NAMES_SETS) * FLAC_NAMES_WAYS * FLAC_NAMES_ENTRY;
}

void flac_names_add(uint32_t *table, uint32_t key, uint32_t info)
{
    if (key == 0 || info == 0)
        return;
    uint32_t *set = set_of(table, key);
    for (int way = 0; way < FLAC_NAMES_WAYS; way++, set += FLAC_NAMES_ENTRY) {
        if (set[0] == key) {
            set[1] = info;
            return;
        }
    }
    /* New: the oldest name goes. */
    set = set_of(table, key);
    set[2] = set[0];
    set[3] = set[1];
    set[0] = key;
    set[1] = info;
}

uint32_t flac_names_get(const uint32_t *table, uint32_t key)
{
    const uint32_t *set = set_of(table, key);
    if (key == 0)
        return 0;
    for (int way = 0; way < FLAC_NAMES_WAYS; way++, set += FLAC_NAMES_ENTRY) {
        if (set[0] == key)
            return set[1];
    }
    return 0;
}
