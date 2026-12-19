/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Process and output-capture helpers for black-box net.exe tests
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <string.h>

#include "NetTest.h"

static BOOL FileExistsA(PCSTR Path)
{
    DWORD Attributes = GetFileAttributesA(Path);
    return Attributes != INVALID_FILE_ATTRIBUTES &&
           !(Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

BOOL FindNetExe(PSTR Path, DWORD PathSize)
{
    PSTR Slash;
    DWORD Length;

    Length = GetModuleFileNameA(NULL, Path, PathSize);
    if (Length && Length < PathSize)
    {
        Slash = strrchr(Path, '\\');
        if (Slash)
        {
            lstrcpyA(Slash + 1, "net.exe");
            if (FileExistsA(Path))
                return TRUE;
        }
    }

    Length = GetSystemDirectoryA(Path, PathSize);
    if (!Length || Length + 8 >= PathSize)
        return FALSE;
    lstrcatA(Path, "\\net.exe");
    return FileExistsA(Path);
}

BOOL RunNetChild(PCSTR Arguments, DWORD TimeoutMs, NET_CHILD_RESULT *Result)
{
    CHAR NetPath[MAX_PATH];
    CHAR CommandLine[2048];
    CHAR OutputPath[MAX_PATH];
    CHAR TempPath[MAX_PATH];
    STARTUPINFOA StartupInfo;
    PROCESS_INFORMATION Process;
    SECURITY_ATTRIBUTES Security;
    HANDLE OutputFile = INVALID_HANDLE_VALUE;
    HANDLE ReadBack = INVALID_HANDLE_VALUE;
    DWORD Length;
    BOOL Started = FALSE;

    ZeroMemory(Result, sizeof(*Result));
    Result->WaitResult = WAIT_FAILED;

    if (!FindNetExe(NetPath, ARRAYSIZE(NetPath)))
        return FALSE;

    Length = GetTempPathA(MAX_PATH, TempPath);
    if (!Length || Length >= MAX_PATH)
        return FALSE;
    if (!GetTempFileNameA(TempPath, "nto", 0, OutputPath))
        return FALSE;

    Security.nLength = sizeof(Security);
    Security.lpSecurityDescriptor = NULL;
    Security.bInheritHandle = TRUE;
    OutputFile = CreateFileA(OutputPath, GENERIC_WRITE, 0, &Security,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (OutputFile == INVALID_HANDLE_VALUE)
    {
        DeleteFileA(OutputPath);
        return FALSE;
    }

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    StartupInfo.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    StartupInfo.hStdOutput = OutputFile;
    StartupInfo.hStdError = OutputFile;

    if (lstrlenA(NetPath) + lstrlenA(Arguments) + 8 >= (int)sizeof(CommandLine))
        goto cleanup;

    sprintf(CommandLine, "\"%s\" %s", NetPath, Arguments);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                        NULL, NULL, &StartupInfo, &Process))
    {
        goto cleanup;
    }
    Started = TRUE;

    CloseHandle(OutputFile);
    OutputFile = INVALID_HANDLE_VALUE;

    Result->WaitResult = WaitForSingleObject(Process.hProcess, TimeoutMs);
    if (Result->WaitResult == WAIT_TIMEOUT)
    {
        Result->TimedOut = TRUE;
        TerminateProcess(Process.hProcess, 1);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    GetExitCodeProcess(Process.hProcess, &Result->ExitCode);

    ReadBack = CreateFileA(OutputPath, GENERIC_READ, FILE_SHARE_READ,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (ReadBack != INVALID_HANDLE_VALUE)
    {
        DWORD Done = 0;
        if (ReadFile(ReadBack, Result->Output, NET_OUTPUT_LIMIT - 1, &Done, NULL))
            Result->OutputLength = Done;
        Result->Output[Result->OutputLength] = '\0';
        CloseHandle(ReadBack);
    }

    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

cleanup:
    if (OutputFile != INVALID_HANDLE_VALUE)
        CloseHandle(OutputFile);
    DeleteFileA(OutputPath);
    return Started;
}
