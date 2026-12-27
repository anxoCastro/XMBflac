/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - virtual WAV files (see vfile.h).
 *
 * A fixed table of open files, guarded by one kernel semaphore. The XMB
 * keeps at most two fds open per track, plus short-lived ones while
 * listing, so VFILE_MAX leaves plenty of room.
 *
 * The decoder is created on the first read of audio data and freed on close.
 * While listing a folder the XMB also reads the start of the audio, so
 * listing pays for one decoder open per file. Decoding runs on
 * an extended kernel stack (kstack.h), with the lock held: the PSP has one
 * core, so serialising reads costs nothing, and the XMB's prefetch threads
 * share fds anyway.
 *
 * Opening also runs on the extended stack: it reads the tags and the
 * picture's headers, through a 4 KiB window, to build the header and the
 * cover slot. The cover bytes themselves are read from the FLAC when the
 * XMB reads the slot, 64 KiB at a time.
 */
#define LOG_TAG "vfile"

#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <string.h>

#include "cover.h"
#include "cpu_clock.h"
#include "flac_decoder.h"
#include "flac_meta.h"
#include "kernel_util.h"
#include "kstack.h"
#include "log.h"
#include "mem.h"
#include "vfile.h"
#include "xmb_utf8.h"

#define VFILE_MAX   8
#define FD_FREE     (-1)
#define FD_RESERVED (-2)            /* being set up by vfile_open */

/* Window for reading the metadata while opening. */
#define META_WINDOW_SIZE 4096

/* A read of 64 KiB holds ~370 ms of 44.1 kHz stereo audio; warn well
 * before decoding gets close to that. Only sequential reads are checked:
 * after a seek, the binary search alone takes most of this. */
#define SLOW_READ_US 60000

typedef struct {
    const IoFuncs *io;
    SceUID fd;
} FdReader;

typedef struct {
    volatile SceUID fd;             /* backing FLAC fd, or FD_FREE */
    u32 pos;
    WavLayout layout;
    u8 header[WAV_HEADER_SIZE];
    u8 data_header[WAV_DATA_HEADER_SIZE];
    Cover cover;
    FdReader reader;                /* the decoder's I/O context */
    FlacDecoder *decoder;           /* NULL until the first audio read */
    bool decoder_failed;
    u32 next_offset;                /* PCM offset where the last read ended */
    u32 reads, read_us, max_read_us;
} VFile;

static VFile g_files[VFILE_MAX];
static SceUID g_lock = -1;
static const IoFuncs *g_io;

/* ----------------------------------------------------------------- lock */

/* Kernel semaphores reject callers with a user k1, hence the k1 switch. */
static void lock(void)
{
    u32 k1 = k1_enter_kernel();
    sceKernelWaitSema(g_lock, 1, NULL);
    k1_restore(k1);
}

static void unlock(void)
{
    u32 k1 = k1_enter_kernel();
    sceKernelSignalSema(g_lock, 1);
    k1_restore(k1);
}

/* Caller holds the lock. */
static VFile *find(SceUID fd)
{
    for (int i = 0; i < VFILE_MAX; i++)
        if (g_files[i].fd == fd)
            return &g_files[i];
    return NULL;
}

/* --------------------------------------------------------------- probing */

/* FlacReadFn over a kernel fd. Requires k1 = 0. */
static int read_at(void *ctx, uint32_t offset, void *buf, uint32_t len)
{
    const FdReader *r = ctx;
    if (r->io->lseek(r->fd, offset, PSP_SEEK_SET) != (SceOff)offset)
        return -1;
    u32 done = 0;
    while (done < len) {
        int n = r->io->read(r->fd, (u8 *)buf + done, len - done);
        if (n <= 0)
            break;
        done += n;
    }
    return (int)done;
}

/* Requires k1 = 0. */
static int probe_fd(SceUID fd, const char *path, FlacStreamInfo *info, WavLayout *layout)
{
    FdReader reader = { g_io, fd };

    FlacStatus fs = flac_read_streaminfo(read_at, &reader, info);
    if (fs != FLAC_OK) {
        LOG_D("not a FLAC (%d): %s", fs, path);
        return -1;
    }
    WavStatus ws = wav_layout_for(info, layout);
    if (ws != WAV_OK) {
        LOG_D("unsupported (%d): %u Hz, %u ch: %s", ws, (unsigned)info->sample_rate,
              (unsigned)info->channels, path);
        return -1;
    }
    return 0;
}

