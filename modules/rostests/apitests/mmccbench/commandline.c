/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the mmccbench exit status and row reporting
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <stdio.h>
#include <string.h>

static DWORD
RunBench(PCWSTR Arguments, HANDLE Job, PSTR Output, DWORD OutputSize)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Temp[MAX_PATH], Path[MAX_PATH], Command[MAX_PATH];
    LARGE_INTEGER Start;
    HANDLE File;
    DWORD Length, ExitCode, Wait = WAIT_FAILED, Result = MAXDWORD;
    BOOL Started = TRUE, Reap = TRUE;
    UINT Size;

    Output[0] = 0;
    Size = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Size || Size >= ARRAYSIZE(Temp) || !GetTempFileNameW(Temp, L"mcb", 0, Path))
        return Result;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       &Security, OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Path);
        return Result;
    }

    _snwprintf(Command, ARRAYSIZE(Command), L"mmccbench.exe %ls", Arguments);
    Command[ARRAYSIZE(Command) - 1] = 0;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Startup.hStdError = File;
    if (!CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL,
                        &Startup, &Process))
    {
        skip("Could not start mmccbench, error %lu\n", GetLastError());
        CloseHandle(File);
        return Result;
    }

    if (Job != NULL && !AssignProcessToJobObject(Job, Process.hProcess))
    {
        ok(0, "AssignProcessToJobObject failed, error %lu\n", GetLastError());
        Started = FALSE;
    }
    else if (ResumeThread(Process.hThread) == (DWORD)-1)
    {
        ok(0, "ResumeThread failed, error %lu\n", GetLastError());
        Started = FALSE;
    }
    if (!Started)
    {
        Reap = TerminateProcess(Process.hProcess, MAXDWORD);
        ok(Reap, "TerminateProcess failed, error %lu\n", GetLastError());
    }
    if (Reap)
    {
        Wait = WaitForSingleObject(Process.hProcess, INFINITE);
        ok(Wait == WAIT_OBJECT_0, "WaitForSingleObject returned %lu, error %lu\n", Wait, GetLastError());
    }
    if (Started && Wait == WAIT_OBJECT_0)
    {
        if (!GetExitCodeProcess(Process.hProcess, &ExitCode))
        {
            ok(0, "GetExitCodeProcess failed, error %lu\n", GetLastError());
        }
        else
        {
            Result = ExitCode;
            Start.QuadPart = 0;
            if (SetFilePointerEx(File, Start, NULL, FILE_BEGIN) && ReadFile(File, Output, OutputSize - 1, &Length, NULL))
                Output[Length] = 0;
        }
    }
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CloseHandle(File);
    return Result;
}

typedef enum _ROW_STATE
{
    RowMissing,
    RowMeasured,
    RowFailed
} ROW_STATE;

static ROW_STATE
FindRow(PCSTR Report, PCSTR Name)
{
    SIZE_T NameLength = strlen(Name);
    PCSTR Line, End;

    for (Line = Report; *Line; Line = End + strspn(End, "\r\n"))
    {
        End = Line + strcspn(Line, "\r\n");
        if (strncmp(Line, "MMCC ", 5) != 0 || strncmp(Line + 5, Name, NameLength) != 0 || Line[5 + NameLength] != ' ')
            continue;
        for (Line += 5 + NameLength; Line < End; Line++)
        {
            if (!strncmp(Line, " ERROR ", 7))
                return RowFailed;
        }
        return RowMeasured;
    }
    return RowMissing;
}

static CHAR Report[64 * 1024];

START_TEST(exitcode)
{
    DWORD Result;

    Result = RunBench(L"-suite net -only net_luid_to_index -ms 1", NULL, Report, sizeof(Report));
    ok(Result == 0, "A measured row returned %lu\n", Result);
    ok(FindRow(Report, "net_luid_to_index") == RowMeasured, "net_luid_to_index was not measured:\n%s\n", Report);

    Result = RunBench(L"-suite net -only net_getaddrinfo_host -host invalid.invalid -ms 1", NULL, Report,
                      sizeof(Report));
    ok(Result == 1, "A failed row returned %lu\n", Result);
    ok(FindRow(Report, "net_getaddrinfo_host") == RowFailed, "net_getaddrinfo_host did not fail:\n%s\n", Report);
}

START_TEST(wsfixture)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = { { { { 0 } } } };
    HANDLE Job;
    DWORD Result;

    Job = CreateJobObjectW(NULL, NULL);
    ok(Job != NULL, "CreateJobObjectW failed, error %lu\n", GetLastError());
    if (Job == NULL)
        return;
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    Limits.ProcessMemoryLimit = 128 * 1024 * 1024;
    if (!SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)))
    {
        ok(0, "SetInformationJobObject failed, error %lu\n", GetLastError());
        CloseHandle(Job);
        return;
    }

    Result = RunBench(L"-only mm -ms 1", Job, Report, sizeof(Report));
    ok(Result == 1, "A failed working set fixture returned %lu\n", Result);
    ok(FindRow(Report, "mm_ws_query") == RowFailed, "mm_ws_query did not fail:\n%s\n", Report);
    ok(FindRow(Report, "mm_fault_demand_zero") == RowMeasured, "mm_fault_demand_zero was not measured:\n%s\n", Report);
    ok(FindRow(Report, "mm_reserve_release") == RowMeasured, "mm_reserve_release was not measured:\n%s\n", Report);
    ok(FindRow(Report, "mm_section_map_unmap") == RowMeasured, "mm_section_map_unmap was not measured:\n%s\n", Report);
    CloseHandle(Job);
}
