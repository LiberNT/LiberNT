/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 environment block snapshots and variable sizes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#undef GetEnvironmentStrings

START_TEST(EnvironmentBlock)
{
    WCHAR TestBlock[] = L"ALPHA=abcdef\0EMPTY=\0VAR=var\0";
    CHAR Expected[] = "ALPHA=abcdef\0EMPTY=\0VAR=var\0";
    CHAR Alternate[] = "BETA=abcd\0";
    WCHAR Wide[32];
    CHAR Ansi[32];
    WCHAR Unsorted[] = L"Beta=one\0ALPHA=two\0Beta=three\0";
    WCHAR Malformed[] = L"X=one\0BAD\0";
    WCHAR Empty[] = L"\0";
    LPWSTR Original = GetEnvironmentStringsW(), Snapshot;
    LPSTR Narrow;
    DWORD Length;
    BOOL Result;

    ok(Original != NULL, "Cannot save the process environment\n");
    if (!Original)
        return;

    Result = SetEnvironmentStringsW(TestBlock);
    ok(Result, "Cannot install the test environment, error %lu\n", GetLastError());
    if (!Result)
        goto Restore;

    Snapshot = GetEnvironmentStringsW();
    Narrow = GetEnvironmentStrings();
    ok(Snapshot && Snapshot != TestBlock, "Expected a separate wide snapshot\n");
    ok(Narrow != NULL, "Expected an OEM snapshot\n");
    ok(SetEnvironmentVariableA("alpha", "changed"), "Cannot replace ALPHA\n");
    if (Snapshot)
    {
        ok(!memcmp(Snapshot, TestBlock, sizeof(TestBlock)), "Changing ALPHA changed the snapshot\n");
        ok(FreeEnvironmentStringsW(Snapshot), "Cannot release the wide snapshot\n");
    }
    if (Narrow)
    {
        ok(!memcmp(Narrow, Expected, sizeof(Expected)), "Changing ALPHA changed the OEM snapshot\n");
        ok(FreeEnvironmentStringsA(Narrow), "Cannot release the OEM snapshot\n");
    }

    memset(Wide, '!', sizeof(Wide));
    memset(Ansi, '!', sizeof(Ansi));
    SetLastError(4242);
    Length = GetEnvironmentVariableW(L"EMPTY", Wide, 0);
    ok_eq_ulong(GetLastError(), 4242);
    ok_eq_ulong(Length, 1);
    ok_eq_int(Wide[0], 0x2121);
    Length = GetEnvironmentVariableA("EMPTY", Ansi, 1);
    ok_eq_ulong(Length, 0);
    ok_eq_int(Ansi[0], 0);
    ok_eq_int(Ansi[1], '!');
    Length = GetEnvironmentVariableW(L"alpha", Wide, 7);
    ok_eq_ulong(Length, 8);
    ok_eq_int(Wide[0], 0);
    ok_eq_int(Wide[1], 0x2121);
    Length = GetEnvironmentVariableA("ALPHA", Ansi + 1, 7);
    ok_eq_ulong(Length, 8);
    ok_eq_int(Ansi[1], '!');
    Length = GetEnvironmentVariableA("ALPHA", Ansi, 8);
    ok_eq_ulong(Length, 7);
    ok_str(Ansi, "changed");

    ok(SetEnvironmentVariableW(L"=Z:", L"Z:\\foo"), "Cannot set a drive entry\n");
    Length = GetEnvironmentVariableW(L"=Z:", Wide, ARRAYSIZE(Wide));
    ok_eq_ulong(Length, 6);
    if (Length == 6)
        ok_wstr(Wide, L"Z:\\foo");
    SetLastError(4242);
    Result = SetEnvironmentVariableW(L"BAD=VAR", L"bad");
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    ok_eq_int(Result, FALSE);
    SetLastError(4242);
    Result = SetEnvironmentVariableW(L"MISSING", NULL);
    ok_eq_ulong(GetLastError(), 4242);
    ok_eq_int(Result, TRUE);
    ok(SetEnvironmentStringsA(Alternate), "Cannot install an ANSI environment\n");
    SetLastError(4242);
    Length = GetEnvironmentVariableW(L"ALPHA", Wide, ARRAYSIZE(Wide));
    ok_eq_ulong(GetLastError(), ERROR_ENVVAR_NOT_FOUND);
    ok_eq_ulong(Length, 0);
    Length = ExpandEnvironmentStringsW(L"%beta%", Wide, ARRAYSIZE(Wide));
    ok_eq_ulong(Length, 5);
    if (Length == 5)
        ok_wstr(Wide, L"abcd");

    ok(SetEnvironmentStringsW(Unsorted), "Cannot install the unsorted block\n");
    Snapshot = GetEnvironmentStringsW();
    ok(Snapshot != NULL, "Cannot copy the unsorted block\n");
    if (Snapshot)
    {
        ok(!lstrcmpW(Snapshot, L"Beta=one"), "The first entry was reordered or replaced\n");
        FreeEnvironmentStringsW(Snapshot);
    }
    SetLastError(4242);
    Result = SetEnvironmentStringsW(Malformed);
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    ok_eq_int(Result, FALSE);
    SetLastError(4242);
    Result = SetEnvironmentStringsW(Empty);
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    ok_eq_int(Result, FALSE);
    Length = GetEnvironmentVariableW(L"Beta", Wide, ARRAYSIZE(Wide));
    ok_eq_ulong(Length, 3);
    if (Length == 3)
        ok_wstr(Wide, L"one");

Restore:
    ok(SetEnvironmentStringsW(Original), "Cannot restore the process environment\n");
    ok(FreeEnvironmentStringsW(Original), "Cannot release the saved environment\n");
}
