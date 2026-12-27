/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - tests for mips.h and the XMB trampolines (xmb_tramp.c).
 */
#include <stdlib.h>

#include "flac_names.h"
#include "mips.h"
#include "mips_sim.h"
#include "rco_icon.h"
#include "test.h"
#include "wav.h"
#include "xmb_tramp.h"

/* Encodings checked against the research branch's hand-written hex. */
static void encoder(void)
{
    CHECK_EQ(ADDIU(R_SP, R_SP, -16), 0x27BDFFF0);
    CHECK_EQ(SW(R_S0, 0, R_SP), 0xAFB00000);
    CHECK_EQ(SW(R_RA, 8, R_SP), 0xAFBF0008);
    CHECK_EQ(LW(R_A2, 36, R_S0), 0x8E060024);
    CHECK_EQ(LI(R_V0, 720), 0x240202D0);
    CHECK_EQ(SW(R_V0, 0, R_A1), 0xACA20000);
    CHECK_EQ(MOVE(R_A2, R_SP), 0x03A03021);
    CHECK_EQ(MOVE(R_V1, R_ZERO), 0x00001821);
    CHECK_EQ(JR(R_RA), 0x03E00008);
    CHECK_EQ(LUI(R_T0, 0x28), 0x3C080028);
    CHECK_EQ(ORI(R_T0, R_T0, 0x1234), 0x35081234);
    CHECK_EQ(BEQZ(R_A2, 4), 0x10C00004);
    CHECK_EQ(J(0x0A1DB568), 0x0A876D5A);
    CHECK_EQ(JAL(0x0A1E6E90), 0x0E879BA4);

    CHECK_EQ(mips_branch_target(0x1000, BNE(R_A1, R_V0, -2)), 0x1000 + 4 - 8);
    CHECK_EQ(mips_jump_target(0x0A000000, J(0x0A1DB568)), 0x0A1DB568);
    CHECK(mips_can_jump(0x09F00000, 0x0A1DB568));
    CHECK(!mips_can_jump(0x88000000, 0x0A1DB568));
}

