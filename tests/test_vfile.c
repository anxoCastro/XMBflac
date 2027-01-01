/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - tests for vfile.c: what the XMB gets from the reads it does, and
 * what those cost on the Memory Stick.
 */
#include <pspkernel.h>
#include <pspsdk.h>
#include <stdlib.h>

#include "cover.h"
#include "cpu_clock.h"
#include "flac_fixture.h"
#include "kstack.h"
#include "test.h"
#include "vfile.h"
#include "wav.h"
#include "xmb_utf8.h"

#define SEEK_TYPE    3
#define VORBIS_TYPE  4
#define PICTURE_TYPE 6
#define BLOCK_FRAMES 4096
#define BLOCKS       8
#define PATH         "ms0:/MUSIC/a.flac"
#define WAV_PATH     "ms0:/MUSIC/a.wav"

/* Where the XMB reads the header of the "data" chunk: 16 KiB of it while
 * listing, and 64 KiB to start playing. */
#define DATA_READ_AT (WAV_DATA_HEADER_OFFSET & ~0x3FFF)
#define LIST_READ    0x4000
#define PLAY_READ    0x10000

#define COVER_SIZE   9000
#define COVER_AT     (WAV_COVER_OFFSET + COVER_LEAD)     /* the cover's byte 2 */

int g_test_failures;

/* ---------------------------------------------------------------- the PSP */

static int g_sema, g_locked[4];

u32 pspSdkSetK1(u32 k1) { (void)k1; return 0; }
u32 pspSdkGetK1(void) { return 0; }
u32 sceKernelGetSystemTimeLow(void) { return 0; }
int kstack_run(int (*fn)(void *arg), void *arg) { return fn(arg); }
bool xmb_utf8_active(void) { return false; }
int cpu_clock_floor_for(uint32_t rate, uint8_t channels) { return (void)rate, (void)channels, 95; }
void cpu_clock_hold(int mhz) { (void)mhz; }
void cpu_clock_release(void) {}
int cpu_clock_mhz(void) { return 222; }

SceUID sceKernelCreateSema(const char *name, u32 attr, int count, int max, void *option)
{
    (void)name, (void)attr, (void)count, (void)max, (void)option;
    return ++g_sema;
}

int sceKernelWaitSema(SceUID sema, int count, u32 *timeout)
{
    (void)timeout;
    if (g_locked[sema])
        abort();                        /* a deadlock */
    return g_locked[sema] = count;
}

int sceKernelSignalSema(SceUID sema, int count)
{
    return g_locked[sema] -= count;
}

/* -------------------------------------------------------- the Memory Stick */

static uint8_t g_file[BLOCKS * (BLOCK_FRAMES * 4 + 16) + sizeof(FlacFixture)];
static u32 g_size, g_pos[8];
static bool g_open[8], g_deleted;
static int g_opens, g_reads;
static int g_fail_read;                 /* the read to fail, from 1; 0: none */

static SceUID io_open(const char *path, int flags, SceMode mode)
{
    (void)flags, (void)mode;
    g_opens++;
    for (int fd = 0; !g_deleted && strcmp(path, PATH) == 0 && fd < 8; fd++) {
        if (g_open[fd])
            continue;
        g_open[fd] = true;
        g_pos[fd] = 0;
        return fd;
    }
    return -1;
}

static int io_close(SceUID fd)
{
    g_open[fd] = false;
    return 0;
}

static int io_read(SceUID fd, void *buf, SceSize len)
{
    g_reads++;
    if (g_fail_read && --g_fail_read == 0)
        return -5;
    u32 left = g_pos[fd] < g_size ? g_size - g_pos[fd] : 0;
    u32 n = len < left ? len : left;
    memcpy(buf, g_file + g_pos[fd], n);
    g_pos[fd] += n;
    return (int)n;
}

static SceOff io_lseek(SceUID fd, SceOff offset, int whence)
{
    return g_pos[fd] = (u32)(whence == PSP_SEEK_END ? g_size + offset : offset);
}

static const IoFuncs k_io = {
    .open = io_open, .close = io_close, .read = io_read, .lseek = io_lseek,
};

/* ---------------------------------------------------------------- the FLAC */

/* Never 0, to tell it from silence. */
static int16_t sample(u32 frame, int channel)
{
    return (int16_t)(1 + (frame * 37 + (u32)channel * 1000) % 30000);
}

static u32 crc(const uint8_t *p, const uint8_t *end, int bits, u32 poly)
{
    u32 c = 0, top = 1u << (bits - 1);
    for (; p < end; p++) {
        c ^= (u32)*p << (bits - 8);
        for (int i = 0; i < 8; i++)
            c = c & top ? c << 1 ^ poly : c << 1;
    }
    return c & (top * 2 - 1);
}

static uint8_t cover_byte(u32 i)
{
    return (uint8_t)(i * 7 + 1);
}

