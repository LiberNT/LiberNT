/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which command interpreter CreateProcess starts for a batch file
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static BOOL
WriteText(_In_ PCWSTR Path, _In_ PCSTR Text)
{
    HANDLE File;
    DWORD Written;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL);
    CloseHandle(File);
    return Result;
}

START_TEST(BatchShellPath)
{
    WCHAR Directory[MAX_PATH], Self[MAX_PATH], Planted[MAX_PATH], Batch[MAX_PATH], Marker[MAX_PATH], Saved[MAX_PATH];
    WCHAR CommandLine[] = L"batshell.bat";
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    DWORD ExitCode;

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    StringCchCatW(Directory, ARRAYSIZE(Directory), L"batshell");
    CreateDirectoryW(Directory, NULL);
    StringCchPrintfW(Planted, ARRAYSIZE(Planted), L"%s\\cmd.exe", Directory);
    StringCchPrintfW(Batch, ARRAYSIZE(Batch), L"%s\\batshell.bat", Directory);
    StringCchPrintfW(Marker, ARRAYSIZE(Marker), L"%s\\batshell.txt", Directory);
    DeleteFileW(Marker);

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    ok(CopyFileW(Self, Planted, FALSE), "Planting %ls failed: %lu\n", Planted, GetLastError());
    ok(WriteText(Batch, "@echo batch>batshell.txt\r\n@exit 5\r\n"), "Writing %ls failed: %lu\n", Batch, GetLastError());

    GetCurrentDirectoryW(ARRAYSIZE(Saved), Saved);
    ok(SetCurrentDirectoryW(Directory), "SetCurrentDirectoryW failed: %lu\n", GetLastError());
    if (CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok_int(WaitForSingleObject(ProcessInfo.hProcess, 5000), WAIT_OBJECT_0);
        ExitCode = 0xdeadbeef;
        GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
        ok(ExitCode == 5, "The batch file exit code is %lu\n", ExitCode);
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
    }
    else
    {
        ok(0, "CreateProcessW failed: %lu\n", GetLastError());
    }
    SetCurrentDirectoryW(Saved);

    ok(GetFileAttributesW(Marker) != INVALID_FILE_ATTRIBUTES, "The batch file did not run under the system command interpreter\n");

    DeleteFileW(Marker);
    DeleteFileW(Batch);
    DeleteFileW(Planted);
    RemoveDirectoryW(Directory);
}
