/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Legacy DLL load behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define _CRT_OBSOLETE_NO_WARNINGS
#define _CRT_ENABLE_OBSOLETE_LOADLIBRARY_FUNCTIONS
#include <apitest.h>
#include <errno.h>
#include <process.h>
#include <windows.h>
static void CheckLoadFailure(const char *Label, char *Name, unsigned long ExpectedLast)
{
    intptr_t Handle;
    int Error;
    unsigned long Last;

    errno = 7;
    SetLastError(7);
    Handle = _loaddll(Name);
    Error = errno;
    Last = GetLastError();
    ok(Handle == 0, "_loaddll %s returned %p\n", Label, (void *)Handle);
    ok(Error == 7, "_loaddll %s errno %d\n", Label, Error);
    ok(Last == ExpectedLast, "_loaddll %s last error %lx expected %lx\n", Label, Last, ExpectedLast);
}

static void CheckValidLoad(const char *Label, intptr_t Handle)
{
    ok(Handle != 0, "_loaddll %s returned null\n", Label);
}

static void CheckUnload(const char *Label, intptr_t Handle, int Expected)
{
    int Result;
    int Error;
    unsigned long Last;

    errno = 7;
    SetLastError(7);
    Result = _unloaddll(Handle);
    Error = errno;
    Last = GetLastError();
    ok(Result == Expected, "_unloaddll %s returned %d expected %d\n", Label, Result, Expected);
    ok(Error == 7, "_unloaddll %s errno %d\n", Label, Error);
    ok(Last == (Expected ? ERROR_MOD_NOT_FOUND : 7), "_unloaddll %s last error %lx\n", Label, Last);
}

START_TEST(legacy_dll_load)
{
    intptr_t Handle1;
    intptr_t Handle2;
    int Error;
    unsigned long Last;

    CheckLoadFailure("empty", "", ERROR_INVALID_PARAMETER);
    CheckLoadFailure("missing", "definitely-not-a-real-module.dll", ERROR_MOD_NOT_FOUND);

    errno = 7;
    SetLastError(7);
    Handle1 = _loaddll("ucrtbase.dll");
    Error = errno;
    Last = GetLastError();
    CheckValidLoad("first", Handle1);
    ok(Error == 7, "_loaddll first errno %d\n", Error);
    ok(Last == 7, "_loaddll first last error %lx\n", Last);

    errno = 7;
    SetLastError(7);
    Handle2 = _loaddll("ucrtbase.dll");
    Error = errno;
    Last = GetLastError();
    CheckValidLoad("second", Handle2);
    ok(Handle1 == Handle2, "_loaddll repeated handle differs\n");
    ok(Error == 7, "_loaddll second errno %d\n", Error);
    ok(Last == 7, "_loaddll second last error %lx\n", Last);

    CheckUnload("zero", 0, ERROR_MOD_NOT_FOUND);
    CheckUnload("first", Handle1, 0);
    CheckUnload("second", Handle2, 0);
}
