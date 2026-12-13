/*
 * PROJECT:         LiberNT kernel-mode tests
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Kernel-Mode Test Suite kernel time API
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static
VOID
TestTimeIncrement(VOID)
{
    ULONG Increment = KeQueryTimeIncrement();

    ok(Increment >= 1000 && Increment <= 1000000, "KeQueryTimeIncrement=%lu out of range\n", Increment);
}

static
VOID
TestInterruptTime(VOID)
{
    ULONGLONG T1, T2;
    LARGE_INTEGER Interval;

    T1 = KeQueryInterruptTime();
    ok(T1 != 0, "InterruptTime is zero\n");

    Interval.QuadPart = -10 * 1000 * 20;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);

    T2 = KeQueryInterruptTime();
    ok(T2 > T1, "InterruptTime did not advance: %I64u -> %I64u\n", T1, T2);
}

static
VOID
TestSystemTime(VOID)
{
    LARGE_INTEGER S1, S2;
    LARGE_INTEGER Interval;

    KeQuerySystemTime(&S1);
    ok(S1.QuadPart > 0x01C0000000000000LL, "SystemTime implausible: %I64x\n", S1.QuadPart);

    Interval.QuadPart = -10 * 1000 * 20;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);

    KeQuerySystemTime(&S2);
    ok(S2.QuadPart > S1.QuadPart, "SystemTime did not advance: %I64d -> %I64d\n", S1.QuadPart, S2.QuadPart);
}

static
VOID
TestTickCount(VOID)
{
    LARGE_INTEGER C1, C2;
    LARGE_INTEGER Interval;

    KeQueryTickCount(&C1);
    ok(C1.QuadPart > 0, "TickCount is zero\n");

    Interval.QuadPart = -10 * 1000 * 40;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);

    KeQueryTickCount(&C2);
    ok(C2.QuadPart > C1.QuadPart, "TickCount did not advance: %I64d -> %I64d\n", C1.QuadPart, C2.QuadPart);
}

static
VOID
TestPerformanceCounter(VOID)
{
    LARGE_INTEGER Freq, P1, P2;
    ULONG i;

    P1 = KeQueryPerformanceCounter(&Freq);
    ok(Freq.QuadPart > 0, "QPC frequency not positive: %I64d\n", Freq.QuadPart);
    ok(P1.QuadPart > 0, "QPC not positive: %I64d\n", P1.QuadPart);

    for (i = 0; i < 1000; i++)
        YieldProcessor();

    P2 = KeQueryPerformanceCounter(NULL);
    ok(P2.QuadPart >= P1.QuadPart, "QPC went backwards: %I64d -> %I64d\n", P1.QuadPart, P2.QuadPart);
}

static
VOID
TestPreciseTime(VOID)
{
    ULONG64 Qpc1 = 0, Qpc2 = 0;
    ULONGLONG I1, I2, Plain;
    LARGE_INTEGER S1, S2;

    Plain = KeQueryInterruptTime();
    I1 = KeQueryInterruptTimePrecise(&Qpc1);
    I2 = KeQueryInterruptTimePrecise(&Qpc2);
    ok(I2 >= I1, "precise InterruptTime went backwards: %I64u -> %I64u\n", I1, I2);
    ok(Qpc2 >= Qpc1, "precise qpc stamp went backwards: %I64u -> %I64u\n", Qpc1, Qpc2);
    ok(I1 >= Plain, "precise InterruptTime %I64u behind the plain one read before it, %I64u\n", I1, Plain);

    KeQuerySystemTimePrecise(&S1);
    KeQuerySystemTimePrecise(&S2);
    ok(S2.QuadPart >= S1.QuadPart, "precise SystemTime went backwards: %I64d -> %I64d\n", S1.QuadPart, S2.QuadPart);
}

static
ULONGLONG
PreciseInterruptTime(VOID)
{
    ULONG64 Qpc;

    return KeQueryInterruptTimePrecise(&Qpc);
}

static
VOID
WatchPreciseTime(
    _In_ ULONGLONG Duration,
    _Inout_ PULONGLONG Last,
    _Inout_ PULONG Backwards,
    _Inout_ PULONGLONG Worst)
{
    ULONGLONG Start = KeQueryInterruptTime(), Now;

    while (KeQueryInterruptTime() - Start < Duration)
    {
        Now = PreciseInterruptTime();
        if (Now < *Last)
        {
            (*Backwards)++;
            if (*Last - Now > *Worst) *Worst = *Last - Now;
        }
        *Last = Now;
    }
}

static
VOID
TestPreciseTimeAcrossRateChange(VOID)
{
    ULONG Fine, Coarse, Cycle, Backwards = 0;
    ULONGLONG Start, Plain, Before, After, Last, Worst = 0;

    Fine = ExSetTimerResolution(10000, TRUE);
    Coarse = ExSetTimerResolution(10000, FALSE);
    if (Coarse <= Fine)
    {
        skip(FALSE, "The clock already runs at %lu\n", Fine);
        return;
    }

    /* Wait until a coarse period has run longer than a fine one */
    Start = KeQueryInterruptTime();
    do
    {
        Plain = KeQueryInterruptTime();
        Before = PreciseInterruptTime();
    } while ((Before - Plain < 2 * Fine || KeQueryInterruptTime() != Plain) &&
             KeQueryInterruptTime() - Start < 10 * Coarse);

    /* The period in progress keeps its length when a shorter one is asked for */
    Fine = ExSetTimerResolution(10000, TRUE);
    After = PreciseInterruptTime();
    ok(After >= Before, "precise InterruptTime went back from %I64u to %I64u when the clock period shortened\n", Before, After);

    Last = After;
    for (Cycle = 0; Cycle < 4; Cycle++)
    {
        WatchPreciseTime(2 * Fine, &Last, &Backwards, &Worst);
        ExSetTimerResolution(10000, FALSE);
        WatchPreciseTime(Coarse + 2 * Fine, &Last, &Backwards, &Worst);
        ExSetTimerResolution(10000, TRUE);
    }
    ExSetTimerResolution(10000, FALSE);

    ok(Backwards == 0, "precise InterruptTime went back %lu times, by up to %I64u, while the clock period changed\n", Backwards, Worst);
}

static
VOID
TestPreciseTimeAcrossDebuggerStop(VOID)
{
    ULONG Increment = KeQueryTimeIncrement(), Stop, Entry, Backwards = 0;
    ULONGLONG Last, Worst = 0;

    if (!KD_DEBUGGER_ENABLED)
    {
        skip(FALSE, "No kernel debugger to hold the machine\n");
        return;
    }

    Last = PreciseInterruptTime();
    for (Stop = 0; Stop < 4; Stop++)
    {
        WatchPreciseTime(1, &Last, &Backwards, &Worst);

        /* Looking for the debugger holds the machine each time */
        for (Entry = 0; Entry < 16; Entry++)
            KdRefreshDebuggerNotPresent();
        WatchPreciseTime(2 * Increment, &Last, &Backwards, &Worst);
    }

    ok(Backwards == 0, "precise InterruptTime went back %lu times, by up to %I64u, after the debugger held the machine\n", Backwards, Worst);
}

START_TEST(KeTime)
{
    TestTimeIncrement();
    TestInterruptTime();
    TestSystemTime();
    TestTickCount();
    TestPerformanceCounter();
    TestPreciseTime();
    TestPreciseTimeAcrossRateChange();
    TestPreciseTimeAcrossDebuggerStop();
}
