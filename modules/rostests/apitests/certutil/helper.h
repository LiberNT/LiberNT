/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run certutil and handle the files of its tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <apitest.h>
#include <strsafe.h>

#define OUTPUT_SIZE 16384

static WCHAR CertUtil[MAX_PATH];
static WCHAR WorkDir[MAX_PATH];
static char Output[OUTPUT_SIZE];

static DWORD RunCertUtil(LPCWSTR Arguments)
{
    SECURITY_ATTRIBUTES Security = {sizeof(Security), NULL, TRUE};
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup = {0};
    WCHAR Command[1024];
    HANDLE Read, Write;
    DWORD Length = 0, Chunk, ExitCode = MAXDWORD;

    Output[0] = 0;
    if (!CreatePipe(&Read, &Write, &Security, 0))
        return MAXDWORD;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" %s", CertUtil, Arguments);
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (!CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, WorkDir, &Startup, &Process))
    {
        CloseHandle(Read);
        CloseHandle(Write);
        return MAXDWORD;
    }
    CloseHandle(Write);
    while (Length < OUTPUT_SIZE - 1 && ReadFile(Read, Output + Length, OUTPUT_SIZE - 1 - Length, &Chunk, NULL) && Chunk)
        Length += Chunk;
    Output[Length] = 0;
    CloseHandle(Read);
    WaitForSingleObject(Process.hProcess, 30000);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return ExitCode;
}

static void WorkPath(LPCWSTR Name, LPWSTR Path)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", WorkDir, Name);
}

static void PutFile(LPCWSTR Name, const void *Data, DWORD Length)
{
    WCHAR Path[MAX_PATH];
    DWORD Written = 0;
    HANDLE File;

    WorkPath(Name, Path);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create %ls: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, Data, Length, &Written, NULL);
    CloseHandle(File);
}

static DWORD GetFile(LPCWSTR Name, BYTE *Data, DWORD Size)
{
    WCHAR Path[MAX_PATH];
    DWORD Read = 0;
    HANDLE File;

    WorkPath(Name, Path);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return MAXDWORD;
    ReadFile(File, Data, Size, &Read, NULL);
    CloseHandle(File);
    return Read;
}

static BOOL FileExists(LPCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    WorkPath(Name, Path);
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static void DeleteWork(LPCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    WorkPath(Name, Path);
    DeleteFileW(Path);
}

#define ok_output(Text) ok(strstr(Output, Text) != NULL, "output lacks \"%s\":\n%s\n", Text, Output)

static BOOL StartCertUtilTest(void)
{
    WCHAR Temp[MAX_PATH];

    GetSystemDirectoryW(CertUtil, ARRAYSIZE(CertUtil));
    StringCchCatW(CertUtil, ARRAYSIZE(CertUtil), L"\\certutil.exe");
    if (GetFileAttributesW(CertUtil) == INVALID_FILE_ATTRIBUTES)
    {
        skip("certutil.exe is missing\n");
        return FALSE;
    }
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    StringCchPrintfW(WorkDir, ARRAYSIZE(WorkDir), L"%scertutil_apitest_%lu", Temp, GetCurrentProcessId());
    CreateDirectoryW(WorkDir, NULL);
    return TRUE;
}
