/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - FLAC codec labels in the XMB (see xmb_codec.h).
 *
 * Offsets are relative to music_browser's text_addr, from the 6.61 module
 * (research branch). Every feature checks the original code first.
 */
#define LOG_TAG "codec"

#include <pspkernel.h>
#include <pspsysmem_kernel.h>
#include <string.h>

#include "flac_names.h"
#include "log.h"
#include "mips.h"
#include "rco_icon.h"
#include "sysctrl.h"
#include "xmb_codec.h"
#include "xmb_patch.h"
#include "xmb_tramp.h"

#define PARTITION_USER  2
#define TEXT_UNITS      64          /* the rewritten codec text, NUL included */

/*
 * What the trampolines use, in user memory. Allocated when music_browser
 * first loads and kept from then on: the names outlive its reloads.
 */
typedef struct {
    u32 names[FLAC_NAMES_WORDS];
    u16 text[TEXT_UNITS];
    u32 holders[XMB_SHADOW_DELTA / 4 + 1];  /* icon, ..., shadow (see patch_icon) */
    char texture[32];                       /* the icon's name in the RCO */
} Shared;

static Shared *g_shared;

static Shared *shared(void)
{
    if (!g_shared) {
        SceUID id = sceKernelAllocPartitionMemory(PARTITION_USER, "xmbflac_names",
                                                  PSP_SMEM_High, sizeof(Shared), NULL);
        if (id < 0) {
            LOG_E("no memory for the FLAC names: %08X", (unsigned)id);
            return NULL;
        }
        Shared *s = sceKernelGetBlockHeadAddr(id);
        memset(s, 0, sizeof(*s));
        strcpy(s->texture, RCO_ICON_TEXTURE);
        g_shared = s;
    }
    return g_shared;
}

void xmb_codec_add_name(const char *name, unsigned bits, unsigned channels)
{
    Shared *s = g_shared;
    if (s)
        flac_names_add(s->names, flac_name_key(name), FLAC_NAME_INFO(bits, channels));
}

/* ------------------------------------------------------------ helpers */

/* is_flac and flac_text, shared by both features; 0 if they do not fit. */
static u32 g_is_flac, g_flac_text;

static bool build_helpers(void)
{
    Shared *s = shared();
    if (!s)
        return false;
    enum { IS_FLAC_WORDS = 64, TEXT_WORDS = 96 };
    u32 *is_flac = patch_code_alloc(IS_FLAC_WORDS);
    u32 *text = patch_code_alloc(TEXT_WORDS);
    if (!is_flac || !text ||
        !tramp_is_flac(is_flac, IS_FLAC_WORDS, (u32)s->names) ||
        !tramp_flac_text(text, TEXT_WORDS, (u32)s->text, TEXT_UNITS)) {
        LOG_E("FLAC helpers do not fit");
        return false;
    }
    g_is_flac = (u32)is_flac;
    g_flac_text = (u32)text;
    return true;
}

/* ---------------------------------------------------------- codec text */

/*
 * The function at +0xD600 builds the Information lines of a track, with
 * the list item in s8 (from a1, at +0xD60C). It asks content_browser for
 * the codec text (export 0x2AB605FF, through its import stub) at three
 * places; those calls are redirected to a trampoline.
 */
#define INFO_SET_ITEM   0xD60C
#define CODEC_STUB      0x297B0
#define CB_CODEC_TEXT   0x2AB605FF

static const u32 k_codec_calls[] = { 0xDC24, 0xDD50, 0xDD6C };
#define CODEC_CALLS (sizeof(k_codec_calls) / sizeof(k_codec_calls[0]))

