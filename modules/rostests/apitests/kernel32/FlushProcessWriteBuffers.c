/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     FlushProcessWriteBuffers interrupts exactly the other processors running the process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/exfuncs.h>

#define FLUSH_CALLS 2000
#define FLUSH_BLOCKS 20
#define HANG_GUARD_MS 120000

static volatile LONG SpinStop;
static volatile LONG SpinStarted;
static volatile LONG SpinProgress;

static
DWORD
WINAPI
SpinThread(
    _In_ PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    InterlockedExchange(&SpinStarted, 1);
    while (!ReadNoFence(&SpinStop))
        InterlockedIncrement(&SpinProgress);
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
    for (Index = 0; Index < FLUSH_CALLS / 4; Index++)
        FlushProcessWriteBuffers();
    return 0;
}

static
BOOL
RunRounds(
    _In_ BOOL Flush,
    _In_ ULONG Rounds)
{
    ULONGLONG Deadline = GetTickCount64() + HANG_GUARD_MS;
    ULONG Index;
    LONG Seen;

    /* A round ends once the thread on processor 1 has run since the last one */
    for (Index = 0; Index < Rounds; Index++)
    {
        Seen = ReadNoFence(&SpinProgress);
        while (ReadNoFence(&SpinProgress) == Seen)
        {
            if (GetTickCount64() >= Deadline)
                return FALSE;
            YieldProcessor();
        }
        if (Flush)
            FlushProcessWriteBuffers();
    }

    return TRUE;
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

START_TEST(FlushProcessWriteBuffers)
{
    SYSTEM_INFO System;
    HANDLE Thread;
    DWORD_PTR Mask;
    LARGE_INTEGER Start, End, IdleEnd, Frequency;
    ULONG Before[64], Middle[64], After[64], Index, Count, Cpu, Block;
    LONG Flushed[64], Idle[64];
    LONGLONG FlushTime, IdleTime;
    double Scale;
    BOOL Ran;

    GetSystemInfo(&System);
    if (System.dwNumberOfProcessors < 2)
    {
        skip("needs two processors\n");
        return;
    }

    Mask = SetThreadAffinityMask(GetCurrentThread(), 1);
    Thread = CreateThread(NULL, 0, SpinThread, NULL, CREATE_SUSPENDED, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return;
    SetThreadAffinityMask(Thread, 2);
    SetThreadPriority(Thread, THREAD_PRIORITY_TIME_CRITICAL);
    ResumeThread(Thread);
    while (!ReadNoFence(&SpinStarted))
        YieldProcessor();
    Sleep(10);

    QueryPerformanceFrequency(&Frequency);
    Count = ReadInterrupts(Before);
    Ran = Count >= 2;
    ZeroMemory(Flushed, sizeof(Flushed));
    ZeroMemory(Idle, sizeof(Idle));
    FlushTime = IdleTime = 0;
    for (Block = 0; Ran && Block < FLUSH_BLOCKS; Block++)
    {
        /* Each block runs the calls and then as many rounds without them, so both see the same load */
        Ran = ReadInterrupts(Before) == Count;
        QueryPerformanceCounter(&Start);
        Ran = Ran && RunRounds(TRUE, FLUSH_CALLS / FLUSH_BLOCKS);
        QueryPerformanceCounter(&End);
        ok(Ran, "the thread on processor 1 stopped running during the calls\n");
        Ran = Ran && ReadInterrupts(Middle) == Count && RunRounds(FALSE, FLUSH_CALLS / FLUSH_BLOCKS);
        QueryPerformanceCounter(&IdleEnd);
        ok(Ran, "the thread on processor 1 stopped running without the calls\n");
        Ran = Ran && ReadInterrupts(After) == Count;
        if (!Ran)
            break;
        /* The clock interrupts a processor at a rate, so the rounds without calls are scaled to the time the calls took */
        Scale = (double)(End.QuadPart - Start.QuadPart) / (double)max(IdleEnd.QuadPart - End.QuadPart, 1);
        for (Cpu = 0; Cpu < Count; Cpu++)
        {
            Flushed[Cpu] += (LONG)(Middle[Cpu] - Before[Cpu]);
            Idle[Cpu] += (LONG)((After[Cpu] - Middle[Cpu]) * Scale);
        }
        FlushTime += End.QuadPart - Start.QuadPart;
        IdleTime += IdleEnd.QuadPart - End.QuadPart;
    }
    if (Ran)
    {
        trace("%u calls took %lld us, as many rounds without them %lld us\n", FLUSH_CALLS,
              FlushTime * 1000000 / Frequency.QuadPart, IdleTime * 1000000 / Frequency.QuadPart);
        for (Cpu = 0; Cpu < Count; Cpu++)
            trace("processor %lu interrupts: %ld during the calls, %ld in the same time without them\n", Cpu, Flushed[Cpu], Idle[Cpu]);
        /* A call that finds processor 1 already in an interrupt is served by it without one of its own */
        ok(Flushed[1] - Idle[1] >= FLUSH_CALLS / 2,
           "processor 1 took %ld interrupts during %u calls and %ld without them\n", Flushed[1], FLUSH_CALLS, Idle[1]);
        for (Cpu = 0; Cpu < Count; Cpu++)
        {
            if (Cpu == 1)
                continue;
            ok(Flushed[Cpu] - Idle[Cpu] < FLUSH_CALLS / 10,
               "processor %lu, which runs no other thread of the process, took %ld interrupts during %u calls and %ld without them\n",
               Cpu, Flushed[Cpu], FLUSH_CALLS, Idle[Cpu]);
        }
    }

    InterlockedExchange(&SpinStop, 1);
    WaitForSingleObject(Thread, 10000);
    CloseHandle(Thread);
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
