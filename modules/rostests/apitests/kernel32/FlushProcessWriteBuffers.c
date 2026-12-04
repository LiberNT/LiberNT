/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     FlushProcessWriteBuffers interrupts exactly the other processors running the process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/exfuncs.h>

#define FLUSH_CALLS 200
#define HANG_GUARD_MS 120000

static volatile LONG SpinStop;
static volatile LONG SpinPark;
static volatile LONG SpinProgress;
static HANDLE SpinParked;
static HANDLE SpinResume;

static
DWORD
WINAPI
SpinThread(
    _In_ PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    while (!ReadNoFence(&SpinStop))
    {
        if (ReadNoFence(&SpinPark))
        {
            SetEvent(SpinParked);
            WaitForSingleObject(SpinResume, INFINITE);
            continue;
        }
        InterlockedIncrement(&SpinProgress);
    }
    return 0;
}

static
DWORD
WINAPI
FlushThread(
    _In_ PVOID Parameter)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(Parameter);
    for (Index = 0; Index < FLUSH_CALLS; Index++)
        FlushProcessWriteBuffers();
    return 0;
}

static
ULONG
ReadInterrupts(
    _Out_writes_(64) PULONG Counts)
{
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Info[64];
    ULONG Length = 0, Index;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemProcessorPerformanceInformation, Info, sizeof(Info), &Length);
    ok(NT_SUCCESS(Status), "SystemProcessorPerformanceInformation failed: %lx\n", Status);
    if (!NT_SUCCESS(Status))
        return 0;
    for (Index = 0; Index < Length / sizeof(Info[0]); Index++)
        Counts[Index] = Info[Index].InterruptCount;
    return Length / sizeof(Info[0]);
}

/* Counts, for each processor, the calls during which it took at least one interrupt */
static
BOOL
CountInterruptedCalls(
    _In_ BOOL SpinnerRuns,
    _In_ ULONG Count,
    _Out_writes_(64) PLONG Interrupted)
{
    ULONGLONG Deadline = GetTickCount64() + HANG_GUARD_MS;
    ULONG Before[64], After[64], Index, Cpu;
    LONG Seen;

    ZeroMemory(Interrupted, 64 * sizeof(LONG));
    for (Index = 0; Index < FLUSH_CALLS; Index++)
    {
        /* A call counts for the thread on processor 1 only once that thread has run since the last one */
        Seen = ReadNoFence(&SpinProgress);
        while (SpinnerRuns && ReadNoFence(&SpinProgress) == Seen)
        {
            if (GetTickCount64() >= Deadline)
                return FALSE;
        }
        if (ReadInterrupts(Before) != Count)
            return FALSE;
        FlushProcessWriteBuffers();
        if (ReadInterrupts(After) != Count)
            return FALSE;
        for (Cpu = 0; Cpu < Count; Cpu++)
        {
            if (After[Cpu] != Before[Cpu])
                Interrupted[Cpu]++;
        }
    }

    return TRUE;
}

START_TEST(FlushProcessWriteBuffers)
{
    SYSTEM_INFO System;
    HANDLE Thread;
    DWORD_PTR Mask;
    ULONG Index, Count, Cpu;
    LONG Running[64], Parked[64];
    ULONG Probe[64];
    BOOL Ran;

    GetSystemInfo(&System);
    if (System.dwNumberOfProcessors < 2)
    {
        skip("needs two processors\n");
        return;
    }

    SpinParked = CreateEventW(NULL, FALSE, FALSE, NULL);
    SpinResume = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(SpinParked != NULL && SpinResume != NULL, "CreateEventW failed: %lu\n", GetLastError());
    if (!SpinParked || !SpinResume)
        return;

    Mask = SetThreadAffinityMask(GetCurrentThread(), 1);
    Thread = CreateThread(NULL, 0, SpinThread, NULL, CREATE_SUSPENDED, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return;
    SetThreadAffinityMask(Thread, 2);
    SetThreadPriority(Thread, THREAD_PRIORITY_TIME_CRITICAL);
    ResumeThread(Thread);

    /* The same calls, first while processor 1 runs another thread of the process, then while that thread waits */
    Count = ReadInterrupts(Probe);
    Ran = Count >= 2 && CountInterruptedCalls(TRUE, Count, Running);
    ok(Ran, "the calls with the thread on processor 1 running did not complete\n");
    if (Ran)
    {
        InterlockedExchange(&SpinPark, 1);
        Ran = WaitForSingleObject(SpinParked, HANG_GUARD_MS) == WAIT_OBJECT_0;
        ok(Ran, "the thread on processor 1 did not stop\n");
    }
    Ran = Ran && CountInterruptedCalls(FALSE, Count, Parked);
    InterlockedExchange(&SpinPark, 0);
    SetEvent(SpinResume);

    if (Ran)
    {
        for (Cpu = 0; Cpu < Count; Cpu++)
            trace("processor %lu took interrupts during %ld of %u calls with the thread on processor 1 running, %ld with it waiting\n",
                  Cpu, Running[Cpu], FLUSH_CALLS, Parked[Cpu]);
        ok(Running[1] >= FLUSH_CALLS / 2,
           "processor 1, which runs another thread of the process, took interrupts during only %ld of %u calls\n",
           Running[1], FLUSH_CALLS);
        for (Cpu = 0; Cpu < Count; Cpu++)
        {
            ok(Parked[Cpu] < FLUSH_CALLS / 2,
               "processor %lu took interrupts during %ld of %u calls while no other thread of the process ran\n",
               Cpu, Parked[Cpu], FLUSH_CALLS);
        }
    }
    else
    {
        skip("SystemProcessorPerformanceInformation did not answer for every processor\n");
    }

    InterlockedExchange(&SpinStop, 1);
    SetEvent(SpinResume);
    WaitForSingleObject(Thread, 10000);
    CloseHandle(Thread);
    CloseHandle(SpinParked);
    CloseHandle(SpinResume);
    SetThreadAffinityMask(GetCurrentThread(), Mask);

    {
        HANDLE Flushers[4];
        ULONG Started = 0;
        DWORD Wait;

        for (Cpu = 0; Cpu < RTL_NUMBER_OF(Flushers) && Cpu < System.dwNumberOfProcessors; Cpu++)
        {
            Flushers[Started] = CreateThread(NULL, 0, FlushThread, NULL, CREATE_SUSPENDED, NULL);
            ok(Flushers[Started] != NULL, "CreateThread failed: %lu\n", GetLastError());
            if (!Flushers[Started])
                break;
            SetThreadAffinityMask(Flushers[Started], (DWORD_PTR)1 << Cpu);
            Started++;
        }
        for (Index = 0; Index < Started; Index++)
            ResumeThread(Flushers[Index]);
        Wait = WaitForMultipleObjects(Started, Flushers, TRUE, 30000);
        ok(Wait == WAIT_OBJECT_0, "%lu threads flushing at once did not finish: %lu\n", Started, Wait);
        for (Index = 0; Index < Started; Index++)
            CloseHandle(Flushers[Index]);
    }
}
