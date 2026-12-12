/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for lowio OS handle conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include "lowio_testlib.h"
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef intptr_t (__cdecl *GETOSFHANDLE)(int);
typedef int (__cdecl *OPENOSFHANDLE)(intptr_t, int);

typedef struct
{
    int Flags;
    const char *Name;
} FLAG_CASE;

typedef struct
{
    int Flags;
    const char *Name;
    unsigned int Length;
    unsigned char Bytes[4];
} WRITE_CASE;

static const FLAG_CASE FlagCases[] =
{
    {0, "zero"},
    {_O_BINARY, "binary"},
    {_O_TEXT, "text"},
    {_O_APPEND, "append"},
    {_O_NOINHERIT, "noinherit"},
    {_O_WTEXT, "wtext"},
    {_O_U8TEXT, "u8text"},
    {0x80000000, "highflag"},
};

static const WRITE_CASE WriteCases[] =
{
    {0, "zero", 2, {'a', '\n', 0, 0}},
    {_O_TEXT, "text", 3, {'a', '\r', '\n', 0}},
    {_O_WTEXT, "wtext", 2, {'a', '\n', 0, 0}},
    {_O_U8TEXT, "u8text", 2, {'a', '\n', 0, 0}},
};

static GETOSFHANDLE p_get_osfhandle;
static OPENOSFHANDLE p_open_osfhandle;
static unsigned InvalidCount;

static void __cdecl InvalidHandler(const wchar_t *Expression,const wchar_t *Function,const wchar_t *File,unsigned Line,uintptr_t Reserved)
{
    ++InvalidCount;
}

static unsigned long DosErr(void)
{
    unsigned long Value = 999999;
    _get_doserrno(&Value);
    return Value;
}

static HANDLE MakeFile(const char *Path, const char *Text)
{
    DWORD Written = 0;
    HANDLE Handle = CreateFileA(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Handle != INVALID_HANDLE_VALUE && Text)
        WriteFile(Handle, Text, (DWORD)strlen(Text), &Written, NULL);
    return Handle;
}

