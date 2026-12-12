/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the names SHFileOperation gives with FOF_RENAMEONCOLLISION
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "shelltest.h"
#include <strsafe.h>

static WCHAR g_Root[MAX_PATH];

static VOID
MakePath(PWSTR Path, PCWSTR Name)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", g_Root, Name);
}

static VOID
MakeFile(PCWSTR Name)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;

    MakePath(Path, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: %lu\n", Path, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static VOID
MakeDir(PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    MakePath(Path, Name);
    ok(CreateDirectoryW(Path, NULL), "%ls: %lu\n", Path, GetLastError());
}

static BOOL
Exists(PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    MakePath(Path, Name);
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static int
CopyRename(PCWSTR From, PCWSTR To)
{
    WCHAR FromPath[MAX_PATH + 1] = { 0 }, ToPath[MAX_PATH + 1] = { 0 };
    SHFILEOPSTRUCTW Op = { 0 };

    MakePath(FromPath, From);
    MakePath(ToPath, To);
    Op.wFunc = FO_COPY;
    Op.pFrom = FromPath;
    Op.pTo = ToPath;
    Op.fFlags = FOF_RENAMEONCOLLISION | FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR | FOF_SILENT | FOF_NOERRORUI;
    return SHFileOperationW(&Op);
}

static VOID
RemoveTree(VOID)
{
    WCHAR Path[MAX_PATH + 1] = { 0 };
    SHFILEOPSTRUCTW Op = { 0 };

    StringCchCopyW(Path, MAX_PATH, g_Root);
    Op.wFunc = FO_DELETE;
    Op.pFrom = Path;
    Op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    SHFileOperationW(&Op);
}

START_TEST(SHFileOperationRename)
{
    WCHAR Name[MAX_PATH];
    PCWSTR Copy = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE ? L"\x30b3\x30d4\x30fc" : L"Copy";

    GetTempPathW(_countof(g_Root), g_Root);
    StringCchCatW(g_Root, _countof(g_Root), L"SHFileOperationRename");
    RemoveTree();
    ok(CreateDirectoryW(g_Root, NULL), "%ls: %lu\n", g_Root, GetLastError());

    MakeFile(L"memo.txt");
    MakeFile(L"noext");
    MakeDir(L"fold");
    MakeDir(L"dir.ext");
    MakeDir(L"other");
    MakeFile(L"other\\memo.txt");
    MakeFile(L"other\\noext");
    MakeDir(L"other\\fold");

    ok_int(CopyRename(L"memo.txt", L""), 0);
    StringCchPrintfW(Name, _countof(Name), L"memo - %s.txt", Copy);
    ok(Exists(Name), "%ls missing\n", Name);
    ok_int(CopyRename(L"memo.txt", L""), 0);
    StringCchPrintfW(Name, _countof(Name), L"memo - %s (2).txt", Copy);
    ok(Exists(Name), "%ls missing\n", Name);

    ok_int(CopyRename(L"noext", L""), 0);
    StringCchPrintfW(Name, _countof(Name), L"noext - %s", Copy);
    ok(Exists(Name), "%ls missing\n", Name);

    ok_int(CopyRename(L"fold", L""), 0);
    StringCchPrintfW(Name, _countof(Name), L"fold - %s", Copy);
    ok(Exists(Name), "%ls missing\n", Name);

    ok_int(CopyRename(L"dir.ext", L""), 0);
    StringCchPrintfW(Name, _countof(Name), L"dir.ext - %s", Copy);
    ok(Exists(Name), "%ls missing\n", Name);

    ok_int(CopyRename(L"memo.txt", L"other"), 0);
    StringCchPrintfW(Name, _countof(Name), L"other\\memo - %s.txt", Copy);
    ok(Exists(Name), "%ls missing\n", Name);
    ok_int(CopyRename(L"noext", L"other"), 0);
    StringCchPrintfW(Name, _countof(Name), L"other\\noext - %s", Copy);
    ok(Exists(Name), "%ls missing\n", Name);
    ok_int(CopyRename(L"fold", L"other"), 0);
    StringCchPrintfW(Name, _countof(Name), L"other\\fold - %s", Copy);
    ok(Exists(Name), "%ls missing\n", Name);
    ok(!Exists(L"memo (1).txt") && !Exists(L"other\\memo (1).txt"), "numbered copy created\n");

    RemoveTree();
}
