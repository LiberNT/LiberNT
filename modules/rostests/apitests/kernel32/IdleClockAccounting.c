/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test timer expiry, interrupt time and processor times across long idle periods
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define TICK_100NS 156250ULL
#define LONG_IDLE_MS 1500
#define MAX_TEST_PROCESSORS 64
#define HANG_GUARD_MS 10000

typedef VOID (WINAPI *PQUERY_INTERRUPT_TIME)(PULONGLONG);

static PQUERY_INTERRUPT_TIME pQueryInterruptTime;
static PQUERY_INTERRUPT_TIME pQueryInterruptTimePrecise;

static DWORD WINAPI
WakeProcessorThread(_In_ PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return 0;
}

static VOID
WakeEveryProcessor(_In_ DWORD_PTR ProcessorMask)
{
    HANDLE Thread;
    ULONG Processor;

    for (Processor = 0; Processor < MAX_TEST_PROCESSORS; Processor++)
    {
        if (!(ProcessorMask & ((DWORD_PTR)1 << Processor)))
            continue;
        Thread = CreateThread(NULL, 0, WakeProcessorThread, NULL, CREATE_SUSPENDED, NULL);
        ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
        if (Thread == NULL)
            continue;
        ok(SetThreadAffinityMask(Thread, (DWORD_PTR)1 << Processor) != 0,
           "SetThreadAffinityMask(%lu) failed: %lu\n", Processor, GetLastError());
        ok(ResumeThread(Thread) == 1, "ResumeThread failed: %lu\n", GetLastError());
        ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "Processor %lu did not run the thread\n", Processor);
        CloseHandle(Thread);
    }
}

static BOOL
QueryProcessorTimes(
    _Out_writes_(Count) PSYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Information,
    _In_ ULONG Count)
{
    NTSTATUS Status;
    ULONG Length = 0;

    Status = NtQuerySystemInformation(SystemProcessorPerformanceInformation,
                                      Information,
                                      Count * sizeof(*Information),
                                      &Length);
    ok(Status == STATUS_SUCCESS, "NtQuerySystemInformation returned 0x%lx\n", Status);
    ok(Length == Count * sizeof(*Information), "Length %lu, expected %lu\n", Length, (ULONG)(Count * sizeof(*Information)));
    return NT_SUCCESS(Status) && (Length == Count * sizeof(*Information));
}

static VOID
TestSleepAcrossIdle(_In_ DWORD Milliseconds)
{
    ULONGLONG Before, Coarse, Precise;
    ULONGLONG Requested = Milliseconds * 10000ULL;

    if (!pQueryInterruptTime || !pQueryInterruptTimePrecise)
        return;

    /* The wait ends on the clock tick that reaches its due time, never before */
    pQueryInterruptTime(&Before);
    Sleep(Milliseconds);
    pQueryInterruptTimePrecise(&Precise);
    pQueryInterruptTime(&Coarse);
    ok(Precise >= Before + Requested,
       "Sleep(%lu) returned %I64u us before its due time\n", Milliseconds, (Before + Requested - Precise) / 10);
    ok(Coarse >= Before + Requested,
       "The clock tick that ended Sleep(%lu) left the interrupt time %I64u us before its due time\n",
       Milliseconds, (Before + Requested - Coarse) / 10);
    /* TODO: how late Sleep returns after a long idle needs a non-timing check */
    /* TODO: how far the tick count and the coarse interrupt time trail after a long idle needs a non-timing check */
    /* TODO: the run time charged to a thread across an idle period needs a non-timing check */
}

static VOID
CheckChargeInvariants(
    _In_reads_(Count) const SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION *Before,
    _In_reads_(Count) const SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION *After,
    _In_ ULONG Count)
{
    ULONG Processor;
    ULONGLONG Kernel, Idle;

    for (Processor = 0; Processor < Count; Processor++)
    {
        ok(After[Processor].KernelTime.QuadPart >= Before[Processor].KernelTime.QuadPart,
           "Processor %lu kernel time went backwards\n", Processor);
        ok(After[Processor].UserTime.QuadPart >= Before[Processor].UserTime.QuadPart,
           "Processor %lu user time went backwards\n", Processor);
        ok(After[Processor].IdleTime.QuadPart >= Before[Processor].IdleTime.QuadPart,
           "Processor %lu idle time went backwards\n", Processor);
        Kernel = After[Processor].KernelTime.QuadPart - Before[Processor].KernelTime.QuadPart;
        Idle = After[Processor].IdleTime.QuadPart - Before[Processor].IdleTime.QuadPart;
        ok(Idle <= Kernel + TICK_100NS,
           "Processor %lu idle %I64u us exceeds its kernel time %I64u us\n", Processor, Idle / 10, Kernel / 10);
    }
}

