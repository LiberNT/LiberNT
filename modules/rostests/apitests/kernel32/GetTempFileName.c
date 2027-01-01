/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that GetTempFileNameW keeps prefix + hex id + .tmp names when generated names collide
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static UINT ParseTempName(PCWSTR Dir, PCWSTR Name, PCWSTR Prefix, BOOL *Valid)
{
    SIZE_T DirLen = wcslen(Dir), PrefixLen = wcslen(Prefix), Digits;
    PCWSTR p;

    *Valid = FALSE;
    if (_wcsnicmp(Name, Dir, DirLen) || Name[DirLen] != L'\\')
        return 0;
    p = Name + DirLen + 1;
    if (_wcsnicmp(p, Prefix, PrefixLen))
        return 0;
    p += PrefixLen;
    for (Digits = 0; iswxdigit(p[Digits]); Digits++);
    if (Digits == 0 || Digits > 4 || _wcsicmp(p + Digits, L".tmp"))
        return 0;
    *Valid = TRUE;
    return wcstoul(p, NULL, 16);
}

static void TestUniqueWord(PCWSTR Dir)
{
    WCHAR Name[MAX_PATH];
    UINT Id, Parsed;
    BOOL Valid;

    Id = GetTempFileNameW(Dir, L"abc", 0x11234, Name);
    ok(Id == 0x1234, "Expected the low word, got %x\n", Id);
    if (Id)
    {
        Parsed = ParseTempName(Dir, Name, L"abc", &Valid);
        ok(Valid && Parsed == 0x1234, "unexpected name '%S'\n", Name);
        ok(GetFileAttributesW(Name) == INVALID_FILE_ATTRIBUTES, "file '%S' was created\n", Name);
    }

    Id = GetTempFileNameW(Dir, L"abc", 0x10000, Name);
    ok(Id && Id <= 0xffff, "Expected a generated identifier, got %x\n", Id);
    if (Id)
    {
        Parsed = ParseTempName(Dir, Name, L"abc", &Valid);
        ok(Valid && Parsed == Id, "unexpected name '%S' for id %x\n", Name, Id);
        ok(GetFileAttributesW(Name) != INVALID_FILE_ATTRIBUTES, "file '%S' was not created\n", Name);
    }
}

static void TestNoPath(PCWSTR Path)
{
    WCHAR Name[MAX_PATH] = L"";
    UINT Id = 0;

    StartSeh()
        Id = GetTempFileNameW(Path, L"abc", 0x1234, Name);
    EndSeh(STATUS_SUCCESS);

    ok(Id == 0x1234, "GetTempFileNameW returned %x, error %lu\n", Id, GetLastError());
    ok(!_wcsicmp(Name, L"\\abc1234.tmp"), "unexpected name '%S'\n", Name);
}

static void TestIdSource(PCWSTR Dir)
{
    DWORD Before[9], After[9];
    WCHAR Name[MAX_PATH];
    UINT Ids[9], i, Step;

    for (i = 0; i < ARRAYSIZE(Ids); i++)
    {
        Before[i] = GetTickCount();
        Ids[i] = GetTempFileNameW(Dir, L"idt", 0, Name);
        After[i] = GetTickCount();
        ok(Ids[i] != 0, "Call %u failed, error %lu\n", i, GetLastError());
        ok(DeleteFileW(Name), "Call %u: deleting failed, error %lu\n", i, GetLastError());
    }

    /* An identifier is the tick count plus the number of identifiers the process has used, and never 0 */
    for (i = 1; i < ARRAYSIZE(Ids); i++)
    {
        Step = (Ids[i] - Ids[i - 1] - 1) & 0xffff;
        ok(Step >= Before[i] - After[i - 1] && Step <= After[i] - Before[i - 1] + (Ids[i] < Ids[i - 1]),
           "Call %u: %x after %x, ticks %lu to %lu\n", i, Ids[i], Ids[i - 1], Before[i] - After[i - 1], After[i] - Before[i - 1]);
    }
}

