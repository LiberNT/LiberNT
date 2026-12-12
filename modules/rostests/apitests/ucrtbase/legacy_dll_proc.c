/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Legacy DLL procedure lookup behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define _CRT_OBSOLETE_NO_WARNINGS
#define _CRT_ENABLE_OBSOLETE_LOADLIBRARY_FUNCTIONS
#include <apitest.h>
#include <errno.h>
#include <process.h>
#include <windows.h>
static void CheckProc(const char *Label, intptr_t Handle, char *Name, intptr_t Ordinal,
                      int ExpectedPresent, unsigned long ExpectedLast)
{
    _GetDllProcAddrProcType Proc;
    int Error;
    unsigned long Last;

    errno = 7;
    SetLastError(7);
    Proc = _getdllprocaddr(Handle, Name, Ordinal);
    Error = errno;
    Last = GetLastError();
    ok((Proc != NULL) == ExpectedPresent, "_getdllprocaddr %s returned %p\n", Label, (void *)Proc);
    ok(Error == 7, "_getdllprocaddr %s errno %d\n", Label, Error);
    ok(Last == ExpectedLast, "_getdllprocaddr %s last error %lx expected %lx\n", Label, Last, ExpectedLast);
}

START_TEST(legacy_dll_proc)
{
    intptr_t Handle1;
    intptr_t Handle2;

    Handle1 = _loaddll("ucrtbase.dll");
    Handle2 = _loaddll("ucrtbase.dll");
    ok(Handle1 != 0, "_loaddll first returned null\n");
    ok(Handle2 != 0, "_loaddll second returned null\n");
    ok(Handle1 == Handle2, "_loaddll repeated handle differs\n");

    CheckProc("name", Handle1, "_loaddll", -1, 1, 7);
    CheckProc("missing-name", Handle1, "definitely_not_an_export", -1, 0, ERROR_PROC_NOT_FOUND);
    CheckProc("name-ordinal0", Handle1, "_loaddll", 0, 0, 7);
    CheckProc("null-65536", Handle1, NULL, 65536, 0, 7);
    CheckProc("null-handle", 0, "_loaddll", -1, 0, ERROR_PROC_NOT_FOUND);

    _unloaddll(Handle1);
    _unloaddll(Handle2);
}