static void labels(void)
{
    uint32_t code[8];
    MipsAsm a;
    mips_init(&a, code, 8);
    uint32_t b = mips_emit(&a, BEQZ(R_A0, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, NOP);
    mips_bind(&a, b);
    mips_emit(&a, NOP);
    CHECK_EQ(code[b], BEQZ(R_A0, 2));           /* from the delay slot */
    CHECK(!a.overflow);

    mips_init(&a, code, 1);
    mips_emit(&a, NOP);
    mips_emit(&a, NOP);
    CHECK(a.overflow);
}

/* music_browser where the research dump had it. */
#define BASE 0x0A1BCD00u

static void folder(void)
{
    const uint32_t wma = BASE + 0x2128C, resume = BASE + 0x210D0, at = 0x09F00000;
    uint32_t code[32];
    uint32_t n = tramp_folder_cover(code, 32, wma, resume);
    const uint32_t expect[] = {
        LI(R_V0, 10), BNE(R_A2, R_V0, 4), NOP, MOVE(R_A2, R_SP), J(wma), NOP,
        LI(R_V0, 6), BNE(R_A2, R_V0, 6), NOP,
        LUI(R_V0, WAV_COVER_SLOT >> 16), ORI(R_V0, R_V0, WAV_COVER_SLOT & 0xFFFF),
        SW(R_V0, 0, R_SP), LI(R_V0, WAV_COVER_OFFSET), SW(R_V0, 4, R_SP),
        LI(R_V0, 10), J(resume), MOVE(R_A2, R_SP),
    };
    CHECK_EQ(n, sizeof(expect) / 4);
    for (uint32_t i = 0; i < n && i < sizeof(expect) / 4; i++)
        CHECK_EQ(code[i], expect[i]);

    /* The branches land on "li v0,6" and on the common exit. */
    CHECK_EQ(mips_branch_target(at + 4, code[1]), at + 6 * 4);
    CHECK_EQ(mips_branch_target(at + 7 * 4, code[7]), at + 14 * 4);
    CHECK_EQ(tramp_folder_cover(code, 10, wma, resume), 0);
}

/* The research branch's tested trampoline, plus the out-of-memory check
 * at word 10. */
static void track(void)
{
    const uint32_t alloc = BASE + 0x2A190, loader = BASE + 0x29C90, epilogue = BASE + 0x1E868;
    uint32_t code[48];
    uint32_t n = tramp_track_cover(code, 48, alloc, loader, epilogue);
    const uint32_t expect[] = {
        0x24020007, BNE(R_A1, R_V0, 33), 0x00001821,
        0x27BDFFF0, 0xAFB00000, 0xAFB10004, 0xAFBF0008, 0x00E08021,
        JAL(alloc), 0x24040138,
        BEQZ(R_V0, 17), 0x00408821,
        0x8E060024, 0x10C00004, 0x00000000, 0x8CC5000C, 0x10000003, 0x00000000,
        0x8E05001C, 0x26060010, 0x8CC60004,
        LI(R_A3, WAV_COVER_OFFSET), LUI(R_T0, WAV_COVER_SLOT >> 16),
        ORI(R_T0, R_T0, WAV_COVER_SLOT & 0xFFFF), 0x02202021, 0x00004821,
        JAL(loader), 0x00005021,
        0x02201821, 0x8FB00000, 0x8FB10004, 0x8FBF0008, 0x27BD0010, J(epilogue), 0x00000000,
        J(epilogue), 0x00000000,
    };
    CHECK_EQ(n, sizeof(expect) / 4);
    for (uint32_t i = 0; i < n && i < sizeof(expect) / 4; i++)
        CHECK_EQ(code[i], expect[i]);
    CHECK_EQ(tramp_track_cover(code, 20, alloc, loader, epilogue), 0);
}

/* ----------------------------------------------- FLAC codec labels */

/* Where things go in the simulated memory. */
#define SIM_TABLE   (SIM_BASE + 0x1000)
#define SIM_IS_FLAC (SIM_BASE + 0x2000)
#define SIM_TEXT    (SIM_BASE + 0x2400)
#define SIM_WRAP    (SIM_BASE + 0x2800)
#define SIM_ORIG    (SIM_BASE + 0x2C00)
#define SIM_ITEM    (SIM_BASE + 0x3000)
#define SIM_NAME    (SIM_BASE + 0x3100)
#define SIM_DATA    (SIM_BASE + 0x4000)
#define SIM_BUF     (SIM_BASE + 0x5000)
#define BUF_UNITS   32

/* UTF-8 -> UTF-16, enough for the test names. */
static uint32_t to_utf16(const char *s, uint16_t *out, uint32_t max)
{
    const uint8_t *p = (const uint8_t *)s;
    uint32_t n = 0;
    while (*p && n + 2 < max) {
        uint32_t c = *p++;
        if (c >= 0xF0) {
            c = ((c & 7) << 18) | ((p[0] & 63u) << 12) | ((p[1] & 63u) << 6) | (p[2] & 63u);
            p += 3;
            out[n++] = (uint16_t)(0xD800 | ((c - 0x10000) >> 10));
            out[n++] = (uint16_t)(0xDC00 | ((c - 0x10000) & 0x3FF));
            continue;
        }
        if (c >= 0xE0) {
            c = ((c & 15) << 12) | ((p[0] & 63u) << 6) | (p[1] & 63u);
            p += 2;
        } else if (c >= 0xC0) {
            c = ((c & 31) << 6) | (p[0] & 63u);
            p += 1;
        }
        out[n++] = (uint16_t)c;
    }
    out[n] = 0;
    return n;
}

/* An item of `type` named `name` (NULL: no name) at SIM_ITEM. */
static void put_item(MipsSim *s, uint32_t type, const uint16_t *name, uint32_t units)
{
    uint32_t *item = sim_ptr(s, SIM_ITEM, 64);
    memset(item, 0, 64);
    item[XMB_ITEM_TYPE / 4] = type;
    item[XMB_ITEM_NAME / 4] = name ? SIM_NAME : 0;
    if (name)
        memcpy(sim_ptr(s, SIM_NAME, (units + 1) * 2), name, (units + 1) * 2);
}

static uint32_t run_is_flac(MipsSim *s, uint32_t item)
{
    const uint32_t args[4] = { item };
    uint32_t v = sim_call(s, SIM_IS_FLAC, args);
    CHECK(s->error == NULL);
    return v;
}

static void load_code(MipsSim *s, uint32_t addr, const uint32_t *code, uint32_t n)
{
    CHECK(n > 0);
    sim_load(s, addr, code, n);
}

static void names(void)
{
    static const char *const listed[] = {
        "01. Mafalda - Intro.wav", "deConStrucciÓn.wav", "Acción Directa.WAV",
        "日本語.wav", "emoji 🎵.wav", "x.wav", "ZZ Top - Azul.wav",
    };
    MipsSim *s = calloc(1, sizeof(*s));
    sim_init(s);
    uint32_t code[128], n;

    uint32_t *table = sim_ptr(s, SIM_TABLE, FLAC_NAMES_WORDS * 4);
    for (size_t i = 0; i < sizeof(listed) / sizeof(listed[0]); i++)
        flac_names_add(table, flac_name_key(listed[i]), FLAC_NAME_INFO(16 + i, 1 + i % 2));
    n = tramp_is_flac(code, 128, SIM_TABLE);
    load_code(s, SIM_IS_FLAC, code, n);

    /* Listed names match whatever the ASCII case, and give their info;
     * others do not. */
    static const char *const probes[] = {
        "01. Mafalda - Intro.wav", "01. MAFALDA - INTRO.WAV", "deConStrucciÓn.wav",
        "deconstrucciÓn.wav", "deConStrucción.wav", "acción directa.wav", "日本語.wav",
        "emoji 🎵.wav", "x.wav", "y.wav", "Intro.wav", "", "zz top - azul.wav",
        "ZZ TOP - AZUL.WAV",
    };
    static const int expect[] = { 1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 0, 0, 1, 1 };
    for (size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); i++) {
        uint16_t w[300];
        uint32_t units = to_utf16(probes[i], w, 300);
        put_item(s, XMB_TRACK_TYPE_WAV, w, units);
        uint32_t got = run_is_flac(s, SIM_ITEM);
        CHECK_EQ(got != 0, expect[i]);
        CHECK_EQ(got, flac_names_get(table, flac_name_key16(w)));
        CHECK_EQ(flac_name_key16(w), flac_name_key(probes[i]));
    }

    /* Not a WAV, no name, no item. */
    uint16_t w[64];
    uint32_t units = to_utf16("x.wav", w, 64);
    put_item(s, 1, w, units);
    CHECK_EQ(run_is_flac(s, SIM_ITEM), 0);
    put_item(s, XMB_TRACK_TYPE_WAV, NULL, 0);
    CHECK_EQ(run_is_flac(s, SIM_ITEM), 0);
    units = to_utf16("ZZ TOP - azul.wav", w, 64);
    put_item(s, XMB_TRACK_TYPE_WAV, w, units);
    CHECK_EQ(run_is_flac(s, SIM_ITEM), FLAC_NAME_INFO(22, 1));
    CHECK_EQ(run_is_flac(s, 0), 0);

    /* Longest name that counts, and one more unit. */
    uint16_t lng[FLAC_NAME_MAX + 2];
    for (int i = 0; i < FLAC_NAME_MAX + 1; i++)
        lng[i] = 'a';
    lng[FLAC_NAME_MAX] = 0;
    uint32_t key = flac_name_key16(lng);
    CHECK(key != 0);
    flac_names_add(table, key, FLAC_NAME_INFO(24, 2));
    put_item(s, XMB_TRACK_TYPE_WAV, lng, FLAC_NAME_MAX);
    CHECK_EQ(run_is_flac(s, SIM_ITEM), FLAC_NAME_INFO(24, 2));
    lng[FLAC_NAME_MAX] = 'a';
    lng[FLAC_NAME_MAX + 1] = 0;
    CHECK_EQ(flac_name_key16(lng), 0);
    uint32_t h = FLAC_NAME_FNV_BASIS;              /* its hash, were it allowed */
    for (int i = 0; i < FLAC_NAME_MAX + 1; i++)
        h = (h ^ 'a') * FLAC_NAME_FNV_PRIME;
    flac_names_add(table, h ? h : 1, FLAC_NAME_INFO(16, 2));
    put_item(s, XMB_TRACK_TYPE_WAV, lng, FLAC_NAME_MAX + 1);
    CHECK_EQ(run_is_flac(s, SIM_ITEM), 0);

    /* A name pushed to the second way of its set still matches. */
    char other[32];
    uint32_t first = flac_name_key("x.wav");
    for (int i = 0;; i++) {
        snprintf(other, sizeof(other), "n%d.wav", i);
        uint32_t k = flac_name_key(other);
        if (k != first && k % FLAC_NAMES_SETS == first % FLAC_NAMES_SETS)
            break;
    }
    flac_names_add(table, flac_name_key(other), FLAC_NAME_INFO(16, 2));
    CHECK_EQ(table[(first % FLAC_NAMES_SETS) * 4 + 2], first);
    units = to_utf16("x.wav", w, 64);
    put_item(s, XMB_TRACK_TYPE_WAV, w, units);
    CHECK_EQ(run_is_flac(s, SIM_ITEM), FLAC_NAME_INFO(21, 2));

    /* Bad UTF-8 has no key; a set keeps the two newest names. */
    CHECK_EQ(flac_name_key("a\xC3("), 0);
    CHECK_EQ(flac_name_key("\xED\xA0\x80"), 0);              /* a surrogate */
    uint32_t t2[FLAC_NAMES_WORDS] = { 0 };
    uint32_t k1 = 7, k2 = 7 + FLAC_NAMES_SETS, k3 = 7 + 2 * FLAC_NAMES_SETS;
    flac_names_add(t2, k1, 1);
    flac_names_add(t2, k2, 2);
    flac_names_add(t2, k2, 3);                  /* updates, keeps k1 */
    CHECK_EQ(flac_names_get(t2, k1), 1);
    CHECK_EQ(flac_names_get(t2, k2), 3);
    flac_names_add(t2, k1, 4);
    CHECK_EQ(flac_names_get(t2, k1), 4);
    CHECK_EQ(flac_names_get(t2, k2), 3);
    flac_names_add(t2, k3, 5);
    CHECK(!flac_names_has(t2, k1) && flac_names_has(t2, k2) && flac_names_has(t2, k3));
    CHECK_EQ(flac_names_get(t2, k3), 5);
    CHECK(!flac_names_has(t2, 0));
    flac_names_add(t2, 9, 0);                   /* no info: not added */
    CHECK(!flac_names_has(t2, 9));
    free(s);
}

