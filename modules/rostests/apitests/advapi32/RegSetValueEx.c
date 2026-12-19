/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the data size RegSetValueExW stores for strings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/cmfuncs.h>

typedef struct _SET_CASE
{
    DWORD Type;
    DWORD Size;
    DWORD Stored;
} SET_CASE;

static const BYTE ValueData[12] = { 'A', 0, 'B', 0, 0, 0, 0, 0, 0, 0, 0, 0 };

static const SET_CASE SetCases[] =
{
    { REG_SZ, 1, 1 },
    { REG_SZ, 2, 2 },
    { REG_SZ, 3, 3 },
    { REG_SZ, 4, 6 },
    { REG_SZ, 5, 5 },
    { REG_SZ, 6, 6 },
    { REG_EXPAND_SZ, 4, 6 },
    { REG_EXPAND_SZ, 5, 5 },
    { REG_MULTI_SZ, 4, 6 },
    { REG_MULTI_SZ, 5, 5 },
    { REG_MULTI_SZ, 6, 6 },
    { REG_BINARY, 4, 4 },
};

START_TEST(RegSetValueEx)
{
    WCHAR Name[16];
    DWORD Type;
    DWORD Size;
    HKEY Key;
    WCHAR KeyName[80];
    DWORD Disposition = 0;
    HRESULT Result;
    NTSTATUS DeleteStatus;
    LONG Status;
    ULONG Index;

    Result = StringCchPrintfW(KeyName, _countof(KeyName), L"Software\\LiberNTRegSetValueExTest_%lx_%I64x", GetCurrentProcessId(), GetTickCount64());
    ok(SUCCEEDED(Result), "StringCchPrintfW returned %#lx\n", Result);
    if (FAILED(Result))
        return;

    Status = RegCreateKeyExW(HKEY_CURRENT_USER, KeyName, 0, NULL, REG_OPTION_VOLATILE, KEY_QUERY_VALUE | KEY_SET_VALUE | DELETE, NULL, &Key, &Disposition);
    ok(Status == ERROR_SUCCESS, "RegCreateKeyExW returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    ok(Disposition == REG_CREATED_NEW_KEY, "%ls already exists\n", KeyName);
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(Key);
        return;
    }

    for (Index = 0; Index < _countof(SetCases); Index++)
    {
        const SET_CASE *Case = &SetCases[Index];

        StringCbPrintfW(Name, sizeof(Name), L"Value%lu", Index);
        Status = RegSetValueExW(Key, Name, 0, Case->Type, ValueData, Case->Size);
        ok(Status == ERROR_SUCCESS, "type %lu, size %lu: RegSetValueExW returned %ld\n", Case->Type, Case->Size, Status);

        Type = 0xDEADBEEF;
        Size = 0;
        Status = RegQueryValueExW(Key, Name, NULL, &Type, NULL, &Size);
        ok(Status == ERROR_SUCCESS, "type %lu, size %lu: RegQueryValueExW returned %ld\n", Case->Type, Case->Size, Status);
        ok(Type == Case->Type, "type %lu, size %lu: got type %lu\n", Case->Type, Case->Size, Type);
        ok(Size == Case->Stored, "type %lu, size %lu: stored %lu bytes\n", Case->Type, Case->Size, Size);
    }

    DeleteStatus = NtDeleteKey(Key);
    ok(DeleteStatus == STATUS_SUCCESS, "NtDeleteKey returned %#lx\n", DeleteStatus);
    Status = RegCloseKey(Key);
    ok(Status == ERROR_SUCCESS, "RegCloseKey returned %ld\n", Status);
}
