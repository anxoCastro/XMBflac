/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - trampolines for the XMB patches (see xmb_tramp.h).
 */
#include "flac_names.h"
#include "mips.h"
#include "wav.h"
#include "xmb_tramp.h"

uint32_t tramp_folder_cover(uint32_t *code, uint32_t capacity, uint32_t wma, uint32_t resume)
{
    MipsAsm a;
    mips_init(&a, code, capacity);

    /* WMA: exactly what the original did. */
    mips_emit(&a, LI(R_V0, XMB_TRACK_TYPE_WMA));
    uint32_t not_wma = mips_emit(&a, BNE(R_A2, R_V0, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, MOVE(R_A2, R_SP));
    mips_emit(&a, J(wma));
    mips_emit(&a, NOP);

    /* WAV: announce the cover slot, sp+0 = size and sp+4 = offset. */
    mips_bind(&a, not_wma);
    mips_emit(&a, LI(R_V0, XMB_TRACK_TYPE_WAV));
    uint32_t not_wav = mips_emit(&a, BNE(R_A2, R_V0, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, LUI(R_V0, WAV_COVER_SLOT >> 16));
    mips_emit(&a, ORI(R_V0, R_V0, WAV_COVER_SLOT & 0xFFFF));
    mips_emit(&a, SW(R_V0, 0, R_SP));
    mips_emit(&a, LI(R_V0, WAV_COVER_OFFSET));
    mips_emit(&a, SW(R_V0, 4, R_SP));

    /* Everything else: back to the original path, registers as it left
     * them (v0 = 10, a2 = sp). */
    mips_bind(&a, not_wav);
    mips_emit(&a, LI(R_V0, XMB_TRACK_TYPE_WMA));
    mips_emit(&a, J(resume));
    mips_emit(&a, MOVE(R_A2, R_SP));


    return a.overflow ? 0 : a.count;
}

uint32_t tramp_track_cover(uint32_t *code, uint32_t capacity, uint32_t alloc,
                           uint32_t loader_init, uint32_t epilogue)
{
    MipsAsm a;
    mips_init(&a, code, capacity);

    /* Only the cover subtype; v1 = 0 is "no resource". */
    mips_emit(&a, LI(R_V0, XMB_SUBTYPE_COVER));
    uint32_t other = mips_emit(&a, BNE(R_A1, R_V0, 0));
    mips_emit(&a, MOVE(R_V1, R_ZERO));

    mips_emit(&a, ADDIU(R_SP, R_SP, -16));
    mips_emit(&a, SW(R_S0, 0, R_SP));
    mips_emit(&a, SW(R_S1, 4, R_SP));
    mips_emit(&a, SW(R_RA, 8, R_SP));
    mips_emit(&a, MOVE(R_S0, R_A3));                    /* this */

    mips_emit(&a, JAL(alloc));
    mips_emit(&a, LI(R_A0, XMB_IMAGE_LOADER_SIZE));
    uint32_t no_memory = mips_emit(&a, BEQZ(R_V0, 0));
    mips_emit(&a, MOVE(R_S1, R_V0));                    /* loader (0 if none) */

    /* Stream and path, as the MP3 case finds them. */
    mips_emit(&a, LW(R_A2, 36, R_S0));
    uint32_t no_stream = mips_emit(&a, BEQZ(R_A2, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, LW(R_A1, 12, R_A2));
    uint32_t have_stream = mips_emit(&a, BEQZ(R_ZERO, 0));   /* always */
    mips_emit(&a, NOP);
    mips_bind(&a, no_stream);
    mips_emit(&a, LW(R_A1, 28, R_S0));
    mips_emit(&a, ADDIU(R_A2, R_S0, 16));
    mips_bind(&a, have_stream);
    mips_emit(&a, LW(R_A2, 4, R_A2));                   /* path */

    /* loader_init(loader, stream, path, offset, size, 0, 0) */
    mips_emit(&a, LI(R_A3, WAV_COVER_OFFSET));
    mips_emit(&a, LUI(R_T0, WAV_COVER_SLOT >> 16));
    mips_emit(&a, ORI(R_T0, R_T0, WAV_COVER_SLOT & 0xFFFF));
    mips_emit(&a, MOVE(R_A0, R_S1));
    mips_emit(&a, MOVE(R_T1, R_ZERO));
    mips_emit(&a, JAL(loader_init));
    mips_emit(&a, MOVE(R_T2, R_ZERO));

    mips_bind(&a, no_memory);
    mips_emit(&a, MOVE(R_V1, R_S1));                    /* the resource */
    mips_emit(&a, LW(R_S0, 0, R_SP));
    mips_emit(&a, LW(R_S1, 4, R_SP));
    mips_emit(&a, LW(R_RA, 8, R_SP));
    mips_emit(&a, ADDIU(R_SP, R_SP, 16));
    mips_emit(&a, J(epilogue));
    mips_emit(&a, NOP);

    mips_bind(&a, other);
    mips_emit(&a, J(epilogue));
    mips_emit(&a, NOP);


    return a.overflow ? 0 : a.count;
}

/* ------------------------------------------------- FLAC codec labels */

/* Loads a 32-bit constant: lui + ori. */
static void emit_li32(MipsAsm *a, int reg, uint32_t value)
{
    mips_emit(a, LUI(reg, value >> 16));
    mips_emit(a, ORI(reg, reg, value & 0xFFFF));
}

uint32_t tramp_is_flac(uint32_t *code, uint32_t capacity, uint32_t table)
{
    MipsAsm a;
    mips_init(&a, code, capacity);
    uint32_t no[5];

    /* A WAV item with a name. */
    no[0] = mips_emit(&a, BEQZ(R_A0, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, LW(R_T0, XMB_ITEM_TYPE, R_A0));
    mips_emit(&a, LI(R_T1, XMB_TRACK_TYPE_WAV));
    no[1] = mips_emit(&a, BNE(R_T0, R_T1, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, LW(R_T0, XMB_ITEM_NAME, R_A0));
    no[2] = mips_emit(&a, BEQZ(R_T0, 0));
    mips_emit(&a, NOP);

    /* t1 = key of the name at t0 (flac_name_key16), t3 = units left. */
    emit_li32(&a, R_T1, FLAC_NAME_FNV_BASIS);
    emit_li32(&a, R_T2, FLAC_NAME_FNV_PRIME);
    mips_emit(&a, LI(R_T3, FLAC_NAME_MAX + 1));
    uint32_t loop = mips_here(&a);
    mips_emit(&a, LHU(R_T4, 0, R_T0));
    uint32_t end = mips_emit(&a, BEQZ(R_T4, 0));
    mips_emit(&a, ADDIU(R_T3, R_T3, -1));
    no[3] = mips_emit(&a, BEQZ(R_T3, 0));               /* too long */
    mips_emit(&a, NOP);
    mips_emit(&a, ADDIU(R_T5, R_T4, -'A'));             /* lower ASCII letters */
    mips_emit(&a, SLTIU(R_T5, R_T5, 26));
    mips_emit(&a, SLL(R_T5, R_T5, 5));
    mips_emit(&a, ADDU(R_T4, R_T4, R_T5));
    mips_emit(&a, XOR(R_T1, R_T1, R_T4));
    mips_emit(&a, MULTU(R_T1, R_T2));
    mips_emit(&a, MFLO(R_T1));
    mips_emit_to(&a, B(0), loop);
    mips_emit(&a, ADDIU(R_T0, R_T0, 2));

    /* Look the key up in its set (flac_names_get). */
    mips_bind(&a, end);
    mips_emit(&a, SLTIU(R_T5, R_T1, 1));                /* 0 is never a key */
    mips_emit(&a, OR(R_T1, R_T1, R_T5));
    mips_emit(&a, ANDI(R_T5, R_T1, FLAC_NAMES_SETS - 1));
    mips_emit(&a, SLL(R_T5, R_T5, 4));                  /* 16 bytes a set */
    emit_li32(&a, R_T4, table);
    mips_emit(&a, ADDU(R_T4, R_T4, R_T5));
    mips_emit(&a, LW(R_T5, 0, R_T4));
    uint32_t yes0 = mips_emit(&a, BEQ(R_T5, R_T1, 0));
    mips_emit(&a, LW(R_V0, 4, R_T4));                   /* its info */
    mips_emit(&a, LW(R_T5, 8, R_T4));
    uint32_t yes1 = mips_emit(&a, BEQ(R_T5, R_T1, 0));
    mips_emit(&a, LW(R_V0, 12, R_T4));

    for (int i = 0; i < 4; i++)
        mips_bind(&a, no[i]);
    mips_emit(&a, MOVE(R_V0, R_ZERO));
    mips_bind(&a, yes0);
    mips_bind(&a, yes1);
    mips_emit(&a, JR(R_RA));
    mips_emit(&a, NOP);

    return a.overflow ? 0 : a.count;
}

/* The longest codec name skipped, in units; a bound for odd texts. */
#define CODEC_NAME_MAX 64

uint32_t tramp_flac_text(uint32_t *code, uint32_t capacity, uint32_t buf, uint32_t units)
{
    static const char k_flac[] = "FLAC";
    MipsAsm a;
    mips_init(&a, code, capacity);
    if (units < 8)
        return 0;

    uint32_t none = mips_emit(&a, BEQZ(R_A0, 0));       /* no text: return it */
    mips_emit(&a, MOVE(R_V0, R_A0));
    emit_li32(&a, R_T1, buf);
    mips_emit(&a, MOVE(R_V0, R_T1));
    for (int i = 0; i < 4; i++) {
        mips_emit(&a, LI(R_T2, k_flac[i]));
        mips_emit(&a, SH(R_T2, i * 2, R_T1));
    }
    mips_emit(&a, ADDIU(R_T1, R_T1, 8));

    /* Skip the codec name: letters (Latin ones included), spaces, '-'. */
    mips_emit(&a, LI(R_T5, CODEC_NAME_MAX));
    uint32_t skip = mips_here(&a);
    mips_emit(&a, LHU(R_T2, 0, R_A0));
    mips_emit(&a, ORI(R_T3, R_T2, 0x20));
    mips_emit(&a, ADDIU(R_T3, R_T3, -'a'));
    mips_emit(&a, SLTIU(R_T3, R_T3, 26));
    uint32_t letter = mips_emit(&a, BNEZ(R_T3, 0));
    mips_emit(&a, ADDIU(R_T3, R_T2, -' '));
    uint32_t space = mips_emit(&a, BEQZ(R_T3, 0));
    mips_emit(&a, ADDIU(R_T3, R_T2, -'-'));
    uint32_t dash = mips_emit(&a, BEQZ(R_T3, 0));
    mips_emit(&a, ADDIU(R_T3, R_T2, -0xC0));
    mips_emit(&a, SLTIU(R_T3, R_T3, 0x250 - 0xC0));    /* U+00C0..U+024F */
    uint32_t other = mips_emit(&a, BEQZ(R_T3, 0));
    mips_emit(&a, NOP);
    mips_bind(&a, letter);
    mips_bind(&a, space);
    mips_bind(&a, dash);
    mips_emit(&a, ADDIU(R_T5, R_T5, -1));
    mips_emit_to(&a, BNEZ(R_T5, 0), skip);
    mips_emit(&a, ADDIU(R_A0, R_A0, 2));

    /* " " and the rest, cut to the buffer, with %1 and %2 filled in. */
    mips_bind(&a, other);
    mips_emit(&a, LI(R_T2, ' '));
    mips_emit(&a, SH(R_T2, 0, R_T1));
    mips_emit(&a, ADDIU(R_T1, R_T1, 2));
    emit_li32(&a, R_T4, buf + (units - 1) * 2);
    uint32_t copy = mips_here(&a);
    uint32_t full = mips_emit(&a, BEQ(R_T1, R_T4, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, LHU(R_T2, 0, R_A0));
    mips_emit(&a, ADDIU(R_T3, R_T2, -'%'));
    uint32_t plain = mips_emit(&a, BNEZ(R_T3, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, LHU(R_T3, 2, R_A0));                  /* what follows '%' */
    mips_emit(&a, ADDIU(R_T5, R_T3, -'1'));
    uint32_t bits = mips_emit(&a, BEQZ(R_T5, 0));
    mips_emit(&a, ANDI(R_T6, R_A1, 0xFF));
    mips_emit(&a, ADDIU(R_T5, R_T3, -'2'));
    uint32_t plain2 = mips_emit(&a, BNEZ(R_T5, 0));
    mips_emit(&a, SRL(R_T6, R_A1, 8));
    mips_emit(&a, ANDI(R_T6, R_T6, 0xFF));             /* channels */

    /* t6 in decimal (below 100): t7 = tens, t6 = ones. */
    mips_bind(&a, bits);
    mips_emit(&a, MOVE(R_T7, R_ZERO));
    uint32_t tens = mips_here(&a);
    mips_emit(&a, SLTIU(R_T3, R_T6, 10));
    uint32_t ones = mips_emit(&a, BNEZ(R_T3, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, ADDIU(R_T6, R_T6, -10));
    mips_emit_to(&a, B(0), tens);
    mips_emit(&a, ADDIU(R_T7, R_T7, 1));
    mips_bind(&a, ones);
    uint32_t no_tens = mips_emit(&a, BEQZ(R_T7, 0));
    mips_emit(&a, ADDIU(R_T7, R_T7, '0'));
    uint32_t full_tens = mips_emit(&a, BEQ(R_T1, R_T4, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, SH(R_T7, 0, R_T1));
    mips_emit(&a, ADDIU(R_T1, R_T1, 2));
    mips_bind(&a, no_tens);
    uint32_t full_ones = mips_emit(&a, BEQ(R_T1, R_T4, 0));
    mips_emit(&a, ADDIU(R_T6, R_T6, '0'));
    mips_emit(&a, SH(R_T6, 0, R_T1));
    mips_emit(&a, ADDIU(R_T1, R_T1, 2));
    mips_emit_to(&a, B(0), copy);
    mips_emit(&a, ADDIU(R_A0, R_A0, 4));                /* past "%n" */

    mips_bind(&a, plain);
    mips_bind(&a, plain2);
    mips_emit(&a, SH(R_T2, 0, R_T1));
    mips_emit(&a, ADDIU(R_A0, R_A0, 2));
    mips_emit_to(&a, BNEZ(R_T2, 0), copy);
    mips_emit(&a, ADDIU(R_T1, R_T1, 2));
    mips_bind(&a, none);
    mips_emit(&a, JR(R_RA));
    mips_emit(&a, NOP);
    mips_bind(&a, full);
    mips_bind(&a, full_tens);
    mips_bind(&a, full_ones);
    mips_emit(&a, JR(R_RA));
    mips_emit(&a, SH(R_ZERO, 0, R_T1));

    return a.overflow ? 0 : a.count;
}

uint32_t tramp_codec_text(uint32_t *code, uint32_t capacity, uint32_t orig, uint32_t is_flac,
                          uint32_t flac_text)
{
    MipsAsm a;
    mips_init(&a, code, capacity);

    mips_emit(&a, ADDIU(R_SP, R_SP, -16));
    mips_emit(&a, SW(R_RA, 8, R_SP));
    mips_emit(&a, JAL(orig));
    mips_emit(&a, SW(R_A1, 4, R_SP));                   /* codec */
    mips_emit(&a, LW(R_A1, 4, R_SP));
    mips_emit(&a, LI(R_T0, XMB_CODEC_LPCM));
    uint32_t other = mips_emit(&a, BNE(R_A1, R_T0, 0));
    mips_emit(&a, SW(R_V0, 0, R_SP));                   /* the text */
    mips_emit(&a, JAL(is_flac));
    mips_emit(&a, MOVE(R_A0, R_S8));
    mips_emit(&a, MOVE(R_A1, R_V0));                    /* its info */
    uint32_t not_flac = mips_emit(&a, BEQZ(R_A1, 0));
    mips_emit(&a, LW(R_V0, 0, R_SP));
    mips_emit(&a, JAL(flac_text));
    mips_emit(&a, LW(R_A0, 0, R_SP));
    mips_bind(&a, other);
    mips_bind(&a, not_flac);
    mips_emit(&a, LW(R_RA, 8, R_SP));
    mips_emit(&a, JR(R_RA));
    mips_emit(&a, ADDIU(R_SP, R_SP, 16));

    return a.overflow ? 0 : a.count;
}

uint32_t tramp_icon_type(uint32_t *code, uint32_t capacity, const uint32_t first[2],
                         uint32_t resume, uint32_t is_flac)
{
    MipsAsm a;
    mips_init(&a, code, capacity);

    mips_emit(&a, ADDIU(R_SP, R_SP, -16));
    mips_emit(&a, SW(R_RA, 8, R_SP));
    uint32_t call = mips_emit(&a, BAL(0));              /* the original */
    mips_emit(&a, SW(R_A0, 4, R_SP));
    mips_emit(&a, LI(R_T0, XMB_ICON_PCM));
    uint32_t other = mips_emit(&a, BNE(R_V0, R_T0, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, JAL(is_flac));
    mips_emit(&a, LW(R_A0, 4, R_SP));
    uint32_t pcm = mips_emit(&a, BEQZ(R_V0, 0));
    mips_emit(&a, LI(R_V0, XMB_ICON_PCM));
    mips_emit(&a, LI(R_V0, XMB_ICON_FLAC));
    mips_bind(&a, other);
    mips_bind(&a, pcm);
    mips_emit(&a, LW(R_RA, 8, R_SP));
    mips_emit(&a, JR(R_RA));
    mips_emit(&a, ADDIU(R_SP, R_SP, 16));

    /* The original: its first two instructions, then the rest in place. */
    mips_bind(&a, call);
    mips_emit(&a, first[0]);
    mips_emit(&a, first[1]);
    mips_emit(&a, J(resume));
    mips_emit(&a, NOP);

    return a.overflow ? 0 : a.count;
}

uint32_t tramp_icon_slot(uint32_t *code, uint32_t capacity, uint32_t slot, uint32_t table,
                         uint32_t out)
{
    MipsAsm a;
    mips_init(&a, code, capacity);

    mips_emit(&a, LI(R_T0, XMB_ICON_FLAC));
    uint32_t other = mips_emit(&a, BNE(R_A0, R_T0, 0));
    mips_emit(&a, NOP);
    emit_li32(&a, R_V0, slot);
    mips_emit(&a, JR(R_RA));
    mips_emit(&a, NOP);

    /* The original two instructions, then on in place. */
    mips_bind(&a, other);
    mips_emit(&a, SLTIU(R_V0, R_A0, XMB_ICON_SLOTS));
    uint32_t big = mips_emit(&a, BEQZ(R_V0, 0));
    mips_emit(&a, LI(R_V1, XMB_ICON_SLOTS));
    mips_emit(&a, J(table));
    mips_emit(&a, NOP);
    mips_bind(&a, big);
    mips_emit(&a, J(out));
    mips_emit(&a, NOP);

    return a.overflow ? 0 : a.count;
}

uint32_t tramp_texture_load(uint32_t *code, uint32_t capacity, uint32_t assign,
                            uint32_t get_texture, uint32_t plugin, uint32_t name,
                            uint32_t holders)
{
    MipsAsm a;
    mips_init(&a, code, capacity);

    /* 0(sp): the temporary texture reference; 12(sp): the result. */
    mips_emit(&a, ADDIU(R_SP, R_SP, -16));
    mips_emit(&a, SW(R_RA, 8, R_SP));
    mips_emit(&a, SW(R_S0, 4, R_SP));
    mips_emit(&a, JAL(assign));                         /* the original call */
    mips_emit(&a, SW(R_ZERO, 0, R_SP));
    mips_emit(&a, SW(R_V0, 12, R_SP));                  /* its result, kept */
    mips_emit(&a, LW(R_A1, 0, R_V0));                   /* it returns the holder */
    emit_li32(&a, R_S0, holders);
    mips_emit(&a, JAL(assign));
    mips_emit(&a, ADDIU(R_A0, R_S0, XMB_SHADOW_DELTA));

    emit_li32(&a, R_A1, plugin);
    mips_emit(&a, LW(R_A1, 0, R_A1));
    emit_li32(&a, R_A2, name);
    mips_emit(&a, JAL(get_texture));
    mips_emit(&a, MOVE(R_A0, R_SP));
    mips_emit(&a, LW(R_A1, 0, R_SP));
    mips_emit(&a, JAL(assign));
    mips_emit(&a, MOVE(R_A0, R_S0));
    mips_emit(&a, MOVE(R_A0, R_SP));
    mips_emit(&a, JAL(assign));
    mips_emit(&a, MOVE(R_A1, R_ZERO));

    mips_emit(&a, LW(R_V0, 12, R_SP));
    mips_emit(&a, LW(R_S0, 4, R_SP));
    mips_emit(&a, LW(R_RA, 8, R_SP));
    mips_emit(&a, JR(R_RA));
    mips_emit(&a, ADDIU(R_SP, R_SP, 16));

    return a.overflow ? 0 : a.count;
}

uint32_t tramp_texture_release(uint32_t *code, uint32_t capacity, uint32_t assign,
                               uint32_t holders)
{
    MipsAsm a;
    mips_init(&a, code, capacity);

    mips_emit(&a, ADDIU(R_SP, R_SP, -16));
    mips_emit(&a, SW(R_RA, 8, R_SP));
    mips_emit(&a, SW(R_A0, 0, R_SP));
    emit_li32(&a, R_A0, holders);
    mips_emit(&a, JAL(assign));
    mips_emit(&a, MOVE(R_A1, R_ZERO));
    emit_li32(&a, R_A0, holders + XMB_SHADOW_DELTA);
    mips_emit(&a, JAL(assign));
    mips_emit(&a, MOVE(R_A1, R_ZERO));

    /* The original call, as a tail call. */
    mips_emit(&a, LW(R_A0, 0, R_SP));
    mips_emit(&a, LW(R_RA, 8, R_SP));
    mips_emit(&a, MOVE(R_A1, R_ZERO));
    mips_emit(&a, J(assign));
    mips_emit(&a, ADDIU(R_SP, R_SP, 16));

    return a.overflow ? 0 : a.count;
}

/* ------------------------------------------------------ WAV tag text */

uint32_t tramp_text_encoding(uint32_t *code, uint32_t capacity, uint32_t ctor)
{
    /* Lead bytes whose second byte has a narrower range than 80..BF: no
     * overlong forms, surrogates or code points over U+10FFFF. */
    static const struct { uint8_t lead, low, count; } k_narrow[] = {
        { 0xE0, 0xA0, 0x20 }, { 0xED, 0x80, 0x20 }, { 0xF0, 0x90, 0x30 }, { 0xF4, 0x80, 0x10 },
    };
    MipsAsm a;
    mips_init(&a, code, capacity);

    /* t0 = next byte, t1 = bytes left, t6 = encoding if the text is valid. */
    uint32_t no_text = mips_emit(&a, BEQZ(R_A1, 0));
    mips_emit(&a, MOVE(R_T0, R_A1));
    mips_emit(&a, MOVE(R_T1, R_A2));
    mips_emit(&a, MOVE(R_T6, R_A3));

    uint32_t loop = mips_here(&a);
    uint32_t end = mips_emit(&a, BEQZ(R_T1, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, LBU(R_T2, 0, R_T0));
    uint32_t nul = mips_emit(&a, BEQZ(R_T2, 0));
    mips_emit(&a, ADDIU(R_T1, R_T1, -1));
    mips_emit(&a, SLTIU(R_T7, R_T2, 0x80));
    mips_emit_to(&a, BNEZ(R_T7, 0), loop);              /* ASCII */
    mips_emit(&a, ADDIU(R_T0, R_T0, 1));

    /* A lead byte, C2..F4: t3 = bytes that follow. */
    mips_emit(&a, ADDIU(R_T7, R_T2, -0xC2));
    mips_emit(&a, SLTIU(R_T7, R_T7, 0xF5 - 0xC2));
    uint32_t bad_lead = mips_emit(&a, BEQZ(R_T7, 0));
    mips_emit(&a, SLTIU(R_T3, R_T2, 0xE0));
    mips_emit(&a, SLTIU(R_T7, R_T2, 0xF0));
    mips_emit(&a, ADDU(R_T3, R_T3, R_T7));
    mips_emit(&a, LI(R_T7, 3));
    mips_emit(&a, SUBU(R_T3, R_T7, R_T3));

    /* The next byte must be one of the t5 values from -t4 on. */
    mips_emit(&a, LI(R_T4, -0x80));
    mips_emit(&a, LI(R_T5, 0x40));
    for (uint32_t i = 0; i < sizeof(k_narrow) / sizeof(k_narrow[0]); i++) {
        mips_emit(&a, LI(R_T7, k_narrow[i].lead));
        uint32_t skip = mips_emit(&a, BNE(R_T2, R_T7, 0));
        mips_emit(&a, NOP);
        mips_emit(&a, LI(R_T4, -k_narrow[i].low));
        mips_emit(&a, LI(R_T5, k_narrow[i].count));
        mips_bind(&a, skip);
    }
    uint32_t next = mips_here(&a);
    uint32_t cut = mips_emit(&a, BEQZ(R_T1, 0));        /* incomplete */
    mips_emit(&a, ADDIU(R_T1, R_T1, -1));
    mips_emit(&a, LBU(R_T7, 0, R_T0));
    mips_emit(&a, ADDIU(R_T0, R_T0, 1));
    mips_emit(&a, ADDU(R_T7, R_T7, R_T4));
    mips_emit(&a, SLTU(R_T7, R_T7, R_T5));
    uint32_t bad_next = mips_emit(&a, BEQZ(R_T7, 0));
    mips_emit(&a, LI(R_T4, -0x80));
    mips_emit(&a, ADDIU(R_T3, R_T3, -1));
    mips_emit_to(&a, BNEZ(R_T3, 0), next);
    mips_emit(&a, LI(R_T5, 0x40));
    mips_emit_to(&a, B(0), loop);
    mips_emit(&a, LI(R_T6, XMB_TEXT_UTF8));

    mips_bind(&a, end);
    mips_bind(&a, nul);
    mips_emit(&a, MOVE(R_A3, R_T6));
    mips_bind(&a, no_text);
    mips_bind(&a, bad_lead);
    mips_bind(&a, cut);
    mips_bind(&a, bad_next);
    mips_emit(&a, J(ctor));                             /* returns to the caller */
    mips_emit(&a, NOP);

    return a.overflow ? 0 : a.count;
}
