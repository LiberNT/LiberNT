/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The tick count and the interrupt time count a sleep, the unbiased time leaves it out
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ntos/ke/clockint.c"
#include <hostrt.h>

#define PERIOD 156250
#define SHORT_PERIOD 10000
#define SECOND 10000000ULL

static KUSER_SHARED_DATA SharedData;
PKUSER_SHARED_DATA MmWriteableSharedUserData = &SharedData;
LARGE_INTEGER KdTimerDifference;
static LONGLONG Counter;
static ULONGLONG Slept;

LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER Frequency)
{
    LARGE_INTEGER Value;

    if (Frequency != NULL)
        Frequency->QuadPart = SECOND;
    Value.QuadPart = Counter;
    return Value;
}

static void CheckClocks(void)
{
    LARGE_INTEGER Ticks, Shared;
    ULONGLONG Time = KeQueryInterruptTime();

    KeQueryTickCount(&Ticks);
    HOST_CHECK_MSG((ULONGLONG)Ticks.QuadPart == Time / PERIOD, "%llu ticks at %llu, a period is %u",
                   (unsigned long long)Ticks.QuadPart, (unsigned long long)Time, PERIOD);
    Shared = KiReadSystemTime(&SharedData.TickCount);
    HOST_CHECK_MSG(Shared.QuadPart == Ticks.QuadPart, "user mode sees %llu ticks, not %llu",
                   (unsigned long long)Shared.QuadPart, (unsigned long long)Ticks.QuadPart);
    HOST_CHECK(SharedData.TickCountLowDeprecated == Ticks.LowPart);
    Shared = KiReadSystemTime(&SharedData.InterruptTime);
    HOST_CHECK((ULONGLONG)Shared.QuadPart == Time);
    HOST_CHECK_MSG(SharedData.InterruptTimeBias == Slept, "user mode leaves out %llu, not %llu",
                   (unsigned long long)SharedData.InterruptTimeBias, (unsigned long long)Slept);
}

static void Run(ULONG Increment, int Periods)
{
    KIRQL OldIrql;

    while (Periods--)
    {
        Counter += Increment;
        KeRaiseIrql(CLOCK_LEVEL, &OldIrql);
        KiUpdateSharedTime(Increment, TRUE, NULL);
        KeLowerIrql(OldIrql);
        CheckClocks();
    }
}

static void Sleep(ULONGLONG Time)
{
    ULONGLONG Before = KeQueryInterruptTime();
    KIRQL OldIrql;

    KeRaiseIrql(IPI_LEVEL, &OldIrql);
    KiSuspendClockTime();
    KiUpdateSharedTime(PERIOD, TRUE, NULL);
    HOST_CHECK(KeQueryInterruptTime() == Before);
    KiResumeClockTime(Time);
    KeLowerIrql(OldIrql);
    Slept += Time;
    HOST_CHECK(KeQueryInterruptTime() == Before + Time);
    CheckClocks();
}

KTIMER_TABLE_ENTRY KiTimerTableListHead[TIMER_TABLE_SIZE];
KDPC KiTimerExpireDpc;
BOOLEAN KdDebuggerEnabled;
static BOOLEAN Busy;
static ULONG Offers, Start, Span;

VOID NTAPI KdpLogWatchdogCheck(ULONGLONG Time) { }

BOOLEAN NTAPI KeInsertQueueDpc(PRKDPC Dpc, PVOID First, PVOID Count)
{
    HOST_CHECK(Dpc == &KiTimerExpireDpc);
    ++Offers;
    Start = PtrToUlong(First);
    Span = PtrToUlong(Count);
    return !Busy;
}

static void CheckTimerScan(void)
{
    static KIPCR Pcr;
    ULONGLONG Now = KeQueryInterruptTime();
    ULONGLONG Alarm = Now + (TIMER_TABLE_SIZE - 1ULL) * PERIOD;
    ULONG Bucket = KiComputeTimerTableIndex(Alarm);
    ULONG Index;
    KIRQL Irql;

    Pcr.Self = (PVOID)&Pcr;
    Pcr.CurrentPrcb = &Pcr.Prcb;
    HostUseProcessorBlock(&Pcr);
    KiClockOwnerPrcb = Pcr.CurrentPrcb;
    KiQuantumCalibrated = TRUE;
    for (Index = 0; Index < TIMER_TABLE_SIZE; ++Index)
        KiTimerTableListHead[Index].Time.QuadPart = MAXLONGLONG;

    KeRaiseIrql(CLOCK_LEVEL, &Irql);
    KiTickClockOwner(Now);
    KeLowerIrql(Irql);
    HOST_CHECK(!Offers);
    KiTimerTableListHead[Bucket].Time.QuadPart = Alarm;
    Sleep(TIMER_TABLE_SIZE * (ULONGLONG)PERIOD);

    KeRaiseIrql(CLOCK_LEVEL, &Irql);
    Busy = TRUE;
    KiTickClockOwner(KeQueryInterruptTime());
    HOST_CHECK(Offers == 1 && Span == TIMER_TABLE_SIZE - 1);
    Busy = FALSE;
    KiTickClockOwner(KeQueryInterruptTime());
    HOST_CHECK(Offers == 2 && Start == KiComputeTimerTableIndex(Now) && Span == TIMER_TABLE_SIZE - 1);
    KiTickClockOwner(KeQueryInterruptTime());
    HOST_CHECK(Offers == 2);
    KeLowerIrql(Irql);
    HostUseProcessorBlock(NULL);
}

int main(void)
{
    /* 8 hours are more hundreds of nanoseconds than 32 bits hold */
    static const ULONGLONG Sleeps[] =
    {
        30 * SECOND, 0, 1, PERIOD - 1, PERIOD, PERIOD + 1, 180 * SECOND + 12345, 8 * 3600 * SECOND, SHORT_PERIOD
    };
    size_t Index;

    KeSetTimeIncrement(PERIOD, 5000);
    Run(PERIOD, 3);
    for (Index = 0; Index < RTL_NUMBER_OF(Sleeps); Index++)
    {
        Sleep(Sleeps[Index]);
        Run(SHORT_PERIOD, 40);
        Sleep(Sleeps[Index]);
        Run(PERIOD, 3);
    }
    CheckTimerScan();
    return HOST_CHECK_DONE();
}
