/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - CPU clock floor (see cpu_clock.h).
 *
 * What the firmware does, as read in 6.61's vshmain.prx and power.prx:
 *
 * - The XMB sets the PLL, CPU and bus clocks together, through
 *   scePower_469989AD: 74/37/37 MHz when the screen turns off (95/47/47 on a
 *   PSP-1000) and 222/222/111 when it turns on. It remembers what it asked
 *   for and does not ask again, so a clock changed behind its back stays.
 * - The PLL only runs at 19, 37, 74, 95, 111, 133, 148, 166, 190, 222, 266 or
 *   333 MHz. A request gets the next one up: 100 would run it at 111.
 * - Changing the PLL takes a mutex and waits for the next vertical blank.
 *   Other requests may come in the meantime.
 * - Clocks read back rounded down, 37 as 36 and 95 as 94: a reading must never
 *   be used as a request, or the clock drops a little every time.
 */
#define LOG_TAG "clock"

#include <pspintrman.h>
#include <psppower.h>
#include <stdbool.h>
#include <stdint.h>

#include "cpu_clock.h"
#include "hook.h"
#include "log.h"
#include "sysctrl.h"

#define SET_CLOCKS_NID 0x469989AD

#define FLOOR_BUS_MHZ (CPU_CLOCK_FLOOR_MHZ / 2)

typedef struct {
    int pll, cpu, bus;
} Clocks;

/* The clock should be g_request, raised to the floor if g_floor_on. Both
 * change with interrupts suspended, and g_version with them. */
static Clocks g_request;            /* the XMB's last one; all 0 until then */
static bool g_floor_on;
static volatile u32 g_version;

static HookTrampoline g_trampoline;
static int (*g_set_clocks)(int pll, int cpu, int bus);  /* the original */

static bool below_floor(Clocks c)
{
    return c.cpu > 0 && c.cpu < CPU_CLOCK_FLOOR_MHZ;
}

static Clocks raise_to_floor(Clocks c)
{
    if (c.pll < CPU_CLOCK_FLOOR_MHZ)
        c.pll = CPU_CLOCK_FLOOR_MHZ;
    if (c.bus < FLOOR_BUS_MHZ)
        c.bus = FLOOR_BUS_MHZ;
    c.cpu = CPU_CLOCK_FLOOR_MHZ;
    return c;
}

/*
 * Sets the clock the request and the floor call for. The XMB's threads and
 * ours may be in here at once, waiting for each other's change to finish, in
 * any order. Each one starts over if something changed since it looked, so
 * the last one to finish always leaves the right clock.
 */
static int apply(void)
{
    u32 version;
    int ret;
    do {
        int intr = sceKernelCpuSuspendIntr();
        version = g_version;
        Clocks asked = g_request;
        bool raise = g_floor_on && below_floor(asked);
        sceKernelCpuResumeIntr(intr);

        Clocks c = raise ? raise_to_floor(asked) : asked;
        ret = g_set_clocks(c.pll, c.cpu, c.bus);
        LOG_I("XMB's request of %d/%d/%d MHz %s: %08X, CPU at %d, bus at %d", asked.pll,
              asked.cpu, asked.bus, raise ? "raised to the floor" : "set as it is", (unsigned)ret,
              scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
    } while (version != g_version);
    return ret;
}

static int set_clocks_hook(int pll, int cpu, int bus)
{
    int intr = sceKernelCpuSuspendIntr();
    g_request = (Clocks){ pll, cpu, bus };
    g_version++;
    sceKernelCpuResumeIntr(intr);
    return apply();
}

int cpu_clock_install(void)
{
    u32 addr = sctrlHENFindFunction("scePower_Service", "scePower", SET_CLOCKS_NID);
    if (!addr) {
        LOG_E("scePower_%08X not found", (unsigned)SET_CLOCKS_NID);
        return -1;
    }
    HookStatus s = hook_inline((void *)(uintptr_t)addr, set_clocks_hook, &g_trampoline,
                               (void **)&g_set_clocks);
    if (s != HOOK_OK) {
        LOG_E("cannot hook scePower_%08X: %d", (unsigned)SET_CLOCKS_NID, s);
        return -1;
    }
    LOG_I("hook installed, floor of %d MHz", CPU_CLOCK_FLOOR_MHZ);
    return 0;
}

static void set_floor(bool on)
{
    int intr = sceKernelCpuSuspendIntr();
    bool changed = g_floor_on != on;
    bool matters = below_floor(g_request);
    if (changed) {
        g_floor_on = on;
        g_version++;
    }
    sceKernelCpuResumeIntr(intr);

    /* A request at or above the floor is the same with and without it: leave
     * the clock alone, someone else may have set it (ARK-4 can fix the XMB's
     * clock). Without the hook there is never a request. */
    if (changed && matters)
        apply();
}

void cpu_clock_hold(void)
{
    set_floor(true);
}

void cpu_clock_release(void)
{
    set_floor(false);
}

int cpu_clock_mhz(void)
{
    return scePowerGetCpuClockFrequencyInt();
}
