/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests standard handle inheritance by child processes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/psfuncs.h>
#include <winbase_undoc.h>

#define CHILD_OUTPUT "StdHandleInheritance child output\r\n"

static
int
RunChild(VOID)
{
    HANDLE Output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD Written = 0;

    if (Output == NULL || Output == INVALID_HANDLE_VALUE)
        return 2;

    if (!WriteFile(Output, CHILD_OUTPUT, sizeof(CHILD_OUTPUT) - 1, &Written, NULL) ||
        Written != sizeof(CHILD_OUTPUT) - 1)
    {
        return 3;
    }

    return 0;
}

static
VOID
TestInheritance(
    _In_ PCWSTR Application,
    _In_ BOOL UseHandleList)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    LPPROC_THREAD_ATTRIBUTE_LIST Attributes = NULL;
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOEXW Startup;
    WCHAR CommandLine[MAX_PATH + 64];
    HANDLE Read = NULL, Write = NULL, Previous;
    CHAR Buffer[128];
    DWORD Received = 0, ExitCode = MAXULONG;
    SIZE_T Size = 0;
    BOOL Success;

    Success = CreatePipe(&Read, &Write, &Security, 0);
    ok(Success, "[%d] CreatePipe failed with %lu\n", UseHandleList, GetLastError());
    if (!Success)
        return;

    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);

    ZeroMemory(&Startup, sizeof(Startup));
    Startup.StartupInfo.cb = UseHandleList ? sizeof(Startup) : sizeof(Startup.StartupInfo);

    if (UseHandleList)
    {
        InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
        Attributes = HeapAlloc(GetProcessHeap(), 0, Size);
        Success = Attributes && InitializeProcThreadAttributeList(Attributes, 1, 0, &Size);
        ok(Success, "InitializeProcThreadAttributeList failed with %lu\n", GetLastError());
        if (Success)
        {
            Success = UpdateProcThreadAttribute(Attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &Write,
                                                sizeof(Write), NULL, NULL);
            ok(Success, "UpdateProcThreadAttribute failed with %lu\n", GetLastError());
        }
        if (!Success)
            goto Cleanup;

        Startup.lpAttributeList = Attributes;
    }

    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" StdHandleInheritance child", Application);

    Previous = GetStdHandle(STD_OUTPUT_HANDLE);
    SetStdHandle(STD_OUTPUT_HANDLE, Write);
    Success = CreateProcessW(Application, CommandLine, NULL, NULL, TRUE,
                             UseHandleList ? EXTENDED_STARTUPINFO_PRESENT : 0, NULL, NULL,
                             &Startup.StartupInfo, &ProcessInfo);
    SetStdHandle(STD_OUTPUT_HANDLE, Previous);
    ok(Success, "[%d] CreateProcessW failed with %lu\n", UseHandleList, GetLastError());

    CloseHandle(Write);
    Write = NULL;
    if (!Success)
        goto Cleanup;

    ok_eq_ulong(WaitForSingleObject(ProcessInfo.hProcess, 60000), WAIT_OBJECT_0);
    ok(GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode), "GetExitCodeProcess failed with %lu\n", GetLastError());
    ok(ExitCode == 0, "[%d] child exit code %lu\n", UseHandleList, ExitCode);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);

    Success = ReadFile(Read, Buffer, sizeof(Buffer) - 1, &Received, NULL);
    ok(Success, "[%d] ReadFile failed with %lu\n", UseHandleList, GetLastError());
    Buffer[Success ? Received : 0] = ANSI_NULL;
    ok(!strcmp(Buffer, CHILD_OUTPUT), "[%d] child wrote '%s'\n", UseHandleList, Buffer);

Cleanup:
    if (Attributes)
    {
        DeleteProcThreadAttributeList(Attributes);
        HeapFree(GetProcessHeap(), 0, Attributes);
    }
    if (Write)
        CloseHandle(Write);
    CloseHandle(Read);
}

static
VOID
TestUnlistedStdHandle(
    _In_ PCWSTR Application)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    LPPROC_THREAD_ATTRIBUTE_LIST Attributes;
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOEXW Startup;
    WCHAR CommandLine[MAX_PATH + 64];
    HANDLE Read, Write, Listed;
    CHAR Buffer[128];
    DWORD Received = 0, ExitCode = MAXULONG;
    SIZE_T Size = 0;
    BOOL Success;

    if (!CreatePipe(&Read, &Write, &Security, 0))
    {
        ok(0, "CreatePipe failed with %lu\n", GetLastError());
        return;
    }
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    Listed = CreateEventW(&Security, TRUE, FALSE, NULL);

    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Attributes = HeapAlloc(GetProcessHeap(), 0, Size);
    Success = Listed && Attributes && InitializeProcThreadAttributeList(Attributes, 1, 0, &Size);
    ok(Success, "InitializeProcThreadAttributeList failed with %lu\n", GetLastError());
    if (Success)
    {
        Success = UpdateProcThreadAttribute(Attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &Listed,
                                            sizeof(Listed), NULL, NULL);
        ok(Success, "UpdateProcThreadAttribute failed with %lu\n", GetLastError());
    }
    if (Success)
    {
        ZeroMemory(&Startup, sizeof(Startup));
        Startup.StartupInfo.cb = sizeof(Startup);
        Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        Startup.StartupInfo.hStdOutput = Write;
        Startup.lpAttributeList = Attributes;
        StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" StdHandleInheritance child", Application);
        Success = CreateProcessW(Application, CommandLine, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT, NULL,
                                 NULL, &Startup.StartupInfo, &ProcessInfo);
        ok(Success, "CreateProcessW failed with %lu\n", GetLastError());
    }
    CloseHandle(Write);

    if (Success)
    {
        ok_eq_ulong(WaitForSingleObject(ProcessInfo.hProcess, 5000), WAIT_OBJECT_0);
        GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
        ok_eq_ulong(ExitCode, 3UL);
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);

        Success = ReadFile(Read, Buffer, sizeof(Buffer) - 1, &Received, NULL);
        ok(!Success && GetLastError() == ERROR_BROKEN_PIPE, "ReadFile returned %d with %lu, %lu bytes\n", Success,
           GetLastError(), Received);
    }

    if (Attributes)
    {
        DeleteProcThreadAttributeList(Attributes);
        HeapFree(GetProcessHeap(), 0, Attributes);
    }
    if (Listed)
        CloseHandle(Listed);
    CloseHandle(Read);
}