static void patch_codec_text(SceModule *mod)
{
    u32 base = mod->text_addr;
    u32 orig = sctrlHENFindFunction(XMB_CONTENT_BROWSER, "content_browser", CB_CODEC_TEXT);
    PatchWord expect[2 + CODEC_CALLS] = {
        { INFO_SET_ITEM, MOVE(R_S8, R_A1) },
        { CODEC_STUB, J(orig) },                    /* the import, linked */
    };
    for (u32 i = 0; i < CODEC_CALLS; i++)
        expect[2 + i] = (PatchWord){ k_codec_calls[i], JAL(base + CODEC_STUB) };
    if (!orig) {
        LOG_W("codec text: no content_browser export: not patching");
        return;
    }
    if (!patch_expect(mod, "codec text", expect, 2 + CODEC_CALLS))
        return;

    enum { WORDS = 24 };
    u32 *code = patch_code_alloc(WORDS);
    if (!code || !tramp_codec_text(code, WORDS, orig, g_is_flac, g_flac_text) ||
        !mips_can_jump(base, (u32)code) || !mips_can_jump((u32)code, orig)) {
        LOG_E("codec text: trampoline does not fit or reach");
        return;
    }
    for (u32 i = 0; i < CODEC_CALLS; i++)
        patch_write(mod, k_codec_calls[i], JAL(code));
    LOG_I("codec text: %u calls -> %08X", (unsigned)CODEC_CALLS, (unsigned)code);
}

/* --------------------------------------------------------------- icon */

/*
 * The track list draws a codec icon in three places. Each gets the item's
 * icon type from +0x6E18 (a WAV's is its codec, 4), turns it into a slot
 * with +0x6DA4 (types up to 8 map to themselves, the rest to 9), and, if
 * the slot is below 9 (a signed compare), uses the texture holders
 * &icons[slot] and &shadows[slot] (shadows = icons + 0x24). The textures
 * come from the RCO by name, loaded at start-up into the holders and
 * released on exit.
 *
 * FLAC gets a type of its own, with no texture taken from another codec:
 *
 *  - +0x6E18 returns XMB_ICON_FLAC for FLAC items (tramp_icon_type);
 *  - +0x6DA4 maps it to a negative slot whose &icons[slot] is our icon
 *    holder in user memory, so &shadows[slot] lands on our shadow holder,
 *    0x24 after it (tramp_icon_slot). The address is slot << 2: the shift
 *    drops the top two bits, so setting the sign bit gives a negative
 *    slot for a holder anywhere;
 *  - while loading, our holders get the FLAC icon (RCO_ICON_TEXTURE, see
 *    rco_icon.h) and the codec shadow; while releasing, they are emptied.
 */
#define ICON_TYPE       0x6E18
#define ICON_SLOT       0x6DA4
#define ICON_SLOT_TABLE 0x6DB0      /* its path for types below 9 */
#define ICON_SLOT_OUT   0x6DD0      /* return v1 */
#define ICONS           0x2E51C     /* the icon holders (data) */
#define CODEC_SHADOW    0x2E564     /* the codec shadow holder */
#define PLUGIN          0x2E320     /* the plugin, for its resources */
#define FN_ASSIGN       0x26A1C     /* assign(&holder, texture) */
#define TEXTURE_STUB    0x2A0F0     /* scePaf GetTexture(&out, plugin, name) */
#define PAF_GET_TEXTURE 0x23A245C3
#define LOAD_SHADOW     0x4534      /* assign(&codec_shadow, tmp) */
#define RELEASE_ICON0   0x5040      /* assign(&icons[0], 0) */