static VOID
TestProcessorTimesAcrossIdle(_In_ DWORD_PTR ProcessorMask, _In_ ULONG Count)
{
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Before[MAX_TEST_PROCESSORS];
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION After[MAX_TEST_PROCESSORS];
    ULONGLONG Deadline;
    ULONG Processor, Waiting = Count;

    WakeEveryProcessor(ProcessorMask);
    if (!QueryProcessorTimes(Before, Count))
        return;

    /* Every processor that sleeps is charged idle time, however long the sleep lasted */
    Deadline = GetTickCount64() + HANG_GUARD_MS;
    while (Waiting != 0 && GetTickCount64() < Deadline)
    {
        Sleep(LONG_IDLE_MS);
        WakeEveryProcessor(ProcessorMask);
        if (!QueryProcessorTimes(After, Count))
            return;
        Waiting = 0;
        for (Processor = 0; Processor < Count; Processor++)
        {
            if (After[Processor].IdleTime.QuadPart == Before[Processor].IdleTime.QuadPart)
                Waiting++;
        }
    }
    for (Processor = 0; Processor < Count; Processor++)
    {
        ok(After[Processor].IdleTime.QuadPart > Before[Processor].IdleTime.QuadPart,
           "Processor %lu was never charged idle time\n", Processor);
        ok(After[Processor].KernelTime.QuadPart > Before[Processor].KernelTime.QuadPart,
           "Processor %lu was never charged kernel time\n", Processor);
    }
    CheckChargeInvariants(Before, After, Count);
    /* TODO: that each processor is charged every clock period of an idle window needs a non-timing check */
}

static volatile LONG StopSpinning;

static DWORD WINAPI
SpinProcessorThread(_In_ PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    while (!StopSpinning)
        YieldProcessor();
    return 0;
}

/* Waits until processor Busy has been charged user time past From, the spinning thread's own progress */
static BOOL
WaitForUserCharge(
    _In_ ULONG Busy,
    _In_ ULONG Count,
    _In_ const SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION *From,
    _Out_writes_(Count) PSYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Now)
{
    ULONGLONG Deadline = GetTickCount64() + HANG_GUARD_MS;

    do
    {
        Sleep(16);
        if (!QueryProcessorTimes(Now, Count))
            return FALSE;
        if (Now[Busy].UserTime.QuadPart > From[Busy].UserTime.QuadPart)
            return TRUE;
    } while (GetTickCount64() < Deadline);
    return FALSE;
}

static VOID
TestProcessorTimesUnderLoad(_In_ ULONG Count)
{
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Start[MAX_TEST_PROCESSORS];
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Before[MAX_TEST_PROCESSORS];
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION After[MAX_TEST_PROCESSORS];
    HANDLE Thread;
    ULONG Busy = Count - 1;
    BOOL Charged;

    if (Count < 2)
    {
        skip("One processor cannot be both busy and idle\n");
        return;
    }
    if (!QueryProcessorTimes(Start, Count))
        return;

    InterlockedExchange(&StopSpinning, 0);
    Thread = CreateThread(NULL, 0, SpinProcessorThread, NULL, CREATE_SUSPENDED, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread == NULL)
        return;
    ok(SetThreadAffinityMask(Thread, (DWORD_PTR)1 << Busy) != 0,
       "SetThreadAffinityMask(%lu) failed: %lu\n", Busy, GetLastError());
    ok(ResumeThread(Thread) == 1, "ResumeThread failed: %lu\n", GetLastError());

    /* Once the spinning thread has been charged, the processor it never leaves is not charged idle time */
    Charged = WaitForUserCharge(Busy, Count, Start, Before);
    ok(Charged, "The spinning thread's processor %lu was never charged user time\n", Busy);
    if (Charged)
    {
        Charged = WaitForUserCharge(Busy, Count, Before, After);
        ok(Charged, "The spinning thread's processor %lu was charged user time only once\n", Busy);
    }

    InterlockedExchange(&StopSpinning, 1);
    ok(WaitForSingleObject(Thread, HANG_GUARD_MS) == WAIT_OBJECT_0, "The spinning thread did not stop\n");
    CloseHandle(Thread);
    if (!Charged)
        return;

    ok(After[Busy].IdleTime.QuadPart == Before[Busy].IdleTime.QuadPart,
       "Busy processor %lu was charged %I64u us idle time\n", Busy,
       (After[Busy].IdleTime.QuadPart - Before[Busy].IdleTime.QuadPart) / 10);
    CheckChargeInvariants(Before, After, Count);
    /* TODO: the share of processor time read as usage under load needs a non-timing check */
}

START_TEST(IdleClockAccounting)
{
    DWORD_PTR ProcessMask, SystemMask;
    SYSTEM_INFO SystemInfo;
    HMODULE Module;

    Module = GetModuleHandleW(L"kernelbase.dll");
    if (Module == NULL)
        Module = GetModuleHandleW(L"kernel32.dll");
    pQueryInterruptTime = (PQUERY_INTERRUPT_TIME)GetProcAddress(Module, "QueryInterruptTime");
    pQueryInterruptTimePrecise = (PQUERY_INTERRUPT_TIME)GetProcAddress(Module, "QueryInterruptTimePrecise");
    ok(pQueryInterruptTime != NULL, "QueryInterruptTime is not exported\n");
    ok(pQueryInterruptTimePrecise != NULL, "QueryInterruptTimePrecise is not exported\n");

    TestSleepAcrossIdle(20);
    TestSleepAcrossIdle(300);
    TestSleepAcrossIdle(LONG_IDLE_MS);

    GetSystemInfo(&SystemInfo);
    if (!GetProcessAffinityMask(GetCurrentProcess(), &ProcessMask, &SystemMask) ||
        (SystemInfo.dwNumberOfProcessors > MAX_TEST_PROCESSORS) ||
        (ProcessMask != SystemMask))
    {
        skip("Cannot reach every processor\n");
        return;
    }
    TestProcessorTimesAcrossIdle(ProcessMask, SystemInfo.dwNumberOfProcessors);
    TestProcessorTimesUnderLoad(SystemInfo.dwNumberOfProcessors);
}
