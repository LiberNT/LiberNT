/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the error LoadLibrary reports for an empty or missing module name
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static void
CheckFailure(
    _In_ PCSTR Label,
    _In_opt_ HMODULE Module,
    _In_ DWORD Expected)
{
    DWORD Error = GetLastError();

    ok(Module == NULL, "%s returned %p\n", Label, Module);
    ok(Error == Expected, "%s last error %lu, expected %lu\n", Label, Error, Expected);
}

START_TEST(LoadLibraryEmptyName)
{
    HMODULE Module;

    SetLastError(0xdeadbeef);
    Module = LoadLibraryA("");
    CheckFailure("LoadLibraryA(\"\")", Module, ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    Module = LoadLibraryW(L"");
    CheckFailure("LoadLibraryW(L\"\")", Module, ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    Module = LoadLibraryExA("", NULL, 0);
    CheckFailure("LoadLibraryExA(\"\")", Module, ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    Module = LoadLibraryExW(L"", NULL, 0);
    CheckFailure("LoadLibraryExW(L\"\")", Module, ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    Module = LoadLibraryExW(L"", NULL, LOAD_LIBRARY_AS_DATAFILE);
    CheckFailure("LoadLibraryExW(L\"\", AS_DATAFILE)", Module, ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    Module = LoadLibraryExW(NULL, NULL, 0);
    CheckFailure("LoadLibraryExW(NULL)", Module, ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    Module = LoadLibraryExA(NULL, NULL, 0);
    CheckFailure("LoadLibraryExA(NULL)", Module, ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    Module = LoadLibraryExW(L"definitely-not-a-real-module.dll", NULL, 0);
    CheckFailure("LoadLibraryExW(missing)", Module, ERROR_MOD_NOT_FOUND);
}
