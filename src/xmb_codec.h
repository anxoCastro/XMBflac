/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - XMB patches that label the virtual WAVs as FLAC.
 *
 * Two features, in music_browser, for firmware 6.60/6.61:
 *
 *  - codec text: Information says "FLAC 16 bits 2 ch." instead of
 *    "PCM linear 16 bits 2 ch.", with the FLAC's own bits and channels;
 *  - icon: the track list shows a FLAC icon instead of the PCM one, as a
 *    codec type of its own (see xmb_codec.c and rco_icon.h).
 *
 * The XMB code only has the track's file name, so the I/O hooks register
 * every FLAC they list (xmb_codec_add_name) in a name set the trampolines
 * read directly (flac_names.h). A real WAV named like a listed FLAC gets
 * the label too.
 */
#ifndef XMBFLAC_XMB_CODEC_H
#define XMBFLAC_XMB_CODEC_H

#include <psploadcore.h>

/* From the module start handler, for the XMB modules (see xmb_patch.h). */
void xmb_codec_on_module_start(SceModule *mod);

/* Adds the virtual WAV name `name` (UTF-8, no folder) of a FLAC with
 * `bits` per sample and `channels`. Does nothing until music_browser has
 * loaded once. */
void xmb_codec_add_name(const char *name, unsigned bits, unsigned channels);

#endif /* XMBFLAC_XMB_CODEC_H */