/* Two calls in one tick of the system time, the first name now belongs to a directory */
static void TestDirectoryName(PCWSTR Dir)
{
    WCHAR Taken[MAX_PATH], Name[MAX_PATH];
    CHAR DirA[MAX_PATH], NameA[MAX_PATH];
    FILETIME Start, End;
    UINT Id, IdA, i, Forced = 0;
    DWORD Error, ErrorA;

    WideCharToMultiByte(CP_ACP, 0, Dir, -1, DirA, ARRAYSIZE(DirA), NULL, NULL);
    for (i = 0; i < 4096 && Forced < 8; i++)
    {
        GetSystemTimeAsFileTime(&Start);
        Id = GetTempFileNameW(Dir, L"dir", 0, Taken);
        ok(Id != 0, "GetTempFileNameW failed, error %lu\n", GetLastError());
        if (!Id || !DeleteFileW(Taken) || !CreateDirectoryW(Taken, NULL))
            break;
        SetLastError(0xdeadbeef);
        Id = GetTempFileNameW(Dir, L"dir", 0, Name);
        Error = GetLastError();
        SetLastError(0xdeadbeef);
        IdA = GetTempFileNameA(DirA, "dir", 0, NameA);
        ErrorA = GetLastError();
        GetSystemTimeAsFileTime(&End);

        if (Start.dwLowDateTime == End.dwLowDateTime)
        {
            Forced++;
            ok(Id != 0, "GetTempFileNameW failed next to a directory, error %lu\n", Error);
            ok(IdA != 0, "GetTempFileNameA failed next to a directory, error %lu\n", ErrorA);
        }
        if (Id)
            DeleteFileW(Name);
        if (IdA)
            DeleteFileA(NameA);
        RemoveDirectoryW(Taken);
    }
    if (Forced < 8)
        skip("The system time moved in all but %u of %u rounds\n", Forced, i);
}

static void CleanupDir(PCWSTR Dir)
{
    WCHAR Pattern[MAX_PATH], Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    StringCchPrintfW(Pattern, ARRAYSIZE(Pattern), L"%s\\*.tmp", Dir);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Dir, Data.cFileName);
            DeleteFileW(Path);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    RemoveDirectoryW(Dir);
}

START_TEST(GetTempFileName)
{
    WCHAR TempPath[MAX_PATH], Dir[MAX_PATH], Name[MAX_PATH], Blocker[MAX_PATH];
    UINT First, Id, Parsed, i;
    DWORD Length, Error;
    HANDLE File;
    BOOL Valid;

    TestNoPath(L"");
    TestNoPath(NULL);

    Length = GetTempPathW(ARRAYSIZE(TempPath), TempPath);
    ok(Length && Length < ARRAYSIZE(TempPath), "GetTempPathW returned %lu, error %lu\n", Length, GetLastError());
    if (!Length || Length >= ARRAYSIZE(TempPath))
        return;

    for (i = 0; ; ++i)
    {
        if (FAILED(StringCchPrintfW(Dir, ARRAYSIZE(Dir), L"%sGetTempFileName_%lx_%x",
                                    TempPath, GetCurrentProcessId(), i)) || wcslen(Dir) > MAX_PATH - 14)
        {
            skip("Temporary directory path is too long\n");
            return;
        }
        if (CreateDirectoryW(Dir, NULL))
            break;
        Error = GetLastError();
        if (Error != ERROR_ALREADY_EXISTS || i == MAXDWORD)
        {
            skip("CreateDirectoryW(%S) failed, error %lu\n", Dir, Error);
            return;
        }
    }

    Id = GetTempFileNameW(Dir, L"abc", 0x1234, Name);
    ok(Id == 0x1234, "GetTempFileNameW returned %x\n", Id);
    if (!Id)
        goto cleanup;
    Parsed = ParseTempName(Dir, Name, L"abc", &Valid);
    ok(Valid && Parsed == 0x1234, "unexpected name '%S'\n", Name);
    ok(GetFileAttributesW(Name) == INVALID_FILE_ATTRIBUTES, "file '%S' was created\n", Name);

    TestUniqueWord(Dir);
    TestIdSource(Dir);
    TestDirectoryName(Dir);
    First = GetTempFileNameW(Dir, L"abc", 0, Name);
    ok(First != 0, "GetTempFileNameW failed, error %lu\n", GetLastError());
    if (!First)
        goto cleanup;
    Parsed = ParseTempName(Dir, Name, L"abc", &Valid);
    ok(Valid && Parsed == First, "unexpected name '%S' for id %x\n", Name, First);
    ok(GetFileAttributesW(Name) != INVALID_FILE_ATTRIBUTES, "file '%S' was not created\n", Name);

    for (i = 1; i <= 16; i++)
    {
        StringCchPrintfW(Blocker, ARRAYSIZE(Blocker), L"%s\\abc%x.tmp", Dir, (First + i) & 0xFFFF);
        File = CreateFileW(Blocker, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
    }

    for (i = 0; i < 4; i++)
    {
        Id = GetTempFileNameW(Dir, L"abc", 0, Name);
        ok(Id != 0, "GetTempFileNameW failed, error %lu\n", GetLastError());
        if (!Id)
            continue;
        Parsed = ParseTempName(Dir, Name, L"abc", &Valid);
        ok(Valid && Parsed == Id, "unexpected name '%S' for id %x\n", Name, Id);
        ok(GetFileAttributesW(Name) != INVALID_FILE_ATTRIBUTES, "file '%S' was not created\n", Name);
    }

cleanup:
    CleanupDir(Dir);
}
