/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Process and output-capture helpers for black-box ftp.exe tests
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <string.h>

#include "FtpTest.h"

static BOOL FileExistsA(PCSTR Path)
{
    DWORD Attributes = GetFileAttributesA(Path);
    return Attributes != INVALID_FILE_ATTRIBUTES &&
           !(Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

BOOL FindFtpExe(PSTR Path, DWORD PathSize)
{
    PSTR Slash;
    DWORD Length;

    Length = GetModuleFileNameA(NULL, Path, PathSize);
    if (Length && Length < PathSize)
    {
        Slash = strrchr(Path, '\\');
        if (Slash)
        {
            lstrcpyA(Slash + 1, "ftp.exe");
            if (FileExistsA(Path))
                return TRUE;
        }
    }

    Length = GetSystemDirectoryA(Path, PathSize);
    if (!Length || Length + 8 >= PathSize)
        return FALSE;
    lstrcatA(Path, "\\ftp.exe");
    return FileExistsA(Path);
}

static HANDLE OpenChildOutputFile(PSTR Path)
{
    CHAR TempPath[MAX_PATH];
    SECURITY_ATTRIBUTES Security;
    DWORD Length;

    Length = GetTempPathA(MAX_PATH, TempPath);
    if (!Length || Length >= MAX_PATH)
        return INVALID_HANDLE_VALUE;
    if (!GetTempFileNameA(TempPath, "fto", 0, Path))
        return INVALID_HANDLE_VALUE;

    Security.nLength = sizeof(Security);
    Security.lpSecurityDescriptor = NULL;
    Security.bInheritHandle = TRUE;
    return CreateFileA(Path, GENERIC_WRITE, 0, &Security, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}

static HANDLE CreateChildInputFile(PCSTR Input, SIZE_T InputLength, PSTR Path)
{
    CHAR TempPath[MAX_PATH];
    SECURITY_ATTRIBUTES Security;
    HANDLE InputFile;
    SIZE_T Written = 0;
    DWORD Length;

    Length = GetTempPathA(MAX_PATH, TempPath);
    if (!Length || Length >= MAX_PATH)
        return INVALID_HANDLE_VALUE;
    if (!GetTempFileNameA(TempPath, "fti", 0, Path))
        return INVALID_HANDLE_VALUE;

    Security.nLength = sizeof(Security);
    Security.lpSecurityDescriptor = NULL;
    Security.bInheritHandle = TRUE;
    InputFile = CreateFileA(Path, GENERIC_READ | GENERIC_WRITE, 0, &Security,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (InputFile == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;

    while (Written < InputLength)
    {
        DWORD Chunk = InputLength - Written > 65536 ? 65536 : (DWORD)(InputLength - Written);
        DWORD Done = 0;

        if (!WriteFile(InputFile, Input + Written, Chunk, &Done, NULL) || !Done)
        {
            CloseHandle(InputFile);
            return INVALID_HANDLE_VALUE;
        }
        Written += Done;
    }

    if (SetFilePointer(InputFile, 0, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER)
    {
        CloseHandle(InputFile);
        return INVALID_HANDLE_VALUE;
    }
    return InputFile;
}

BOOL StartFtpChild(PCSTR Input, SIZE_T InputLength, PCSTR WorkDirectory,
                   FTP_CHILD *Child)
{
    STARTUPINFOA StartupInfo;
    HANDLE InputFile = INVALID_HANDLE_VALUE;
    HANDLE OutputFile = INVALID_HANDLE_VALUE;
    CHAR FtpPath[MAX_PATH];
    CHAR CommandLine[2 * MAX_PATH];
    BOOL Success = FALSE;

    ZeroMemory(Child, sizeof(*Child));
    if (!FindFtpExe(FtpPath, ARRAYSIZE(FtpPath)))
        return FALSE;

    InputFile = CreateChildInputFile(Input, InputLength, Child->InputPath);
    if (InputFile == INVALID_HANDLE_VALUE)
    {
        DeleteFileA(Child->InputPath);
        return FALSE;
    }

    OutputFile = OpenChildOutputFile(Child->OutputPath);
    if (OutputFile == INVALID_HANDLE_VALUE)
        goto cleanup;

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    StartupInfo.hStdInput = InputFile;
    StartupInfo.hStdOutput = OutputFile;
    StartupInfo.hStdError = OutputFile;

    sprintf(CommandLine, "\"%s\" -i -n", FtpPath);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                        NULL, WorkDirectory, &StartupInfo, &Child->Process))
    {
        goto cleanup;
    }
    Child->Started = TRUE;
    Success = TRUE;

cleanup:
    if (InputFile != INVALID_HANDLE_VALUE)
        CloseHandle(InputFile);
    if (OutputFile != INVALID_HANDLE_VALUE)
        CloseHandle(OutputFile);
    if (!Success)
    {
        DeleteFileA(Child->InputPath);
        if (Child->OutputPath[0])
            DeleteFileA(Child->OutputPath);
        if (Child->Started)
        {
            TerminateProcess(Child->Process.hProcess, 1);
            CloseHandle(Child->Process.hThread);
            CloseHandle(Child->Process.hProcess);
            Child->Started = FALSE;
        }
    }
    return Success;
}

VOID FinishFtpChild(FTP_CHILD *Child, DWORD TimeoutMs,
                    FTP_CHILD_RESULT *Result)
{
    HANDLE OutputFile;
    DWORD Available;

    ZeroMemory(Result, sizeof(*Result));
    if (!Child->Started)
    {
        Result->WaitResult = WAIT_FAILED;
        return;
    }

    Result->WaitResult = WaitForSingleObject(Child->Process.hProcess, TimeoutMs);
    if (Result->WaitResult == WAIT_TIMEOUT)
    {
        Result->TimedOut = TRUE;
        TerminateProcess(Child->Process.hProcess, 1);
        WaitForSingleObject(Child->Process.hProcess, 5000);
    }
    GetExitCodeProcess(Child->Process.hProcess, &Result->ExitCode);

    OutputFile = CreateFileA(Child->OutputPath, GENERIC_READ, FILE_SHARE_READ,
                             NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (OutputFile != INVALID_HANDLE_VALUE)
    {
        DWORD Done = 0;
        Available = FTP_OUTPUT_LIMIT - 1;
        if (ReadFile(OutputFile, Result->Output, Available, &Done, NULL))
            Result->OutputLength = Done;
        Result->Output[Result->OutputLength] = '\0';
        CloseHandle(OutputFile);
    }
    DeleteFileA(Child->OutputPath);
    DeleteFileA(Child->InputPath);

    CloseHandle(Child->Process.hThread);
    CloseHandle(Child->Process.hProcess);
    Child->Started = FALSE;
}

BOOL RunFtpChild(PCSTR Input, SIZE_T InputLength, PCSTR WorkDirectory,
                 DWORD TimeoutMs, FTP_CHILD_RESULT *Result)
{
    FTP_CHILD Child;

    if (!StartFtpChild(Input, InputLength, WorkDirectory, &Child))
    {
        ZeroMemory(Result, sizeof(*Result));
        Result->WaitResult = WAIT_FAILED;
        return FALSE;
    }
    FinishFtpChild(&Child, TimeoutMs, Result);
    return TRUE;
}
