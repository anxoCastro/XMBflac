/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - FLAC playback for the PSP XMB music player (ARK-4 VSH plugin).
 *
 * Module entry points: set up the logger and the decoder, install the I/O
 * and clock hooks, and patch the XMB's music modules as they load.
 */
#define LOG_TAG "main"

#include <pspkernel.h>
#include <string.h>

#include "cpu_clock.h"
#include "io_hooks.h"
#include "kstack.h"
#include "xmb_patch.h"
#include "log.h"

void drflac_enable_clz(void);   /* drflac_impl.c */

/* Both are normally provided by the Makefile. */
#ifndef XMBFLAC_VERSION
#define XMBFLAC_VERSION "unknown"
#endif
#ifndef XMBFLAC_VARIANT
#define XMBFLAC_VARIANT "unknown"
#endif

/* Kernel module, loaded by ARK-4 in the vsh runlevel. */
PSP_MODULE_INFO("XMBflac", PSP_MODULE_KERNEL, 0, 1);

/* module_start's argument is the path the plugin was loaded from. Only trust
 * it if it is NUL-terminated within the size the loader reports. */
static const char *module_path(SceSize args, const void *argp)
{
    if (args == 0 || argp == NULL || memchr(argp, '\0', args) == NULL)
        return NULL;
    return argp;
}

int module_start(SceSize args, void *argp)
{
    const char *path = module_path(args, argp);

    log_init(path);
    LOG_I("XMBflac %s (%s) loaded from %s", XMBFLAC_VERSION, XMBFLAC_VARIANT,
          path ? path : "<unknown>");

    drflac_enable_clz();
    kstack_self_test();

    /* On failure the plugin stays loaded but inert: never fail the VSH. */
    if (io_hooks_install() < 0) {
        LOG_E("I/O hooks not installed, FLAC files will not be shown");
        return 0;
    }
    if (cpu_clock_install() < 0)
        LOG_E("no CPU clock floor, FLAC may stutter with the screen off");
    xmb_patch_install();
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args;
    (void)argp;

    /* The VSH never unloads plugins. The hooks are not removed. */
    LOG_I("stopping");
    log_shutdown();
    return 0;
}
