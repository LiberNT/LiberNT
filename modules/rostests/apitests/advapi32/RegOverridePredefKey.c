/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test who owns the key handle given to RegOverridePredefKey
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static
DWORD
ReadMark(HKEY Key)
{
    DWORD Value = 0, Size = sizeof(Value);

    if (RegQueryValueExW(Key, L"Mark", NULL, NULL, (PBYTE)&Value, &Size) != ERROR_SUCCESS)
        return 0;
    return Value;
}

static
HKEY
CreateMarkedKey(PCWSTR Name, DWORD Mark)
{
    HKEY Key;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Name, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "Could not create %ls, error %ld\n", Name, Error);
    if (Error != ERROR_SUCCESS)
        return NULL;
    Error = RegSetValueExW(Key, L"Mark", 0, REG_DWORD, (const BYTE *)&Mark, sizeof(Mark));
    ok(Error == ERROR_SUCCESS, "Could not mark %ls, error %ld\n", Name, Error);
    return Key;
}

START_TEST(RegOverridePredefKey)
{
    static const WCHAR FirstName[] = L"Software\\LiberNT_Override1";
    static const WCHAR SecondName[] = L"Software\\LiberNT_Override2";
    HKEY First, Second;

    First = CreateMarkedKey(FirstName, 1);
    Second = CreateMarkedKey(SecondName, 2);
    if (First != NULL && Second != NULL)
    {
        ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, First), ERROR_SUCCESS);
        ok_long(ReadMark(HKEY_CLASSES_ROOT), 1);
        ok_long(ReadMark(First), 1);

        /* A second override and the default both leave the handles of the caller open */
        ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, Second), ERROR_SUCCESS);
        ok_long(ReadMark(HKEY_CLASSES_ROOT), 2);
        ok_long(ReadMark(First), 1);
        ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, NULL), ERROR_SUCCESS);
        ok_long(ReadMark(HKEY_CLASSES_ROOT), 0);
        ok_long(ReadMark(Second), 2);

        /* The override stays when the caller closes its handle */
        ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, Second), ERROR_SUCCESS);
        ok_long(RegCloseKey(Second), ERROR_SUCCESS);
        Second = NULL;
        ok_long(ReadMark(HKEY_CLASSES_ROOT), 2);
        ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, NULL), ERROR_SUCCESS);
        ok_long(ReadMark(HKEY_CLASSES_ROOT), 0);
    }

    if (First != NULL)
        ok_long(RegCloseKey(First), ERROR_SUCCESS);
    if (Second != NULL)
        ok_long(RegCloseKey(Second), ERROR_SUCCESS);
    RegDeleteKeyW(HKEY_CURRENT_USER, FirstName);
    RegDeleteKeyW(HKEY_CURRENT_USER, SecondName);
}