int vfile_probe(const char *flac_path, WavLayout *layout, FlacStreamInfo *info)
{
    u32 k1 = k1_enter_kernel();
    int ret = -1;
    SceUID fd = g_io->open(flac_path, PSP_O_RDONLY, 0);
    if (fd >= 0) {
        FlacStreamInfo own;
        ret = probe_fd(fd, flac_path, info ? info : &own, layout);
        g_io->close(fd);
    }
    k1_restore(k1);
    return ret;
}

/* ------------------------------------------------------------ open files */

int vfile_init(const IoFuncs *io)
{
    g_io = io;
    for (int i = 0; i < VFILE_MAX; i++)
        g_files[i].fd = FD_FREE;
    g_lock = sceKernelCreateSema("xmbflac_vfile", 0, 1, 1, NULL);
    return g_lock < 0 ? g_lock : 0;
}

typedef struct {
    VFile *file;
    SceUID fd;
    const char *path;
} OpenJob;

/* On the extended stack, k1 = 0: layout, headers and cover of a reserved
 * slot. */
static int open_job(void *arg)
{
    OpenJob *job = arg;
    VFile *v = job->file;
    FlacStreamInfo info;

    if (probe_fd(job->fd, job->path, &info, &v->layout) != 0)
        return -1;

    FdReader reader = { g_io, job->fd };
    u8 window[META_WINDOW_SIZE];
    FlacTags tags;
    FlacPicture picture;
    FlacStatus ms = flac_read_metadata(read_at, &reader, &info, window, sizeof(window), &tags,
                                       &picture);
    if (ms != FLAC_OK)
        LOG_W("cannot read metadata (%d): %s", ms, job->path);
    wav_write_header(&v->layout, &tags,
                     xmb_utf8_active() ? WAV_TEXT_UTF8 : WAV_TEXT_LATIN1, v->header);
    wav_write_data_header(&v->layout, v->data_header);
    if (!cover_prepare(read_at, &reader, &picture, WAV_COVER_SLOT, &v->cover) && picture.length)
        LOG_D("cover not usable (%u bytes): %s", (unsigned)picture.length, job->path);

    LOG_I("open fd %08X: %u Hz, %u ch, %u s, \"%s\", cover %ux%u: %s", (unsigned)job->fd,
          (unsigned)v->layout.sample_rate, (unsigned)v->layout.channels,
          (unsigned)(v->layout.frames / v->layout.sample_rate), tags.value[FLAC_TAG_TITLE],
          (unsigned)v->cover.width, (unsigned)v->cover.height, job->path);
    return 0;
}

SceUID vfile_open(const char *flac_path)
{
    u32 k1 = k1_enter_kernel();

    SceUID fd = g_io->open(flac_path, PSP_O_RDONLY, 0);
    if (fd < 0)
        goto out;

    lock();
    VFile *v = find(FD_FREE);
    if (v)
        v->fd = FD_RESERVED;
    unlock();
    if (!v) {
        LOG_W("too many open files, refusing %s", flac_path);
        g_io->close(fd);
        fd = SCE_ERROR_ERRNO_EMFILE;
        goto out;
    }

    OpenJob job = { v, fd, flac_path };
    if (kstack_run(open_job, &job) != 0) {
        lock();
        v->fd = FD_FREE;
        unlock();
        g_io->close(fd);
        fd = SCE_ERROR_ERRNO_ENOENT;
        goto out;
    }

    v->pos = 0;
    v->reader = (FdReader){ g_io, fd };
    v->decoder = NULL;
    v->decoder_failed = false;
    v->next_offset = 0;
    v->reads = v->read_us = v->max_read_us = 0;
    lock();
    v->fd = fd;                         /* publishes the slot */
    unlock();

out:
    k1_restore(k1);
    return fd;
}

bool vfile_owns(SceUID fd)
{
    if (fd < 0)
        return false;
    for (int i = 0; i < VFILE_MAX; i++)
        if (g_files[i].fd == fd)
            return true;
    return false;
}

typedef struct {
    VFile *file;
    u8 *dst;
    u32 offset;                     /* into the PCM data */
    u32 len;
} PcmJob;

