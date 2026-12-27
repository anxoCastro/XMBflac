/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - XMB cover patches (see xmb_cover.h).
 *
 * Offsets are relative to each module's text_addr and come from reverse
 * engineering the 6.61 modules (docs of the research branch). Every
 * feature checks the original code before writing anything.
 */
#define LOG_TAG "cover"

#include <string.h>

#include "cover.h"
#include "log.h"
#include "mips.h"
#include "wav.h"
#include "xmb_cover.h"
#include "xmb_patch.h"
#include "xmb_tramp.h"

/* --------------------------------------------------------- image limit */

/*
 * Two virtual methods per module return the largest image size:
 * "li v0,720; sw v0,0(a1); jr ra; sw v0,0(a2)". The music_browser ones
 * (entry 4 of every track class) are the limit that matters for covers.
 */
static const u32 k_limit_content_browser[] = { 0x329D0, 0x32E88 };
static const u32 k_limit_music_browser[] = { 0x27288, 0x274B8 };

#define LIMIT_SITES 2

static void patch_image_limit(SceModule *mod, const u32 *sites)
{
    PatchWord expect[LIMIT_SITES * 2];
    for (int i = 0; i < LIMIT_SITES; i++) {
        expect[i * 2] = (PatchWord){ sites[i], LI(R_V0, 720) };
        expect[i * 2 + 1] = (PatchWord){ sites[i] + 4, SW(R_V0, 0, R_A1) };
    }
    if (!patch_expect(mod, "image limit", expect, LIMIT_SITES * 2))
        return;
    for (int i = 0; i < LIMIT_SITES; i++)
        patch_write(mod, sites[i], LI(R_V0, COVER_MAX_DIM));
    LOG_I("image limit in %s: 720 -> %d", mod->modname, COVER_MAX_DIM);
}

/* ------------------------------------------------------ decoder memory */

/*
 * To show a progressive JPEG, content_browser holds all its coefficients in
 * memory: 6 MB for 1000x1000 pixels without chroma subsampling. Its libjpeg
 * takes blocks over 128 KiB from scePaf's heap, about 10 MB that the whole
 * XMB shares, if 128 KiB would still be free there, and from its own heap if
 * not. If neither has room, there is no image.
 *
 * Covers of up to 720x720 left enough for the rest of the XMB. Larger ones
 * may not, and the XMB crashes if it cannot allocate its next screen. So
 * leave more free. At +0x25648, with the size in a0:
 *
 *   lui  v1,2              128 KiB
 *   ...
 *   addu v1,a0,v1          is there a free block this large?
 */
#define DECODER_SPARE_SITE  0x25648
#define DECODER_SPARE       0x200000    /* bytes, a multiple of 64 KiB */

static void patch_decoder_memory(SceModule *mod)
{
    const PatchWord expect[] = {
        { DECODER_SPARE_SITE, LUI(R_V1, 0x20000 >> 16) },
        { DECODER_SPARE_SITE + 12, ADDU(R_V1, R_A0, R_V1) },
    };
    if (!patch_expect(mod, "decoder memory", expect, 2))
        return;
    patch_write(mod, DECODER_SPARE_SITE, LUI(R_V1, DECODER_SPARE >> 16));
    LOG_I("decoder memory: leaves %d KiB free for the XMB", DECODER_SPARE / 1024);
}

/* ------------------------------------------------------------- folders */

/*
 * music_browser +0x21054 picks the cover reader of a folder's first track
 * by track type (a2): 1 MP3, 8/9 MP4, 10 WMA; anything else gets none. The
 * reader leaves the image size in sp+0 and its offset in sp+4, then
 * +0x210D0 creates the image loader if both are set. At +0x210C4:
 *
 *   li   v0,10
 *   beq  a2,v0,wma
 *   move a2,sp             (delay slot)
 *
 * which is replaced by a jump to a trampoline that does the same and, for
 * WAV tracks, fills in the cover slot.
 */
#define FOLDER_SITE         0x210C4
#define FOLDER_CONTINUE     (FOLDER_SITE + 12)

