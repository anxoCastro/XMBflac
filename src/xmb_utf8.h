/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - XMB patch that shows UTF-8 tags of WAV files.
 *
 * music_browser reads INAM, IPRD, IART and IGNR from WAV files and hands
 * them to content_browser's string constructor (0xB00B60B6) with encoding
 * 0x00F0, the system's code page. The XMB also knows UTF-8 (0x3084, which
 * MP3 ID3v2.4 tags use). Those four calls serve every WAV, not only our
 * virtual ones, so they go through a trampoline that picks UTF-8 only for
 * texts that are valid UTF-8 (tramp_text_encoding): real WAVs with Latin-1
 * tags look as they always did.
 */
#ifndef XMBFLAC_XMB_UTF8_H
#define XMBFLAC_XMB_UTF8_H

#include <psploadcore.h>
#include <stdbool.h>

/* From the module start handler, for the XMB modules (see xmb_patch.h). */
void xmb_utf8_on_module_start(SceModule *mod);

/* Whether the loaded music_browser is patched, so it can read UTF-8 tags. */
bool xmb_utf8_active(void);

#endif /* XMBFLAC_XMB_UTF8_H */
