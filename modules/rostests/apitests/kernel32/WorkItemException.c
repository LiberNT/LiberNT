/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that an unhandled exception in a work item callback ends the process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define CHILD_SURVIVED 7
#define CHILD_SETUP_FAILED 8

static
DWORD
WINAPI
FaultingWorkItem(
    _In_ PVOID Parameter)
{
    *(volatile LONG *)Parameter = 1;
    return 0;
}

static
VOID
WINAPI
FaultingCompletion(
    _In_ DWORD Error,
    _In_ DWORD Transferred,
    _In_ LPOVERLAPPED Overlapped)
{
    UNREFERENCED_PARAMETER(Error);
    UNREFERENCED_PARAMETER(Transferred);
    UNREFERENCED_PARAMETER(Overlapped);
    *(volatile LONG *)NULL = 1;
}

static
int
QueueFaultingCompletion(VOID)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    static OVERLAPPED Overlapped;
    static const char Data[] = "x";
    HANDLE File;

    if (!GetTempPathW(ARRAYSIZE(Directory), Directory) || !GetTempFileNameW(Directory, L"wie", 0, Path))
        return CHILD_SETUP_FAILED;
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                       FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return CHILD_SETUP_FAILED;
    if (!BindIoCompletionCallback(File, FaultingCompletion, 0))
        return CHILD_SETUP_FAILED;
    if (!WriteFile(File, Data, 1, NULL, &Overlapped) && GetLastError() != ERROR_IO_PENDING)
        return CHILD_SETUP_FAILED;
    return 0;
}

static
int
RunChild(
    _In_ const char *Mode)
{
    HANDLE Never;
    int Result = 0;

    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    Never = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Never)
        return CHILD_SETUP_FAILED;

    if (!strcmp(Mode, "default"))
        Result = QueueUserWorkItem(FaultingWorkItem, NULL, WT_EXECUTEDEFAULT) ? 0 : CHILD_SETUP_FAILED;
    else if (!strcmp(Mode, "long"))
        Result = QueueUserWorkItem(FaultingWorkItem, NULL, WT_EXECUTELONGFUNCTION) ? 0 : CHILD_SETUP_FAILED;
    else if (!strcmp(Mode, "io"))
        Result = QueueUserWorkItem(FaultingWorkItem, NULL, WT_EXECUTEINIOTHREAD) ? 0 : CHILD_SETUP_FAILED;
    else if (!strcmp(Mode, "completion"))
        Result = QueueFaultingCompletion();
    else
        Result = CHILD_SETUP_FAILED;
    if (Result)
        return Result;

    WaitForSingleObject(Never, 2000);
    return CHILD_SURVIVED;
}

static
VOID
TestMode(
    _In_ PCWSTR Application,
    _In_ PCWSTR Mode)
{
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR CommandLine[MAX_PATH + 64];
    DWORD ExitCode = MAXULONG, Wait;

    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" WorkItemException child %s", Application, Mode);
    if (!CreateProcessW(Application, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &ProcessInfo))
    {
        ok(0, "[%ls] CreateProcessW failed with %lu\n", Mode, GetLastError());
        return;
    }
    Wait = WaitForSingleObject(ProcessInfo.hProcess, 5000);
    ok(Wait == WAIT_OBJECT_0, "[%ls] wait returned %lu\n", Mode, Wait);
    if (Wait != WAIT_OBJECT_0)
        TerminateProcess(ProcessInfo.hProcess, MAXULONG);
    GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
    ok(ExitCode == (DWORD)STATUS_ACCESS_VIOLATION, "[%ls] child exit code 0x%lx\n", Mode, ExitCode);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}

START_TEST(WorkItemException)
{
    WCHAR Application[MAX_PATH];
    char **Arguments;
    int ArgumentCount;

    ArgumentCount = winetest_get_mainargs(&Arguments);
    if (ArgumentCount >= 4 && !strcmp(Arguments[2], "child"))
        TerminateProcess(GetCurrentProcess(), RunChild(Arguments[3]));

    if (!GetModuleFileNameW(NULL, Application, ARRAYSIZE(Application)))
    {
        ok(0, "GetModuleFileNameW failed with %lu\n", GetLastError());
        return;
    }

    TestMode(Application, L"default");
    TestMode(Application, L"long");
    TestMode(Application, L"io");
    TestMode(Application, L"completion");
}
