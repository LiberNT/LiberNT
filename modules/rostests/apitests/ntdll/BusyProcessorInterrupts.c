/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the rate of interrupts a processor takes while it runs a thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define MAX_PROCESSORS 64
#define SETTLE_MS      300
#define SAMPLE_MS      1500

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

START_TEST(BusyProcessorInterrupts)
{
    static SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Before[MAX_PROCESSORS], After[MAX_PROCESSORS];
    HANDLE Threads[MAX_PROCESSORS];
    LARGE_INTEGER Frequency, Start, End;
    DWORD Adjustment, Increment;
    BOOL AdjustmentDisabled;
    SYSTEM_INFO SystemInfo;
    ULONG Count, Started = 0, Index, Length;
    double Seconds, ClockRate, Rate;
    NTSTATUS Status;

#ifndef _M_ARM64
    skip("The interrupt rate of a busy processor is only known for ARM64\n");
    return;
#endif

    if (!GetSystemTimeAdjustment(&Adjustment, &Increment, &AdjustmentDisabled) || Increment == 0)
    {
        skip("No clock increment\n");
        return;
    }
    ClockRate = 10000000.0 / Increment;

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

    QueryPerformanceFrequency(&Frequency);
    Sleep(SETTLE_MS);
    Status = NtQuerySystemInformation(SystemProcessorPerformanceInformation, Before, Count * sizeof(Before[0]), &Length);
    QueryPerformanceCounter(&Start);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Sleep(SAMPLE_MS);
    Status = NtQuerySystemInformation(SystemProcessorPerformanceInformation, After, Count * sizeof(After[0]), &Length);
    QueryPerformanceCounter(&End);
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

    Seconds = (double)(End.QuadPart - Start.QuadPart) / Frequency.QuadPart;
    for (Index = 0; Index < Count; Index++)
    {
        Rate = (After[Index].InterruptCount - Before[Index].InterruptCount) / Seconds;
        ok(Rate >= 2 * ClockRate, "processor %lu: %.0f interrupts per second with a clock of %.0f per second\n",
           Index, Rate, ClockRate);
    }
}