/* Runs flac_text on `in` with `info` and compares with `out`. */
static void check_text(MipsSim *s, const char *in, uint32_t info, const char *out)
{
    uint16_t w[128], e[128];
    uint32_t units = to_utf16(in, w, 128);
    memcpy(sim_ptr(s, SIM_DATA, (units + 1) * 2), w, (units + 1) * 2);
    const uint32_t args[4] = { SIM_DATA, info };
    uint32_t v = sim_call(s, SIM_TEXT, args);
    CHECK(s->error == NULL);
    CHECK_EQ(v, SIM_BUF);
    uint32_t n = to_utf16(out, e, 128);
    const uint16_t *got = sim_ptr(s, SIM_BUF, BUF_UNITS * 2);
    if (memcmp(got, e, (n + 1) * 2) != 0) {
        fprintf(stderr, "flac_text(\"%s\") != \"%s\"\n", in, out);
        g_test_failures++;
    }
}

static void text(void)
{
    MipsSim *s = calloc(1, sizeof(*s));
    sim_init(s);
    uint32_t code[128];
    load_code(s, SIM_TEXT, code, tramp_flac_text(code, 128, SIM_BUF, BUF_UNITS));
    CHECK_EQ(tramp_flac_text(code, 128, SIM_BUF, 4), 0);

    const uint32_t i24 = FLAC_NAME_INFO(24, 2), i16 = FLAC_NAME_INFO(16, 1);
    check_text(s, "PCM linear %1 bits %2 can.", i24, "FLAC 24 bits 2 can.");
    check_text(s, "PCM linear %1 bits %2 can.", i16, "FLAC 16 bits 1 can.");
    check_text(s, "Linear PCM %1bit %2ch", i24, "FLAC 24bit 2ch");
    check_text(s, "%2 ch %1 bits", FLAC_NAME_INFO(8, 2), "FLAC 2 ch 8 bits");
    check_text(s, "PCM lineal-ñ %1", FLAC_NAME_INFO(32, 2), "FLAC 32");
    check_text(s, "%1 bits", FLAC_NAME_INFO(4, 1), "FLAC 4 bits");
    check_text(s, "PCM 100% %3 %% %", i24, "FLAC 100% %3 %% %");
    check_text(s, "PCM", i24, "FLAC ");
    check_text(s, "", i24, "FLAC ");
    /* Cut to the buffer: 31 units and the NUL, numbers included. */
    check_text(s, "PCM %1 bits %2 canales, muestreo de 44,1 kHz", i24,
               "FLAC 24 bits 2 canales, muestre");
    check_text(s, "PCM 000000000000000000000000 %1", i24,
               "FLAC 000000000000000000000000 2");
    check_text(s, "PCM 0000000000000000000000000 %1", i24,
               "FLAC 0000000000000000000000000 ");

    const uint32_t none[4] = { 0 };
    CHECK_EQ(sim_call(s, SIM_TEXT, none), 0);
    free(s);
}