static
VOID
TestConsoleCreationStdHandles(
    _In_ PCWSTR Application,
    _In_ DWORD CreationFlags,
    _In_ DWORD StartupFlags,
    _In_opt_ HANDLE Output)
{
    PROCESS_BASIC_INFORMATION BasicInfo;
    PROCESS_INFORMATION ProcessInfo;
    PRTL_USER_PROCESS_PARAMETERS RemoteParameters = NULL;
    STARTUPINFOW Startup;
    WCHAR CommandLine[MAX_PATH + 64];
    HANDLE Handles[3] = { INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE };
    ULONG WindowFlags = 0;
    NTSTATUS Status;
    BOOL Success;

    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = StartupFlags;
    Startup.hStdOutput = Output;
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" StdHandleInheritance child", Application);
    Success = CreateProcessW(Application, CommandLine, NULL, NULL, FALSE, CreationFlags | CREATE_SUSPENDED, NULL,
                             NULL, &Startup, &ProcessInfo);
    ok(Success, "[0x%lx] CreateProcessW failed with %lu\n", CreationFlags, GetLastError());
    if (!Success)
        return;

    Status = NtQueryInformationProcess(ProcessInfo.hProcess, ProcessBasicInformation, &BasicInfo,
                                       sizeof(BasicInfo), NULL);
    ok(Status == STATUS_SUCCESS, "[0x%lx] NtQueryInformationProcess returned 0x%lx\n", CreationFlags, Status);
    Success = Status == STATUS_SUCCESS &&
              ReadProcessMemory(ProcessInfo.hProcess, &BasicInfo.PebBaseAddress->ProcessParameters,
                                &RemoteParameters, sizeof(RemoteParameters), NULL) &&
              ReadProcessMemory(ProcessInfo.hProcess, &RemoteParameters->StandardInput, Handles,
                                sizeof(Handles), NULL) &&
              ReadProcessMemory(ProcessInfo.hProcess, &RemoteParameters->WindowFlags, &WindowFlags,
                                sizeof(WindowFlags), NULL);
    ok(Success, "[0x%lx] ReadProcessMemory failed with %lu\n", CreationFlags, GetLastError());
    ok(Handles[0] == NULL, "[0x%lx] input %p\n", CreationFlags, Handles[0]);
    ok(Handles[1] == Output, "[0x%lx] output %p\n", CreationFlags, Handles[1]);
    ok(Handles[2] == NULL, "[0x%lx] error %p\n", CreationFlags, Handles[2]);
    ok(WindowFlags == (StartupFlags & ~STARTF_USESTDHANDLES), "[0x%lx] flags 0x%lx\n", CreationFlags, WindowFlags);

    TerminateProcess(ProcessInfo.hProcess, 0);
    WaitForSingleObject(ProcessInfo.hProcess, 5000);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}

START_TEST(StdHandleInheritance)
{
    WCHAR Application[MAX_PATH];
    char **Arguments;
    int ArgumentCount;

    ArgumentCount = winetest_get_mainargs(&Arguments);
    if (ArgumentCount >= 3 && !strcmp(Arguments[2], "child"))
        TerminateProcess(GetCurrentProcess(), RunChild());

    if (!GetModuleFileNameW(NULL, Application, ARRAYSIZE(Application)))
    {
        ok(0, "GetModuleFileNameW failed with %lu\n", GetLastError());
        return;
    }

    TestInheritance(Application, FALSE);
    TestInheritance(Application, TRUE);
    TestUnlistedStdHandle(Application);
    TestConsoleCreationStdHandles(Application, CREATE_NO_WINDOW, 0, NULL);
    TestConsoleCreationStdHandles(Application, CREATE_NO_WINDOW, STARTF_USESHOWWINDOW | STARTF_HASSHELLDATA,
                                  (HANDLE)(ULONG_PTR)0x10001);
    TestConsoleCreationStdHandles(Application, CREATE_NEW_CONSOLE, 0, NULL);
    TestConsoleCreationStdHandles(Application, CREATE_NEW_CONSOLE, STARTF_USESTDHANDLES | STARTF_HASSHELLDATA,
                                  (HANDLE)(ULONG_PTR)0x10001);
    TestConsoleCreationStdHandles(Application, DETACHED_PROCESS, 0, NULL);
    TestConsoleCreationStdHandles(Application, DETACHED_PROCESS, STARTF_USEHOTKEY, (HANDLE)(ULONG_PTR)0x10001);
}