static void patch_folder_cover(SceModule *mod)
{
    const PatchWord expect[] = {
        { FOLDER_SITE, LI(R_V0, XMB_TRACK_TYPE_WMA) },
        { FOLDER_SITE + 8, MOVE(R_A2, R_SP) },
    };
    u32 beq = patch_read(mod, FOLDER_SITE + 4);
    if (!patch_expect(mod, "folder cover", expect, 2))
        return;
    if ((beq & 0xFFFF0000u) != BEQ(R_A2, R_V0, 0)) {
        LOG_W("folder cover: no beq a2,v0 at +0x%X (%08X): not patching", FOLDER_SITE + 4,
              (unsigned)beq);
        return;
    }
    u32 base = mod->text_addr;
    u32 wma = mips_branch_target(base + FOLDER_SITE + 4, beq);

    enum { WORDS = 24 };
    u32 *code = patch_code_alloc(WORDS);
    if (!code)
        return;
    u32 words = tramp_folder_cover(code, WORDS, wma, base + FOLDER_CONTINUE);
    if (words == 0 || !mips_can_jump(base + FOLDER_SITE, (u32)code) ||
        !mips_can_jump((u32)code, base)) {
        LOG_E("folder cover: trampoline does not fit or reach");
        return;
    }
    patch_write(mod, FOLDER_SITE, J(code));
    patch_write(mod, FOLDER_SITE + 4, NOP);
    LOG_I("folder cover: +0x%X -> %08X", FOLDER_SITE, (unsigned)code);
}

/* -------------------------------------------------------------- tracks */

/*
 * Each track class has a vtable whose entry 3, GetResource(this = a3,
 * subtype = a1, resource), dispatches on the resource through a jump
 * table; resource 8 is the cover. For MP3 (case at +0x1BB04) it allocates
 * a 312-byte image loader and starts it with the track's stream, path,
 * offset and size. For WAV, entry 8 of its table (+0x2D4C4) is the
 * "return nothing" case. That entry is pointed at a trampoline doing what
 * the MP3 case does, with the cover slot. It must not touch the WAV track
 * info: it is 48 bytes, the MP3 fields would fall outside it.
 */
#define WAV_RESOURCE_COVER  0x2D4E4     /* &wav_jump_table[8] */
#define WAV_CASE_NONE       0x1E908     /* its original value */
#define RESOURCE_EPILOGUE   0x1E868     /* v0 = v1; return */
#define MP3_CASE_COVER      0x1BB04
#define FN_ALLOC            0x2A190     /* allocate (a0 = size) */
#define FN_LOADER_INIT      0x29C90     /* start an image loader */
#define SCAN_WORDS          64

/* Whether `insn` is among the first `words` words at `offset`. */
static bool code_has(const SceModule *mod, u32 offset, u32 words, u32 insn)
{
    for (u32 i = 0; i < words; i++)
        if (patch_read(mod, offset + i * 4) == insn)
            return true;
    return false;
}

static void patch_track_cover(SceModule *mod)
{
    u32 base = mod->text_addr;
    const PatchWord expect[] = { { WAV_RESOURCE_COVER, base + WAV_CASE_NONE } };
    if (!patch_expect(mod, "track cover", expect, 1))
        return;
    /* The functions and the epilogue the trampoline relies on: the MP3
     * case calls the same two functions, and the WAV "none" case returns
     * through the same epilogue. */
    if (!code_has(mod, MP3_CASE_COVER, SCAN_WORDS, JAL(base + FN_ALLOC)) ||
        !code_has(mod, MP3_CASE_COVER, SCAN_WORDS, JAL(base + FN_LOADER_INIT)) ||
        !code_has(mod, MP3_CASE_COVER, SCAN_WORDS, LI(R_A0, XMB_IMAGE_LOADER_SIZE)) ||
        !code_has(mod, WAV_CASE_NONE, 4, J(base + RESOURCE_EPILOGUE))) {
        LOG_W("track cover: MP3 cover case or WAV epilogue not as expected: not patching");
        return;
    }

    enum { WORDS = 40 };
    u32 *code = patch_code_alloc(WORDS);
    if (!code)
        return;
    u32 words = tramp_track_cover(code, WORDS, base + FN_ALLOC, base + FN_LOADER_INIT,
                                  base + RESOURCE_EPILOGUE);
    if (words == 0 || !mips_can_jump((u32)code, base)) {
        LOG_E("track cover: trampoline does not fit or reach");
        return;
    }
    patch_write(mod, WAV_RESOURCE_COVER, (u32)code);
    LOG_I("track cover: WAV resource 8 -> %08X", (unsigned)code);
}

/* ------------------------------------------------------------------ */

void xmb_cover_on_module_start(SceModule *mod)
{
    if (strcmp(mod->modname, XMB_CONTENT_BROWSER) == 0) {
        patch_image_limit(mod, k_limit_content_browser);
        patch_decoder_memory(mod);
    } else if (strcmp(mod->modname, XMB_MUSIC_BROWSER) == 0) {
        patch_image_limit(mod, k_limit_music_browser);
        patch_folder_cover(mod);
        patch_track_cover(mod);
    }
}
