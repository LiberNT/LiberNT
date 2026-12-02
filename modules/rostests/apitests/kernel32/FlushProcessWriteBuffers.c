/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     FlushProcessWriteBuffers interrupts exactly the other processors running the process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/exfuncs.h>

#define FLUSH_CALLS 2000

static volatile LONG SpinStop;
static volatile LONG SpinStarted;

static
DWORD
WINAPI
SpinThread(
    _In_ PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    InterlockedExchange(&SpinStarted, 1);
    while (!ReadNoFence(&SpinStop))
        YieldProcessor();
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
    LARGE_INTEGER Start, End, Now, Frequency;
    ULONG Before[64], Middle[64], After[64], Index, Count, Cpu;
    LONG Flushed, Idle;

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
    ResumeThread(Thread);
    while (!ReadNoFence(&SpinStarted))
        YieldProcessor();
    Sleep(10);

    QueryPerformanceFrequency(&Frequency);
    Count = ReadInterrupts(Before);
    QueryPerformanceCounter(&Start);
    for (Index = 0; Index < FLUSH_CALLS; Index++)
        FlushProcessWriteBuffers();
    QueryPerformanceCounter(&End);
    if (Count >= 2 && ReadInterrupts(Middle) == Count)
    {
        do
            QueryPerformanceCounter(&Now);
        while (Now.QuadPart - End.QuadPart < End.QuadPart - Start.QuadPart);
        if (ReadInterrupts(After) == Count)
        {
            trace("%u calls took %lld us\n", FLUSH_CALLS, (End.QuadPart - Start.QuadPart) * 1000000 / Frequency.QuadPart);
            for (Cpu = 0; Cpu < Count; Cpu++)
            {
                Flushed = (LONG)(Middle[Cpu] - Before[Cpu]);
                Idle = (LONG)(After[Cpu] - Middle[Cpu]);
                trace("processor %lu interrupts: %ld during the calls, %ld in the same time without them\n", Cpu, Flushed, Idle);
            }
            Flushed = (LONG)(Middle[1] - Before[1]);
            Idle = (LONG)(After[1] - Middle[1]);
            ok(Flushed - Idle >= FLUSH_CALLS * 9 / 10,
               "processor 1 took %ld interrupts during %u calls and %ld without them\n", Flushed, FLUSH_CALLS, Idle);
            for (Cpu = 0; Cpu < Count; Cpu++)
            {
                if (Cpu == 1)
                    continue;
                Flushed = (LONG)(Middle[Cpu] - Before[Cpu]);
                Idle = (LONG)(After[Cpu] - Middle[Cpu]);
                ok(Flushed - Idle < FLUSH_CALLS / 10,
                   "processor %lu, which runs no other thread of the process, took %ld interrupts during %u calls and %ld without them\n",
                   Cpu, Flushed, FLUSH_CALLS, Idle);
            }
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
