/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - iofilemgr hooks (see io_hooks.h).
 *
 * The hooks are inline because ARK-4's vshctrl already replaces the
 * iofilemgr syscall table entries in the VSH. They patch the shared
 * implementation, so they also see kernel callers, including the plugin's
 * own logger; anything that is not ours is passed straight through.
 *
 * They run on the caller's thread, inside its syscall, on its kernel stack:
 * 2 KiB for everything, from the custom firmware's own hooks to the driver, and
 * a thread that runs over it is killed. So the driver is called either from the
 * hk_*() functions, whose frames the Makefile checks, or on an extended stack
 * (kstack.h). What needs room, a path to start with, is in functions of its own
 * (APART), which give it back when they return.
 */
#define LOG_TAG "io"

#include <pspintrman.h>
#include <pspiofilemgr.h>
#include <stddef.h>
#include <string.h>

#include "hook.h"
#include "io_funcs.h"
#include "io_hooks.h"
#include "kernel_util.h"
#include "kstack.h"
#include "log.h"
#include "path.h"
#include "rco_icon.h"
#include "sysctrl.h"
#include "vfile.h"
#include "xmb_codec.h"

/* Not merged into its caller, whose frame would then have its variables. */
#define APART __attribute__((noinline))

#define WRITE_FLAGS (PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC | PSP_O_APPEND)

static IoFuncs g_io;

/* ------------------------------------------------------ open directories */

/*
 * Dread only gets an fd, but probing an entry needs its full path, so the
 * path of each open music directory is remembered. Only music directories
 * (path_is_music_dir): other plugins, such as game category ones, keep
 * directories of their own open, which must neither fill the table nor see
 * their FLAC files renamed. The XMB rarely has more than two music
 * directories open at a time.
 */
#define DIR_MAX  8
#define DIR_FREE (-1)

typedef struct {
    volatile SceUID fd;
    char path[PATH_MAX_LEN];
} OpenDir;

static OpenDir g_dirs[DIR_MAX] = {
    [0 ... DIR_MAX - 1] = { .fd = DIR_FREE },
};

static OpenDir *dir_find(SceUID fd)
{
    for (int i = 0; i < DIR_MAX; i++)
        if (g_dirs[i].fd == fd)
            return &g_dirs[i];
    return NULL;
}

static void dir_track(SceUID fd, const char *path)
{
    size_t len = strnlen(path, PATH_MAX_LEN);
    if (len == PATH_MAX_LEN)
        return;

    int intr = sceKernelCpuSuspendIntr();
    OpenDir *d = dir_find(fd);          /* fd reused without a Dclose seen */
    if (!d)
        d = dir_find(DIR_FREE);
    if (d)
        d->fd = fd;
    sceKernelCpuResumeIntr(intr);

    if (d)
        memcpy(d->path, path, len + 1);
    else
        LOG_W("too many open directories, not tracking %s", path);
}

static void dir_untrack(SceUID fd)
{
    int intr = sceKernelCpuSuspendIntr();
    OpenDir *d = dir_find(fd);
    if (d)
        d->fd = DIR_FREE;
    sceKernelCpuResumeIntr(intr);
}

/* ------------------------------------------------------------- listing */

/*
 * The XMB opens the MUSIC folder each time the user enters Music, before any other.
 * That is when files may have changed since they were seen: another card, or USB
 * mode, takes the XMB out of Music.
 */
static SceUID hk_dopen(const char *path)
{
    bool ours = caller_may_access(path, 1) && path_is_music_dir(path);
    if (ours && path_is_music_root(path))
        vfile_doubt();
    SceUID fd = g_io.dopen(path);
    if (fd < 0)
        return fd;
    if (ours)
        dir_track(fd, path);
    else
        dir_untrack(fd);                /* fd reused without a Dclose seen */
    return fd;
}

static int hk_dclose(SceUID fd)
{
    dir_untrack(fd);
    return g_io.dclose(fd);
}

/* What the Memory Stick driver puts in d_private, if the caller passes one:
 * the 8.3 short name and, if it fits, a copy of the long name. */
