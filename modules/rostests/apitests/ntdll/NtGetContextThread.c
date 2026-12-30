/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test reading the registers of threads while they end
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

#define EXITING_THREADS 4000
#define WORKER_MILLISECONDS 30000

#if defined(_M_IX86)
#define CONTEXT_PC(Context) ((Context)->Eip)
#define CONTEXT_SP(Context) ((Context)->Esp)
#elif defined(_M_AMD64)
#define CONTEXT_PC(Context) ((Context)->Rip)
#define CONTEXT_SP(Context) ((Context)->Rsp)
#elif defined(_M_PPC)
#define CONTEXT_PC(Context) ((Context)->Iar)
#define CONTEXT_SP(Context) ((Context)->Gpr1)
#else
#define CONTEXT_PC(Context) ((Context)->Pc)
#define CONTEXT_SP(Context) ((Context)->Sp)
#endif

#define CALLING_THREADS 3
#define CALLING_MILLISECONDS 5000

static volatile LONG Readers;
static volatile BOOL StopCalling;

static DWORD WINAPI EndAtOnce(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    return 7;
}

static DWORD WINAPI ReadWhileEnding(PVOID Context)
{
    ULONG Index, Reads = 0, Ended = 0;
    DWORD Start = GetTickCount();
    CONTEXT Registers;
    HANDLE Thread;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Context);
    for (Index = 0; Index < EXITING_THREADS && GetTickCount() - Start < WORKER_MILLISECONDS; Index++)
    {
        Thread = CreateThread(NULL, 0, EndAtOnce, NULL, 0, NULL);
        if (!Thread)
        {
            trace("CreateThread %lu failed: %lu\n", Index, GetLastError());
            return 1;
        }
        do
        {
            Registers.ContextFlags = CONTEXT_CONTROL;
            Status = NtGetContextThread(Thread, &Registers);
            if (NT_SUCCESS(Status))
                Reads++;
        } while (WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT);
        Ended++;
        CloseHandle(Thread);
    }
    InterlockedAdd(&Readers, (LONG)(Reads != 0));
    return Ended == Index ? 0 : 3;
}

static DWORD WINAPI CallServices(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    while (!StopCalling)
        NtYieldExecution();
    return 0;
}

static VOID Test_ThreadsInServices(VOID)
{
    HANDLE Threads[CALLING_THREADS];
    ULONG Index, Count, Reads = 0, Empty = 0, Failed = 0;
    CONTEXT Registers;
    DWORD Start;

    StopCalling = FALSE;
    for (Count = 0; Count < CALLING_THREADS; Count++)
    {
        Threads[Count] = CreateThread(NULL, 0, CallServices, NULL, 0, NULL);
        ok(Threads[Count] != NULL, "CreateThread failed: %lu\n", GetLastError());
        if (!Threads[Count])
            break;
    }
    Sleep(100);

    Start = GetTickCount();
    for (Index = 0; Count == CALLING_THREADS && GetTickCount() - Start < CALLING_MILLISECONDS; Index = (Index + 1) % Count)
    {
        if (SuspendThread(Threads[Index]) == (DWORD)-1)
        {
            Failed++;
            continue;
        }
        ZeroMemory(&Registers, sizeof(Registers));
        Registers.ContextFlags = CONTEXT_CONTROL;
        if (!NT_SUCCESS(NtGetContextThread(Threads[Index], &Registers)))
            Failed++;
        else if (CONTEXT_PC(&Registers) == 0 || CONTEXT_SP(&Registers) == 0)
            Empty++;
        Reads++;
        if (ResumeThread(Threads[Index]) == (DWORD)-1)
            Failed++;
    }
    ok(Reads != 0 && Failed == 0, "%lu reads, %lu calls failed\n", Reads, Failed);
    ok(Empty == 0, "%lu of %lu reads returned an empty record\n", Empty, Reads);

    StopCalling = TRUE;
    if (Count != 0)
        ok(WaitForMultipleObjects(Count, Threads, TRUE, 10000) == WAIT_OBJECT_0, "the calling threads did not end\n");
    while (Count != 0)
        CloseHandle(Threads[--Count]);
}

START_TEST(NtGetContextThread)
{
    SYSTEM_INFO Info;
    HANDLE Workers[8];
    DWORD Count, Index, Result, ExitCode;

    GetSystemInfo(&Info);
    Count = min(max(Info.dwNumberOfProcessors, 2), ARRAYSIZE(Workers));
    for (Index = 0; Index < Count; Index++)
    {
        Workers[Index] = CreateThread(NULL, 0, ReadWhileEnding, NULL, 0, NULL);
        ok(Workers[Index] != NULL, "CreateThread failed: %lu\n", GetLastError());
        if (!Workers[Index])
            return;
    }
    Result = WaitForMultipleObjects(Count, Workers, TRUE, 120000);
    ok(Result < WAIT_OBJECT_0 + Count, "reading the registers of ending threads hung: %lu\n", Result);
    for (Index = 0; Index < Count; Index++)
    {
        ExitCode = 0xFFFFFFFF;
        GetExitCodeThread(Workers[Index], &ExitCode);
        ok(ExitCode == 0, "worker %lu ended with %lu\n", Index, ExitCode);
        CloseHandle(Workers[Index]);
    }
    ok(Readers != 0, "no register read succeeded\n");

    Test_ThreadsInServices();
}
