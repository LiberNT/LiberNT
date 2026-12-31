/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 temporary names and DOS 8.3 conversion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static VOID
CheckDosName(VOID)
{
    CHAR Buffer[16];
    BOOL Valid, Spaces, Result;
    ULONG Length;

    for (Length = 0; Length < sizeof("ABC.TXT"); ++Length)
    {
        Valid = 42;
        Spaces = 43;
        memset(Buffer, '!', sizeof(Buffer));
        SetLastError(0x1234);
        Result = CheckNameLegalDOS8Dot3W(L"abc.txt", Buffer, Length, &Spaces, &Valid);
        ok_eq_ulong(GetLastError(), ERROR_INSUFFICIENT_BUFFER);
        ok_eq_int(Result, FALSE);
        ok_eq_int(Valid, 42);
        ok_eq_int(Spaces, 43);
        ok_eq_int(Buffer[0], '!');
    }

    Result = CheckNameLegalDOS8Dot3W(L"abc.txt", Buffer, sizeof("ABC.TXT"), &Spaces, &Valid);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Valid, TRUE);
    ok_eq_int(Spaces, FALSE);
    ok(!memcmp(Buffer, "ABC.TXT", sizeof("ABC.TXT")), "Missing terminated OEM name\n");
    ok_eq_int(Buffer[8], '!');

    Result = CheckNameLegalDOS8Dot3A("a b", Buffer, sizeof(Buffer), &Spaces, &Valid);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Valid, TRUE);
    ok_eq_int(Spaces, TRUE);
    ok(!memcmp(Buffer, "A B", sizeof("A B")), "Invalid ANSI conversion\n");

    memset(Buffer, '!', sizeof(Buffer));
    Spaces = 43;
    Result = CheckNameLegalDOS8Dot3W(L"bad*", Buffer, sizeof(Buffer), &Spaces, &Valid);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Valid, FALSE);
    ok_eq_int(Spaces, 43);
    ok_eq_int(Buffer[0], '!');
    Result = CheckNameLegalDOS8Dot3A("abcdefghi", Buffer, 1, NULL, &Valid);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Valid, FALSE);
    Result = CheckNameLegalDOS8Dot3W(L"abc", NULL, 0, NULL, &Valid);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Valid, TRUE);

    SetLastError(0x1234);
    Result = CheckNameLegalDOS8Dot3A("abc", NULL, 1, NULL, &Valid);
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    ok_eq_int(Result, FALSE);
    Valid = 42;
    SetLastError(0x1234);
    Result = CheckNameLegalDOS8Dot3A(NULL, NULL, 0, NULL, &Valid);
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    ok_eq_int(Result, FALSE);
    ok_eq_int(Valid, 42);
    Result = CheckNameLegalDOS8Dot3A("", NULL, 0, NULL, &Valid);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Valid, TRUE);
    SetLastError(0x1234);
    Result = SetFileShortNameW(INVALID_HANDLE_VALUE, L"");
    ok_eq_ulong(GetLastError(), ERROR_INVALID_HANDLE);
    ok_eq_int(Result, FALSE);
    SetLastError(0x1234);
    Result = SetFileShortNameA(INVALID_HANDLE_VALUE, "a");
    ok_eq_ulong(GetLastError(), ERROR_INVALID_HANDLE);
    ok_eq_int(Result, FALSE);
}

static VOID
CheckTempName(VOID)
{
    WCHAR Output[MAX_PATH], LongPath[MAX_PATH], WithSlash[MAX_PATH];
    CHAR Ansi[MAX_PATH];
    UINT Id, Index;

    Id = GetTempFileNameW(L".", L"abcd", 0x1abcd, Output);
    ok_eq_uint(Id, 0xabcd);
    if (Id)
        ok_wstr(Output, L".\\abcABCD.tmp");
    Id = GetTempFileNameA(".\\", "xy", 1, Ansi);
    ok_eq_uint(Id, 1);
    if (Id)
        ok_str(Ansi, ".\\xy1.tmp");
    Id = GetTempFileNameA(".", "tmp", 0x10000, Ansi);
    ok(Id && Id <= MAXUSHORT, "Generated ANSI id %#x\n", Id);
    if (Id)
    {
        ok(!strncmp(Ansi, ".\\tmp", 5), "Unexpected prefix %s\n", Ansi);
        ok(GetFileAttributesA(Ansi) != INVALID_FILE_ATTRIBUTES, "Missing generated file\n");
        ok(DeleteFileA(Ansi), "Could not delete generated file\n");
    }
    Id = GetTempFileNameW(L".", NULL, 0x123, Output);
    ok_eq_uint(Id, 0x123);
    if (Id)
        ok_wstr(Output, L".\\123.tmp");

    for (Index = 0; Index < MAX_PATH - 12; ++Index)
        LongPath[Index] = L'x';
    LongPath[Index] = 0;
    Output[0] = L'!';
    SetLastError(0x1234);
    Id = GetTempFileNameW(LongPath, L"xx", 0x123, Output);
    ok_eq_ulong(GetLastError(), ERROR_BUFFER_OVERFLOW);
    ok_eq_uint(Id, 0);
    ok_eq_int(Output[0], L'!');

    /* A regular file in the supplied path cannot be a directory. */
    if (!GetTempFileNameW(L".", L"tfn", 0, LongPath))
    {
        skip("Cannot create test file, error %lu\n", GetLastError());
        return;
    }
    SetLastError(0x1234);
    Id = GetTempFileNameW(LongPath, L"abc", 1, Output);
    ok_eq_ulong(GetLastError(), ERROR_DIRECTORY);
    ok_eq_uint(Id, 0);
    ok_wstr(Output, LongPath);
    StringCchPrintfW(WithSlash, ARRAYSIZE(WithSlash), L"%s\\", LongPath);
    Id = GetTempFileNameW(WithSlash, L"abc", 1, Output);
    ok_eq_ulong(GetLastError(), ERROR_DIRECTORY);
    ok_eq_uint(Id, 0);
    ok_wstr(Output, LongPath);
    DeleteFileW(LongPath);
}

START_TEST(FileNames)
{
    CheckDosName();
    CheckTempName();
}