/* Decoder step hook: on the extended stack, k1 = 0, lock held. */
static void clock_step(void *arg)
{
    (void)arg;
    cpu_clock_hold();
}

/* On the extended stack, k1 = 0, lock held. */
static int pcm_job(void *arg)
{
    PcmJob *job = arg;
    VFile *v = job->file;

    if (!v->decoder && !v->decoder_failed) {
        SceOff size = g_io->lseek(v->fd, 0, PSP_SEEK_END);
        if (size > 0 && size <= 0xFFFFFFFFLL)
            v->decoder = flac_decoder_open(read_at, &v->reader, (u32)size);
        if (v->decoder) {
            /* Checked before every decoding step: the screen may turn
             * off, and the clock drop, in the middle of a read. */
            flac_decoder_set_step_hook(v->decoder, clock_step, NULL);
        } else {
            v->decoder_failed = true;
            LOG_E("cannot open decoder for fd %08X, playing silence", (unsigned)v->fd);
        }
    }
    if (v->decoder)
        flac_decoder_read_pcm(v->decoder, job->offset, job->dst, job->len);
    else
        memset(job->dst, 0, job->len);
    return 0;
}

static void read_pcm(VFile *v, u8 *dst, u32 offset, u32 len)
{
    u32 start = sceKernelGetSystemTimeLow();
    PcmJob job = { v, dst, offset, len };
    if (kstack_run(pcm_job, &job) < 0)
        memset(dst, 0, len);
    u32 us = sceKernelGetSystemTimeLow() - start;
    bool sequential = offset == v->next_offset;
    v->next_offset = offset + len;

    v->reads++;
    v->read_us += us;
    if (us > v->max_read_us)
        v->max_read_us = us;
    if (sequential && us > SLOW_READ_US)
        LOG_W("slow read: %u ms for %u bytes at %u s, CPU at %d MHz", (unsigned)(us / 1000),
              (unsigned)len,
              (unsigned)(offset / (v->layout.sample_rate * v->layout.channels * 2)),
              cpu_clock_mhz());
}

/* ------------------------------------------------------------ cover read */

/*
 * The XMB reads the cover slot 8 KiB at a time, each read a seek and an
 * unaligned read on the Memory Stick. One aligned 64 KiB read ahead serves
 * eight of them. A single buffer is enough: the XMB loads one cover at a
 * time, and the lock is held. It belongs to the file it holds data of and
 * is freed when that file is closed.
 */
#define READ_AHEAD_SIZE 0x10000

/* The XMB reads the first 16 KiB of every file it lists: keep that read
 * off the JPEG, so listing reads nothing from the FLAC for it. */
_Static_assert(WAV_COVER_OFFSET + COVER_LEAD == 0x4000, "cover lead");

static struct {
    const VFile *owner;
    u32 offset, length;             /* the part of the FLAC it holds */
    u8 *data;
} g_ahead;

/* FlacReadFn for the cover bytes, over g_ahead. Lock held, k1 = 0. */
static int read_ahead(void *ctx, uint32_t offset, void *buf, uint32_t len)
{
    VFile *v = ctx;
    if (!g_ahead.data && !(g_ahead.data = mem_alloc(READ_AHEAD_SIZE)))
        return read_at(&v->reader, offset, buf, len);

    u8 *out = buf;
    u32 done = 0;
    while (done < len) {
        u32 at = offset + done;
        if (g_ahead.owner != v || at < g_ahead.offset ||
            at - g_ahead.offset >= g_ahead.length) {
            u32 base = at & ~(u32)(READ_AHEAD_SIZE - 1);
            int r = read_at(&v->reader, base, g_ahead.data, READ_AHEAD_SIZE);
            g_ahead.owner = v;
            g_ahead.offset = base;
            g_ahead.length = r > 0 ? (u32)r : 0;
            if (at - base >= g_ahead.length)
                break;                  /* error or end of file */
        }
        u32 n = g_ahead.length - (at - g_ahead.offset);
        n = n < len - done ? n : len - done;
        memcpy(out + done, g_ahead.data + (at - g_ahead.offset), n);
        done += n;
    }
    return (int)done;
}