/* The codec text and icon wrappers, around fake originals. */
static void wrappers(void)
{
    MipsSim *s = calloc(1, sizeof(*s));
    sim_init(s);
    uint32_t code[128], n;
    uint32_t *table = sim_ptr(s, SIM_TABLE, FLAC_NAMES_WORDS * 4);
    flac_names_add(table, flac_name_key("song.wav"), FLAC_NAME_INFO(24, 2));
    load_code(s, SIM_IS_FLAC, code, tramp_is_flac(code, 128, SIM_TABLE));
    load_code(s, SIM_TEXT, code, tramp_flac_text(code, 128, SIM_BUF, BUF_UNITS));

    uint16_t flac[16], pcm[16], tmpl[64];
    uint32_t nf = to_utf16("Song.wav", flac, 16), np = to_utf16("other.wav", pcm, 16);
    uint32_t nt = to_utf16("PCM linear %1 bits %2 can.", tmpl, 64);
    memcpy(sim_ptr(s, SIM_DATA, (nt + 1) * 2), tmpl, (nt + 1) * 2);

    /* Codec text: the original returns the template; s8 is the item. */
    const uint32_t orig_text[] = {
        LUI(R_V0, SIM_DATA >> 16), JR(R_RA), ORI(R_V0, R_V0, SIM_DATA & 0xFFFF),
    };
    sim_load(s, SIM_ORIG, orig_text, 3);
    n = tramp_codec_text(code, 128, SIM_ORIG, SIM_IS_FLAC, SIM_TEXT);
    load_code(s, SIM_WRAP, code, n);
    const struct { const uint16_t *name; uint32_t units, codec, ret; } cases[] = {
        { flac, nf, XMB_CODEC_LPCM, SIM_BUF },
        { pcm, np, XMB_CODEC_LPCM, SIM_DATA },
        { flac, nf, 6, SIM_DATA },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        put_item(s, XMB_TRACK_TYPE_WAV, cases[i].name, cases[i].units);
        s->r[R_S8] = SIM_ITEM;
        s->r[R_S0] = 0x1234;
        const uint32_t args[4] = { 0x99, cases[i].codec };
        CHECK_EQ(sim_call(s, SIM_WRAP, args), cases[i].ret);
        CHECK(s->error == NULL);
        CHECK_EQ(s->r[R_SP], SIM_BASE + SIM_SIZE - 256);
        CHECK_EQ(s->r[R_S8], SIM_ITEM);
        CHECK_EQ(s->r[R_S0], 0x1234);
        if (cases[i].ret == SIM_BUF) {             /* with the FLAC's info */
            uint16_t e[64];
            uint32_t ne = to_utf16("FLAC 24 bits 2 can.", e, 64);
            CHECK(memcmp(sim_ptr(s, SIM_BUF, (ne + 1) * 2), e, (ne + 1) * 2) == 0);
        }
    }

    /* Icon type: the original returns item[+48] through its prologue. */
    const uint32_t site[] = {
        ADDIU(R_SP, R_SP, -16), SW(R_S0, 0, R_SP),
        LW(R_V0, 48, R_A0), LW(R_S0, 0, R_SP), JR(R_RA), ADDIU(R_SP, R_SP, 16),
    };
    sim_load(s, SIM_ORIG, site, 6);
    n = tramp_icon_type(code, 128, site, SIM_ORIG + 8, SIM_IS_FLAC);
    load_code(s, SIM_WRAP, code, n);
    const struct { const uint16_t *name; uint32_t units, icon, ret; } icons[] = {
        { flac, nf, XMB_ICON_PCM, XMB_ICON_FLAC },
        { pcm, np, XMB_ICON_PCM, XMB_ICON_PCM },
        { flac, nf, 6, 6 },
    };
    for (size_t i = 0; i < sizeof(icons) / sizeof(icons[0]); i++) {
        put_item(s, XMB_TRACK_TYPE_WAV, icons[i].name, icons[i].units);
        ((uint32_t *)sim_ptr(s, SIM_ITEM, 64))[48 / 4] = icons[i].icon;
        s->r[R_S0] = 0x5678;
        const uint32_t args[4] = { SIM_ITEM };
        CHECK_EQ(sim_call(s, SIM_WRAP, args), icons[i].ret);
        CHECK(s->error == NULL);
        CHECK_EQ(s->r[R_SP], SIM_BASE + SIM_SIZE - 256);
        CHECK_EQ(s->r[R_S0], 0x5678);
    }
    free(s);
}

