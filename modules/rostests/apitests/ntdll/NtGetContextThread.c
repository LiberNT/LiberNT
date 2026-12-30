/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test reading the registers of threads while they end
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

#define EXITING_THREADS 4000
#define WORKER_MILLISECONDS 30000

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
    ULONG Index, Reads = 0, Empty = 0, Failed = 0;
    ULONG_PTR Pc, Sp;
    CONTEXT Registers;
    DWORD Start;

    StopCalling = FALSE;
    for (Index = 0; Index < CALLING_THREADS; Index++)
    {
        Threads[Index] = CreateThread(NULL, 0, CallServices, NULL, 0, NULL);
        ok(Threads[Index] != NULL, "CreateThread failed: %lu\n", GetLastError());
        if (!Threads[Index])
        {
            StopCalling = TRUE;
            WaitForMultipleObjects(Index, Threads, TRUE, 10000);
            return;
        }
    }
    Sleep(100);

    Start = GetTickCount();
    for (Index = 0; GetTickCount() - Start < CALLING_MILLISECONDS; Index = (Index + 1) % CALLING_THREADS)
    {
        ZeroMemory(&Registers, sizeof(Registers));
        Registers.ContextFlags = CONTEXT_CONTROL;
        SuspendThread(Threads[Index]);
        if (NT_SUCCESS(NtGetContextThread(Threads[Index], &Registers)))
        {
#if defined(_M_ARM64)
            Pc = Registers.Pc;
            Sp = Registers.Sp;
#elif defined(_M_AMD64)
            Pc = Registers.Rip;
            Sp = Registers.Rsp;
#else
            Pc = Registers.Eip;
            Sp = Registers.Esp;
#endif
            Reads++;
            if (Pc == 0 || Sp == 0)
                Empty++;
        }
        else
        {
            Failed++;
        }
        ResumeThread(Threads[Index]);
    }

    StopCalling = TRUE;
    ok(WaitForMultipleObjects(CALLING_THREADS, Threads, TRUE, 10000) == WAIT_OBJECT_0, "the calling threads did not end\n");
    ok(Reads != 0 && Failed == 0, "%lu reads, %lu failed\n", Reads, Failed);
    ok(Empty == 0, "%lu of %lu reads returned an empty record\n", Empty, Reads);
    for (Index = 0; Index < CALLING_THREADS; Index++)
        CloseHandle(Threads[Index]);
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
