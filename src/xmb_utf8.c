/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - native UTF-8 WAV tag decoding in the XMB (see xmb_utf8.h).
 *
 * Verified against decrypted PSP 6.60 music_browser.prx and
 * content_browser.prx (offsets match 6.61).
 */
#define LOG_TAG "utf8"

#include <string.h>

#include "log.h"
#include "mips.h"
#include "sysctrl.h"
#include "xmb_patch.h"
#include "xmb_utf8.h"

#define CB_STRING_CTOR      0xB00B60B6
#define CB_STRING_STUB      0x29AF8
#define XMB_ENCODING_LOCALE 0x00F0
#define XMB_ENCODING_UTF8   0x3084

/* Delay slots of the four WAV LIST/INFO string constructor calls:
 * IGNR (+0x1E5B8), IART (+0x1E638), IPRD (+0x1E678), INAM (+0x1E6B8). */
static const u32 k_wav_tag_calls[] = { 0x1E5B8, 0x1E638, 0x1E678, 0x1E6B8 };
#define WAV_TAG_CALLS (sizeof(k_wav_tag_calls) / sizeof(k_wav_tag_calls[0]))

void xmb_utf8_on_module_start(SceModule *mod)
{
    if (strcmp(mod->modname, XMB_MUSIC_BROWSER) != 0)
        return;

    u32 base = mod->text_addr;
    u32 ctor = sctrlHENFindFunction(XMB_CONTENT_BROWSER, "content_browser", CB_STRING_CTOR);
    if (!ctor) {
        LOG_W("wav utf8: no content_browser string ctor export: not patching");
        return;
    }

    PatchWord expect[1 + 2 * WAV_TAG_CALLS];
    expect[0] = (PatchWord){ CB_STRING_STUB, J(ctor) };
    for (u32 i = 0; i < WAV_TAG_CALLS; i++) {
        expect[1 + i * 2] = (PatchWord){ k_wav_tag_calls[i], JAL(base + CB_STRING_STUB) };
        expect[1 + i * 2 + 1] = (PatchWord){ k_wav_tag_calls[i] + 4, LI(R_A3, XMB_ENCODING_LOCALE) };
    }
    if (!patch_expect(mod, "wav utf8", expect, sizeof(expect) / sizeof(expect[0])))
        return;

    for (u32 i = 0; i < WAV_TAG_CALLS; i++)
        patch_write(mod, k_wav_tag_calls[i] + 4, LI(R_A3, XMB_ENCODING_UTF8));
    LOG_I("wav utf8: %u tag encodings 0x%04X -> 0x%04X", (unsigned)WAV_TAG_CALLS,
          XMB_ENCODING_LOCALE, XMB_ENCODING_UTF8);
}