/* ------------------------------------------------- the FLAC icon type */

/* The slot function: our type gives the slot; others go on in place. */
static void icon_slot(void)
{
    MipsSim *s = calloc(1, sizeof(*s));
    sim_init(s);
    uint32_t code[64];
    const uint32_t table = SIM_ORIG, out = SIM_ORIG + 0x40, slot = 0xFFC12345;
    const uint32_t identity[] = { JR(R_RA), MOVE(R_V0, R_A0) };    /* stands for the table */
    const uint32_t ret_v1[] = { JR(R_RA), MOVE(R_V0, R_V1) };
    sim_load(s, table, identity, 2);
    sim_load(s, out, ret_v1, 2);
    load_code(s, SIM_WRAP, code, tramp_icon_slot(code, 64, slot, table, out));

    const uint32_t types[][2] = {
        { XMB_ICON_FLAC, slot }, { 0, 0 }, { XMB_ICON_PCM, XMB_ICON_PCM }, { 8, 8 },
        { 9, 9 }, { 18, 9 }, { 0xFFFFFFFF, 9 },
    };
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
        const uint32_t args[4] = { types[i][0] };
        CHECK_EQ(sim_call(s, SIM_WRAP, args), types[i][1]);
        CHECK(s->error == NULL);
    }
    free(s);
}

/* Test doubles: a texture is { vtable, refs }. */
#define OBJ_ICON    (SIM_DATA + 0x100)
#define OBJ_SHADOW  (SIM_DATA + 0x110)
#define OBJ_OTHER   (SIM_DATA + 0x120)
#define PLUGIN_PTR  (SIM_DATA + 0x200)
#define NAME        (SIM_DATA + 0x300)
#define SEEN        (SIM_DATA + 0x400)      /* get_texture's plugin, name */
#define HOLDERS     (SIM_DATA + 0x800)
#define HOLDER_CB   (SIM_DATA + 0x900)      /* the XMB's codec shadow holder */
#define FN_ASSIGN   (SIM_ORIG)
#define FN_GET      (SIM_ORIG + 0x100)

