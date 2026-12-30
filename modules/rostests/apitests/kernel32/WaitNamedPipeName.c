/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pipe names WaitNamedPipe finds: aliases, but not names with an empty component, a name below a pipe or half a character
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winioctl.h>
#include <ndk/iofuncs.h>

static
VOID
TestAlias(VOID)
{
    /* The service manager serves ntsvcs; svcctl is an alias of it */
    static const PCWSTR Names[] = { L"\\\\.\\pipe\\ntsvcs", L"\\\\.\\pipe\\svcctl", L"\\\\.\\pipe\\SvcCtl" };
    ULONG i;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        SetLastError(0xdeadbeef);
        Result = WaitNamedPipeW(Names[i], NMPWAIT_WAIT_FOREVER);
        ok(Result, "WaitNamedPipeW(%S) failed: %lu\n", Names[i], GetLastError());
    }
}

static
VOID
TestOddLength(VOID)
{
    static const PCWSTR Names[] = { L"ntsvcs", L"svcctl" };
    UCHAR Buffer[FIELD_OFFSET(FILE_PIPE_WAIT_FOR_BUFFER, Name) + 32];
    PFILE_PIPE_WAIT_FOR_BUFFER Wait = (PFILE_PIPE_WAIT_FOR_BUFFER)Buffer;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    HANDLE Root;
    ULONG i;

    Root = CreateFileW(L"\\\\.\\pipe\\", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Root != INVALID_HANDLE_VALUE, "opening the pipe file system failed: %lu\n", GetLastError());
    if (Root == INVALID_HANDLE_VALUE)
        return;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        ZeroMemory(Buffer, sizeof(Buffer));
        Wait->NameLength = (ULONG)(wcslen(Names[i]) * sizeof(WCHAR)) + 1;
        CopyMemory(Wait->Name, Names[i], Wait->NameLength - 1);
        Status = NtFsControlFile(Root, NULL, NULL, NULL, &IoStatus, FSCTL_PIPE_WAIT, Buffer, sizeof(Buffer), NULL, 0);
        ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "waiting for %S and half a character returned %lx\n", Names[i], Status);
    }
    CloseHandle(Root);
}

START_TEST(WaitNamedPipeName)
{
    WCHAR Doubled[MAX_PATH], Collapsed[MAX_PATH], Missing[MAX_PATH], Below[MAX_PATH];
    CHAR DoubledA[MAX_PATH];
    BYTE Buffer[sizeof(FILE_NAME_INFO) + MAX_PATH * sizeof(WCHAR)];
    FILE_NAME_INFO *NameInfo = (FILE_NAME_INFO *)Buffer;
    WCHAR Expected[MAX_PATH];
    HANDLE Server, Client;
    DWORD Error;
    BOOL Result;

    TestAlias();
    TestOddLength();

    StringCchPrintfW(Doubled, ARRAYSIZE(Doubled), L"\\\\.\\pipe\\lnt_wait_%lu\\\\pipe\\inner", GetCurrentProcessId());
    StringCchPrintfW(Collapsed, ARRAYSIZE(Collapsed), L"\\\\.\\pipe\\lnt_wait_%lu\\pipe\\inner", GetCurrentProcessId());
    StringCchPrintfW(Missing, ARRAYSIZE(Missing), L"\\\\.\\pipe\\lnt_wait_%lu\\\\pipe\\missing", GetCurrentProcessId());
    StringCchPrintfW(Below, ARRAYSIZE(Below), L"\\\\.\\pipe\\lnt_wait_%lu\\pipe\\inner\\below", GetCurrentProcessId());
    StringCchPrintfA(DoubledA, ARRAYSIZE(DoubledA), "\\\\.\\pipe\\lnt_wait_%lu\\\\pipe\\inner", GetCurrentProcessId());
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"\\lnt_wait_%lu\\pipe\\inner", GetCurrentProcessId());

    Server = CreateNamedPipeW(Doubled, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, PIPE_UNLIMITED_INSTANCES,
                              0, 0, 5000, NULL);
    ok(Server != INVALID_HANDLE_VALUE, "CreateNamedPipeW with an empty name component failed: %lu\n", GetLastError());
    if (Server == INVALID_HANDLE_VALUE)
        return;

    ZeroMemory(Buffer, sizeof(Buffer));
    Result = GetFileInformationByHandleEx(Server, FileNameInfo, NameInfo, sizeof(Buffer));
    ok(Result, "GetFileInformationByHandleEx failed: %lu\n", GetLastError());
    if (Result)
    {
        ok(NameInfo->FileNameLength == wcslen(Expected) * sizeof(WCHAR) &&
           !_wcsnicmp(NameInfo->FileName, Expected, wcslen(Expected)),
           "server pipe name is %.*ls\n", (int)(NameInfo->FileNameLength / sizeof(WCHAR)), NameInfo->FileName);
    }

    SetLastError(0xdeadbeef);
    Result = WaitNamedPipeW(Doubled, NMPWAIT_USE_DEFAULT_WAIT);
    Error = GetLastError();
    ok(!Result && Error == ERROR_FILE_NOT_FOUND, "WaitNamedPipeW with an empty name component returned %d, error %lu\n",
       Result, Error);

    SetLastError(0xdeadbeef);
    Result = WaitNamedPipeA(DoubledA, NMPWAIT_USE_DEFAULT_WAIT);
    Error = GetLastError();
    ok(!Result && Error == ERROR_FILE_NOT_FOUND, "WaitNamedPipeA with an empty name component returned %d, error %lu\n",
       Result, Error);

    SetLastError(0xdeadbeef);
    Result = WaitNamedPipeW(Below, NMPWAIT_USE_DEFAULT_WAIT);
    Error = GetLastError();
    ok(!Result && Error == ERROR_FILE_NOT_FOUND, "WaitNamedPipeW with a name below the pipe returned %d, error %lu\n",
       Result, Error);

    SetLastError(0xdeadbeef);
    Result = WaitNamedPipeW(Collapsed, NMPWAIT_USE_DEFAULT_WAIT);
    Error = GetLastError();
    ok(Result, "WaitNamedPipeW with the collapsed name failed: %lu\n", Error);

    SetLastError(0xdeadbeef);
    Result = WaitNamedPipeW(Missing, NMPWAIT_USE_DEFAULT_WAIT);
    Error = GetLastError();
    ok(!Result && Error == ERROR_FILE_NOT_FOUND, "WaitNamedPipeW for a missing pipe returned %d, error %lu\n",
       Result, Error);

    Client = CreateFileW(Doubled, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Client != INVALID_HANDLE_VALUE, "CreateFileW with an empty name component failed: %lu\n", GetLastError());
    if (Client != INVALID_HANDLE_VALUE)
        CloseHandle(Client);
    CloseHandle(Server);
}
