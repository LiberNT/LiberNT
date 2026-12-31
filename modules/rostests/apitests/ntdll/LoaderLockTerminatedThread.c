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

static HANDLE Stop, Exiting;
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
    HANDLE *Threads = Context;
    DWORD Wait;
    ULONG i;

    if (GetCurrentThreadId() != CallbackThread || TerminatedCount)
        return;

    SetEvent(Stop);
    for (i = 0; i < 2; i++)
    {
        if (!Threads[i])
            Threads[i] = CreateThread(NULL, 0, EmptyThread, NULL, 0, NULL);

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
    return LoadLibraryW(L"version.dll") != NULL;
}

static DWORD WINAPI FreeThread(PVOID Parameter)
{
    CallbackThread = GetCurrentThreadId();
    return FreeLibrary(GetModuleHandleW(L"version.dll"));
}

static BOOL TestCall(PCSTR Name, LPTHREAD_START_ROUTINE Function)
{
    HANDLE Threads[2] = { NULL, NULL }, Thread;
    DWORD Wait, Result = 0;
    PREGISTER Register = (PREGISTER)GetProcAddress(GetModuleHandleW(L"ntdll"), "LdrRegisterDllNotification");
    PUNREGISTER Unregister = (PUNREGISTER)GetProcAddress(GetModuleHandleW(L"ntdll"), "LdrUnregisterDllNotification");
    PVOID Cookie;
    ULONG i;

    TerminatedCount = 0;
    Stop = CreateEventW(NULL, FALSE, FALSE, NULL);
    Exiting = CreateEventW(NULL, FALSE, FALSE, NULL);
    Threads[0] = CreateThread(NULL, 0, ExitingThread, NULL, 0, NULL);
    WaitForSingleObject(Exiting, INFINITE);
    ok(Register(0, Notification, Threads, &Cookie) == 0, "%s: LdrRegisterDllNotification failed\n", Name);

    Thread = CreateThread(NULL, 0, Function, NULL, 0, NULL);
    Wait = WaitForSingleObject(Thread, 10000);
    ok(TerminatedCount == 2, "%s: %lu threads terminated\n", Name, TerminatedCount);
    ok(Wait == WAIT_OBJECT_0, "%s: does not return\n", Name);
    if (Wait != WAIT_OBJECT_0)
        return FALSE;

    GetExitCodeThread(Thread, &Result);
    ok(Result == TRUE, "%s: failed\n", Name);
    CloseHandle(Thread);
    Unregister(Cookie);

    for (i = 0; i < 4; i++)
    {
        Thread = CreateThread(NULL, 0, EmptyThread, NULL, 0, NULL);
        Wait = WaitForSingleObject(Thread, 3000);
        ok(Wait == WAIT_OBJECT_0, "%s: New thread %lu does not end\n", Name, i);
        CloseHandle(Thread);
    }

    CloseHandle(Threads[0]);
    CloseHandle(Threads[1]);
    CloseHandle(Exiting);
    CloseHandle(Stop);
    return TRUE;
}

START_TEST(LoaderLockTerminatedThread)
{
    ok(GetModuleHandleW(L"version.dll") == NULL, "version.dll is already loaded\n");
    if (TestCall("LoadLibrary", LoadThread))
        TestCall("FreeLibrary", FreeThread);
}
