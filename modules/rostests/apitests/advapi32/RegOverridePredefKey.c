/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test who owns the key handle given to RegOverridePredefKey
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define UNKNOWN_KEY ((HKEY)(ULONG_PTR)0x7FFFFFF0)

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
DWORD
ReadChildMark(HKEY Key, BOOL Extended)
{
    DWORD Value;
    HKEY Child;
    LONG Error;

    Error = Extended ? RegOpenKeyExW(Key, L"LiberNT_Child", 0, KEY_READ, &Child)
                     : RegOpenKeyW(Key, L"LiberNT_Child", &Child);
    if (Error != ERROR_SUCCESS)
        return 0;
    Value = ReadMark(Child);
    RegCloseKey(Child);
    return Value;
}

/* The two ways to open a key do not have to look at the same table */
#define ok_mapping(Key, Mark) \
    do \
    { \
        ok_long(ReadChildMark(Key, TRUE), Mark); \
        ok_long(ReadChildMark(Key, FALSE), Mark); \
    } while (0)

static
BOOL
CreateMarkedKey(HKEY Root, PCWSTR Name, DWORD Mark, PHKEY Key)
{
    HKEY Child = NULL;
    LONG Error;

    Error = RegCreateKeyExW(Root, Name, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, Key, NULL);
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(*Key, L"Mark", 0, REG_DWORD, (const BYTE *)&Mark, sizeof(Mark));
    if (Error == ERROR_SUCCESS)
        Error = RegCreateKeyExW(*Key, L"LiberNT_Child", 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Child, NULL);
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Child, L"Mark", 0, REG_DWORD, (const BYTE *)&Mark, sizeof(Mark));
    if (Child != NULL)
        RegCloseKey(Child);
    ok(Error == ERROR_SUCCESS, "Could not create the key %ls, error %ld\n", Name, Error);
    return Error == ERROR_SUCCESS;
}

static
VOID
TestOverride(HKEY First, PHKEY Second)
{
    ok_mapping(HKEY_CLASSES_ROOT, 0);

    ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, First), ERROR_SUCCESS);
    ok_long(ReadMark(HKEY_CLASSES_ROOT), 1);
    ok_mapping(HKEY_CLASSES_ROOT, 1);
    ok_long(ReadMark(First), 1);

    /* A refused override leaves the previous one in place */
    ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, UNKNOWN_KEY), ERROR_INVALID_HANDLE);
    ok_mapping(HKEY_CLASSES_ROOT, 1);
    ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, HKEY_USERS), ERROR_INVALID_HANDLE);
    ok_mapping(HKEY_CLASSES_ROOT, 1);

    /* A second override and the default both leave the handles of the caller open */
    ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, *Second), ERROR_SUCCESS);
    ok_mapping(HKEY_CLASSES_ROOT, 2);
    ok_long(ReadMark(First), 1);
    ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, NULL), ERROR_SUCCESS);
    ok_mapping(HKEY_CLASSES_ROOT, 0);
    ok_long(ReadMark(*Second), 2);

    /* The override stays when the caller closes its handle */
    ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, *Second), ERROR_SUCCESS);
    ok_long(RegCloseKey(*Second), ERROR_SUCCESS);
    *Second = NULL;
    ok_mapping(HKEY_CLASSES_ROOT, 2);
    ok_long(RegOverridePredefKey(HKEY_CLASSES_ROOT, NULL), ERROR_SUCCESS);
    ok_mapping(HKEY_CLASSES_ROOT, 0);

    /* This key has no default to open, its override ends all the same */
    ok_long(RegOverridePredefKey(HKEY_PERFORMANCE_DATA, First), ERROR_SUCCESS);
    ok_long(RegOverridePredefKey(HKEY_PERFORMANCE_DATA, NULL), ERROR_SUCCESS);
}

START_TEST(RegOverridePredefKey)
{
    HKEY Root, First = NULL, Second = NULL;
    DWORD Disposition = 0;
    WCHAR RootName[64];
    LONG Error;

    StringCchPrintfW(RootName, ARRAYSIZE(RootName), L"Software\\LiberNT_Override_%lx_%I64x", GetCurrentProcessId(),
                     GetTickCount64());
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, RootName, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Root,
                            &Disposition);
    ok(Error == ERROR_SUCCESS, "Could not create %ls, error %ld\n", RootName, Error);
    if (Error != ERROR_SUCCESS)
        return;
    ok(Disposition == REG_CREATED_NEW_KEY, "%ls already exists\n", RootName);
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(Root);
        return;
    }

    if (CreateMarkedKey(Root, L"First", 1, &First) && CreateMarkedKey(Root, L"Second", 2, &Second))
        TestOverride(First, &Second);

    if (First != NULL)
        ok_long(RegCloseKey(First), ERROR_SUCCESS);
    if (Second != NULL)
        ok_long(RegCloseKey(Second), ERROR_SUCCESS);
    ok_long(RegDeleteTreeW(Root, NULL), ERROR_SUCCESS);
    ok_long(RegDeleteKeyW(HKEY_CURRENT_USER, RootName), ERROR_SUCCESS);
    RegCloseKey(Root);
}
