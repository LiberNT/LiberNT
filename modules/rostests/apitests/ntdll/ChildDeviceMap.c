/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the drive letters of a child of a process with its own device map
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include "../../../../dll/win32/syssetup/childproc.h"

#define CHILD_SEES_DRIVE 1
#define PLAIN_CHILD_SEES 1
#define GIVEN_CHILD_SEES 2
#define PARENT_SEES      4
#define PARENT_FAILED    0x100

static WCHAR TestDrive[] = L"?:";

static
DWORD
WaitForExit(HANDLE Process)
{
    DWORD ExitCode = PARENT_FAILED;

    WaitForSingleObject(Process, INFINITE);
    GetExitCodeProcess(Process, &ExitCode);
    CloseHandle(Process);
    return ExitCode;
}

static
BOOL
TestDriveExists(VOID)
{
    WCHAR Root[] = L"?:\\";

    Root[0] = TestDrive[0];
    return GetFileAttributesW(Root) != INVALID_FILE_ATTRIBUTES;
}

static
HANDLE
CreateDosDevices(PCWSTR Target)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name, LinkTarget;
    HANDLE Directory, Link;

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    if (!NT_SUCCESS(NtCreateDirectoryObject(&Directory, DIRECTORY_ALL_ACCESS, &ObjectAttributes)))
        return NULL;
    RtlInitUnicodeString(&Name, TestDrive);
    RtlInitUnicodeString(&LinkTarget, Target);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, Directory, NULL);
    return NT_SUCCESS(NtCreateSymbolicLinkObject(&Link, SYMBOLIC_LINK_ALL_ACCESS, &ObjectAttributes, &LinkTarget)) ? Directory : NULL;
}

static
DWORD
RunParent(PCWSTR Program)
{
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    WCHAR SystemDrive[] = L"?:", WindowsDir[MAX_PATH], Target[MAX_PATH], CommandLine[2 * MAX_PATH];
    DWORD Result = 0;
    HANDLE Directory, Child;

    if (!GetWindowsDirectoryW(WindowsDir, ARRAYSIZE(WindowsDir)))
        return PARENT_FAILED;
    SystemDrive[0] = WindowsDir[0];
    if (!QueryDosDeviceW(SystemDrive, Target, ARRAYSIZE(Target)))
        return PARENT_FAILED;
    Directory = CreateDosDevices(Target);
    if (!Directory || !NT_SUCCESS(NtSetInformationProcess(NtCurrentProcess(), ProcessDeviceMap, &Directory, sizeof(Directory))))
        return PARENT_FAILED;
    if (TestDriveExists())
        Result |= PARENT_SEES;

    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ChildDeviceMap child %s", Program, TestDrive);
    if (!CreateProcessW(Program, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
        return PARENT_FAILED;
    CloseHandle(ProcessInfo.hThread);
    if (WaitForExit(ProcessInfo.hProcess) == CHILD_SEES_DRIVE)
        Result |= PLAIN_CHILD_SEES;

    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ChildDeviceMap child %s", Program, TestDrive);
    if (StartProcessOnDosDevices(Program, CommandLine, Directory, &Child) != ERROR_SUCCESS)
        return PARENT_FAILED;
    if (WaitForExit(Child) == CHILD_SEES_DRIVE)
        Result |= GIVEN_CHILD_SEES;
    return Result;
}

START_TEST(ChildDeviceMap)
{
    WCHAR Program[MAX_PATH], CommandLine[2 * MAX_PATH];
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    DWORD Drives, Result;
    char **Arguments;
    int Count;

    GetModuleFileNameW(NULL, Program, ARRAYSIZE(Program));
    Count = winetest_get_mainargs(&Arguments);
    if (Count >= 4)
    {
        TestDrive[0] = Arguments[3][0];
        if (!strcmp(Arguments[2], "parent"))
            ExitProcess(RunParent(Program));
        ExitProcess(TestDriveExists() ? CHILD_SEES_DRIVE : 0);
    }

    Drives = GetLogicalDrives();
    TestDrive[0] = L'Z';
    while (TestDrive[0] > L'C' && (Drives & (1 << (TestDrive[0] - L'A'))))
        TestDrive[0]--;
    ok(TestDrive[0] > L'C', "All drive letters are in use\n");
    ok(!TestDriveExists(), "%S exists\n", TestDrive);

    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ChildDeviceMap parent %s", Program, TestDrive);
    if (!CreateProcessW(Program, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(FALSE, "CreateProcessW failed: %lu\n", GetLastError());
        return;
    }
    CloseHandle(ProcessInfo.hThread);
    Result = WaitForExit(ProcessInfo.hProcess);
    ok(!(Result & PARENT_FAILED), "The parent could not set up its drive: 0x%lx\n", Result);
    ok(Result & PARENT_SEES, "The parent does not see the drive of its own map\n");
    ok(!(Result & PLAIN_CHILD_SEES), "A child inherited the map of its parent\n");
    ok(Result & GIVEN_CHILD_SEES, "A child does not see the drive of the map it was given\n");
    ok(!TestDriveExists(), "%S is visible outside the map\n", TestDrive);
}