/* Lock held. */
static void read_ahead_release(const VFile *v)
{
    if (g_ahead.owner != v)
        return;
    mem_free(g_ahead.data);
    g_ahead.data = NULL;
    g_ahead.owner = NULL;
}

/* Lock held, k1 = 0. One region of the file (see wav.h) at a time. */
static u32 read_region(VFile *v, u32 pos, u8 *dst, u32 len)
{
    u32 n;
    if (pos < WAV_COVER_OFFSET) {
        n = WAV_COVER_OFFSET - pos;
        n = n < len ? n : len;
        memcpy(dst, v->header + pos, n);
    } else if (pos < WAV_DATA_HEADER_OFFSET) {
        n = WAV_DATA_HEADER_OFFSET - pos;
        n = n < len ? n : len;
        cover_read(&v->cover, pos - WAV_COVER_OFFSET, dst, n, read_ahead, v);
    } else if (pos < WAV_DATA_OFFSET) {
        n = WAV_DATA_OFFSET - pos;
        n = n < len ? n : len;
        memcpy(dst, v->data_header + (pos - WAV_DATA_HEADER_OFFSET), n);
    } else {
        n = len;
        read_pcm(v, dst, pos - WAV_DATA_OFFSET, n);
    }
    return n;
}

int vfile_read(SceUID fd, void *buf, u32 len)
{
    lock();
    VFile *v = find(fd);
    if (!v) {
        unlock();
        return SCE_KERNEL_ERROR_BADF;
    }

    u32 size = v->layout.file_size;
    u32 pos = v->pos;
    u32 total = pos < size ? size - pos : 0;
    if (total > len)
        total = len;

    u32 k1 = k1_enter_kernel();
    u8 *out = buf;
    for (u32 done = 0; done < total;)
        done += read_region(v, pos + done, out + done, total - done);
    k1_restore(k1);
    v->pos = pos + total;

    unlock();
    return (int)total;
}

SceOff vfile_lseek(SceUID fd, SceOff offset, int whence)
{
    lock();
    VFile *v = find(fd);
    if (!v) {
        unlock();
        return (s32)SCE_KERNEL_ERROR_BADF;
    }

    SceOff base;
    switch (whence) {
    case PSP_SEEK_SET: base = 0; break;
    case PSP_SEEK_CUR: base = v->pos; break;
    case PSP_SEEK_END: base = v->layout.file_size; break;
    default: base = -1; break;
    }
    SceOff target = base + offset;
    SceOff ret;
    if (base < 0 || target < 0 || target > 0xFFFFFFFFLL) {
        ret = (s32)SCE_ERROR_ERRNO_EINVAL;
    } else {
        v->pos = (u32)target;
        ret = target;
    }

    unlock();
    return ret;
}

int vfile_close(SceUID fd)
{
    lock();
    VFile *v = find(fd);
    FlacDecoder *decoder = NULL;
    u32 reads = 0, read_us = 0, max_read_us = 0;
    if (v) {
        decoder = v->decoder;
        reads = v->reads;
        read_us = v->read_us;
        max_read_us = v->max_read_us;
        v->decoder = NULL;
        bool decoding = false;
        for (int i = 0; i < VFILE_MAX; i++)
            decoding |= g_files[i].decoder != NULL;
        if (decoder && !decoding) {     /* the last one: playback is over */
            u32 k1 = k1_enter_kernel();
            cpu_clock_release();
            k1_restore(k1);
        }
        read_ahead_release(v);
        v->fd = FD_FREE;                /* freed before the fd can be reused */
    }
    unlock();
    if (!v)
        return SCE_KERNEL_ERROR_BADF;

    if (decoder) {
        FlacDecoderStats st;
        flac_decoder_stats(decoder, &st);
        LOG_D("close fd %08X: %u reads, %u/%u ms avg/max, %u seeks, %u file reads",
              (unsigned)fd, (unsigned)reads, (unsigned)(reads ? read_us / reads / 1000 : 0),
              (unsigned)(max_read_us / 1000), (unsigned)st.seeks, (unsigned)st.io_reads);
        flac_decoder_close(decoder);
    } else {
        LOG_D("close fd %08X", (unsigned)fd);
    }

    u32 k1 = k1_enter_kernel();
    int ret = g_io->close(fd);
    k1_restore(k1);
    return ret;
}
