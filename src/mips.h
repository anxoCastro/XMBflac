/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - encoder for the few MIPS instructions the XMB patches need, so
 * trampolines read as assembly instead of hex. Pure, header-only.
 */
#ifndef XMBFLAC_MIPS_H
#define XMBFLAC_MIPS_H

#include <stdint.h>

enum {
    R_ZERO = 0, R_V0 = 2, R_V1 = 3,
    R_A0 = 4, R_A1 = 5, R_A2 = 6, R_A3 = 7,
    R_T0 = 8, R_T1 = 9, R_T2 = 10, R_T3 = 11, R_T4 = 12, R_T5 = 13, R_T6 = 14, R_T7 = 15,
    R_S0 = 16, R_S1 = 17, R_S2 = 18, R_S3 = 19, R_S5 = 21,
    R_SP = 29, R_S8 = 30, R_RA = 31,
};

#define MIPS_I(op, rs, rt, imm) \
    (((uint32_t)(op) << 26) | ((uint32_t)(rs) << 21) | ((uint32_t)(rt) << 16) | \
     ((uint32_t)(imm) & 0xFFFF))
#define MIPS_R(rs, rt, rd, funct) \
    (((uint32_t)(rs) << 21) | ((uint32_t)(rt) << 16) | ((uint32_t)(rd) << 11) | (funct))

#define NOP                     0x00000000u
#define ADDIU(rt, rs, imm)      MIPS_I(0x09, rs, rt, imm)
#define LI(rt, imm)             ADDIU(rt, R_ZERO, imm)      /* 16-bit signed */
#define SLTI(rt, rs, imm)       MIPS_I(0x0A, rs, rt, imm)
#define SLTIU(rt, rs, imm)      MIPS_I(0x0B, rs, rt, imm)
#define ANDI(rt, rs, imm)       MIPS_I(0x0C, rs, rt, imm)
#define ORI(rt, rs, imm)        MIPS_I(0x0D, rs, rt, imm)
#define LUI(rt, imm)            MIPS_I(0x0F, 0, rt, imm)
#define LW(rt, off, base)       MIPS_I(0x23, base, rt, off)
#define LBU(rt, off, base)      MIPS_I(0x24, base, rt, off)
#define LHU(rt, off, base)      MIPS_I(0x25, base, rt, off)
#define SH(rt, off, base)       MIPS_I(0x29, base, rt, off)
#define SW(rt, off, base)       MIPS_I(0x2B, base, rt, off)
#define SLL(rd, rt, sa)         (MIPS_R(0, rt, rd, 0x00) | ((uint32_t)(sa) << 6))
#define SRL(rd, rt, sa)         (MIPS_R(0, rt, rd, 0x02) | ((uint32_t)(sa) << 6))
#define ADDU(rd, rs, rt)        MIPS_R(rs, rt, rd, 0x21)
#define SUBU(rd, rs, rt)        MIPS_R(rs, rt, rd, 0x23)
#define OR(rd, rs, rt)          MIPS_R(rs, rt, rd, 0x25)
#define XOR(rd, rs, rt)         MIPS_R(rs, rt, rd, 0x26)
#define SLTU(rd, rs, rt)        MIPS_R(rs, rt, rd, 0x2B)
#define MULTU(rs, rt)           MIPS_R(rs, rt, 0, 0x19)
#define MFLO(rd)                MIPS_R(0, 0, rd, 0x12)
#define MOVE(rd, rs)            ADDU(rd, rs, R_ZERO)
#define JR(rs)                  MIPS_R(rs, 0, 0, 0x08)

/* Jumps within the current 256 MiB region. */
#define J(target)               (0x08000000u | (((uint32_t)(target) >> 2) & 0x03FFFFFFu))
#define JAL(target)             (0x0C000000u | (((uint32_t)(target) >> 2) & 0x03FFFFFFu))

/* Branches: `words` is the offset in instructions from the delay slot. */
#define BEQ(rs, rt, words)      MIPS_I(0x04, rs, rt, words)
#define BNE(rs, rt, words)      MIPS_I(0x05, rs, rt, words)
#define BEQZ(rs, words)         BEQ(rs, R_ZERO, words)
#define BNEZ(rs, words)         BNE(rs, R_ZERO, words)
#define B(words)                BEQ(R_ZERO, R_ZERO, words)
#define BAL(words)              MIPS_I(0x01, 0, 0x11, words)    /* bgezal zero */

/* The lui and the signed low part that make up `addr` (lui + addiu/lw). */
#define MIPS_HI(addr)           ((((uint32_t)(addr)) + 0x8000u) >> 16)
#define MIPS_LO(addr)           ((uint32_t)(addr) & 0xFFFFu)

/* Field access, for checking and decoding existing code. */
#define MIPS_OP(insn)           ((uint32_t)(insn) >> 26)
#define MIPS_IMM(insn)          ((int16_t)((insn) & 0xFFFF))

/* Destination of the branch at `addr`. */
static inline uint32_t mips_branch_target(uint32_t addr, uint32_t insn)
{
    return addr + 4 + (uint32_t)((int32_t)MIPS_IMM(insn) * 4);
}

/* Destination of the j/jal at `addr`. */
static inline uint32_t mips_jump_target(uint32_t addr, uint32_t insn)
{
    return ((addr + 4) & 0xF0000000u) | ((insn & 0x03FFFFFFu) << 2);
}

/* Whether a j/jal at `from` can reach `to` (same 256 MiB region). */
static inline int mips_can_jump(uint32_t from, uint32_t to)
{
    return ((from + 4) & 0xF0000000u) == (to & 0xF0000000u);
}

/*
 * Writes instructions into a buffer, with branches resolved by label so
 * offsets are never counted by hand:
 *
 *   uint32_t skip = mips_emit(&a, BEQZ(R_A0, 0));   // forward: target unknown
 *   ...
 *   mips_bind(&a, skip);                            // branches here
 *
 *   uint32_t loop = mips_here(&a);                  // backward
 *   ...
 *   mips_emit_to(&a, BNEZ(R_T0, 0), loop);
 */
typedef struct {
    uint32_t *code;
    uint32_t count;
    uint32_t capacity;
    int overflow;
} MipsAsm;

static inline void mips_init(MipsAsm *a, uint32_t *code, uint32_t capacity)
{
    a->code = code;
    a->count = 0;
    a->capacity = capacity;
    a->overflow = 0;
}

/* Appends `insn`; returns its index (for mips_bind). */
static inline uint32_t mips_emit(MipsAsm *a, uint32_t insn)
{
    if (a->count >= a->capacity) {
        a->overflow = 1;
        return a->count;
    }
    a->code[a->count] = insn;
    return a->count++;
}

/* Index of the next instruction, as a backward branch target. */
static inline uint32_t mips_here(const MipsAsm *a)
{
    return a->count;
}

/* Appends the branch `insn` aimed at index `target`. */
static inline uint32_t mips_emit_to(MipsAsm *a, uint32_t insn, uint32_t target)
{
    uint32_t offset = target - (a->count + 1);
    return mips_emit(a, (insn & 0xFFFF0000u) | (offset & 0xFFFFu));
}

/* Points the branch at index `branch` to the next instruction emitted. */
static inline void mips_bind(MipsAsm *a, uint32_t branch)
{
    if (branch >= a->count) {
        a->overflow = 1;
        return;
    }
    uint32_t offset = a->count - (branch + 1);
    a->code[branch] = (a->code[branch] & 0xFFFF0000u) | (offset & 0xFFFFu);
}

#endif /* XMBFLAC_MIPS_H */
