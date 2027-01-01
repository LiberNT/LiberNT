/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A symbol session lasts until every SymInitialize has had its SymCleanup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dbghelp.h>

#define MODULE_BASE 0x10000000

static
VOID
CheckOpen(PCSTR Path, BOOL Invade, BOOL Expected)
{
    DWORD Error;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = SymInitialize(GetCurrentProcess(), Path, Invade);
    Error = GetLastError();
    ok(!Result == !Expected, "%s: result %d, error %lu\n", Path, Result, Error);
    if (!Expected)
        ok(Error == ERROR_INVALID_PARAMETER, "%s: error %lu\n", Path, Error);
}

static
VOID
CheckClose(BOOL Expected)
{
    DWORD Error;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = SymCleanup(GetCurrentProcess());
    Error = GetLastError();
    ok(!Result == !Expected, "SymCleanup: result %d, error %lu\n", Result, Error);
    if (!Expected)
        ok(Error == ERROR_INVALID_HANDLE, "SymCleanup: error %lu\n", Error);
}

static
VOID
CheckPath(PCSTR Expected)
{
    CHAR Path[MAX_PATH] = "";
    BOOL Result = SymGetSearchPath(GetCurrentProcess(), Path, sizeof(Path));

    ok(Result == (Expected != NULL), "SymGetSearchPath: result %d\n", Result);
    if (Expected)
        ok(!strcmp(Path, Expected), "Path %s, expected %s\n", Path, Expected);
}

START_TEST(SymSessions)
{
    CHAR Module[MAX_PATH];

    CheckClose(FALSE);
    CheckOpen("C:\\one", FALSE, TRUE);
    CheckOpen("C:\\two", FALSE, TRUE);
    CheckPath("C:\\one");
    CheckOpen("C:\\three", TRUE, FALSE);
    CheckPath("C:\\one");

    GetModuleFileNameA(GetModuleHandleA("kernel32.dll"), Module, sizeof(Module));
    ok(SymLoadModuleEx(GetCurrentProcess(), NULL, Module, NULL, MODULE_BASE, 0x1000, NULL, 0) == MODULE_BASE,
       "SymLoadModuleEx failed with %lu\n", GetLastError());
    CheckClose(TRUE);
    ok(SymGetModuleBase64(GetCurrentProcess(), MODULE_BASE + 0x10) == MODULE_BASE, "The first cleanup dropped the module\n");
    CheckPath("C:\\one");
    CheckClose(TRUE);
    CheckPath(NULL);
    CheckClose(FALSE);

    CheckOpen("C:\\one", TRUE, TRUE);
    CheckOpen("C:\\one", TRUE, FALSE);
    CheckClose(TRUE);
    CheckClose(FALSE);
}
