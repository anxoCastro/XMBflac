/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - UTF-8 WAV tags in the XMB (see xmb_utf8.h).
 *
 * Offsets are relative to music_browser's text_addr, and are the same in
 * 6.60 and 6.61.
 */
#define LOG_TAG "utf8"

#include <string.h>

#include "log.h"
#include "mips.h"
#include "sysctrl.h"
#include "xmb_patch.h"
#include "xmb_tramp.h"
#include "xmb_utf8.h"

#define CB_STRING_CTOR      0xB00B60B6
#define CB_STRING_STUB      0x29AF8

/* The string constructor calls for IGNR, IART, IPRD and INAM. Each one's
 * delay slot sets the encoding. */
static const u32 k_wav_tag_calls[] = { 0x1E5B8, 0x1E638, 0x1E678, 0x1E6B8 };
#define WAV_TAG_CALLS (sizeof(k_wav_tag_calls) / sizeof(k_wav_tag_calls[0]))

static volatile bool g_active;

bool xmb_utf8_active(void)
{
    return g_active;
}

void xmb_utf8_on_module_start(SceModule *mod)
{
    if (strcmp(mod->modname, XMB_MUSIC_BROWSER) != 0)
        return;
    g_active = false;                   /* a new, unpatched instance */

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
        expect[2 + i * 2] = (PatchWord){ k_wav_tag_calls[i] + 4, LI(R_A3, XMB_TEXT_LOCALE) };
    }
    if (!patch_expect(mod, "wav utf8", expect, sizeof(expect) / sizeof(expect[0])))
        return;

    enum { WORDS = 72 };
    u32 *code = patch_code_alloc(WORDS);
    if (!code || !tramp_text_encoding(code, WORDS, ctor) ||
        !mips_can_jump(base, (u32)code) || !mips_can_jump((u32)code, ctor)) {
        LOG_E("wav utf8: trampoline does not fit or reach");
        return;
    }
    for (u32 i = 0; i < WAV_TAG_CALLS; i++)
        patch_write(mod, k_wav_tag_calls[i], JAL(code));
    g_active = true;
    LOG_I("wav utf8: %u calls -> %08X", (unsigned)WAV_TAG_CALLS, (unsigned)code);
}
