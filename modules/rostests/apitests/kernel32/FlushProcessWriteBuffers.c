/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     FlushProcessWriteBuffers interrupts the other processors running the process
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
BOOLEAN
ReadInterrupts(
    _In_ ULONG Processor,
    _Out_ PULONG Count)
{
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Info[64];
    ULONG Length = 0;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemProcessorPerformanceInformation, Info, sizeof(Info), &Length);
    ok(NT_SUCCESS(Status), "SystemProcessorPerformanceInformation failed: %lx\n", Status);
    if (!NT_SUCCESS(Status) || Length < (Processor + 1) * sizeof(Info[0]))
        return FALSE;
    *Count = Info[Processor].InterruptCount;
    return TRUE;
}

START_TEST(FlushProcessWriteBuffers)
{
    SYSTEM_INFO System;
    HANDLE Thread;
    DWORD_PTR Mask;
    LARGE_INTEGER Start, End, Now, Frequency;
    ULONG Before, Middle, After, Index;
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
    if (ReadInterrupts(1, &Before))
    {
        QueryPerformanceCounter(&Start);
        for (Index = 0; Index < FLUSH_CALLS; Index++)
            FlushProcessWriteBuffers();
        QueryPerformanceCounter(&End);
        if (ReadInterrupts(1, &Middle))
        {
            do
                QueryPerformanceCounter(&Now);
            while (Now.QuadPart - End.QuadPart < End.QuadPart - Start.QuadPart);
            if (ReadInterrupts(1, &After))
            {
                Flushed = (LONG)(Middle - Before);
                Idle = (LONG)(After - Middle);
                trace("processor 1 interrupts: %ld during %u calls (%lld us), %ld in the same time without them\n",
                      Flushed, FLUSH_CALLS, (End.QuadPart - Start.QuadPart) * 1000000 / Frequency.QuadPart, Idle);
                ok(Flushed - Idle >= FLUSH_CALLS * 9 / 10,
                   "processor 1 took %ld interrupts during %u calls and %ld without them\n", Flushed, FLUSH_CALLS, Idle);
            }
        }
    }

    InterlockedExchange(&SpinStop, 1);
    WaitForSingleObject(Thread, 10000);
    CloseHandle(Thread);
    SetThreadAffinityMask(GetCurrentThread(), Mask);
}
