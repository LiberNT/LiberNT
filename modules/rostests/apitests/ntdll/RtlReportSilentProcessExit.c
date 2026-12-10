/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for RtlReportSilentProcessExit
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *PFN_RTL_REPORT_SILENT_PROCESS_EXIT)(HANDLE, NTSTATUS);

START_TEST(RtlReportSilentProcessExit)
{
    PFN_RTL_REPORT_SILENT_PROCESS_EXIT pRtlReportSilentProcessExit;
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR CommandLine[MAX_PATH + 32];
    HANDLE Event, Synchronize;
    NTSTATUS Status;
    UINT Length;

    pRtlReportSilentProcessExit = (PFN_RTL_REPORT_SILENT_PROCESS_EXIT)
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlReportSilentProcessExit");
    ok(pRtlReportSilentProcessExit != NULL, "ntdll does not export RtlReportSilentProcessExit\n");
    if (!pRtlReportSilentProcessExit)
        return;

    Status = pRtlReportSilentProcessExit(NtCurrentProcess(), STATUS_SUCCESS);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Status = pRtlReportSilentProcessExit(NtCurrentProcess(), STATUS_ACCESS_VIOLATION);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Status = pRtlReportSilentProcessExit(NULL, STATUS_SUCCESS);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    Status = pRtlReportSilentProcessExit((HANDLE)(ULONG_PTR)0xDEAC, STATUS_SUCCESS);
    ok_ntstatus(Status, STATUS_INVALID_HANDLE);
    Status = pRtlReportSilentProcessExit(NtCurrentThread(), STATUS_SUCCESS);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEventW failed, error %lu\n", GetLastError());
    if (Event)
    {
        Status = pRtlReportSilentProcessExit(Event, STATUS_SUCCESS);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
        CloseHandle(Event);
    }

    Length = GetSystemDirectoryW(CommandLine, MAX_PATH);
    ok(Length != 0 && Length < MAX_PATH, "GetSystemDirectoryW returned %u\n", Length);
    if (Length == 0 || Length >= MAX_PATH)
        return;
    StringCchCatW(CommandLine, ARRAYSIZE(CommandLine), L"\\cmd.exe /c exit 7");
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(0, "CreateProcessW failed, error %lu\n", GetLastError());
        return;
    }

    /* Reporting never ends the process: the caller terminates it itself */
    Status = pRtlReportSilentProcessExit(ProcessInfo.hProcess, 7);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(WaitForSingleObject(ProcessInfo.hProcess, 0), WAIT_TIMEOUT);

    ok(DuplicateHandle(GetCurrentProcess(), ProcessInfo.hProcess, GetCurrentProcess(), &Synchronize,
                       SYNCHRONIZE, FALSE, 0),
       "DuplicateHandle failed, error %lu\n", GetLastError());
    Status = pRtlReportSilentProcessExit(Synchronize, 7);
    ok_ntstatus(Status, STATUS_SUCCESS);
    CloseHandle(Synchronize);

    Status = pRtlReportSilentProcessExit(ProcessInfo.hThread, 7);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);

    ok(TerminateProcess(ProcessInfo.hProcess, 7), "TerminateProcess failed, error %lu\n", GetLastError());
    ok_long(WaitForSingleObject(ProcessInfo.hProcess, 5000), WAIT_OBJECT_0);
    Status = pRtlReportSilentProcessExit(ProcessInfo.hProcess, 7);
    ok_ntstatus(Status, STATUS_SUCCESS);

    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}