static unsigned int ReadBytes(const char *Path, unsigned char *Buffer, unsigned int Capacity)
{
    DWORD Got = 0;
    HANDLE Handle = CreateFileA(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return 0;
    ReadFile(Handle, Buffer, Capacity, &Got, NULL);
    CloseHandle(Handle);
    return Got;
}

static void CloseWrapped(int Fd, HANDLE Handle)
{
    if (Fd >= 0)
        _close(Fd);
    else
        CloseHandle(Handle);
}

static void CheckWrap(const FLAG_CASE *Case)
{
    char Path[64];
    HANDLE Handle;
    int Fd;

    snprintf(Path, sizeof(Path), "open_osfh_wrap_%s.tmp", Case->Name);
    DeleteFileA(Path);
    Handle = MakeFile(Path, "xy");
    ok(Handle != INVALID_HANDLE_VALUE, "Failed to create file for %s\n", Case->Name);
    if (Handle == INVALID_HANDLE_VALUE)
        return;

    errno = 7;
    _set_doserrno(8);
    Fd = p_open_osfhandle((intptr_t)Handle, Case->Flags);
    ok(Fd >= 0, "Wrapping with %s failed\n", Case->Name);
    ok(errno == 7, "errno for %s is %d\n", Case->Name, errno);
    ok(DosErr() == 8, "doserrno for %s is %lu\n", Case->Name, DosErr());
    ok(Fd < 0 || p_get_osfhandle(Fd) == (intptr_t)Handle, "Wrapped handle for %s does not round-trip\n", Case->Name);
    CloseWrapped(Fd, Handle);
    DeleteFileA(Path);
}

static void CheckWrite(const WRITE_CASE *Case)
{
    char Path[80];
    unsigned char Bytes[8] = {0};
    unsigned int Got;
    HANDLE Handle;
    int Fd, Written = -1;

    snprintf(Path, sizeof(Path), "open_osfh_write_%s.tmp", Case->Name);
    DeleteFileA(Path);
    Handle = MakeFile(Path, NULL);
    Fd = p_open_osfhandle((intptr_t)Handle, Case->Flags);
    if (Fd >= 0)
        Written = _write(Fd, "a\n", 2);
    CloseWrapped(Fd, Handle);
    Got = ReadBytes(Path, Bytes, sizeof(Bytes));
    ok(Fd >= 0, "Wrapping write file with %s failed\n", Case->Name);
    ok(Written == 2, "Write with %s returned %d\n", Case->Name, Written);
    ok(Got == Case->Length, "Read length with %s is %u\n", Case->Name, Got);
    ok(Got <= sizeof(Bytes) && memcmp(Bytes, Case->Bytes, Case->Length) == 0, "Written bytes with %s do not match\n", Case->Name);
    DeleteFileA(Path);
}

static void CheckAppend(void)
{
    unsigned char Bytes[8] = {0};
    unsigned int Got;
    HANDLE Handle;
    int Fd, Written = -1;

    DeleteFileA("open_osfh_append.tmp");
    Handle = MakeFile("open_osfh_append.tmp", "xy");
    Fd = p_open_osfhandle((intptr_t)Handle, _O_APPEND);
    if (Fd >= 0)
        Written = _write(Fd, "z", 1);
    CloseWrapped(Fd, Handle);
    Got = ReadBytes("open_osfh_append.tmp", Bytes, sizeof(Bytes));
    ok(Fd >= 0, "Wrapping append file failed\n");
    ok(Written == 1, "Append write returned %d\n", Written);
    ok(Got == 3, "Append file length is %u\n", Got);
    ok(memcmp(Bytes, "xyz", 3) == 0, "Append bytes do not match\n");
    DeleteFileA("open_osfh_append.tmp");
}

static void CheckOwnership(void)
{
    HANDLE Handle;
    DWORD Type, LastError;
    int Fd;

    DeleteFileA("open_osfh_owner.tmp");
    Handle = MakeFile("open_osfh_owner.tmp", "xy");
    Fd = p_open_osfhandle((intptr_t)Handle, 0);
    CloseWrapped(Fd, Handle);
    Type = GetFileType(Handle);
    LastError = GetLastError();
    ok(Fd >= 0, "Wrapping ownership file failed\n");
    ok(Type == FILE_TYPE_UNKNOWN, "Closed file type is %lu\n", Type);
    ok(LastError == ERROR_INVALID_HANDLE, "Closed handle error is %lu\n", LastError);
    DeleteFileA("open_osfh_owner.tmp");
}

static void CheckPipe(void)
{
    HANDLE ReadHandle = NULL, WriteHandle = NULL;
    char Bytes[4] = {0};
    int ReadFd = -1, WriteFd = -1, Written = -1, Got = -1;

    ok(CreatePipe(&ReadHandle, &WriteHandle, NULL, 0) != 0, "CreatePipe failed\n");
    if (!ReadHandle || !WriteHandle)
        return;
    ReadFd = p_open_osfhandle((intptr_t)ReadHandle, 0);
    WriteFd = p_open_osfhandle((intptr_t)WriteHandle, 0);
    if (WriteFd >= 0)
        Written = _write(WriteFd, "abc", 3);
    CloseWrapped(WriteFd, WriteHandle);
    if (ReadFd >= 0)
        Got = _read(ReadFd, Bytes, 3);
    CloseWrapped(ReadFd, ReadHandle);
    ok(ReadFd >= 0, "Wrapping pipe read handle failed\n");
    ok(WriteFd >= 0, "Wrapping pipe write handle failed\n");
    ok(Written == 3, "Pipe write returned %d\n", Written);
    ok(Got == 3, "Pipe read returned %d\n", Got);
    ok(memcmp(Bytes, "abc", 3) == 0, "Pipe bytes do not match\n");
}

static void CheckInvalidHandle(intptr_t Handle, unsigned ExpectedError)
{
    int Fd;

    errno = 7;
    _set_doserrno(8);
    Fd = p_open_osfhandle(Handle, 0);
    ok(Fd == -1, "Invalid operating-system handle unexpectedly wrapped\n");
    ok(errno == EBADF, "errno is %d\n", errno);
    ok(DosErr() == ExpectedError, "doserrno is %lu\n", DosErr());
    ok(InvalidCount == 0, "Invalid operating-system handle invoked the invalid-parameter handler\n");
}

static void RunLowioOpenOsfhandle(void)
{
    HMODULE Dll = GetModuleHandleA(TEST_DLL_NAME);
    size_t Index;

    p_get_osfhandle = (GETOSFHANDLE)GetProcAddress(Dll, "_get_osfhandle");
    p_open_osfhandle = (OPENOSFHANDLE)GetProcAddress(Dll, "_open_osfhandle");
    ok(p_get_osfhandle != NULL, "_get_osfhandle is not exported\n");
    ok(p_open_osfhandle != NULL, "_open_osfhandle is not exported\n");
    if (!p_get_osfhandle || !p_open_osfhandle)
        return;

    _set_invalid_parameter_handler(InvalidHandler);
    for (Index = 0; Index < sizeof(FlagCases) / sizeof(FlagCases[0]); ++Index)
        CheckWrap(&FlagCases[Index]);
    for (Index = 0; Index < sizeof(WriteCases) / sizeof(WriteCases[0]); ++Index)
        CheckWrite(&WriteCases[Index]);
    CheckAppend();
    CheckOwnership();
    CheckPipe();
    CheckInvalidHandle(0, ERROR_INVALID_HANDLE);
    CheckInvalidHandle((intptr_t)INVALID_HANDLE_VALUE, ERROR_INVALID_HANDLE);
}

START_TEST(lowio_open_osfhandle)
{
    char OriginalDirectory[MAX_PATH];
    _invalid_parameter_handler OldHandler;

    if (!StartLowioWorkDir(OriginalDirectory, ARRAYSIZE(OriginalDirectory)))
    {
        ok(0, "failed to create the lowio test directory\n");
        return;
    }
    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    RunLowioOpenOsfhandle();
    _set_invalid_parameter_handler(OldHandler);
    EndLowioWorkDir(OriginalDirectory);
}
