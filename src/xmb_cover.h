/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - XMB patches that make it show the cover of the virtual WAVs.
 *
 * The XMB only looks for cover art in MP3, MP4 and WMA files, and limits
 * images to 720x720. Four features, for firmware 6.60/6.61:
 *
 *  - image limit: 720 -> COVER_MAX_DIM, in content_browser and
 *    music_browser;
 *  - decoder memory: larger covers must leave enough for the XMB's screens;
 *  - folder cover: the folder view's cover selector also answers WAV
 *    tracks, with the fixed cover slot (see wav.h);
 *  - track cover: the WAV track class gets the cover resource that MP3
 *    tracks have, pointing at the same slot.
 *
 * For a real WAV, the XMB reads the slot, finds no JPEG and shows nothing.
 */
#ifndef XMBFLAC_XMB_COVER_H
#define XMBFLAC_XMB_COVER_H

#include <psploadcore.h>

/* From the module start handler, for the XMB modules (see xmb_patch.h):
 * patches those this feature needs. */
void xmb_cover_on_module_start(SceModule *mod);

#endif /* XMBFLAC_XMB_COVER_H */
