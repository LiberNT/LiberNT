/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the Tegra 3 counter's 64-bit extension of TIMERUS and the clock's trigger value
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdint.h>
typedef uint32_t ULONG;
typedef uint64_t ULONG64, ULONGLONG;
typedef int64_t LONG64;
typedef void VOID;
#define _In_
#define FORCEINLINE static inline
#define ASSERT assert
#define min(a, b) ((a) < (b) ? (a) : (b))
static ULONG TimerUs;
static unsigned Barriers, Exchanges, TimerReads;
static void (*BeforeExchange)(volatile LONG64 *Target);
static ULONG Tegra30ReadTimerUs(VOID) { ++TimerReads; return TimerUs; }
#define MemoryBarrier() (++Barriers)
static LONG64 InterlockedCompareExchange64(volatile LONG64 *Target, LONG64 Exchange, LONG64 Comparand)
{
    LONG64 Previous;
    if (BeforeExchange && Exchange != Comparand)
    {
        void (*Hook)(volatile LONG64 *) = BeforeExchange;
        BeforeExchange = 0;
        Hook(Target);
    }
    Previous = *Target;
    if (Previous == Comparand)
    {
        *Target = Exchange;
        Exchanges += Exchange != Comparand;
    }
    return Previous;
}

#include "tegra30_timer_defines.h"
#include "tegra30_timer_counter.h"
static LONG64 Injected;
static void Inject(volatile LONG64 *Target) { *Target = Injected; }

int main(void)
{
    ULONG64 Value, Previous;
    unsigned Step;

    assert(Tegra30ExtendCounter(0x100000100ULL, 0x200) == 0x100000200ULL);
    assert(Tegra30ExtendCounter(0xFFFFFFF0ULL, 0x10) == 0x100000010ULL);
    assert(Tegra30ExtendCounter(0x2FFFFFFFFULL, 0xFFFFFFFF) == 0x2FFFFFFFFULL);
    assert(Tegra30ExtendCounter(0x200000000ULL, 0xFFFFFFFF) == 0x2FFFFFFFFULL);

    /* A read extends from the base it saw before the register and never writes it. */
    Tegra30CounterBase = 0xFFFFFFF0;
    TimerUs = 0x10;
    Barriers = Exchanges = TimerReads = 0;
    assert(Tegra30TimerReadCounter() == 0x100000010ULL);
    assert(Tegra30CounterBase == 0xFFFFFFF0 && Exchanges == 0 && TimerReads == 1 && Barriers == 1);

    /* Advancing across the wrap carries into the high word. */
    Tegra30AdvanceCounter();
    assert(Tegra30CounterBase == 0x100000010LL && Exchanges == 1 && Barriers == 2);

    /* No time passed: nothing is written. */
    Tegra30AdvanceCounter();
    assert(Tegra30CounterBase == 0x100000010LL && Exchanges == 1);

    /* Another processor installs a later count first: it stays. */
    TimerUs = 0x100;
    Injected = 0x100000200LL;
    BeforeExchange = Inject;
    Tegra30AdvanceCounter();
    assert(Tegra30CounterBase == 0x100000200LL && Exchanges == 1);

    /* Another processor installs an earlier count first: this one replaces it. */
    Tegra30CounterBase = 0x100000010LL;
    TimerUs = 0x300;
    Injected = 0x100000020LL;
    BeforeExchange = Inject;
    Tegra30AdvanceCounter();
    assert(Tegra30CounterBase == 0x100000300LL && Exchanges == 2);

    /* Advancing at least once per wrap keeps the count exact and increasing through several wraps. */
    Tegra30CounterBase = 0;
    TimerUs = 0;
    Previous = 0;
    for (Step = 0; Step < 9; Step++)
    {
        TimerUs += 0x7FFFFFFF;
        Value = Tegra30TimerReadCounter();
        assert(Value == (ULONG64)(Step + 1) * 0x7FFFFFFF);
        assert(Value > Previous);
        Tegra30AdvanceCounter();
        assert((ULONG64)Tegra30CounterBase == Value);
        Previous = Value;
    }

    /* The trigger counts n + 1 ticks: the clock fires after the deadline, never before it. */
    assert(Tegra30ClockTriggerValue(1000, 1000) == 0);
    assert(Tegra30ClockTriggerValue(999, 1000) == 0);
    assert(Tegra30ClockTriggerValue(1001, 1000) == 1);
    assert(Tegra30ClockTriggerValue(1000 + 15625, 1000) == 15625);
    assert(Tegra30ClockTriggerValue(0x100000000ULL, 0xFFFFFFFFULL) == 1);
    assert(Tegra30ClockTriggerValue(1ULL << 40, 0) == TEGRA30_TMR_PTV_VALUE_MASK);
    assert(Tegra30ClockTriggerValue(TEGRA30_TMR_PTV_VALUE_MASK + 5ULL, 5) == TEGRA30_TMR_PTV_VALUE_MASK);
    return 0;
}