/* The front cover: a JPEG as far as its size, which is all that is looked at. */
static u32 cover_block(uint8_t *out)
{
    static const uint8_t header[] = {
        0, 0, 0, 3, 0, 0, 0, 10, 'i', 'm', 'a', 'g', 'e', '/', 'j', 'p', 'e', 'g', 0, 0, 0, 0,
        0, 0, 1, 44, 0, 0, 1, 44, 0, 0, 0, 24, 0, 0, 0, 0, 0, 0, COVER_SIZE >> 8, COVER_SIZE & 255,
    };
    static const uint8_t jpeg[] = {
        0xFF, 0xD8, 0xFF, 0xC0, 0, 17, 8, 1, 44, 1, 44, 3, 1, 17, 0, 2, 17, 1, 3, 17, 1,
    };
    memcpy(out, header, sizeof(header));
    out += sizeof(header);
    for (u32 i = 2; i < COVER_SIZE; i++)
        out[i] = cover_byte(i - 2);
    memcpy(out, jpeg, sizeof(jpeg));
    return sizeof(header) + COVER_SIZE;
}

/* 16-bit stereo at 44.1 kHz, not compressed. The seek table, as long as those of
 * long tracks, leaves the tags for a second read. */
static void make_file(const char *title)
{
    FlacFixture f;
    static const uint8_t seek_table[5000];
    uint8_t body[256];
    static uint8_t picture[COVER_SIZE + 100];
    const char *const comments[] = { title, NULL };
    fixture_build(&f, 44100, 2, 16, BLOCKS * BLOCK_FRAMES, 0, 0);
    fixture_add_block(&f, SEEK_TYPE, seek_table, sizeof(seek_table));
    fixture_add_block(&f, VORBIS_TYPE, body, vorbis_comment(body, comments));
    fixture_add_block(&f, PICTURE_TYPE, picture, cover_block(picture));
    memcpy(g_file, f.data, f.size);
    uint8_t *p = g_file + f.size;
    for (u32 b = 0; b < BLOCKS; b++) {
        uint8_t *block = p;
        const uint8_t header[] = { 0xFF, 0xF8, 0xC9, 0x18, (uint8_t)b };
        memcpy(p, header, sizeof(header));
        p += sizeof(header);
        *p = (uint8_t)crc(block, p, 8, 0x07);
        p++;
        for (int c = 0; c < 2; c++) {
            *p++ = 1 << 1;                  /* verbatim */
            for (u32 i = 0; i < BLOCK_FRAMES; i++) {
                int16_t s = sample(b * BLOCK_FRAMES + i, c);
                *p++ = (uint8_t)(s >> 8);
                *p++ = (uint8_t)s;
            }
        }
        u32 sum = crc(block, p, 16, 0x8005);
        *p++ = (uint8_t)(sum >> 8);
        *p++ = (uint8_t)sum;
    }
    g_size = (u32)(p - g_file);
}

/* ------------------------------------------------------------------- tests */

static uint8_t g_buf[PLAY_READ];

static int read_at(SceUID fd, u32 pos, u32 len)
{
    vfile_lseek(fd, pos, PSP_SEEK_SET);
    return vfile_read(fd, g_buf, len);
}

/* As the XMB lists it, with the file's date. */
static int probe(u16 day)
{
    SceIoStat stat = {
        .st_mode = 0x21FF, .st_size = g_size, .sce_st_mtime = { 2026, 12, day, 23, 59, 58, 0 },
    };
    WavLayout layout;
    return vfile_probe(PATH, &stat, &layout, NULL);
}

/* Whether the WAV header the XMB reads has this title. */
static bool has_title(const char *title)
{
    SceUID fd = vfile_open(PATH);
    CHECK(fd >= 0);
    CHECK_EQ(read_at(fd, 0, WAV_HEADER_SIZE), WAV_HEADER_SIZE);
    vfile_close(fd);
    return memmem(g_buf, WAV_HEADER_SIZE, title, strlen(title)) != NULL;
}

static void playback_starts_at_the_start(void)
{
    SceUID fd = vfile_open(PATH);
    CHECK_EQ(read_at(fd, DATA_READ_AT, PLAY_READ), PLAY_READ);
    u32 frames = (DATA_READ_AT + PLAY_READ - WAV_DATA_OFFSET) / 4, wrong = 0;
    const uint8_t *pcm = g_buf + (WAV_DATA_OFFSET - DATA_READ_AT);
    for (u32 i = 0; i < frames; i++) {
        int16_t got[2];
        memcpy(got, pcm + i * 4, 4);
        wrong += got[0] != sample(i, 0) || got[1] != sample(i, 1);
    }
    CHECK_EQ(wrong, 0);
    vfile_close(fd);
}

static void listing_does_not_decode(void)
{
    SceUID fd = vfile_open(PATH);
    g_reads = 0;
    CHECK_EQ(read_at(fd, DATA_READ_AT, LIST_READ), LIST_READ);
    CHECK_EQ(g_reads, 0);
    CHECK(memcmp(g_buf + (WAV_DATA_HEADER_OFFSET - DATA_READ_AT), "data", 4) == 0);
    vfile_close(fd);
}

static void known_file_is_not_read(void)
{
    CHECK_EQ(probe(1), 0);
    CHECK(has_title("First"));
    g_opens = g_reads = 0;
    CHECK_EQ(probe(1), 0);
    CHECK(has_title("First"));
    CHECK_EQ(g_opens, 0);
    CHECK_EQ(g_reads, 0);
}

