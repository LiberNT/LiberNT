/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the global flags of a process with and without image file execution options
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>

#define OPTIONS_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\"
#define TEST_FLAG   0x00000040 /* FLG_HEAP_VALIDATE_PARAMETERS */

static
DWORD
RunChild(
    _In_ PCWSTR Path)
{
    WCHAR CommandLine[MAX_PATH + 64];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    DWORD ExitCode = 0xFFFFFFFF;

    StringCbPrintfW(CommandLine, sizeof(CommandLine), L"\"%s\" LdrImageFileOptions child", Path);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(0, "CreateProcess failed: %lu\n", GetLastError());
        return ExitCode;
    }
    CloseHandle(ProcessInfo.hThread);
    ok(WaitForSingleObject(ProcessInfo.hProcess, 30000) == WAIT_OBJECT_0, "the child did not exit\n");
    GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
    CloseHandle(ProcessInfo.hProcess);
    return ExitCode;
}

START_TEST(LdrImageFileOptions)
{
    WCHAR Source[MAX_PATH], Directory[MAX_PATH], Path[MAX_PATH], Name[32], KeyName[MAX_PATH];
    UNICODE_STRING ImageName;
    ULONG Value = TEST_FLAG, Before, After;
    char **Arguments;
    NTSTATUS Status;
    HANDLE KeyHandle;
    LONG Error;
    HKEY Key;

    if (winetest_get_mainargs(&Arguments) >= 3 && !strcmp(Arguments[2], "child"))
        ExitProcess(RtlGetNtGlobalFlags());

    StringCbPrintfW(Name, sizeof(Name), L"ldropt%06lx.exe", GetTickCount() & 0xffffff);
    if (!GetModuleFileNameW(NULL, Source, ARRAYSIZE(Source)) || !GetTempPathW(ARRAYSIZE(Directory), Directory) ||
        FAILED(StringCbPrintfW(Path, sizeof(Path), L"%s%s", Directory, Name)) || !CopyFileW(Source, Path, TRUE))
    {
        skip("No copy of the test: %lu\n", GetLastError());
        return;
    }

    RtlInitUnicodeString(&ImageName, Path);
    Status = LdrOpenImageFileOptionsKey(&ImageName, FALSE, &KeyHandle);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "No options: returned 0x%08lx\n", Status);

    Before = RunChild(Path);
    ok(!(Before & TEST_FLAG), "No options: the flags are 0x%08lx\n", Before);

    StringCbPrintfW(KeyName, sizeof(KeyName), OPTIONS_KEY L"%s", Name);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(Key, L"GlobalFlag", 0, REG_DWORD, (PBYTE)&Value, sizeof(Value));
        ok(Error == ERROR_SUCCESS, "RegSetValueExW failed: %ld\n", Error);
        RegCloseKey(Key);

        KeyHandle = NULL;
        Status = LdrOpenImageFileOptionsKey(&ImageName, FALSE, &KeyHandle);
        ok(Status == STATUS_SUCCESS, "With options: returned 0x%08lx\n", Status);
        ok(KeyHandle != NULL, "With options: no handle\n");
        if (NT_SUCCESS(Status))
            NtClose(KeyHandle);

        After = RunChild(Path);
        ok(After == TEST_FLAG, "With options: the flags are 0x%08lx\n", After);

        Error = RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
        ok(Error == ERROR_SUCCESS, "RegDeleteKeyW failed: %ld\n", Error);

        After = RunChild(Path);
        ok(After == Before, "Without the options again: the flags are 0x%08lx, not 0x%08lx\n", After, Before);
    }
    else
    {
        skip("The options cannot be set: %ld\n", Error);
    }

    ok(DeleteFileW(Path), "DeleteFileW failed: %lu\n", GetLastError());
}
