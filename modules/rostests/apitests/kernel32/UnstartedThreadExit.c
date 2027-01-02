/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that nobody keeps an ended process whose thread was ended before it ever ran
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/obfuncs.h>

#define OTHERS 32
#define STUCK_TIMEOUT 120000

static DWORD WINAPI
Idle(PVOID Parameter)
{
    return 0;
}

static ULONG
Handles(_In_ HANDLE Object)
{
    OBJECT_BASIC_INFORMATION Information;
    NTSTATUS Status = NtQueryObject(Object, ObjectBasicInformation, &Information, sizeof(Information), NULL);

    ok(Status == STATUS_SUCCESS, "Status 0x%08lx\n", Status);
    return NT_SUCCESS(Status) ? Information.HandleCount : 0;
}

static VOID
Child(_In_ ULONG Unstarted, _In_ BOOL End, _In_ PCSTR Ready)
{
    HANDLE Thread;

    while (Unstarted--)
    {
        Thread = CreateThread(NULL, 0, Idle, NULL, CREATE_SUSPENDED, NULL);
        if (!Thread) ExitProcess(1);
        if (End && (!TerminateThread(Thread, 0) || WaitForSingleObject(Thread, INFINITE) != WAIT_OBJECT_0))
            ExitProcess(2);
    }
    if (!SetEvent((HANDLE)(ULONG_PTR)strtoul(Ready, NULL, 16))) ExitProcess(3);
    Sleep(INFINITE);
}

static BOOL
Kill(_In_ HANDLE Process)
{
    DWORD Result;

    ok(TerminateProcess(Process, 7), "Error %lu\n", GetLastError());
    Result = WaitForSingleObject(Process, STUCK_TIMEOUT);
    ok(Result == WAIT_OBJECT_0, "Result %lu, error %lu\n", Result, GetLastError());
    return Result == WAIT_OBJECT_0;
}

/* a program that waits, with this many threads that never ran */
static HANDLE
Start(_In_ PCSTR Self, _In_ ULONG Unstarted, _In_ BOOL End)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR CommandLine[MAX_PATH + 64];
    HANDLE Wait[2];
    DWORD Result, Error, ExitCode = 0;

    Wait[0] = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    ok(Wait[0] != NULL, "Error %lu\n", GetLastError());
    if (!Wait[0]) return NULL;
    StringCchPrintfA(CommandLine, _countof(CommandLine), "\"%s\" UnstartedThreadExit child %lu %d %lx", Self, Unstarted, End,
                     HandleToUlong(Wait[0]));
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "Error %lu\n", GetLastError());
        CloseHandle(Wait[0]);
        return NULL;
    }
    CloseHandle(Process.hThread);
    Wait[1] = Process.hProcess;
    Result = WaitForMultipleObjects(2, Wait, FALSE, STUCK_TIMEOUT);
    Error = GetLastError();
    CloseHandle(Wait[0]);
    if (Result == WAIT_OBJECT_0) return Process.hProcess;

    if (Result == WAIT_OBJECT_0 + 1)
    {
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(FALSE, "The program ended with %lu before it was ready\n", ExitCode);
    }
    else
    {
        ok(FALSE, "The program is not ready, result %lu, error %lu\n", Result, Error);
        Kill(Process.hProcess);
    }
    CloseHandle(Process.hProcess);
    return NULL;
}

/* a program without such threads, which everyone has to let go of */
static BOOL
Control(_In_ PCSTR Self)
{
    HANDLE Process = Start(Self, 0, FALSE);
    ULONG Count = 0;
    DWORD Begin;

    if (!Process) return FALSE;
    if (Kill(Process))
    {
        Begin = GetTickCount();
        while ((Count = Handles(Process)) > 1 && GetTickCount() - Begin < STUCK_TIMEOUT)
            SwitchToThread();
        ok(Count == 1, "%lu handles to the ended control program\n", Count);
    }
    CloseHandle(Process);
    return Count == 1;
}

/* the subsystem hears of an end some time later, so other programs that end after this one give the order of events */
static BOOL
HandlesAfterOthers(_In_ PCSTR Self, _In_ HANDLE Process, _Out_ PULONG Count)
{
    ULONG i;

    for (i = 0; (*Count = Handles(Process)) > 1 && i < OTHERS; i++)
    {
        if (!Control(Self)) return FALSE;
    }
    return TRUE;
}

START_TEST(UnstartedThreadExit)
{
    static const struct { ULONG Unstarted; BOOL End; } Tests[] = { { 0, FALSE }, { 1, TRUE }, { 3, TRUE }, { 1, FALSE }, { 3, FALSE } };
    CHAR Self[MAX_PATH];
    HANDLE Living, Process;
    char **Arguments;
    ULONG i, Count;
    BOOL Valid = TRUE;

    if (winetest_get_mainargs(&Arguments) >= 6 && !strcmp(Arguments[2], "child"))
    {
        Child(strtoul(Arguments[3], NULL, 10), atoi(Arguments[4]), Arguments[5]);
        return;
    }
    GetModuleFileNameA(NULL, Self, _countof(Self));

    Living = Start(Self, 1, TRUE);
    if (!Living) return;
    for (i = 0; i < _countof(Tests); i++)
    {
        Process = Start(Self, Tests[i].Unstarted, Tests[i].End);
        Valid = Process != NULL;
        if (!Valid) break;
        ok(Handles(Process) > 1, "%lu: nobody else knows the living process\n", i);
        Valid = Kill(Process) && HandlesAfterOthers(Self, Process, &Count);
        if (Valid) ok(Count == 1, "%lu: %lu handles to the ended process\n", i, Count);
        CloseHandle(Process);
        if (!Valid) break;
    }

    ok(WaitForSingleObject(Living, 0) == WAIT_TIMEOUT, "The other process ended\n");
    ok(Handles(Living) > 1, "Nobody else knows the other process any more\n");
    if (Kill(Living) && Valid && HandlesAfterOthers(Self, Living, &Count))
        ok(Count == 1, "%lu handles to the other process\n", Count);
    CloseHandle(Living);
}