typedef struct {
    SceSize size;
    char short_name[16];
    char long_name[1024];
} MsDirentPrivate;

/* The XMB filters entries by their short name, so rename that one too. */
static void rename_private(SceIoDirent *entry)
{
    MsDirentPrivate *p = (MsDirentPrivate *)entry->d_private;
    if (!caller_may_access(p, sizeof(p->size)))
        return;
    SceSize size = p->size;
    if (size >= offsetof(MsDirentPrivate, long_name) &&
        caller_may_access(p, offsetof(MsDirentPrivate, long_name)))
        short_name_flac_to_wav(p->short_name, sizeof(p->short_name));
    if (size >= sizeof(*p) && caller_may_access(p, sizeof(*p)) &&
        strnlen(p->long_name, sizeof(p->long_name)) < sizeof(p->long_name))
        name_flac_to_wav(p->long_name);
}

/* An entry of a music directory: a FLAC file is made the WAV file the XMB will
 * see. */
static APART void convert_entry(SceUID fd, SceIoDirent *entry)
{
    /* Unknown directory or unsupported file: leave the entry as it is. */
    OpenDir *dir = dir_find(fd);
    char path[PATH_MAX_LEN];
    if (!dir || !path_join(dir->path, entry->d_name, path, sizeof(path)))
        return;
    if (path_is_wav(path))
        vfile_saw_wav(path);
    WavLayout layout;
    FlacStreamInfo info;
    if (!name_is_flac(entry->d_name) ||
        vfile_probe(path, &entry->d_stat, &layout, &info) != 0)
        return;

    entry->d_stat.st_size = layout.file_size;
    name_flac_to_wav(entry->d_name);
    rename_private(entry);
    xmb_codec_add_name(entry->d_name, info.bits_per_sample, info.channels);
}

static int hk_dread(SceUID fd, SceIoDirent *entry)
{
    int ret = g_io.dread(fd, entry);
    if (ret > 0 && caller_may_access(entry, sizeof(*entry)) &&
        !FIO_S_ISDIR(entry->d_stat.st_mode))
        convert_entry(fd, entry);
    return ret;
}

/* The stat of the FLAC to serve as this WAV file, if listings have shown it. */
static APART bool known_flac_stat(const char *wav_path, SceIoStat *stat)
{
    char flac[PATH_MAX_LEN];
    return path_wav_to_flac(wav_path, flac, sizeof(flac)) && vfile_known(wav_path, flac, stat);
}

typedef struct {
    const char *path;
    SceIoStat *stat;
} StatJob;

/* On the extended stack, k1 = 0. */
static int stat_job(void *arg)
{
    const StatJob *job = arg;
    return g_io.getstat(job->path, job->stat);
}

/* The same, going to the file. Returns 0, or -1 if there is no such FLAC. */
static APART int flac_stat(const char *wav_path, SceIoStat *stat)
{
    char flac[PATH_MAX_LEN];
    if (!path_wav_to_flac(wav_path, flac, sizeof(flac)))
        return -1;

    SceIoStat st;
    WavLayout layout;
    StatJob job = { flac, &st };
    if (kstack_run(stat_job, &job) < 0 || vfile_probe(flac, &st, &layout, NULL) != 0)
        return -1;

    st.st_size = layout.file_size;
    *stat = st;
    return 0;
}

static int hk_getstat(const char *path, SceIoStat *stat)
{
    if (!caller_may_access(path, 1) || !caller_may_access(stat, sizeof(*stat)))
        return g_io.getstat(path, stat);
    bool wav = path_is_wav(path);
    if (wav && known_flac_stat(path, stat))
        return 0;
    int ret = g_io.getstat(path, stat);
    return ret < 0 && wav && flac_stat(path, stat) == 0 ? 0 : ret;
}

/* ------------------------------------------------------- resource file */

/*
 * The XMB's music resource file, read with the FLAC icon in place of an
 * unused image (rco_icon.h). Its fds are tracked so reads can be patched;
 * scePaf reads it with plain lseek and read.
 */
#define RCO_FDS 2
#define RCO_FREE (-1)

