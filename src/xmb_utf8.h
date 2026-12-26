/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - XMB patch that decodes WAV LIST/INFO tags as UTF-8.
 *
 * music_browser reads INAM, IPRD, IART and IGNR from WAV files and hands
 * them to content_browser's string constructor (0xB00B60B6) with encoding
 * 0x00F0 (system locale codepage). Firmware 6.60/6.61 already supports
 * UTF-8 (0x3084, used by MP3 ID3v2.4 via scePaf:D229572C). Switching
 * those four call sites to 0x3084 lets CJK and other Unicode tags render
 * natively with zero trampoline code.
 */
#ifndef XMBFLAC_XMB_UTF8_H
#define XMBFLAC_XMB_UTF8_H

#include <psploadcore.h>

/* From the module start handler, for the XMB modules (see xmb_patch.h). */
void xmb_utf8_on_module_start(SceModule *mod);

#endif /* XMBFLAC_XMB_UTF8_H */
