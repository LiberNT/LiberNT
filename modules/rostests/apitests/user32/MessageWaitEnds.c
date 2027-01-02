/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A wait for messages ends with its program and lets user APCs in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/extypes.h>
#include <ndk/exfuncs.h>
#include <ndk/rtlfuncs.h>

typedef enum _WAIT_KIND
{
    WaitGetMessage,
    WaitWaitMessage,
    WaitAnyMessage,
    WaitAnyWithHandle,
    WaitAllWithHandle,
    WaitAlertable,
    WaitInputAvailable,
} WAIT_KIND;

static const char *const Names[] =
{
    "GetMessage", "WaitMessage", "MsgWait", "MsgWait with a handle", "MsgWait for all", "alertable MsgWait",
    "MsgWait for available input",
};

typedef struct _APC_THREAD
{
    HANDLE Ready;
    DWORD Flags;
    DWORD Result;
    BOOL ApcRan;
} APC_THREAD;

static APC_THREAD ApcThread;

static int
RunChild(WAIT_KIND Kind, HANDLE Ready)
{
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    HWND Window = CreateWindowExW(0, L"Static", NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    MSG Msg;

    if (!Event || !Window)
        return 1;
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    SetEvent(Ready);
    for (;;)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        switch (Kind)
        {
            case WaitGetMessage:
                GetMessageW(&Msg, NULL, 0, 0);
                break;
            case WaitWaitMessage:
                WaitMessage();
                break;
            case WaitAnyMessage:
                MsgWaitForMultipleObjects(0, NULL, FALSE, INFINITE, QS_ALLINPUT);
                break;
            case WaitAnyWithHandle:
                MsgWaitForMultipleObjects(1, &Event, FALSE, INFINITE, QS_ALLINPUT);
                break;
            case WaitAllWithHandle:
                MsgWaitForMultipleObjects(1, &Event, TRUE, INFINITE, QS_ALLINPUT);
                break;
            case WaitAlertable:
                MsgWaitForMultipleObjectsEx(1, &Event, INFINITE, QS_ALLINPUT, MWMO_ALERTABLE);
                break;
            case WaitInputAvailable:
                MsgWaitForMultipleObjectsEx(1, &Event, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                break;
        }
    }
}

/* Returns once the thread is in a wait that it entered for user mode */
static BOOL
UntilWaiting(DWORD ProcessId, DWORD ThreadId)
{
    PSYSTEM_PROCESS_INFORMATION Process;
    ULONG Size = 0x100000, Offset, i;
    BOOL InWait = FALSE, Found = TRUE;
    PUCHAR Buffer = HeapAlloc(GetProcessHeap(), 0, Size);

    while (Buffer && Found && !InWait)
    {
        if (!NT_SUCCESS(NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL)))
            break;
        Found = FALSE;
        Offset = 0;
        do
        {
            Process = (PSYSTEM_PROCESS_INFORMATION)(Buffer + Offset);
            if (HandleToUlong(Process->UniqueProcessId) == ProcessId)
            {
                PSYSTEM_THREAD_INFORMATION Threads = (PSYSTEM_THREAD_INFORMATION)(Process + 1);

                for (i = 0; i < Process->NumberOfThreads; i++)
                {
                    if (HandleToUlong(Threads[i].ClientId.UniqueThread) != ThreadId)
                        continue;
                    Found = TRUE;
                    InWait = Threads[i].ThreadState == Waiting &&
                              (Threads[i].WaitReason == UserRequest || Threads[i].WaitReason == WrUserRequest);
                }
                break;
            }
            Offset += Process->NextEntryOffset;
        } while (Process->NextEntryOffset);
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    return InWait;
}

static void
TestKilled(PCWSTR Program, WAIT_KIND Kind)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR Command[MAX_PATH + 60];
    HANDLE Ready;
    DWORD Code = 0;

    Ready = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    wsprintfW(Command, L"\"%s\" MessageWaitEnds %d %lu", Program, Kind, HandleToUlong(Ready));
    if (!CreateProcessW(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "%s: CreateProcess failed, error %lu\n", Names[Kind], GetLastError());
        return;
    }
    WaitForSingleObject(Ready, INFINITE);
    ok(UntilWaiting(Process.dwProcessId, Process.dwThreadId), "%s: the program does not wait\n", Names[Kind]);
    ok(TerminateProcess(Process.hProcess, 77), "%s: TerminateProcess failed, error %lu\n", Names[Kind], GetLastError());
    ok(WaitForSingleObject(Process.hProcess, INFINITE) == WAIT_OBJECT_0, "%s: the program did not end\n", Names[Kind]);
    ok(GetExitCodeProcess(Process.hProcess, &Code) && Code == 77, "%s: exit code %lu\n", Names[Kind], Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CloseHandle(Ready);
}

static VOID CALLBACK
ApcRoutine(ULONG_PTR Parameter)
{
    ApcThread.ApcRan = TRUE;
}

static DWORD WINAPI
AlertableThread(PVOID Parameter)
{
    MSG Msg;

    PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE);
    SetEvent(ApcThread.Ready);
    ApcThread.Result = MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, ApcThread.Flags);
    return 0;
}

static void
TestApc(DWORD Flags, DWORD Expected, BOOL ExpectedRan)
{
    HANDLE Thread;
    DWORD ThreadId;

    ZeroMemory(&ApcThread, sizeof(ApcThread));
    ApcThread.Flags = Flags;
    ApcThread.Result = 0xDEAD;
    ApcThread.Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, AlertableThread, NULL, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (!Thread)
        return;
    WaitForSingleObject(ApcThread.Ready, INFINITE);
    ok(QueueUserAPC(ApcRoutine, Thread, 0) != 0, "QueueUserAPC failed, error %lu\n", GetLastError());
    if (!(Flags & MWMO_ALERTABLE))
        ok(PostThreadMessageW(ThreadId, WM_NULL, 0, 0), "PostThreadMessage failed, error %lu\n", GetLastError());
    WaitForSingleObject(Thread, INFINITE);
    ok(ApcThread.Result == Expected, "flags %lx: result %lx, expected %lx\n", Flags, ApcThread.Result, Expected);
    ok(ApcThread.ApcRan == ExpectedRan, "flags %lx: the APC ran %d\n", Flags, ApcThread.ApcRan);
    CloseHandle(Thread);
    CloseHandle(ApcThread.Ready);
}

START_TEST(MessageWaitEnds)
{
    WCHAR Program[MAX_PATH];
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    int Kind;

    if (Count >= 4)
        ExitProcess(RunChild((WAIT_KIND)atoi(Arguments[2]), UlongToHandle(strtoul(Arguments[3], NULL, 10))));

    GetModuleFileNameW(NULL, Program, _countof(Program));
    for (Kind = WaitGetMessage; Kind <= WaitInputAvailable; Kind++)
        TestKilled(Program, (WAIT_KIND)Kind);

    TestApc(MWMO_ALERTABLE, WAIT_IO_COMPLETION, TRUE);
    TestApc(MWMO_ALERTABLE | MWMO_INPUTAVAILABLE, WAIT_IO_COMPLETION, TRUE);
    TestApc(0, WAIT_OBJECT_0, FALSE);
}