static volatile SceUID g_rco_fds[RCO_FDS] = { [0 ... RCO_FDS - 1] = RCO_FREE };
static int g_rco_state;                 /* 0 unchecked, 1 matches, -1 does not */

/* On the extended stack, k1 = 0. Whether the freshly opened file is the
 * expected one; leaves it at offset 0. Checked once. */
static int rco_check(void *arg)
{
    SceUID fd = *(const SceUID *)arg;
    if (g_rco_state == 0) {
        u8 slot[RCO_ICON_SLOT_SIZE];
        bool ok = g_io.lseek(fd, 0, PSP_SEEK_END) == RCO_ICON_FILE_SIZE &&
                  g_io.lseek(fd, RCO_ICON_SLOT_OFFSET, PSP_SEEK_SET) == RCO_ICON_SLOT_OFFSET &&
                  g_io.read(fd, slot, sizeof(slot)) == (int)sizeof(slot) &&
                  rco_icon_crc32(slot, sizeof(slot)) == RCO_ICON_SLOT_CRC;
        g_io.lseek(fd, 0, PSP_SEEK_SET);
        g_rco_state = ok ? 1 : -1;
        if (ok)
            LOG_I("FLAC icon: serving it in %s", RCO_ICON_PATH);
        else
            LOG_W("FLAC icon: %s is not the expected one, leaving it alone", RCO_ICON_PATH);
    }
    return g_rco_state > 0;
}

/* Replaces the first slot holding `from` with `to`. */
static void rco_swap(SceUID from, SceUID to)
{
    int intr = sceKernelCpuSuspendIntr();
    for (int i = 0; i < RCO_FDS; i++) {
        if (g_rco_fds[i] == from) {
            g_rco_fds[i] = to;
            break;
        }
    }
    sceKernelCpuResumeIntr(intr);
}

static bool rco_owns(SceUID fd)
{
    for (int i = 0; i < RCO_FDS; i++)
        if (g_rco_fds[i] == fd && fd >= 0)
            return true;
    return false;
}

/* After a successful open of `path`. */
static void rco_opened(SceUID fd, const char *path)
{
    if (!rco_icon_is_path(path))
        return;
    if (kstack_run(rco_check, &fd) > 0)
        rco_swap(RCO_FREE, fd);
}

static int rco_read(SceUID fd, void *buf, SceSize len)
{
    u32 k1 = k1_enter_kernel();
    SceOff pos = g_io.lseek(fd, 0, PSP_SEEK_CUR);
    k1_restore(k1);
    int ret = g_io.read(fd, buf, len);
    if (ret > 0 && pos >= 0 && caller_may_access(buf, ret))
        rco_icon_apply((u64)pos, buf, ret);
    return ret;
}

/* --------------------------------------------------------------- files */

/* The FLAC to serve as this WAV file; `if_known`, only if listings have shown it. */
static APART SceUID open_flac(const char *wav_path, bool if_known)
{
    char flac[PATH_MAX_LEN];
    if (!path_wav_to_flac(wav_path, flac, sizeof(flac)) ||
        (if_known && !vfile_known(wav_path, flac, NULL)))
        return -1;
    return vfile_open(flac);
}

static SceUID hk_open(const char *path, int flags, SceMode mode)
{
    if ((flags & WRITE_FLAGS) || !caller_may_access(path, 1))
        return g_io.open(path, flags, mode);
    bool wav = path_is_wav(path);
    SceUID vfd = wav ? open_flac(path, true) : -1;
    if (vfd >= 0)
        return vfd;

    SceUID fd = g_io.open(path, flags, mode);
    if (fd >= 0)
        rco_opened(fd, path);
    else if (wav)
        vfd = open_flac(path, false);
    return vfd >= 0 ? vfd : fd;         /* on failure, the original error */
}

static int hk_close(SceUID fd)
{
    if (vfile_owns(fd))
        return vfile_close(fd);
    if (rco_owns(fd))
        rco_swap(fd, RCO_FREE);
    return g_io.close(fd);
}

