/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the registry record of the Direct3D compositor's renderer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/compinfo.h"

#define TEST_ROOT L"Software\\LiberNT\\Tests\\dwm_composition_info"

static void CheckValues(HKEY Root, PCWSTR Renderer, DWORD FeatureLevel, DWORD Software, ULONGLONG Luid)
{
    WCHAR Text[64];
    DWORD Dword, Type, Size;
    ULONGLONG Qword;
    HKEY Key;

    ok_long(RegOpenKeyExW(Root, DWM_COMPOSITION_INFO_KEY, 0, KEY_QUERY_VALUE, &Key), ERROR_SUCCESS);
    Size = sizeof(Text);
    ok_long(RegQueryValueExW(Key, L"Renderer", NULL, &Type, (BYTE *)Text, &Size), ERROR_SUCCESS);
    ok_long(Type, REG_SZ);
    ok_long(Size, (LONG)((wcslen(Renderer) + 1) * sizeof(WCHAR)));
    ok(!wcscmp(Text, Renderer), "Renderer %S\n", Text);
    Size = sizeof(Dword);
    ok_long(RegQueryValueExW(Key, L"FeatureLevel", NULL, &Type, (BYTE *)&Dword, &Size), ERROR_SUCCESS);
    ok_long(Type, REG_DWORD);
    ok_hex(Dword, FeatureLevel);
    Size = sizeof(Dword);
    ok_long(RegQueryValueExW(Key, L"Software", NULL, &Type, (BYTE *)&Dword, &Size), ERROR_SUCCESS);
    ok_long(Type, REG_DWORD);
    ok_long(Dword, Software);
    Size = sizeof(Qword);
    ok_long(RegQueryValueExW(Key, L"AdapterLuid", NULL, &Type, (BYTE *)&Qword, &Size), ERROR_SUCCESS);
    ok_long(Type, REG_QWORD);
    ok(Qword == Luid, "AdapterLuid %I64x\n", Qword);
    RegCloseKey(Key);
}

static void CheckChildOption(HKEY Root, PCWSTR Path, LONG Expected)
{
    HKEY Parent, Child;
    LONG Error;

    ok_long(RegOpenKeyExW(Root, Path, 0, KEY_CREATE_SUB_KEY, &Parent), ERROR_SUCCESS);
    Error = RegCreateKeyExW(Parent, L"NonVolatileChild", 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Child, NULL);
    ok(Error == Expected, "%S: non-volatile child %ld, expected %ld\n", Path, Error, Expected);
    if (Error == ERROR_SUCCESS)
    {
        RegCloseKey(Child);
        ok_long(RegDeleteKeyW(Parent, L"NonVolatileChild"), ERROR_SUCCESS);
    }
    RegCloseKey(Parent);
}

START_TEST(composition_info)
{
    LUID First = {0x1234, 0x56};
    LUID Second = {0x9abc, 0};
    HKEY Root, Key;

    RegDeleteTreeW(HKEY_CURRENT_USER, TEST_ROOT);
    ok_long(RegCreateKeyExW(HKEY_CURRENT_USER, TEST_ROOT, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Root, NULL),
            ERROR_SUCCESS);

    ok_long(DwmPublishCompositionInfo(Root, L"Basic Render", 0xb000, TRUE, First), ERROR_SUCCESS);
    CheckValues(Root, L"Basic Render", 0xb000, 1, 0x0000005600001234ull);

    CheckChildOption(Root, DWM_COMPOSITION_INFO_KEY, ERROR_CHILD_MUST_BE_VOLATILE);
    CheckChildOption(Root, DWM_COMPOSITION_PARENT_KEY, ERROR_SUCCESS);
    CheckChildOption(Root, L"Software\\LiberNT", ERROR_SUCCESS);

    ok_long(DwmPublishCompositionInfo(Root, L"GPU", 0xc100, FALSE, Second), ERROR_SUCCESS);
    CheckValues(Root, L"GPU", 0xc100, 0, 0x9abcull);

    ok_long(DwmRemoveCompositionInfo(Root), ERROR_SUCCESS);
    ok_long(RegOpenKeyExW(Root, DWM_COMPOSITION_INFO_KEY, 0, KEY_QUERY_VALUE, &Key), ERROR_FILE_NOT_FOUND);
    ok_long(RegOpenKeyExW(Root, DWM_COMPOSITION_PARENT_KEY, 0, KEY_QUERY_VALUE, &Key), ERROR_SUCCESS);
    RegCloseKey(Key);
    ok_long(DwmRemoveCompositionInfo(Root), ERROR_FILE_NOT_FOUND);

    RegCloseKey(Root);
    ok_long(RegDeleteTreeW(HKEY_CURRENT_USER, TEST_ROOT), ERROR_SUCCESS);
}
