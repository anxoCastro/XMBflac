/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - trampoline code for the XMB patches (xmb_cover.c, xmb_codec.c,
 * xmb_utf8.c).
 * Pure: addresses come in as parameters, so the code can be checked on the
 * host. Each builder returns the words written, or 0 if `capacity` is too
 * small.
 */
#ifndef XMBFLAC_XMB_TRAMP_H
#define XMBFLAC_XMB_TRAMP_H

#include <stdint.h>

#define XMB_TRACK_TYPE_WAV      6
#define XMB_TRACK_TYPE_WMA      10
#define XMB_SUBTYPE_COVER       7
#define XMB_IMAGE_LOADER_SIZE   312     /* bytes */

/*
 * Folder cover selector. Replaces "li v0,10; beq a2,v0,wma; move a2,sp":
 * jumps to `wma` for type 10, as before; for WAV (type 6) stores the cover
 * slot's size at sp+0 and offset at sp+4; then resumes at `resume` with
 * v0 = 10 and a2 = sp, as the original left them.
 */
uint32_t tramp_folder_cover(uint32_t *code, uint32_t capacity, uint32_t wma, uint32_t resume);

/*
 * Cover resource of the WAV track class, entered from GetResource's jump
 * table (a3 = this, a1 = subtype). For the cover subtype, allocates a
 * loader with `alloc` and starts it with `loader_init` on the cover slot;
 * returns it in v1 (0 otherwise or if out of memory) through `epilogue`.
 */
uint32_t tramp_track_cover(uint32_t *code, uint32_t capacity, uint32_t alloc,
                           uint32_t loader_init, uint32_t epilogue);

/* ------------------------------------------------- FLAC codec labels */

#define XMB_ITEM_NAME           40      /* UTF-16 file name */
#define XMB_ITEM_TYPE           44      /* track type */
#define XMB_CODEC_LPCM          4       /* codec of a WAV, for its text */
#define XMB_ICON_PCM            4       /* icon type of a WAV */
#define XMB_ICON_FLAC           64      /* ours: no codec has it */
#define XMB_ICON_SLOTS          9       /* the XMB's icon texture slots */
#define XMB_SHADOW_DELTA        0x24    /* from the icon slots to the shadow ones */

/*
 * is_flac(a0 = list item) -> v0 = the name's info (FLAC_NAME_INFO, never 0)
 * if it is a WAV track whose name is in the FLAC name set at `table`
 * (flac_names.h), else 0. A leaf that only uses t0-t5, hi and lo.
 */
uint32_t tramp_is_flac(uint32_t *code, uint32_t capacity, uint32_t table);

/*
 * flac_text(a0 = codec text, a1 = info from is_flac) -> v0: a copy in `buf`
 * (`units` UTF-16 units, NUL included) with the codec name, the leading
 * run of letters, replaced, and %1 and %2 filled with the FLAC's bits per
 * sample and channels (the XMB would fill them from the WAV, always 16
 * bits): "PCM linear %1 bits %2 can." -> "FLAC 24 bits 2 can.". A leaf
 * that only uses a0, t1-t7.
 */
uint32_t tramp_flac_text(uint32_t *code, uint32_t capacity, uint32_t buf, uint32_t units);

/*
 * Replaces the music_browser calls to content_browser's codec text
 * function `orig`(a0, a1 = codec), made while s8 holds the list item:
 * for linear PCM and a FLAC item, returns flac_text of the text and the
 * item's info.
 */
uint32_t tramp_codec_text(uint32_t *code, uint32_t capacity, uint32_t orig, uint32_t is_flac,
                          uint32_t flac_text);

/*
 * Wraps music_browser's icon type function (a0 = item), whose first two
 * instructions `first` are moved here and which goes on at `resume`:
 * XMB_ICON_PCM becomes XMB_ICON_FLAC for FLAC items.
 */
uint32_t tramp_icon_type(uint32_t *code, uint32_t capacity, const uint32_t first[2],
                         uint32_t resume, uint32_t is_flac);

/* The slot, negative as a signed number, whose (slot << 2) + `slots` is
 * `holder` (word aligned). */
static inline uint32_t xmb_icon_slot_for(uint32_t holder, uint32_t slots)
{
    return 0x80000000u | ((holder - slots) >> 2);
}

/*
 * Replaces the first two instructions of the function that turns an icon
 * type (a0) into a texture slot, "sltiu v0,a0,9; beqz v0,out; li v1,9":
 * XMB_ICON_FLAC gives `slot`; other types go on at `table` (below 9) or
 * `out` (v1 = 9), as before.
 */
uint32_t tramp_icon_slot(uint32_t *code, uint32_t capacity, uint32_t slot, uint32_t table,
                         uint32_t out);

/*
 * Takes the place of the call `assign`(a0, a1) that stores the codec
 * shadow texture while music_browser loads its textures. After it, fills
 * the holders at `holders` (icon) and `holders` + XMB_SHADOW_DELTA
 * (shadow): the icon with get_texture(&tmp, *plugin, name), the shadow
 * with the codec shadow just stored. `assign`(&holder, texture) keeps a
 * reference; the temporary one is dropped with assign(&tmp, 0).
 */
uint32_t tramp_texture_load(uint32_t *code, uint32_t capacity, uint32_t assign,
                            uint32_t get_texture, uint32_t plugin, uint32_t name,
                            uint32_t holders);

/* Takes the place of a call assign(a0, 0) while music_browser frees its
 * textures: frees ours too, then makes the call. */
uint32_t tramp_texture_release(uint32_t *code, uint32_t capacity, uint32_t assign,
                               uint32_t holders);

/* ------------------------------------------------------ WAV tag text */

#define XMB_TEXT_LOCALE         0x00F0  /* the system's code page */
#define XMB_TEXT_UTF8           0x3084

/*
 * Goes before the string constructor `ctor`(a0, a1 = text, a2 = bytes,
 * a3 = encoding): makes a3 XMB_TEXT_UTF8 if the text, up to its NUL or a2
 * bytes, is valid UTF-8 with some character outside ASCII. Any other text
 * keeps its encoding. Only uses t0-t7.
 */
uint32_t tramp_text_encoding(uint32_t *code, uint32_t capacity, uint32_t ctor);

#endif /* XMBFLAC_XMB_TRAMP_H */
