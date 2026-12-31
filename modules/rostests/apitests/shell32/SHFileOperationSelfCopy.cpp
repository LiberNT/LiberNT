/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests copying a file onto itself with FOF_RENAMEONCOLLISION
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <strsafe.h>

static WCHAR g_Root[MAX_PATH];

static VOID
MakePath(PWSTR Path, PCWSTR Name)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", g_Root, Name);
}

static BOOL
WriteFileText(PCWSTR Name, PCSTR Text)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written;

    MakePath(Path, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Text, lstrlenA(Text), &Written, NULL);
    CloseHandle(File);
    return TRUE;
}

static BOOL
FileContentMatches(PCWSTR Path, PCSTR Text)
{
    CHAR Buffer[64];
    HANDLE File;
    DWORD Read = 0;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
    CloseHandle(File);
    return Read == (DWORD)lstrlenA(Text) && !memcmp(Buffer, Text, Read);
}

static int
SelfCopy(PCWSTR Name)
{
    WCHAR Path[MAX_PATH + 1] = { 0 };
    SHFILEOPSTRUCTW Op = { 0 };

    MakePath(Path, Name);
    Op.wFunc = FO_COPY;
    Op.pFrom = Path;
    Op.pTo = Path;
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

static int
CountCopies(PCSTR Content)
{
    WCHAR Search[MAX_PATH], Path[MAX_PATH];
    WIN32_FIND_DATAW FindData;
    HANDLE Find;
    int Copies = 0;

    MakePath(Search, L"*");
    Find = FindFirstFileW(Search, &FindData);
    ok(Find != INVALID_HANDLE_VALUE, "FindFirstFileW failed: %lu\n", GetLastError());
    if (Find == INVALID_HANDLE_VALUE)
        return 0;

    do
    {
        if (!lstrcmpiW(FindData.cFileName, L".") ||
            !lstrcmpiW(FindData.cFileName, L"..") ||
            !lstrcmpiW(FindData.cFileName, L"memo.txt"))
        {
            continue;
        }

        Copies++;
        ok(!(FindData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY), "%ls is a directory\n", FindData.cFileName);
        MakePath(Path, FindData.cFileName);
        ok(FileContentMatches(Path, Content), "%ls has wrong content\n", FindData.cFileName);
    } while (FindNextFileW(Find, &FindData));

    FindClose(Find);
    return Copies;
}

START_TEST(SHFileOperationSelfCopy)
{
    static const CHAR Content[] = "self copy";

    GetTempPathW(_countof(g_Root), g_Root);
    StringCchCatW(g_Root, _countof(g_Root), L"SHFileOperationSelfCopy");
    RemoveTree();
    ok(CreateDirectoryW(g_Root, NULL), "%ls: %lu\n", g_Root, GetLastError());

    ok(WriteFileText(L"memo.txt", Content), "failed to create memo.txt\n");

    ok_int(SelfCopy(L"memo.txt"), 0);
    ok_int(CountCopies(Content), 1);

    ok_int(SelfCopy(L"memo.txt"), 0);
    ok_int(CountCopies(Content), 2);

    {
        WCHAR Path[MAX_PATH];
        MakePath(Path, L"memo.txt");
        ok(FileContentMatches(Path, Content), "memo.txt changed\n");
    }

    RemoveTree();
}
