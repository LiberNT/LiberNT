/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that a processor takes interrupts while it runs a thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define MAX_PROCESSORS 64
#define GUARD_MS       10000

static volatile LONG StopSpinning;

static
DWORD
WINAPI
SpinThread(
    _In_ PVOID Parameter)
{
    volatile ULONG Counter = 0;

    UNREFERENCED_PARAMETER(Parameter);

    while (!StopSpinning)
        Counter++;
    return 0;
}

static
ULONG
CountQuietProcessors(
    _In_reads_(Count) const SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION *Before,
    _In_reads_(Count) const SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION *After,
    _In_ ULONG Count)
{
    ULONG Index, Quiet = 0;

    for (Index = 0; Index < Count; Index++)
    {
        if (After[Index].InterruptCount == Before[Index].InterruptCount)
            Quiet++;
    }
    return Quiet;
}

START_TEST(BusyProcessorInterrupts)
{
    static SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Before[MAX_PROCESSORS], After[MAX_PROCESSORS];
    HANDLE Threads[MAX_PROCESSORS];
    SYSTEM_INFO SystemInfo;
    ULONG Count, Started = 0, Index, Length, Quiet;
    DWORD Start;
    NTSTATUS Status;

    GetSystemInfo(&SystemInfo);
    Count = min(SystemInfo.dwNumberOfProcessors, MAX_PROCESSORS);
    for (Index = 0; Index < Count; Index++)
    {
        Threads[Started] = CreateThread(NULL, 0, SpinThread, NULL, CREATE_SUSPENDED, NULL);
        ok(Threads[Started] != NULL, "CreateThread failed: %lu\n", GetLastError());
        if (!Threads[Started])
            continue;

        ok(SetThreadAffinityMask(Threads[Started], (DWORD_PTR)1 << Index) != 0,
           "SetThreadAffinityMask(%lu) failed: %lu\n", Index, GetLastError());
        ResumeThread(Threads[Started]);
        Started++;
    }

    Status = NtQuerySystemInformation(SystemProcessorPerformanceInformation, Before, Count * sizeof(Before[0]), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Quiet = Count;
    Start = GetTickCount();
    while (NT_SUCCESS(Status) && Quiet != 0 && GetTickCount() - Start < GUARD_MS)
    {
        Sleep(1);
        Status = NtQuerySystemInformation(SystemProcessorPerformanceInformation, After, Count * sizeof(After[0]), &Length);
        Quiet = CountQuietProcessors(Before, After, Count);
    }
    ok_ntstatus(Status, STATUS_SUCCESS);

    InterlockedExchange(&StopSpinning, 1);
    if (Started)
        WaitForMultipleObjects(Started, Threads, TRUE, 10000);
    for (Index = 0; Index < Started; Index++)
        CloseHandle(Threads[Index]);

    if (Started != Count)
    {
        skip("not every processor got its thread\n");
        return;
    }

    ok(Quiet == 0, "%lu of %lu busy processors took no interrupt\n", Quiet, Count);
    /* TODO: that a busy ARM64 processor takes at least two interrupts per clock tick needs a non-timing check */
}
