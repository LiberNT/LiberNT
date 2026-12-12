/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _getpid
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>

typedef int (__cdecl *PFN_GETPID)(void);

START_TEST(misc_getpid)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_GETPID GetPid;
    int First, Second, ErrnoAfter;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    GetPid = (PFN_GETPID)GetProcAddress(Ucrtbase, "_getpid");
    ok(GetPid != NULL, "_getpid is not exported\n");
    if (GetPid == NULL)
        return;

    errno = 7;
    First = GetPid();
    Second = GetPid();
    ErrnoAfter = errno;
    ok(First == (int)GetCurrentProcessId(), "_getpid returned %d, current process id is %lu\n",
       First, (unsigned long)GetCurrentProcessId());
    ok(Second == First, "_getpid returned %d and then %d\n", First, Second);
    ok(ErrnoAfter == 7, "_getpid changed errno from 7 to %d\n", ErrnoAfter);
}