static int hk_read(SceUID fd, void *buf, SceSize len)
{
    if (rco_owns(fd))
        return rco_read(fd, buf, len);
    if (!vfile_owns(fd))
        return g_io.read(fd, buf, len);
    if (!caller_may_access(buf, len))
        return SCE_KERNEL_ERROR_ILLEGAL_ADDR;
    return vfile_read(fd, buf, len);
}

static SceOff hk_lseek(SceUID fd, SceOff offset, int whence)
{
    return vfile_owns(fd) ? vfile_lseek(fd, offset, whence) : g_io.lseek(fd, offset, whence);
}

static int hk_lseek32(SceUID fd, int offset, int whence)
{
    return vfile_owns(fd) ? (int)vfile_lseek(fd, offset, whence)
                          : g_io.lseek32(fd, offset, whence);
}

/* ------------------------------------------------------------ deleting */

/* On the extended stack, k1 = 0. */
static int remove_job(void *arg)
{
    return g_io.remove(arg);
}

/* Deletes the FLAC being served as this WAV file, and only if it is. */
static APART int remove_flac(const char *wav_path)
{
    char flac[PATH_MAX_LEN];
    if (!path_wav_to_flac(wav_path, flac, sizeof(flac)) || !vfile_known(wav_path, flac, NULL))
        return SCE_ERROR_ERRNO_ENOENT;
    int ret = kstack_run(remove_job, flac);
    LOG_I("delete: %08X: %s", (unsigned)ret, flac);
    return ret;
}

/* "Delete" in the XMB. */
static int hk_remove(const char *path)
{
    int ret = g_io.remove(path);
    if (!caller_may_access(path, 1) || !path_is_wav(path))
        return ret;
    if (ret == (int)SCE_ERROR_ERRNO_ENOENT)     /* others are about a WAV file that is there */
        ret = remove_flac(path);
    if (ret >= 0)
        vfile_doubt();
    return ret;
}

/* --------------------------------------------------------- installation */

typedef struct {
    u32 nid;
    const char *name;
    void *hook;
    void **original;
} HookDef;

#define HOOK(nid, fn) { nid, #fn, (void *)hk_##fn, (void **)&g_io.fn }

/*
 * IoFileMgrForUser NIDs. Installed in this order: first the hooks that serve
 * virtual fds, last the ones that create them, so a partial install never
 * hands out a virtual fd that cannot be read.
 */
static const HookDef k_hooks[] = {
    HOOK(0x810C4BC3, close),
    HOOK(0x6A638D83, read),
    HOOK(0x27EB27B8, lseek),
    HOOK(0x68963324, lseek32),
    HOOK(0xB29DDF9C, dopen),
    HOOK(0xEB092469, dclose),
    HOOK(0xE3EB004C, dread),
    HOOK(0xACE946E8, getstat),
    HOOK(0xF27A9C51, remove),
    HOOK(0x109F50BC, open),
};

#define HOOK_COUNT (sizeof(k_hooks) / sizeof(k_hooks[0]))

static HookTrampoline g_trampolines[HOOK_COUNT];

int io_hooks_install(void)
{
    /* Resolve everything first: vfile calls the originals through g_io. */
    for (u32 i = 0; i < HOOK_COUNT; i++) {
        u32 addr = sctrlHENFindFunction("sceIOFileManager", "IoFileMgrForUser", k_hooks[i].nid);
        if (!addr) {
            LOG_E("sceIo%s not found", k_hooks[i].name);
            return -1;
        }
        *k_hooks[i].original = (void *)addr;
    }

    int r = vfile_init(&g_io);
    if (r < 0) {
        LOG_E("vfile init failed: %08X", (unsigned)r);
        return r;
    }

    for (u32 i = 0; i < HOOK_COUNT; i++) {
        const HookDef *h = &k_hooks[i];
        HookStatus s = hook_inline(*h->original, h->hook, &g_trampolines[i], h->original);
        if (s != HOOK_OK) {
            LOG_E("cannot hook sceIo%s: %d", h->name, s);
            return -1;
        }
    }
    LOG_I("%u I/O hooks installed", (unsigned)HOOK_COUNT);
    return 0;
}
