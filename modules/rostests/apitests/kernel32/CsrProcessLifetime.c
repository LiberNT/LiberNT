/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a process keeps its subsystem state until its last thread has ended
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define SHUTDOWN_LEVEL 0x2A5
#define TIMEOUT 10000

typedef NTSTATUS (NTAPI *PRTL_CREATE_USER_THREAD)(HANDLE, PSECURITY_DESCRIPTOR, BOOLEAN, ULONG, SIZE_T, SIZE_T,
                                                  PTHREAD_START_ROUTINE, PVOID, PHANDLE, PCLIENT_ID);

static DWORD WINAPI NativeThread(LPVOID MainThread)
{
    DWORD Level = 0;
    DWORD Flags;

    if (WaitForSingleObject(MainThread, TIMEOUT) != WAIT_OBJECT_0)
        ExitProcess(1);
    /* The subsystem hears of the main thread's end some time later */
    Sleep(500);
    if (!GetProcessShutdownParameters(&Level, &Flags))
        ExitProcess(2);
    ExitProcess(Level == SHUTDOWN_LEVEL ? 0 : 3);
    return 0;
}

static VOID Child(VOID)
{
    PRTL_CREATE_USER_THREAD pRtlCreateUserThread;
    HANDLE MainThread;
    HANDLE Thread;

    pRtlCreateUserThread = (PRTL_CREATE_USER_THREAD)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlCreateUserThread");
    if (!pRtlCreateUserThread || !SetProcessShutdownParameters(SHUTDOWN_LEVEL, 0) ||
        !DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &MainThread, SYNCHRONIZE, FALSE, 0))
    {
        ExitProcess(4);
    }
    /* Unlike CreateThread, this does not tell the subsystem about the thread */
    if (pRtlCreateUserThread(GetCurrentProcess(), NULL, FALSE, 0, 0, 0, NativeThread, MainThread, &Thread, NULL) < 0)
        ExitProcess(5);
    ExitThread(0);
}

static BOOL IsProcessReferenced(DWORD ProcessId, const FILETIME *CreationTime)
{
    FILETIME Creation, Exit, Kernel, User;
    HANDLE Process;
    BOOL Same = FALSE;

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    if (!Process)
        return FALSE;
    if (GetProcessTimes(Process, &Creation, &Exit, &Kernel, &User))
        Same = CompareFileTime(&Creation, CreationTime) == 0;
    CloseHandle(Process);
    return Same;
}

START_TEST(CsrProcessLifetime)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    FILETIME Creation, Exit, Kernel, User;
    CHAR CommandLine[MAX_PATH + 64];
    DWORD ExitCode = MAXDWORD;
    BOOL Referenced = TRUE;
    ULONG Waited;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 3 && !strcmp(Argv[2], "child"))
        Child();

    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" CsrProcessLifetime child", Argv[0]);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessA failed with %lu\n", GetLastError());
        return;
    }
    CloseHandle(Process.hThread);

    ok(WaitForSingleObject(Process.hProcess, TIMEOUT) == WAIT_OBJECT_0, "The child did not end\n");
    ok(GetExitCodeProcess(Process.hProcess, &ExitCode), "GetExitCodeProcess failed with %lu\n", GetLastError());
    ok(ExitCode == 0, "The thread that outlived the main thread ended with %lu\n", ExitCode);
    ok(GetProcessTimes(Process.hProcess, &Creation, &Exit, &Kernel, &User), "GetProcessTimes failed with %lu\n", GetLastError());
    TerminateProcess(Process.hProcess, 0);
    CloseHandle(Process.hProcess);

    for (Waited = 0; Waited < TIMEOUT && Referenced; Waited += 100)
    {
        Referenced = IsProcessReferenced(Process.dwProcessId, &Creation);
        if (Referenced)
            Sleep(100);
    }
    ok(!Referenced, "The ended child is still referenced after %lu ms\n", Waited);
}
