/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - patching XMB modules as they load (see xmb_patch.h).
 */
#define LOG_TAG "patch"

#include <pspkernel.h>
#include <pspsysmem_kernel.h>
#include <string.h>

#include "cache.h"
#include "log.h"
#include "sysctrl.h"
#include "xmb_codec.h"
#include "xmb_cover.h"
#include "xmb_patch.h"
#include "xmb_utf8.h"

#define PARTITION_USER  2
#define CODE_ARENA_SIZE 2048        /* bytes of trampoline code */

static STMOD_HANDLER g_previous_handler;
static u32 *g_code;
static u32 g_code_used;             /* words */

bool patch_expect(const SceModule *mod, const char *feature, const PatchWord *words,
                  u32 count)
{
    for (u32 i = 0; i < count; i++) {
        u32 found = patch_read(mod, words[i].offset);
        if (found != words[i].value) {
            LOG_W("%s: %s+0x%X is %08X, expected %08X: not patching", feature,
                  mod->modname, (unsigned)words[i].offset, (unsigned)found,
                  (unsigned)words[i].value);
            return false;
        }
    }
    return true;
}

u32 patch_read(const SceModule *mod, u32 offset)
{
    return *(volatile u32 *)(mod->text_addr + offset);
}

void patch_write(const SceModule *mod, u32 offset, u32 value)
{
    *(volatile u32 *)(mod->text_addr + offset) = value;
}

u32 *patch_code_alloc(u32 words)
{
    if (!g_code) {
        SceUID id = sceKernelAllocPartitionMemory(PARTITION_USER, "xmbflac_code", PSP_SMEM_High,
                                                  CODE_ARENA_SIZE, NULL);
        if (id < 0) {
            LOG_E("no memory for trampolines: %08X", (unsigned)id);
            return NULL;
        }
        g_code = sceKernelGetBlockHeadAddr(id);
    }
    if ((g_code_used + words) * 4 > CODE_ARENA_SIZE) {
        LOG_E("trampoline space exhausted");
        return NULL;
    }
    u32 *p = g_code + g_code_used;
    g_code_used += words;
    return p;
}

void patch_code_reset(void)
{
    g_code_used = 0;
}

void patch_commit(void)
{
    flush_code_cache();
}

static int on_module_start(SceModule *mod)
{
    bool music = strcmp(mod->modname, XMB_MUSIC_BROWSER) == 0;
    if (music || strcmp(mod->modname, XMB_CONTENT_BROWSER) == 0) {
        if (music) {
            LOG_D("%s at %08X", mod->modname, (unsigned)mod->text_addr);
            patch_code_reset();         /* the previous instance is gone */
        }
        xmb_cover_on_module_start(mod);
        xmb_codec_on_module_start(mod);
        xmb_utf8_on_module_start(mod);
        patch_commit();
    }
    return g_previous_handler ? g_previous_handler(mod) : 0;
}

int xmb_patch_install(void)
{
    g_previous_handler = sctrlHENSetStartModuleHandler(on_module_start);
    return 0;
}
