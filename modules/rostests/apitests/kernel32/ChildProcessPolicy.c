/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for which process a child process policy stops, and at which step
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static WCHAR Application[MAX_PATH];

static BOOL
Start(LPCWSTR Image, PCWSTR Arguments, DWORD Attribute, PVOID Value, SIZE_T ValueSize, DWORD Flags, PPROCESS_INFORMATION Process)
{
    STARTUPINFOEXW Startup = {{sizeof(Startup)}};
    WCHAR CommandLine[MAX_PATH + 64];
    SIZE_T Size = 0;
    DWORD Error;
    BOOL Success;

    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" ChildProcessPolicy %s", Application, Arguments);
    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size);
    if (Value)
        ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, Attribute, Value, ValueSize, NULL, NULL), "UpdateProcThreadAttribute failed %lu\n", GetLastError());
    ZeroMemory(Process, sizeof(*Process));
    SetLastError(0xdeadbeef);
    Success = CreateProcessW(Image, CommandLine, NULL, NULL, FALSE, Flags | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &Startup.StartupInfo, Process);
    Error = GetLastError();
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    SetLastError(Error);
    return Success;
}

static VOID
Close(PPROCESS_INFORMATION Process)
{
    TerminateProcess(Process->hProcess, 0);
    CloseHandle(Process->hThread);
    CloseHandle(Process->hProcess);
}

static VOID
TestStart(PCSTR What, LPCWSTR Image, HANDLE Parent, DWORD Expected)
{
    PROCESS_INFORMATION Process;
    BOOL Success = Start(Image, L"idle", PROC_THREAD_ATTRIBUTE_PARENT_PROCESS, Parent ? &Parent : NULL, sizeof(Parent), CREATE_SUSPENDED, &Process);
    DWORD Error = Success ? ERROR_SUCCESS : GetLastError();

    ok(Error == Expected, "%s: error %lu, expected %lu\n", What, Error, Expected);
    if (Success)
        Close(&Process);
}

static VOID
RunChild(DWORD ParentId)
{
    HANDLE Parent = OpenProcess(PROCESS_CREATE_PROCESS, FALSE, ParentId);
    DWORD Override = PROCESS_CREATION_CHILD_PROCESS_OVERRIDE;
    PROCESS_INFORMATION Process;
    BOOL Success;

    ok(Parent != NULL, "OpenProcess failed %lu\n", GetLastError());
    TestStart("a child of a restricted process", Application, NULL, ERROR_CHILD_PROCESS_BLOCKED);
    TestStart("a missing image", L"C:\\LntNoSuchFile.exe", NULL, ERROR_FILE_NOT_FOUND);
    Success = Start(Application, L"idle", PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &Override, sizeof(Override), CREATE_SUSPENDED, &Process);
    ok(!Success && GetLastError() == ERROR_CHILD_PROCESS_BLOCKED, "a child that overrides: %d, error %lu\n", Success, GetLastError());
    if (Success)
        Close(&Process);
    TestStart("a child of an unrestricted process", Application, Parent, ERROR_SUCCESS);
    CloseHandle(Parent);
}

START_TEST(ChildProcessPolicy)
{
    static const struct { DWORD Policy; DWORD Flags; } Cases[] = {{1, 1}, {2, 0}, {4, 0}, {5, 5}};
    PROCESS_INFORMATION Process;
    WCHAR Arguments[32];
    DWORD Index, Policy, Flags, Code;
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    GetModuleFileNameW(NULL, Application, _countof(Application));
    if (argc >= 3)
    {
        if (strcmp(argv[2], "idle"))
            RunChild(strtoul(argv[2], NULL, 10));
        return;
    }

    StringCchPrintfW(Arguments, _countof(Arguments), L"%lu", GetCurrentProcessId());
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        Policy = Cases[Index].Policy;
        if (!Start(Application, L"idle", PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &Policy, sizeof(Policy), CREATE_SUSPENDED, &Process))
        {
            ok(0, "policy %lu: error %lu\n", Policy, GetLastError());
            continue;
        }
        Flags = 0xdeadbeef;
        ok(GetProcessMitigationPolicy(Process.hProcess, ProcessChildProcessPolicy, &Flags, sizeof(Flags)), "GetProcessMitigationPolicy failed %lu\n", GetLastError());
        ok(Flags == Cases[Index].Flags, "policy %lu reads 0x%lx\n", Policy, Flags);
        TestStart("a process given a parent", Application, Process.hProcess, Cases[Index].Flags ? ERROR_CHILD_PROCESS_BLOCKED : ERROR_SUCCESS);
        TestStart("a missing image and a parent", L"C:\\LntNoSuchFile.exe", Process.hProcess, ERROR_FILE_NOT_FOUND);
        Close(&Process);

        if (!Cases[Index].Flags)
            continue;

        ok(Start(Application, Arguments, PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &Policy, sizeof(Policy), 0, &Process), "policy %lu: error %lu\n", Policy, GetLastError());
        WaitForSingleObject(Process.hProcess, INFINITE);
        Code = 0xdead;
        GetExitCodeProcess(Process.hProcess, &Code);
        ok(Code == 0, "policy %lu: the child had %lu failures\n", Policy, Code);
        Close(&Process);
    }
}
