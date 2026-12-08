/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - inline function hooks (see hook.h).
 */
#include <pspintrman.h>
#include <stdbool.h>

#include "hook.h"
#include "cache.h"

#define MIPS_NOP        0x00000000u
#define MIPS_J(addr)    (0x08000000u | (((u32)(addr) & 0x0FFFFFFCu) >> 2))
#define J_REGION_MASK   0xF0000000u     /* "j" stays in the same 256 MiB */

/* Whether `insn` depends on its own address (branch or jump), so it cannot
 * run from the trampoline. */
static bool is_pc_relative(u32 insn)
{
    u32 op = insn >> 26;
    switch (op) {
    case 0x00: {                        /* SPECIAL: jr, jalr */
        u32 funct = insn & 0x3F;
        return funct == 0x08 || funct == 0x09;
    }
    case 0x01:                          /* REGIMM: bltz, bgez, bal... */
    case 0x02: case 0x03:               /* j, jal */
    case 0x04: case 0x05: case 0x06: case 0x07:     /* beq, bne, blez, bgtz */
    case 0x14: case 0x15: case 0x16: case 0x17:     /* the "likely" forms */
        return true;
    case 0x10: case 0x11: case 0x12:    /* COP0-2: bcXf / bcXt */
        return ((insn >> 21) & 0x1F) == 0x08;
    default:
        return false;
    }
}

static bool same_j_region(u32 a, u32 b)
{
    return (a & J_REGION_MASK) == (b & J_REGION_MASK);
}

HookStatus hook_inline(void *target, void *replacement, HookTrampoline *tramp,
                       void **original)
{
    if (!target || !replacement || !tramp || !original)
        return HOOK_ERR_ARG;

    volatile u32 *code = target;
    u32 addr = (u32)target;
    u32 i0 = code[0];
    u32 i1 = code[1];

    if (is_pc_relative(i0) || is_pc_relative(i1))
        return HOOK_ERR_PROLOGUE;
    if (!same_j_region(addr, (u32)replacement) || !same_j_region((u32)tramp, addr + 8))
        return HOOK_ERR_RANGE;

    tramp->insn[0] = i0;
    tramp->insn[1] = i1;
    tramp->insn[2] = MIPS_J(addr + 8);
    tramp->insn[3] = MIPS_NOP;
    flush_code_cache();
    *original = tramp;

    int intr = sceKernelCpuSuspendIntr();
    code[0] = MIPS_J(replacement);
    code[1] = MIPS_NOP;
    sceKernelCpuResumeIntr(intr);
    flush_code_cache();

    return HOOK_OK;
}
