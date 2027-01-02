/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test where netsh writes its error messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <stdio.h>

static
BOOL
RunWithPipes(
    _In_ PCWSTR Arguments,
    _In_ HANDLE Output,
    _In_ HANDLE Error,
    _Out_ PDWORD ExitCode)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR CommandLine[MAX_PATH + 100], System[MAX_PATH];
    BOOL Exited;

    GetSystemDirectoryW(System, ARRAYSIZE(System));
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\\netsh.exe\" %ls", System, Arguments);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = Output;
    Startup.hStdError = Error;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
        return FALSE;

    Exited = WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0;
    if (!Exited)
    {
        TerminateProcess(Process.hProcess, 255);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    GetExitCodeProcess(Process.hProcess, ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Exited;
}

static
VOID
TestError(
    _In_ PCWSTR Arguments)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    HANDLE OutputRead, OutputWrite, ErrorRead, ErrorWrite;
    DWORD OutputLength = 0, ErrorLength = MAXDWORD, ExitCode = 0;
    BOOL Exited;

    if (!CreatePipe(&OutputRead, &OutputWrite, &Security, 4096))
    {
        skip("Creating a pipe failed\n");
        return;
    }
    if (!CreatePipe(&ErrorRead, &ErrorWrite, &Security, 4096))
    {
        skip("Creating a pipe failed\n");
        CloseHandle(OutputRead);
        CloseHandle(OutputWrite);
        return;
    }

    Exited = RunWithPipes(Arguments, OutputWrite, ErrorWrite, &ExitCode);
    ok(Exited, "%ls: netsh did not run to its end\n", Arguments);
    if (Exited)
    {
        PeekNamedPipe(OutputRead, NULL, 0, NULL, &OutputLength, NULL);
        PeekNamedPipe(ErrorRead, NULL, 0, NULL, &ErrorLength, NULL);
        ok(ExitCode == 1, "%ls: exit code %lu\n", Arguments, ExitCode);
        ok(OutputLength != 0, "%ls: nothing on the standard output\n", Arguments);
        ok(ErrorLength == 0, "%ls: %lu bytes on the standard error\n", Arguments, ErrorLength);
    }
    CloseHandle(OutputRead);
    CloseHandle(OutputWrite);
    CloseHandle(ErrorRead);
    CloseHandle(ErrorWrite);
}

START_TEST(errors)
{
    TestError(L"lntnosuchcommand");
    TestError(L"interface lntnosuchcommand");
    TestError(L"interface ipv4 show interfaces interface=lntnosuchinterface");
    TestError(L"-f lntnosuchfile");
}
