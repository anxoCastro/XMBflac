/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - tests for cpu_clock.c, on a simulated scePower.
 *
 * On the PSP a clock change takes long enough for the screen to turn on or
 * off, or a track to end, in the middle of it. So the tests run sequences
 * of those events in which each one may come before, during or after the
 * clock change of the one before.
 */
#include <pspintrman.h>
#include <psppower.h>
#include <stdbool.h>

#include "cpu_clock.h"
#include "hook.h"
#include "sysctrl.h"
#include "test.h"

/* ---------------------------------------------------------- simulation */

typedef int (*SetClocks)(int pll, int cpu, int bus);

static SetClocks g_hook;                /* what the XMB calls */
static int g_pll, g_cpu, g_bus;         /* as set; they read 1 MHz lower */
static int g_changes;
static bool g_intr_off;

typedef enum { SCREEN_ON, SCREEN_OFF, HOLD, RELEASE, EVENTS } Event;
typedef enum { AFTER, BEFORE_CHANGE, AFTER_CHANGE, MOMENTS } Moment;

#define LENGTH 5
static struct { Event event; Moment moment; } g_next[LENGTH];
static int g_at;                        /* the next event to run */
static bool g_xmb_busy, g_plugin_busy;
static bool g_screen_on, g_held;

static void run_event(void);

static bool is_xmb(Event e)
{
    return e == SCREEN_ON || e == SCREEN_OFF;
}

/* The next event, if it comes now, while another one changes the clock. The
 * XMB does one thing at a time, and so does the plugin. */
static void meanwhile(Moment now)
{
    if (g_at < LENGTH && g_next[g_at].moment == now &&
        !(is_xmb(g_next[g_at].event) ? g_xmb_busy : g_plugin_busy))
        run_event();
}

static int set_clocks(int pll, int cpu, int bus)
{
    CHECK(!g_intr_off);                 /* it waits */
    CHECK(cpu > 0 && cpu <= pll && bus * 2 <= pll);
    meanwhile(BEFORE_CHANGE);
    g_pll = pll;
    g_cpu = cpu;
    g_bus = bus;
    g_changes++;
    meanwhile(AFTER_CHANGE);
    return 0;
}

static void run_event(void)
{
    Event e = g_next[g_at++].event;
    bool *busy = is_xmb(e) ? &g_xmb_busy : &g_plugin_busy;
    *busy = true;
    switch (e) {
    case SCREEN_ON:
        g_screen_on = true;
        g_hook(222, 222, 111);
        break;
    case SCREEN_OFF:
        g_screen_on = false;
        g_hook(74, 37, 37);
        break;
    case HOLD:
        g_held = true;
        cpu_clock_hold();
        break;
    default:
        g_held = false;
        cpu_clock_release();
        break;
    }
    *busy = false;
}

int scePowerGetCpuClockFrequencyInt(void)
{
    return g_cpu - 1;
}

int scePowerGetBusClockFrequencyInt(void)
{
    return g_bus - 1;
}

int sceKernelCpuSuspendIntr(void)
{
    CHECK(!g_intr_off);
    g_intr_off = true;
    return 1;
}

void sceKernelCpuResumeIntr(int state)
{
    CHECK(g_intr_off && state == 1);
    g_intr_off = false;
}

static u32 g_function;                  /* the address found; 0 if none */

u32 sctrlHENFindFunction(const char *module, const char *library, u32 nid)
{
    CHECK_STR(module, "scePower_Service");
    CHECK_STR(library, "scePower");
    CHECK_EQ(nid, 0x469989AD);
    return g_function;
}

HookStatus hook_inline(void *target, void *replacement, HookTrampoline *tramp,
                       void **original)
{
    CHECK(target != NULL && tramp != NULL);
    g_hook = (SetClocks)replacement;
    *original = (void *)set_clocks;
    return HOOK_OK;
}

/* --------------------------------------------------------------- tests */

static void check_clock(void)
{
    int cpu = g_screen_on ? 222 : g_held ? CPU_CLOCK_FLOOR_MHZ : 37;
    if (g_cpu == cpu && g_bus == (g_screen_on ? 111 : g_held ? CPU_CLOCK_FLOOR_MHZ / 2 : 37))
        return;
    fprintf(stderr, "  CPU at %d, not %d MHz, after", g_cpu, cpu);
    for (int i = 0; i < LENGTH; i++) {
        static const char *const k_events[] = { "on", "off", "hold", "release" };
        static const char *const k_moments[] = { "", "(before change)", "(after change)" };
        fprintf(stderr, " %s%s", k_events[g_next[i].event], k_moments[g_next[i].moment]);
    }
    fprintf(stderr, "\n");
    g_test_failures++;
}

/* Whatever happens and whenever, the clock ends up right for the screen and
 * the plugin as they are at the end. */
static void any_order(void)
{
    uint32_t total = 1;
    for (int i = 0; i < LENGTH; i++)
        total *= EVENTS * MOMENTS;
    for (uint32_t n = 0; n < total && g_test_failures < 10; n++) {
        uint32_t code = n;
        for (int i = 0; i < LENGTH; i++, code /= EVENTS * MOMENTS) {
            g_next[i].event = code % EVENTS;
            g_next[i].moment = code / EVENTS % MOMENTS;
        }
        if (g_next[0].moment != AFTER)
            continue;                   /* nothing before it */
        g_at = LENGTH;
        g_held = false;
        cpu_clock_release();
        g_screen_on = true;
        g_hook(222, 222, 111);
        for (g_at = 0; g_at < LENGTH;)
            run_event();
        check_clock();
    }
}

/* With the screen on, playing never changes the clock: it takes long. */
static void screen_on(void)
{
    g_at = LENGTH;
    g_hook(222, 222, 111);
    g_changes = 0;
    for (int i = 0; i < 10; i++) {
        cpu_clock_hold();
        cpu_clock_hold();
        cpu_clock_release();
    }
    CHECK_EQ(g_changes, 0);

    g_hook(74, 37, 37);
    g_changes = 0;
    for (int i = 0; i < 10; i++)
        cpu_clock_hold();
    CHECK_EQ(g_changes, 1);
    cpu_clock_release();
    CHECK_EQ(g_changes, 2);
    CHECK_EQ(g_cpu, 37);
}

/* Without requests, as when the CFW fixes the clock, it is left alone. */
static void no_requests(void)
{
    g_at = LENGTH;
    g_changes = 0;
    cpu_clock_hold();
    cpu_clock_release();
    CHECK_EQ(g_changes, 0);
}

void test_clock(void)
{
    g_function = 0;
    CHECK(cpu_clock_install() < 0);
    no_requests();
    g_function = 0x08800000;
    CHECK_EQ(cpu_clock_install(), 0);
    no_requests();
    any_order();
    screen_on();
}
