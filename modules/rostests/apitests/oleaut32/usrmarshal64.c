/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exports of the oleaut32 64-bit user-marshal routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

static const char *const UserMarshal64Routines[] =
{
    "BSTR_UserSize64",
    "BSTR_UserMarshal64",
    "BSTR_UserUnmarshal64",
    "BSTR_UserFree64",
    "VARIANT_UserSize64",
    "VARIANT_UserMarshal64",
    "VARIANT_UserUnmarshal64",
    "VARIANT_UserFree64",
    "LPSAFEARRAY_UserSize64",
    "LPSAFEARRAY_UserMarshal64",
    "LPSAFEARRAY_UserUnmarshal64",
    "LPSAFEARRAY_UserFree64",
};

START_TEST(usrmarshal64)
{
    HMODULE Module;
    ULONG Index;

    if (sizeof(void *) < 8)
    {
        skip("the 64-bit user-marshal routines exist only in 64-bit oleaut32\n");
        return;
    }

    Module = LoadLibraryW(L"oleaut32.dll");
    ok(Module != NULL, "LoadLibraryW(oleaut32.dll) failed, error %lu\n", GetLastError());
    if (!Module)
        return;

    for (Index = 0; Index < ARRAYSIZE(UserMarshal64Routines); Index++)
    {
        ok(GetProcAddress(Module, UserMarshal64Routines[Index]) != NULL,
           "%s is not exported\n", UserMarshal64Routines[Index]);
    }

    FreeLibrary(Module);
}