/* What a listing has shown is known without going to the Memory Stick. */
static void listed_file_is_known(void)
{
    SceIoStat stat;
    g_opens = 0;
    CHECK(vfile_known(WAV_PATH, PATH, NULL));
    CHECK(vfile_known(WAV_PATH, PATH, &stat));
    CHECK_EQ(stat.st_size, WAV_DATA_OFFSET + BLOCKS * BLOCK_FRAMES * 4);
    CHECK_EQ(stat.st_mode, 0x21FF);
    CHECK(stat.sce_st_mtime.year == 2026 && stat.sce_st_mtime.month == 12);
    CHECK(stat.sce_st_mtime.day == 1 && stat.sce_st_mtime.hour == 23);
    CHECK(stat.sce_st_mtime.minute == 59 && stat.sce_st_mtime.second == 58);
    CHECK(!vfile_known("ms0:/MUSIC/b.wav", "ms0:/MUSIC/b.flac", NULL));
    CHECK_EQ(g_opens, 0);

    vfile_saw_wav("ms0:/MUSIC/A.WAV");
    CHECK(!vfile_known(WAV_PATH, PATH, NULL));
}

/* The cover's bytes, at the same place of the slot from any open. */
static void cover_is_read_once(void)
{
    g_opens = g_reads = 0;
    for (int i = 0; i < 3; i++) {
        SceUID fd = vfile_open(PATH);
        CHECK_EQ(read_at(fd, WAV_COVER_OFFSET, 16), 16);
        CHECK_EQ(read_at(fd, COVER_AT, 8192), 8192);
        CHECK_EQ(g_buf[100], cover_byte(100));
        vfile_close(fd);
    }
    CHECK_EQ(g_opens, 1);
    CHECK_EQ(g_reads, 1);
}

/* The same size, as when a tag editor uses the padding. */
static void changed_file_is_read(void)
{
    make_file("TITLE=Other");
    CHECK_EQ(probe(2), 0);
    CHECK(has_title("Other"));
}

/* As changed_file_is_read(), but found out by opening it, or not even there. */
static void file_in_doubt(void)
{
    CHECK(has_title("Other"));
    make_file("TITLE=Third");
    CHECK(has_title("Other"));
    vfile_doubt();
    CHECK(!vfile_known(WAV_PATH, PATH, NULL));
    CHECK(has_title("Third"));

    /* The same as it was: only its stat is needed. */
    CHECK_EQ(probe(2), 0);
    CHECK(has_title("Third"));
    vfile_doubt();
    g_opens = 0;
    CHECK_EQ(probe(2), 0);
    CHECK(vfile_known("ms0:/MUSIC/none.wav", PATH, NULL));
    CHECK(has_title("Third"));
    CHECK_EQ(g_opens, 0);

    vfile_doubt();
    g_deleted = true;
    CHECK(!vfile_known("ms0:/MUSIC/none.wav", PATH, NULL));
    CHECK(vfile_open(PATH) < 0);
    g_deleted = false;
    make_file("TITLE=Other");
}

/* A WAV file that has gone does not hide the FLAC any more. */
static void wav_in_doubt(void)
{
    CHECK_EQ(probe(2), 0);
    vfile_saw_wav(WAV_PATH);
    CHECK(!vfile_known(WAV_PATH, PATH, NULL));
    vfile_doubt();
    CHECK_EQ(probe(2), 0);
    CHECK(vfile_known(WAV_PATH, PATH, NULL));
}

static void read_errors_are_forgotten(void)
{
    g_fail_read = 1;
    CHECK(probe(3) != 0);
    CHECK_EQ(probe(3), 0);

    g_reads = 0;
    CHECK(has_title("Other"));
    int reads = g_reads;
    CHECK(reads > 1);
    for (int i = 1; i <= reads; i++) {
        u16 day = (u16)(3 + i);
        CHECK_EQ(probe(day), 0);        /* a new date: to be opened again */
        g_fail_read = i;
        vfile_close(vfile_open(PATH));
        CHECK_EQ(g_fail_read, 0);
        CHECK(has_title("Other"));
    }
}

static void not_a_flac(void)
{
    memset(g_file, 0, 4);
    CHECK(probe(20) != 0);
    g_opens = 0;
    CHECK(probe(20) != 0);
    CHECK_EQ(g_opens, 0);
    CHECK(vfile_open(PATH) < 0);
}

int main(void)
{
    make_file("TITLE=First");
    vfile_init(&k_io);
    playback_starts_at_the_start();
    listing_does_not_decode();
    known_file_is_not_read();
    listed_file_is_known();
    cover_is_read_once();
    changed_file_is_read();
    file_in_doubt();
    wav_in_doubt();
    read_errors_are_forgotten();
    not_a_flac();
    for (int fd = 0; fd < 8; fd++)
        CHECK(!g_open[fd]);
    if (g_test_failures)
        return fprintf(stderr, "%d check(s) failed\n", g_test_failures), 1;
    printf("all vfile tests passed\n");
    return 0;
}