/* assign(&holder, texture): keeps a reference, drops the old one. */
static uint32_t fake_assign(uint32_t *code)
{
    MipsAsm a;
    mips_init(&a, code, 32);
    mips_emit(&a, LW(R_T0, 0, R_A0));
    uint32_t same = mips_emit(&a, BEQ(R_T0, R_A1, 0));
    mips_emit(&a, NOP);
    uint32_t no_old = mips_emit(&a, BEQZ(R_T0, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, LW(R_T1, 4, R_T0));
    mips_emit(&a, ADDIU(R_T1, R_T1, -1));
    mips_emit(&a, SW(R_T1, 4, R_T0));
    mips_bind(&a, no_old);
    mips_emit(&a, SW(R_A1, 0, R_A0));
    uint32_t no_new = mips_emit(&a, BEQZ(R_A1, 0));
    mips_emit(&a, NOP);
    mips_emit(&a, LW(R_T1, 4, R_A1));
    mips_emit(&a, ADDIU(R_T1, R_T1, 1));
    mips_emit(&a, SW(R_T1, 4, R_A1));
    mips_bind(&a, same);
    mips_bind(&a, no_new);
    mips_emit(&a, JR(R_RA));
    mips_emit(&a, MOVE(R_V0, R_A0));
    return a.count;
}

/* get_texture(&out, plugin, name): a new reference to OBJ_ICON. */
static uint32_t fake_get(uint32_t *code)
{
    MipsAsm a;
    mips_init(&a, code, 32);
    mips_emit(&a, LUI(R_T0, SEEN >> 16));
    mips_emit(&a, ORI(R_T0, R_T0, SEEN & 0xFFFF));
    mips_emit(&a, SW(R_A1, 0, R_T0));
    mips_emit(&a, SW(R_A2, 4, R_T0));
    mips_emit(&a, LUI(R_T0, OBJ_ICON >> 16));
    mips_emit(&a, ORI(R_T0, R_T0, OBJ_ICON & 0xFFFF));
    mips_emit(&a, LW(R_T1, 4, R_T0));
    mips_emit(&a, ADDIU(R_T1, R_T1, 1));
    mips_emit(&a, SW(R_T1, 4, R_T0));
    mips_emit(&a, SW(R_T0, 0, R_A0));
    mips_emit(&a, JR(R_RA));
    mips_emit(&a, MOVE(R_V0, R_A0));
    return a.count;
}

static uint32_t refs(MipsSim *s, uint32_t obj)
{
    return ((uint32_t *)sim_ptr(s, obj, 8))[1];
}

static uint32_t word(MipsSim *s, uint32_t addr)
{
    return *(uint32_t *)sim_ptr(s, addr, 4);
}

static void textures(void)
{
    MipsSim *s = calloc(1, sizeof(*s));
    sim_init(s);
    uint32_t code[64];
    load_code(s, FN_ASSIGN, code, fake_assign(code));
    load_code(s, FN_GET, code, fake_get(code));
    *(uint32_t *)sim_ptr(s, PLUGIN_PTR, 4) = 0xCAFE;

    /* The XMB stores the codec shadow: assign(&cb, tmp holding it). */
    ((uint32_t *)sim_ptr(s, OBJ_SHADOW, 8))[1] = 1;     /* its own tmp */
    load_code(s, SIM_WRAP, code,
              tramp_texture_load(code, 64, FN_ASSIGN, FN_GET, PLUGIN_PTR, NAME, HOLDERS));
    s->r[R_S0] = 0x5555;
    const uint32_t load_args[4] = { HOLDER_CB, OBJ_SHADOW };
    CHECK_EQ(sim_call(s, SIM_WRAP, load_args), HOLDER_CB);
    CHECK(s->error == NULL);
    CHECK_EQ(s->r[R_SP], SIM_BASE + SIM_SIZE - 256);
    CHECK_EQ(s->r[R_S0], 0x5555);
    CHECK_EQ(word(s, HOLDER_CB), OBJ_SHADOW);
    CHECK_EQ(word(s, HOLDERS), OBJ_ICON);
    CHECK_EQ(word(s, HOLDERS + XMB_SHADOW_DELTA), OBJ_SHADOW);
    CHECK_EQ(word(s, SEEN), 0xCAFE);
    CHECK_EQ(word(s, SEEN + 4), NAME);
    CHECK_EQ(refs(s, OBJ_ICON), 1);                     /* the temporary was dropped */
    CHECK_EQ(refs(s, OBJ_SHADOW), 3);                   /* tmp, cb, ours */

    /* The XMB frees a slot: assign(&slot, 0), ours first. */
    *(uint32_t *)sim_ptr(s, SIM_DATA + 0xA00, 4) = OBJ_OTHER;
    ((uint32_t *)sim_ptr(s, OBJ_OTHER, 8))[1] = 1;
    load_code(s, SIM_WRAP, code, tramp_texture_release(code, 64, FN_ASSIGN, HOLDERS));
    const uint32_t free_args[4] = { SIM_DATA + 0xA00, 0 };
    CHECK_EQ(sim_call(s, SIM_WRAP, free_args), SIM_DATA + 0xA00);
    CHECK(s->error == NULL);
    CHECK_EQ(s->r[R_SP], SIM_BASE + SIM_SIZE - 256);
    CHECK_EQ(word(s, HOLDERS), 0);
    CHECK_EQ(word(s, HOLDERS + XMB_SHADOW_DELTA), 0);
    CHECK_EQ(word(s, SIM_DATA + 0xA00), 0);
    CHECK_EQ(refs(s, OBJ_ICON), 0);
    CHECK_EQ(refs(s, OBJ_SHADOW), 2);
    CHECK_EQ(refs(s, OBJ_OTHER), 0);
    free(s);
}

/*
 * Why a slot works for the XMB: it checks slot < 9, signed, then reads
 * &slots[slot] = (slot << 2) + slots. The slot for our holder must pass
 * the check and land on it, wherever it is; the shadow ones sit
 * XMB_SHADOW_DELTA after both.
 */
static void slot_address(void)
{
    const uint32_t slots = 0x0A1EB21C;
    const uint32_t holders[] = { 0x08812340, 0x0A1EC580, 0x0B7E5A00, 0x0A1EB240, 0x0A1EB218 };
    for (size_t i = 0; i < sizeof(holders) / sizeof(holders[0]); i++) {
        uint32_t slot = xmb_icon_slot_for(holders[i], slots);
        CHECK((int32_t)slot < XMB_ICON_SLOTS);
        CHECK((int32_t)slot < 0);
        CHECK_EQ((slot << 2) + slots, holders[i]);
        CHECK_EQ((slot << 2) + slots + XMB_SHADOW_DELTA, holders[i] + XMB_SHADOW_DELTA);
    }
}

/* The icon in the RCO: which file, and the bytes it replaces. */
static void rco(void)
{
    CHECK(rco_icon_is_path(RCO_ICON_PATH));
    CHECK(rco_icon_is_path("FLASH0:/VSH/RESOURCE/MUSIC_BROWSER_PLUGIN.RCO"));
    CHECK(!rco_icon_is_path("flash0:/vsh/resource/music_browser_plugin.rc"));
    CHECK(!rco_icon_is_path("flash0:/vsh/resource/music_browser_plugin.rco2"));
    CHECK(!rco_icon_is_path("ms0:/music_browser_plugin.rco"));
    CHECK_EQ(rco_icon_crc32((const uint8_t *)"123456789", 9), 0xCBF43926);

    /* Reads that cross the slot get the icon there and nothing else. */
    enum { FROM = RCO_ICON_SLOT_OFFSET - 100, LEN = RCO_ICON_SLOT_SIZE + 200 };
    static uint8_t buf[LEN];
    for (uint32_t start = FROM; start < FROM + LEN; start += 37) {
        for (uint32_t len = 1; start + len <= FROM + LEN; len += 53) {
            memset(buf, 0xEE, len);
            rco_icon_apply(start, buf, len);
            for (uint32_t i = 0; i < len; i++) {
                uint32_t at = start + i;
                bool in = at >= RCO_ICON_SLOT_OFFSET &&
                          at < RCO_ICON_SLOT_OFFSET + RCO_ICON_SLOT_SIZE;
                uint8_t want = in ? rco_icon_data[at - RCO_ICON_SLOT_OFFSET] : 0xEE;
                if (buf[i] != want) {
                    CHECK_EQ(buf[i], want);
                    return;
                }
            }
        }
    }
    /* The data starts like an RLZ stream from the tool (mode 5..7). */
    CHECK(rco_icon_data[0] >= 5 && rco_icon_data[0] <= 7);
}

/* --------------------------------------------------- WAV tag text */

/* RFC 3629, written apart from the trampoline: valid and not only ASCII. */
static bool is_utf8_text(const uint8_t *p, uint32_t len)
{
    bool wide = false;
    uint32_t i = 0;
    while (i < len && p[i]) {
        uint32_t c = p[i], n = c < 0x80 ? 0 : c >> 5 == 6 ? 1 : c >> 4 == 14 ? 2 : c >> 3 == 30 ? 3 : 9;
        static const uint32_t k_min[] = { 0, 0x80, 0x800, 0x10000 };
        if (n == 9 || n >= len - i)
            return false;
        c = n ? c & (0x3F >> n) : c;
        for (uint32_t k = 1; k <= n; k++) {
            if ((p[i + k] & 0xC0) != 0x80)
                return false;
            c = c << 6 | (p[i + k] & 0x3F);
        }
        if (c < k_min[n] || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000))
            return false;
        wide |= n > 0;
        i += n + 1;
    }
    return wide;
}

