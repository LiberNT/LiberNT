/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The directories MakeSureDirectoryPathExists makes, and the paths it refuses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dbghelp.h>
#include <strsafe.h>

#define UNTOUCHED 0xdeadbeef

static CHAR Root[MAX_PATH];

static
VOID
CheckPath(PCSTR Path, BOOL Expected, DWORD Error)
{
    DWORD LastError;
    BOOL Result;

    SetLastError(UNTOUCHED);
    Result = MakeSureDirectoryPathExists(Path);
    LastError = GetLastError();
    ok(!Result == !Expected, "%s: result %d, error %lu\n", Path ? Path : "NULL", Result, LastError);
    if (Error != NO_ERROR)
        ok(LastError == Error, "%s: error %lu, expected %lu\n", Path ? Path : "NULL", LastError, Error);
}

static
VOID
Check(PCSTR Prefix, PCSTR Tail, BOOL Expected, DWORD Error)
{
    CHAR Path[MAX_PATH * 2];

    StringCbPrintfA(Path, sizeof(Path), "%s%s%s", Prefix, Root, Tail);
    CheckPath(Path, Expected, Error);
}

static
VOID
CheckMade(PCSTR Tail, BOOL Expected)
{
    CHAR Path[MAX_PATH * 2];
    DWORD Attributes;

    StringCbPrintfA(Path, sizeof(Path), "%s%s", Root, Tail);
    Attributes = GetFileAttributesA(Path);
    ok((Attributes != INVALID_FILE_ATTRIBUTES) == !!Expected, "%s: attributes %#lx\n", Tail, Attributes);
    if (Attributes != INVALID_FILE_ATTRIBUTES)
        ok(RemoveDirectoryA(Path), "%s was not removed, error %lu\n", Tail, GetLastError());
}

START_TEST(MakePath)
{
    CHAR File[MAX_PATH], Before[MAX_PATH];
    HANDLE Handle;

    GetTempPathA(ARRAYSIZE(File), File);
    ok(GetTempFileNameA(File, "mkp", 0, Root) != 0, "No temporary name, error %lu\n", GetLastError());
    DeleteFileA(Root);
    ok(CreateDirectoryA(Root, NULL), "No test directory, error %lu\n", GetLastError());
    StringCbPrintfA(File, sizeof(File), "%s\\file", Root);
    Handle = CreateFileA(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "No test file, error %lu\n", GetLastError());
    CloseHandle(Handle);
    GetCurrentDirectoryA(ARRAYSIZE(Before), Before);
    ok(SetCurrentDirectoryA(Root), "SetCurrentDirectoryA failed with %lu\n", GetLastError());

    CheckPath(NULL, FALSE, ERROR_INVALID_PARAMETER);
    CheckPath("", FALSE, ERROR_INVALID_PARAMETER);
    CheckPath("\\", FALSE, ERROR_PATH_NOT_FOUND);
    CheckPath("\\lntnone\\", FALSE, ERROR_PATH_NOT_FOUND);
    CheckPath("name", TRUE, UNTOUCHED);
    CheckPath("\\\\", TRUE, UNTOUCHED);
    CheckPath("\\\\localhost", TRUE, UNTOUCHED);
    CheckPath("\\\\localhost\\none\\", TRUE, UNTOUCHED);

    Check("", "\\", TRUE, UNTOUCHED);
    Check("", "\\a\\b\\", TRUE, NO_ERROR);
    Check("", "\\a\\b\\", TRUE, UNTOUCHED);
    CheckMade("\\a\\b", TRUE);
    Check("", "\\a\\b", TRUE, UNTOUCHED);
    CheckMade("\\a\\b", FALSE);
    CheckMade("\\a", TRUE);

    Check("", "\\file", TRUE, UNTOUCHED);
    Check("", "\\file\\", FALSE, UNTOUCHED);
    Check("", "\\file\\a\\", FALSE, UNTOUCHED);

    Check("", "\\c\\\\d\\", TRUE, NO_ERROR);
    CheckMade("\\c\\d", TRUE);
    CheckMade("\\c", TRUE);
    Check("", "\\e/f/", TRUE, UNTOUCHED);
    CheckMade("\\e", FALSE);

    CheckPath("g\\h\\", TRUE, NO_ERROR);
    CheckMade("\\g\\h", TRUE);
    CheckMade("\\g", TRUE);
    Check("\\\\?\\", "\\i\\j\\", TRUE, NO_ERROR);
    CheckMade("\\i\\j", TRUE);
    CheckMade("\\i", TRUE);

    ok(SetCurrentDirectoryA(Before), "SetCurrentDirectoryA failed with %lu\n", GetLastError());
    ok(DeleteFileA(File), "The file was not deleted, error %lu\n", GetLastError());
    ok(RemoveDirectoryA(Root), "The directory was not removed, error %lu\n", GetLastError());
}
