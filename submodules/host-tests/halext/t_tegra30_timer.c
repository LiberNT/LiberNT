/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the Tegra 3 counter's 64-bit extension of TIMERUS and the clock's trigger value
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <arc/arc.h>

/* The only processor; the arm64 headers do not declare this ARMv7 export */
#define KeGetCurrentProcessorNumber() 0

static ULONG Barriers, Exchanges;
#undef MemoryBarrier
#define MemoryBarrier() (++Barriers)

/* Another processor changes the count right before this one's exchange */
static VOID (*BeforeExchange)(volatile LONG64 *Target);
static LONG64 HookedExchange(volatile LONG64 *Target, LONG64 Exchange, LONG64 Comparand)
{
    VOID (*Hook)(volatile LONG64 *) = BeforeExchange;

    if (Exchange == Comparand)
        return *Target;
    BeforeExchange = NULL;
    if (Hook)
        Hook(Target);
    if (*Target != Comparand)
        return *Target;
    *Target = Exchange;
    Exchanges++;
    return Comparand;
}
#undef InterlockedCompareExchange64
#define InterlockedCompareExchange64 HookedExchange

#include "hal/halext/tegra30/tegra30_timer.c"
#include <hostrt.h>

static ULONG Tmr[PAGE_SIZE / sizeof(ULONG)];
static volatile ULONG *NTAPI Mmio(ULONG_PTR Base, ULONG Offset) { return (volatile ULONG *)(Base + Offset); }
static const HAL_EXTENSION_SERVICES Services = { .Size = sizeof(Services), .Version = HAL_EXTENSION_SERVICES_VERSION, .Mmio = Mmio };
static LONG64 Injected;
static void Inject(volatile LONG64 *Target) { *Target = Injected; }

int main(void)
{
    ULONG64 Value, Previous;
    ULONG Step;

    HOST_CHECK(HalExtBindServices(&Services) == STATUS_SUCCESS);
    Tegra30TmrBase = (ULONG_PTR)Tmr;

    HOST_CHECK(Tegra30ExtendCounter(0x100000100ULL, 0x200) == 0x100000200ULL);
    HOST_CHECK(Tegra30ExtendCounter(0xFFFFFFF0ULL, 0x10) == 0x100000010ULL);
    HOST_CHECK(Tegra30ExtendCounter(0x2FFFFFFFFULL, 0xFFFFFFFF) == 0x2FFFFFFFFULL);
    HOST_CHECK(Tegra30ExtendCounter(0x200000000ULL, 0xFFFFFFFF) == 0x2FFFFFFFFULL);

    /* A read extends from the base it saw before the register and never writes it. */
    Tegra30CounterBase = 0xFFFFFFF0;
    Tmr[TEGRA30_TIMERUS_CNTR_1US / sizeof(ULONG)] = 0x10;
    Barriers = Exchanges = 0;
    HOST_CHECK(Tegra30TimerReadCounter() == 0x100000010ULL);
    HOST_CHECK(Tegra30CounterBase == 0xFFFFFFF0 && Exchanges == 0 && Barriers == 1);

    /* Advancing across the wrap carries into the high word. */
    Tegra30AdvanceCounter();
    HOST_CHECK(Tegra30CounterBase == 0x100000010LL && Exchanges == 1 && Barriers == 2);

    /* No time passed: nothing is written. */
    Tegra30AdvanceCounter();
    HOST_CHECK(Tegra30CounterBase == 0x100000010LL && Exchanges == 1);

    /* Another processor installs a later count first: it stays. */
    Tmr[TEGRA30_TIMERUS_CNTR_1US / sizeof(ULONG)] = 0x100;
    Injected = 0x100000200LL;
    BeforeExchange = Inject;
    Tegra30AdvanceCounter();
    HOST_CHECK(Tegra30CounterBase == 0x100000200LL && Exchanges == 1);

    /* Another processor installs an earlier count first: this one replaces it. */
    Tegra30CounterBase = 0x100000010LL;
    Tmr[TEGRA30_TIMERUS_CNTR_1US / sizeof(ULONG)] = 0x300;
    Injected = 0x100000020LL;
    BeforeExchange = Inject;
    Tegra30AdvanceCounter();
    HOST_CHECK(Tegra30CounterBase == 0x100000300LL && Exchanges == 2);

    /* Advancing at least once per wrap keeps the count exact and increasing through several wraps. */
    Tegra30CounterBase = 0;
    Tmr[TEGRA30_TIMERUS_CNTR_1US / sizeof(ULONG)] = 0;
    Previous = 0;
    for (Step = 0; Step < 9; Step++)
    {
        Tmr[TEGRA30_TIMERUS_CNTR_1US / sizeof(ULONG)] += 0x7FFFFFFF;
        Value = Tegra30TimerReadCounter();
        HOST_CHECK(Value == (ULONG64)(Step + 1) * 0x7FFFFFFF);
        HOST_CHECK(Value > Previous);
        Tegra30AdvanceCounter();
        HOST_CHECK((ULONG64)Tegra30CounterBase == Value);
        Previous = Value;
    }

    /* The trigger counts n + 1 ticks: the clock fires after the deadline, never before it. */
    HOST_CHECK(Tegra30ClockTriggerValue(1000, 1000) == 0);
    HOST_CHECK(Tegra30ClockTriggerValue(999, 1000) == 0);
    HOST_CHECK(Tegra30ClockTriggerValue(1001, 1000) == 1);
    HOST_CHECK(Tegra30ClockTriggerValue(1000 + 15625, 1000) == 15625);
    HOST_CHECK(Tegra30ClockTriggerValue(0x100000000ULL, 0xFFFFFFFFULL) == 1);
    HOST_CHECK(Tegra30ClockTriggerValue(1ULL << 40, 0) == TEGRA30_TMR_PTV_VALUE_MASK);
    HOST_CHECK(Tegra30ClockTriggerValue(TEGRA30_TMR_PTV_VALUE_MASK + 5ULL, 5) == TEGRA30_TMR_PTV_VALUE_MASK);
    return HOST_CHECK_DONE();
}