/* The encoding the constructor gets for `len` bytes of text at `at`. */
static uint32_t encoding_at(MipsSim *s, uint32_t at, uint32_t len)
{
    const uint32_t args[4] = { 0x1234, at, len, XMB_TEXT_LOCALE };
    uint32_t v0 = sim_call(s, SIM_WRAP, args);
    CHECK(s->error == NULL);
    CHECK_EQ(s->r[R_A0], 0x1234);
    CHECK_EQ(s->r[R_A1], at);
    CHECK_EQ(s->r[R_A2], len);
    return v0;
}

static uint32_t encoding(MipsSim *s, const void *text, uint32_t len)
{
    memcpy(sim_ptr(s, SIM_DATA, len), text, len);
    return encoding_at(s, SIM_DATA, len);
}

static void text_encoding(void)
{
    static MipsSim s;
    uint32_t code[72];
    const uint32_t ctor[] = { JR(R_RA), MOVE(R_V0, R_A3) };
    uint32_t n = tramp_text_encoding(code, 72, SIM_ORIG);
    CHECK(n > 0);
    CHECK_EQ(tramp_text_encoding(code, n - 1, SIM_ORIG), 0);
    CHECK_EQ(tramp_text_encoding(code, 72, SIM_ORIG), n);
    sim_init(&s);
    load_code(&s, SIM_WRAP, code, n);
    load_code(&s, SIM_ORIG, ctor, 2);

#define ENCODING(text) encoding(&s, text, sizeof(text))     /* with the NUL */
    CHECK_EQ(ENCODING("Plain"), XMB_TEXT_LOCALE);
    CHECK_EQ(ENCODING(""), XMB_TEXT_LOCALE);
    CHECK_EQ(ENCODING("Canci\xC3\xB3n \xC3\x81"), XMB_TEXT_UTF8);
    CHECK_EQ(ENCODING("\xE6\x99\xB4\xE5\xA4\xA9"), XMB_TEXT_UTF8);
    CHECK_EQ(ENCODING("\xF0\x9F\x8E\xB5"), XMB_TEXT_UTF8);
    CHECK_EQ(ENCODING("Canci\xF3n \xC1\xC9\xCD\xD3\xDA \xD1 \xFC"), XMB_TEXT_LOCALE);
    CHECK_EQ(ENCODING("Artista \xD1" "and\xFA"), XMB_TEXT_LOCALE);
    CHECK_EQ(ENCODING("Caf\xE9"), XMB_TEXT_LOCALE);
    CHECK_EQ(ENCODING("\xC3\xB3 and \xF3"), XMB_TEXT_LOCALE);     /* mixed */
    CHECK_EQ(ENCODING("\xC3\xB3\0\xF3"), XMB_TEXT_UTF8);          /* up to the NUL */
#undef ENCODING

    /* No text; no NUL, at the very end of memory; cut in a character. */
    CHECK_EQ(encoding_at(&s, 0, 8), XMB_TEXT_LOCALE);
    CHECK_EQ(encoding_at(&s, SIM_DATA, 0), XMB_TEXT_LOCALE);
    const uint32_t last = SIM_BASE + SIM_SIZE - 3;
    memcpy(sim_ptr(&s, last, 3), "\xE6\x99\xB4", 3);
    CHECK_EQ(encoding_at(&s, last, 3), XMB_TEXT_UTF8);
    memcpy(sim_ptr(&s, last, 3), "a\xE6\x99", 3);
    CHECK_EQ(encoding_at(&s, last, 3), XMB_TEXT_LOCALE);

    /* Every lead and second byte, then edge values for the others. */
    static const uint8_t k_edge[] = { 0x00, 0x41, 0x7F, 0x80, 0xBF, 0xC0, 0xFF };
    enum { EDGES = sizeof(k_edge) };
    for (uint32_t i = 0; i < 0x10000 * EDGES * EDGES; i++) {
        uint32_t e = i >> 16;
        const uint8_t t[5] = { i >> 8, i, k_edge[e / EDGES], k_edge[e % EDGES], 0 };
        if (t[0] < 0x7F || (t[0] >= 0x81 && t[0] < 0xC0))
            continue;                               /* all alike */
        uint32_t want = is_utf8_text(t, sizeof(t)) ? XMB_TEXT_UTF8 : XMB_TEXT_LOCALE;
        if (encoding(&s, t, sizeof(t)) != want) {
            fprintf(stderr, "  text %02X %02X %02X %02X\n", t[0], t[1], t[2], t[3]);
            CHECK(!"wrong encoding");
            return;
        }
    }
}

void test_xmb(void)
{
    encoder();
    labels();
    folder();
    track();
    names();
    text();
    wrappers();
    icon_slot();
    textures();
    slot_address();
    text_encoding();
    rco();
}
