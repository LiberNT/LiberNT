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
#include <stdlib.h>
#include <sys/stat.h>

typedef intptr_t (__cdecl *GETOSFHANDLE)(int);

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

static void CheckInvalid(GETOSFHANDLE Function, int Fd, unsigned ExpectedCount)
{
    intptr_t Handle;

    errno = 7;
    _set_doserrno(8);
    Handle = Function(Fd);
    ok(Handle == (intptr_t)-1, "Expected failure for descriptor %d\n", Fd);
    ok(errno == EBADF, "errno is %d\n", errno);
    ok(DosErr() == 0, "doserrno is %lu\n", DosErr());
    ok(InvalidCount == ExpectedCount, "Invalid-parameter count is %u, expected %u\n", InvalidCount, ExpectedCount);
}

static void RunLowioGetOsfhandle(void)
{
    HMODULE Dll = GetModuleHandleA(TEST_DLL_NAME);
    GETOSFHANDLE p_get_osfhandle = (GETOSFHANDLE)GetProcAddress(Dll, "_get_osfhandle");
    const char *Path = "get_osfhandle_test.tmp";
    intptr_t Handle;
    int Fd;

    ok(p_get_osfhandle != NULL, "_get_osfhandle is not exported\n");
    if (!p_get_osfhandle)
        return;

    _set_invalid_parameter_handler(InvalidHandler);
    DeleteFileA(Path);
    Fd = _open(Path, _O_CREAT | _O_TRUNC | _O_RDWR | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "Failed to create the test file\n");
    if (Fd < 0)
        return;

    errno = 7;
    _set_doserrno(8);
    Handle = p_get_osfhandle(Fd);
    ok(Handle != (intptr_t)-1, "Valid descriptor failed\n");
    ok(errno == 7, "errno is %d\n", errno);
    ok(DosErr() == 8, "doserrno is %lu\n", DosErr());
    ok(GetFileType((HANDLE)Handle) == FILE_TYPE_DISK, "File type is %lu\n", GetFileType((HANDLE)Handle));
    ok(InvalidCount == 0, "Valid descriptor invoked the invalid-parameter handler\n");
    _close(Fd);

    CheckInvalid(p_get_osfhandle, Fd, 1);
    CheckInvalid(p_get_osfhandle, -1, 2);
    CheckInvalid(p_get_osfhandle, 8192, 3);
    DeleteFileA(Path);
}

START_TEST(lowio_get_osfhandle)
{
    char OriginalDirectory[MAX_PATH];
    _invalid_parameter_handler OldHandler;

    if (!StartLowioWorkDir(OriginalDirectory, ARRAYSIZE(OriginalDirectory)))
    {
        ok(0, "failed to create the lowio test directory\n");
        return;
    }
    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    RunLowioGetOsfhandle();
    _set_invalid_parameter_handler(OldHandler);
    EndLowioWorkDir(OriginalDirectory);
}