static bool icon_expect(SceModule *mod, u32 get_texture)
{
    u32 base = mod->text_addr;
    u32 icons = base + ICONS, shadows = icons + XMB_SHADOW_DELTA;
    PatchWord expect[] = {
        { ICON_TYPE, ADDIU(R_SP, R_SP, -16) },
        { ICON_TYPE + 4, SW(R_S0, 0, R_SP) },
        { ICON_TYPE + 8, MOVE(R_A1, R_A0) },
        { ICON_TYPE + 12, LI(R_S0, 18) },
        { ICON_SLOT, SLTIU(R_V0, R_A0, XMB_ICON_SLOTS) },
        { ICON_SLOT + 4, BEQZ(R_V0, (ICON_SLOT_OUT - (ICON_SLOT + 8)) / 4) },
        { ICON_SLOT + 8, LI(R_V1, XMB_ICON_SLOTS) },
        { ICON_SLOT_OUT, JR(R_RA) },
        { 0x5830, SLTI(R_V1, R_V0, XMB_ICON_SLOTS) },
        { 0x5848, ADDIU(R_V0, R_V0, MIPS_LO(icons)) },
        { 0x5878, SLTI(R_V1, R_V0, XMB_ICON_SLOTS) },
        { 0x5890, ADDIU(R_V0, R_V0, MIPS_LO(shadows)) },
        { 0x94E8, SLTI(R_S3, R_V0, XMB_ICON_SLOTS) },
        { 0x94FC, ADDIU(R_V0, R_V0, MIPS_LO(icons)) },
        { 0x9554, ADDIU(R_V0, R_V0, MIPS_LO(shadows)) },
        { 0x4518, LW(R_A1, MIPS_LO(base + PLUGIN), R_S2) },
        { 0x4524, JAL(base + TEXTURE_STUB) },
        { LOAD_SHADOW, JAL(base + FN_ASSIGN) },
        { LOAD_SHADOW + 4, ADDIU(R_A0, R_S1, MIPS_LO(base + CODEC_SHADOW)) },
        { RELEASE_ICON0 - 4, MOVE(R_A0, R_S0) },
        { RELEASE_ICON0, JAL(base + FN_ASSIGN) },
        { RELEASE_ICON0 + 4, MOVE(R_A1, R_ZERO) },
        { 0x5030, ADDIU(R_S0, R_S0, MIPS_LO(icons)) },
        { TEXTURE_STUB, J(get_texture) },
    };
    return get_texture && patch_expect(mod, "icon", expect, sizeof(expect) / sizeof(expect[0]));
}

static void patch_icon(SceModule *mod, Shared *s)
{
    u32 base = mod->text_addr;
    u32 get_texture = sctrlHENFindFunction("scePaf_Module", "scePaf", PAF_GET_TEXTURE);
    if (!icon_expect(mod, get_texture))
        return;

    s->holders[0] = s->holders[XMB_SHADOW_DELTA / 4] = 0;   /* the old ones are gone */
    u32 slot = xmb_icon_slot_for((u32)s->holders, base + ICONS);

    enum { TYPE_WORDS = 24, SLOT_WORDS = 16, LOAD_WORDS = 40, RELEASE_WORDS = 24 };
    const u32 first[2] = { ADDIU(R_SP, R_SP, -16), SW(R_S0, 0, R_SP) };
    u32 *type = patch_code_alloc(TYPE_WORDS), *slot_code = patch_code_alloc(SLOT_WORDS);
    u32 *load = patch_code_alloc(LOAD_WORDS), *release = patch_code_alloc(RELEASE_WORDS);
    if (!type || !slot_code || !load || !release ||
        !tramp_icon_type(type, TYPE_WORDS, first, base + ICON_TYPE + 8, g_is_flac) ||
        !tramp_icon_slot(slot_code, SLOT_WORDS, slot, base + ICON_SLOT_TABLE,
                         base + ICON_SLOT_OUT) ||
        !tramp_texture_load(load, LOAD_WORDS, base + FN_ASSIGN, base + TEXTURE_STUB,
                            base + PLUGIN, (u32)s->texture, (u32)s->holders) ||
        !tramp_texture_release(release, RELEASE_WORDS, base + FN_ASSIGN, (u32)s->holders) ||
        !mips_can_jump(base, (u32)type) || !mips_can_jump((u32)type, base)) {
        LOG_E("icon: trampolines do not fit or reach");
        return;
    }
    patch_write(mod, ICON_TYPE, J(type));
    patch_write(mod, ICON_TYPE + 4, NOP);
    patch_write(mod, ICON_SLOT, J(slot_code));
    patch_write(mod, ICON_SLOT + 4, NOP);
    patch_write(mod, LOAD_SHADOW, JAL(load));
    patch_write(mod, RELEASE_ICON0, JAL(release));
    LOG_I("icon: FLAC type %d -> slot %08X, holders at %08X", XMB_ICON_FLAC, (unsigned)slot,
          (unsigned)s->holders);
}

/* ------------------------------------------------------------------ */

void xmb_codec_on_module_start(SceModule *mod)
{
    if (strcmp(mod->modname, XMB_MUSIC_BROWSER) != 0 || !build_helpers())
        return;
    patch_codec_text(mod);
    patch_icon(mod, g_shared);
}
