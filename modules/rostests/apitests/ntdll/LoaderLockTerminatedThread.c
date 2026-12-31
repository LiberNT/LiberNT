/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the loader after a thread that waited for it was terminated
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef VOID (CALLBACK *PNOTIFICATION)(ULONG Reason, PVOID Data, PVOID Context);
typedef NTSTATUS (NTAPI *PREGISTER)(ULONG Flags, PNOTIFICATION Function, PVOID Context, PVOID *Cookie);
typedef NTSTATUS (NTAPI *PUNREGISTER)(PVOID Cookie);

static HANDLE Stop, Exiting, Threads[2];
static HMODULE Module;
static DWORD CallbackThread;
static ULONG TerminatedCount;

static DWORD WINAPI EmptyThread(PVOID Parameter)
{
    return 0;
}

static DWORD WINAPI ExitingThread(PVOID Parameter)
{
    SetEvent(Exiting);
    WaitForSingleObject(Stop, INFINITE);
    return 0;
}

static VOID CALLBACK Notification(ULONG Reason, PVOID Data, PVOID Context)
{
    DWORD Wait;
    ULONG i;

    if (GetCurrentThreadId() != CallbackThread || TerminatedCount)
        return;

    SetEvent(Stop);
    for (i = 0; i < 2; i++)
    {
        if (!Threads[i])
            Threads[i] = CreateThread(NULL, 0, EmptyThread, NULL, 0, NULL);
        ok(Threads[i] != NULL, "Thread %lu: CreateThread: %lu\n", i, GetLastError());
        if (!Threads[i])
            return;

        Wait = WaitForSingleObject(Threads[i], 300);
        ok(Wait == WAIT_TIMEOUT, "Thread %lu: did not wait for the loader: %lu\n", i, Wait);
        ok(TerminateThread(Threads[i], 0), "Thread %lu: TerminateThread: %lu\n", i, GetLastError());
        Wait = WaitForSingleObject(Threads[i], 3000);
        ok(Wait == WAIT_OBJECT_0, "Thread %lu: still runs: %lu\n", i, Wait);
        TerminatedCount++;
    }
}

static DWORD WINAPI LoadThread(PVOID Parameter)
{
    CallbackThread = GetCurrentThreadId();
    Module = LoadLibraryW(L"version.dll");
    return Module != NULL;
}

static DWORD WINAPI FreeThread(PVOID Parameter)
{
    CallbackThread = GetCurrentThreadId();
    return FreeLibrary(Module);
}

static BOOL TestCall(PCSTR Name, LPTHREAD_START_ROUTINE Function)
{
    HANDLE Thread;
    DWORD Wait, Result = 0;
    BOOL Success = FALSE;
    NTSTATUS Status;
    PREGISTER Register = (PREGISTER)GetProcAddress(GetModuleHandleW(L"ntdll"), "LdrRegisterDllNotification");
    PUNREGISTER Unregister = (PUNREGISTER)GetProcAddress(GetModuleHandleW(L"ntdll"), "LdrUnregisterDllNotification");
    PVOID Cookie = NULL;
    ULONG i;

    ok(Register && Unregister, "%s: No loader notifications\n", Name);
    if (!Register || !Unregister)
        return FALSE;

    TerminatedCount = 0;
    Threads[0] = Threads[1] = NULL;
    Stop = CreateEventW(NULL, FALSE, FALSE, NULL);
    Exiting = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Stop && Exiting, "%s: CreateEventW: %lu\n", Name, GetLastError());
    if (!Stop || !Exiting)
        goto Cleanup;
    Threads[0] = CreateThread(NULL, 0, ExitingThread, NULL, 0, NULL);
    ok(Threads[0] != NULL, "%s: CreateThread: %lu\n", Name, GetLastError());
    if (!Threads[0])
        goto Cleanup;
    Wait = WaitForSingleObject(Exiting, 10000);
    ok(Wait == WAIT_OBJECT_0, "%s: The first thread does not start: %lu\n", Name, Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Cleanup;
    Status = Register(0, Notification, NULL, &Cookie);
    ok(Status == STATUS_SUCCESS, "%s: LdrRegisterDllNotification: %lx\n", Name, Status);
    if (Status != STATUS_SUCCESS)
        goto Cleanup;

    Thread = CreateThread(NULL, 0, Function, NULL, 0, NULL);
    ok(Thread != NULL, "%s: CreateThread: %lu\n", Name, GetLastError());
    if (!Thread)
        goto Cleanup;
    Wait = WaitForSingleObject(Thread, 10000);
    ok(TerminatedCount == 2, "%s: %lu threads terminated\n", Name, TerminatedCount);
    ok(Wait == WAIT_OBJECT_0, "%s: does not return\n", Name);
    if (Wait != WAIT_OBJECT_0)
        return FALSE;

    GetExitCodeThread(Thread, &Result);
    ok(Result == TRUE, "%s: failed\n", Name);
    CloseHandle(Thread);
    Success = Result;

    for (i = 0; i < 4; i++)
    {
        Thread = CreateThread(NULL, 0, EmptyThread, NULL, 0, NULL);
        ok(Thread != NULL, "%s: New thread %lu: CreateThread: %lu\n", Name, i, GetLastError());
        if (!Thread)
        {
            Success = FALSE;
            break;
        }
        Wait = WaitForSingleObject(Thread, 3000);
        ok(Wait == WAIT_OBJECT_0, "%s: New thread %lu does not end\n", Name, i);
        if (Wait != WAIT_OBJECT_0)
            Success = FALSE;
        CloseHandle(Thread);
    }

Cleanup:
    if (Cookie)
        Unregister(Cookie);
    if (Stop)
        SetEvent(Stop);
    for (i = 0; i < 2; i++)
    {
        if (!Threads[i])
            continue;
        WaitForSingleObject(Threads[i], 3000);
        CloseHandle(Threads[i]);
    }
    if (Exiting)
        CloseHandle(Exiting);
    if (Stop)
        CloseHandle(Stop);
    return Success;
}

START_TEST(LoaderLockTerminatedThread)
{
    if (GetModuleHandleW(L"version.dll"))
    {
        skip("version.dll is already loaded\n");
        return;
    }
    if (TestCall("LoadLibrary", LoadThread))
        TestCall("FreeLibrary", FreeThread);
}
