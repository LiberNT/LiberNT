/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that OOBEComplete reports whether the first-run setup is over
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

typedef BOOL (WINAPI *PFN_OOBE_COMPLETE)(PBOOL);

static BOOL
ReadExpected(
    _Out_ PBOOL Expected)
{
    DWORD Value = 0, Size = sizeof(Value);
    LONG Error;

    Error = RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\Setup", L"OOBEInProgress", RRF_RT_REG_DWORD,
                         NULL, &Value, &Size);
    ok(Error == ERROR_SUCCESS || Error == ERROR_FILE_NOT_FOUND, "RegGetValueW returned %ld\n", Error);
    *Expected = Error == ERROR_FILE_NOT_FOUND || Value == 0;
    return Error == ERROR_SUCCESS || Error == ERROR_FILE_NOT_FOUND;
}

static void
TestModule(PCWSTR Name, BOOL Expected)
{
    PFN_OOBE_COMPLETE pOOBEComplete;
    HMODULE Module;
    BOOL Result, Complete;

    Module = LoadLibraryW(Name);
    ok(Module != NULL, "%S: LoadLibraryW failed, error %lu\n", Name, GetLastError());
    if (!Module)
        return;

    pOOBEComplete = (PFN_OOBE_COMPLETE)GetProcAddress(Module, "OOBEComplete");
    ok(pOOBEComplete != NULL, "%S: OOBEComplete is missing\n", Name);
    if (pOOBEComplete)
    {
        SetLastError(0xdeadbeef);
        Result = pOOBEComplete(NULL);
        ok(Result == FALSE, "%S: got %d\n", Name, Result);
        ok_err(ERROR_INVALID_PARAMETER);

        Complete = 77;
        SetLastError(0xdeadbeef);
        Result = pOOBEComplete(&Complete);
        ok(Result == TRUE, "%S: got %d\n", Name, Result);
        ok_err(0xdeadbeef);
        ok(Complete == Expected, "%S: got %d, expected %d\n", Name, Complete, Expected);
    }
    FreeLibrary(Module);
}

START_TEST(OOBEComplete)
{
    BOOL Expected;

    if (!ReadExpected(&Expected))
        return;

    trace("The first-run setup is %s\n", Expected ? "over" : "in progress");
    TestModule(L"kernel32.dll", Expected);
    TestModule(L"api-ms-win-oobe-notification-l1-1-0.dll", Expected);
}
