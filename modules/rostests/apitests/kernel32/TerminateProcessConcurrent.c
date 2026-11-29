/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a process terminated by itself and another process at once is released
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define CHILD_THREADS 8
#define ITERATIONS 150

typedef struct _ENDED_CHILD
{
    DWORD ProcessId;
    FILETIME CreationTime;
} ENDED_CHILD;

static volatile LONG StartedThreads;

static DWORD WINAPI IdleThread(LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    InterlockedIncrement(&StartedThreads);
    Sleep(INFINITE);
    return 0;
}

static VOID RunChild(PCSTR EventString, PCSTR SpinString)
{
    HANDLE Event;
    ULONG Spin;
    ULONG Index;
    volatile ULONG Counter = 0;

    if (sscanf(EventString, "%p", &Event) != 1)
        ExitProcess(2);
    Spin = strtoul(SpinString, NULL, 10);
    for (Index = 0; Index < CHILD_THREADS; Index++)
        CloseHandle(CreateThread(NULL, 0, IdleThread, NULL, 0, NULL));
    while (StartedThreads < CHILD_THREADS)
        Sleep(1);
    SetEvent(Event);
    for (Index = 0; Index < Spin; Index++)
        Counter++;
    TerminateProcess(GetCurrentProcess(), 7);
    ExitProcess(3);
}

static BOOL IsProcessReferenced(const ENDED_CHILD *Child)
{
    FILETIME Creation, Exit, Kernel, User;
    HANDLE Process;
    BOOL Same = FALSE;

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Child->ProcessId);
    if (!Process)
        return FALSE;
    if (GetProcessTimes(Process, &Creation, &Exit, &Kernel, &User))
        Same = CompareFileTime(&Creation, &Child->CreationTime) == 0;
    CloseHandle(Process);
    return Same;
}

START_TEST(TerminateProcessConcurrent)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    static ENDED_CHILD Children[ITERATIONS];
    FILETIME Exit, Kernel, User;
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR CommandLine[MAX_PATH + 64];
    ULONG Started = 0;
    ULONG Referenced = 0;
    ULONG Index;
    ULONG Waited;
    HANDLE Event;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 5 && !strcmp(Argv[2], "child"))
        RunChild(Argv[3], Argv[4]);

    Event = CreateEventA(&Attributes, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEventA failed with %lu\n", GetLastError());
    if (!Event)
        return;

    for (Index = 0; Index < ITERATIONS; Index++)
    {
        snprintf(CommandLine, sizeof(CommandLine), "\"%s\" TerminateProcessConcurrent child %p %lu", Argv[0], Event, (Index * 37) % 4000);
        if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
        {
            ok(FALSE, "CreateProcessA failed with %lu\n", GetLastError());
            break;
        }
        if (WaitForSingleObject(Event, 10000) == WAIT_OBJECT_0)
            TerminateProcess(Process.hProcess, 9);
        else
            ok(FALSE, "Child %lu did not start\n", Index);
        ok(WaitForSingleObject(Process.hProcess, 10000) == WAIT_OBJECT_0, "Child %lu did not end\n", Index);
        Children[Started].ProcessId = Process.dwProcessId;
        GetProcessTimes(Process.hProcess, &Children[Started].CreationTime, &Exit, &Kernel, &User);
        Started++;
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CloseHandle(Event);

    for (Waited = 0; Waited <= 5000; Waited += 250)
    {
        Referenced = 0;
        for (Index = 0; Index < Started; Index++)
        {
            if (IsProcessReferenced(&Children[Index]))
                Referenced++;
        }
        if (!Referenced)
            break;
        Sleep(250);
    }
    trace("children=%lu still referenced=%lu after %lu ms\n", Started, Referenced, Waited);
    ok(Referenced == 0, "%lu of %lu ended children are still referenced\n", Referenced, Started);
}
