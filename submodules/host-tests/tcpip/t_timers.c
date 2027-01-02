/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How often the TCP timer runs on clocks that are read at each tick only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/lwip/src/core/timeouts.c"
#include LWIP_HOOK_FILENAME
#include <hostrt.h>

/* Units of the clock in a millisecond */
#define UNITS 10000ULL

struct tcp_pcb *tcp_active_pcbs, *tcp_tw_pcbs;
static struct tcp_pcb Connection;
static uint64_t Clock, TickUnits, HandlerUnits;
static unsigned Runs;
static int TickInRun, TickAfterRead;

BOOLEAN LibTCPCoreHeld(void) { return TRUE; }
void sys_arch_protect(sys_prot_t *Level) { }
void sys_arch_unprotect(sys_prot_t Level) { }

static uint64_t LastTick(void)
{
    return Clock - Clock % TickUnits;
}

u32_t sys_now(void)
{
    const u32_t Now = (u32_t)(LastTick() / UNITS);

    if (TickAfterRead)
        Clock += TickUnits;
    TickAfterRead = 0;
    return Now;
}

void tcp_tmr(void)
{
    Runs++;
    Clock += HandlerUnits;
    TickAfterRead = TickInRun;
}

/* A wait starts at the last tick and ends at the first one that is late enough */
static void RunUntil(uint64_t End)
{
    while (Clock < End)
    {
        const u32_t Milliseconds = sys_timeouts_sleeptime();
        uint64_t Due;

        if (Milliseconds == SYS_TIMEOUTS_SLEEPTIME_INFINITE)
        {
            Clock = End;
            break;
        }
        Due = LastTick() + Milliseconds * UNITS;
        Due = (Due + TickUnits - 1) / TickUnits * TickUnits;
        if (Due > End)
        {
            Clock = End;
            break;
        }
        if (Due > Clock)
            Clock = Due;
        sys_check_timeouts();
    }
}

static void Start(uint64_t Tick, uint64_t Handler)
{
    TickUnits = Tick;
    HandlerUnits = Handler;
    Clock += 12345678;
    Runs = 0;
    tcp_active_pcbs = &Connection;
    tcp_timer_needed();
}

/* The timer ends with the connections */
static void Stop(void)
{
    unsigned Before;

    tcp_active_pcbs = NULL;
    RunUntil(Clock + 1000 * UNITS);
    Before = Runs;
    HOST_CHECK(sys_timeouts_sleeptime() == SYS_TIMEOUTS_SLEEPTIME_INFINITE);
    RunUntil(Clock + 1000 * UNITS);
    HOST_CHECK(Runs == Before);
}

static void TestRate(uint64_t Tick, uint64_t Handler)
{
    uint64_t Begin;
    unsigned Second, Expected;

    Start(Tick, Handler);
    Begin = Clock;
    for (Second = 1; Second <= 60; Second++)
    {
        RunUntil(Begin + Second * 1000 * UNITS);
        Expected = Second * 1000 / TCP_TMR_INTERVAL;
        HOST_CHECK_MSG(Runs <= Expected + 1 && Runs + 2 >= Expected, "tick %u, handler %u, second %u: %u runs, not %u",
                       (unsigned)Tick, (unsigned)Handler, Second, Runs, Expected);
    }
    Stop();
}

/* The runs of the time without the processor are not made up for */
static void TestPause(uint64_t Tick)
{
    unsigned Before;

    Start(Tick, 0);
    RunUntil(Clock + 500 * UNITS);
    Before = Runs;
    Clock += 10000 * UNITS;
    sys_check_timeouts();
    HOST_CHECK(Runs == Before + 1);
    RunUntil(Clock + 100 * UNITS);
    HOST_CHECK_MSG(Runs <= Before + 6 && Runs >= Before + 3, "tick %u: %u runs after a pause", (unsigned)Tick, Runs - Before);
    Stop();
}

/* The first interval after a time without connections is a whole one */
static void TestStart(uint64_t Tick)
{
    unsigned i;

    for (i = 0; i < 40; i++)
    {
        Start(Tick, 0);
        Clock += i * UNITS;
        Runs = 0;
        RunUntil(Clock + 1);
        HOST_CHECK(sys_timeouts_sleeptime() <= TCP_TMR_INTERVAL);
        Stop();
        Start(Tick, 0);
        HOST_CHECK(sys_timeouts_sleeptime() == TCP_TMR_INTERVAL);
        RunUntil(LastTick() + (TCP_TMR_INTERVAL - 1) * UNITS);
        HOST_CHECK(Runs == 0);
        Stop();
    }
}

/* A tick that comes right after a run has looked at the clock does not delay the runs after it */
static void TestTickInRun(uint64_t Tick)
{
    u32_t Due;
    unsigned i;

    Start(Tick, 0);
    Due = sys_now() + TCP_TMR_INTERVAL;
    TickInRun = 1;
    for (i = 1; i <= 100; i++)
    {
        s32_t Left;

        while (sys_timeouts_sleeptime())
            Clock += TickUnits;
        sys_check_timeouts();
        HOST_CHECK(Runs == i && !TickAfterRead);
        Due += TCP_TMR_INTERVAL;
        Left = (s32_t)(Due - sys_now());
        HOST_CHECK_MSG(sys_timeouts_sleeptime() == (Left > 0 ? (u32_t)Left : 0), "tick %u, run %u: %u ms to the next run, not %d",
                       (unsigned)Tick, i, (unsigned)sys_timeouts_sleeptime(), (int)Left);
    }
    TickInRun = 0;
    Stop();
}

int main(void)
{
    static const uint64_t Ticks[] = { 1, 5000, 10000, 100000, 156250 };
    unsigned i;

    mem_init();
    memp_init();
    for (i = 0; i < LWIP_ARRAYSIZE(Ticks); i++)
    {
        TestRate(Ticks[i], 0);
        TestRate(Ticks[i], 3 * UNITS);
        TestRate(Ticks[i], 15 * UNITS);
        TestPause(Ticks[i]);
        TestStart(Ticks[i]);
        if (Ticks[i] >= UNITS)
            TestTickInRun(Ticks[i]);
    }

    /* The clock starts again at 0 */
    Clock = (0xFFFFFFFFULL - 30000) * UNITS;
    TestRate(156250, 0);
    HOST_CHECK(Clock / UNITS > 0xFFFFFFFFULL);
    Clock = (0x1FFFFFFFFULL - 2000) * UNITS;
    TestTickInRun(156250);
    HOST_CHECK(Clock / UNITS > 0x1FFFFFFFFULL);
    return HOST_CHECK_DONE();
}
