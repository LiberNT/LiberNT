/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests WcsGetUsePerUserProfiles for devices without a setting
 * COPYRIGHT:   Copyright 2027 Takayoshi Kawamorita
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <icm.h>

#define MONITOR_CLASS L"{4d36e96e-e325-11ce-bfc1-08002be10318}"

static void Check(PCWSTR Name, DWORD Class, BOOL *Value, BOOL Result, BOOL Expected, DWORD Error)
{
    BOOL Got;

    SetLastError(0xdeadbeef);
    Got = WcsGetUsePerUserProfiles(Name, Class, Value);
    ok(Got == Result, "%ls, %#lx: returned %d\n", Name ? Name : L"(null)", Class, Got);
    if (!Result)
        ok(GetLastError() == Error, "%ls, %#lx: error %lu\n", Name ? Name : L"(null)", Class, GetLastError());
    if (Value)
        ok(*Value == Expected, "%ls, %#lx: value %d\n", Name ? Name : L"(null)", Class, *Value);
}

static void Query(PCWSTR Name, DWORD Class, BOOL Result, BOOL Expected)
{
    BOOL Value = 77;

    Check(Name, Class, &Value, Result, Result ? Expected : 77, ERROR_INVALID_PARAMETER);
}

START_TEST(PerUserProfiles)
{
    Query(NULL, CLASS_MONITOR, FALSE, FALSE);
    Query(L"unknown", 0, FALSE, FALSE);
    Query(L"unknown", 0x78787878, FALSE, FALSE);
    Check(L"unknown", CLASS_MONITOR, NULL, FALSE, FALSE, ERROR_INVALID_PARAMETER);
    Query(L"", CLASS_MONITOR, TRUE, FALSE);
    Query(L"unknown", CLASS_MONITOR, TRUE, FALSE);
    Query(L"unknown", CLASS_PRINTER, TRUE, FALSE);
    Query(L"unknown", CLASS_SCANNER, TRUE, FALSE);
    Query(L"MONITOR\\TEST\\" MONITOR_CLASS L"\\7777", CLASS_MONITOR, TRUE, FALSE);
}
