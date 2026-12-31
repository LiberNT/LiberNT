/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests copying a file onto itself with FOF_RENAMEONCOLLISION
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 *              Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <undocshell.h>
#include <strsafe.h>

static WCHAR g_Root[MAX_PATH];
static BOOL g_Created;

static BOOL
MakePath(PWSTR Path, PCWSTR Name)
{
    return SUCCEEDED(StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", g_Root, Name));
}

static BOOL
CreateRoot(VOID)
{
    WCHAR TempPath[MAX_PATH];
    DWORD Length;
    UINT Attempt;

    Length = GetTempPathW(_countof(TempPath), TempPath);
    if (!Length || Length >= _countof(TempPath))
        return FALSE;

    for (Attempt = 0; Attempt < 100; Attempt++)
    {
        if (FAILED(StringCchPrintfW(g_Root, _countof(g_Root), L"%sSHFileOperationSelfCopy-%lu-%u",
                                    TempPath, GetCurrentProcessId(), Attempt)))
            return FALSE;
        if (CreateDirectoryW(g_Root, NULL))
        {
            g_Created = TRUE;
            return TRUE;
        }
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }
    return FALSE;
}

static BOOL
WriteFileText(PCWSTR Name, PCSTR Text)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written = 0, Length = (DWORD)lstrlenA(Text);
    BOOL Success = FALSE;

    if (!MakePath(Path, Name))
        return FALSE;
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (WriteFile(File, Text, Length, &Written, NULL) && Written == Length)
        Success = TRUE;
    CloseHandle(File);
    return Success;
}

static BOOL
FileContentMatches(PCWSTR Path, PCSTR Text)
{
    CHAR Buffer[64];
    HANDLE File;
    DWORD Read = 0;
    BOOL Success;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
    CloseHandle(File);
    return Success && Read == (DWORD)lstrlenA(Text) && !memcmp(Buffer, Text, Read);
}

#define COPY_FLAGS (FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR | FOF_SILENT | FOF_NOERRORUI)

static int
SelfCopy(PCWSTR Name, UINT Flags)
{
    WCHAR Path[MAX_PATH + 1] = { 0 };
    SHFILEOPSTRUCTW Op = { 0 };

    if (!MakePath(Path, Name))
        return -1;
    Op.wFunc = FO_COPY;
    Op.pFrom = Path;
    Op.pTo = Path;
    Op.fFlags = Flags;
    return SHFileOperationW(&Op);
}

static int
CreateTree(VOID)
{
    WCHAR Path[MAX_PATH];

    if (!MakePath(Path, L"tree") || !CreateDirectoryW(Path, NULL))
        return -1;
    return WriteFileText(L"tree\\inside.txt", "inside") ? 0 : -1;
}

static int
CopyTreeIntoChild(VOID)
{
    WCHAR From[MAX_PATH + 1] = { 0 }, To[MAX_PATH + 1] = { 0 };
    SHFILEOPSTRUCTW Op = { 0 };

    if (!MakePath(From, L"tree") || !MakePath(To, L"tree\\child"))
        return -1;
    Op.wFunc = FO_COPY;
    Op.pFrom = From;
    Op.pTo = To;
    Op.fFlags = COPY_FLAGS;
    return SHFileOperationW(&Op);
}

static int
RemoveRoot(VOID)
{
    WCHAR Path[MAX_PATH + 1] = { 0 };
    SHFILEOPSTRUCTW Op = { 0 };
    int Result;

    if (!g_Created)
        return 0;
    if (!SUCCEEDED(StringCchCopyW(Path, MAX_PATH, g_Root)))
        return -1;
    Op.wFunc = FO_DELETE;
    Op.pFrom = Path;
    Op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    Result = SHFileOperationW(&Op);
    if (!Result)
        g_Created = FALSE;
    return Result;
}

static int
CountCopies(PCSTR Content)
{
    WCHAR Search[MAX_PATH], Path[MAX_PATH];
    WIN32_FIND_DATAW FindData;
    HANDLE Find;
    int Copies = 0;

    if (!MakePath(Search, L"*"))
    {
        ok(FALSE, "path too long for search\n");
        return 0;
    }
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
        if (!MakePath(Path, FindData.cFileName))
        {
            ok(FALSE, "path too long for %ls\n", FindData.cFileName);
            continue;
        }
        ok(FileContentMatches(Path, Content), "%ls has wrong content\n", FindData.cFileName);
    } while (FindNextFileW(Find, &FindData));

    FindClose(Find);
    return Copies;
}

START_TEST(SHFileOperationSelfCopy)
{
    static const CHAR Content[] = "self copy";
    WCHAR Path[MAX_PATH];

    ok(CreateRoot(), "failed to create a unique temporary directory: %lu\n", GetLastError());
    if (!g_Created)
        return;

    if (!WriteFileText(L"memo.txt", Content))
    {
        ok(FALSE, "failed to create memo.txt: %lu\n", GetLastError());
        goto cleanup;
    }

    ok_int(SelfCopy(L"memo.txt", COPY_FLAGS | FOF_RENAMEONCOLLISION), 0);
    ok_int(CountCopies(Content), 1);

    ok_int(SelfCopy(L"memo.txt", COPY_FLAGS | FOF_RENAMEONCOLLISION), 0);
    ok_int(CountCopies(Content), 2);

    if (!MakePath(Path, L"memo.txt"))
        ok(FALSE, "memo.txt path too long\n");
    else
        ok(FileContentMatches(Path, Content), "memo.txt changed\n");

    ok_int(SelfCopy(L"memo.txt", COPY_FLAGS), DE_SAMEFILE);

    {
        int Result = CreateTree();

        ok_int(Result, 0);
        if (!Result)
            ok_int(CopyTreeIntoChild(), DE_DESTSUBTREE);
    }

cleanup:
    ok_int(RemoveRoot(), 0);
}
