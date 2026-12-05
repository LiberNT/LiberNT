/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test deleting a directory tree whose paths exceed MAX_PATH
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>
#include <strsafe.h>

#define LONG_NAME_LENGTH 150

static WCHAR LongPath[1024];

static void RemoveTree(PWSTR Path, SIZE_T Count)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    SIZE_T Length = wcslen(Path);

    if (FAILED(StringCchCatW(Path, Count, L"\\*")))
        return;
    Find = FindFirstFileW(Path, &Data);
    Path[Length] = UNICODE_NULL;
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
                continue;
            if (FAILED(StringCchPrintfW(Path + Length, Count - Length, L"\\%ls", Data.cFileName)))
                continue;
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveTree(Path, Count);
            else
                DeleteFileW(Path);
            Path[Length] = UNICODE_NULL;
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    RemoveDirectoryW(Path);
}

static BOOL CreateEmptyFile(PCWSTR Path)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    return TRUE;
}

static BOOL AppendLongComponent(WCHAR Fill)
{
    SIZE_T Length = wcslen(LongPath);
    SIZE_T Index;

    if (Length + 1 + LONG_NAME_LENGTH + 1 > ARRAYSIZE(LongPath))
        return FALSE;
    LongPath[Length++] = L'\\';
    for (Index = 0; Index < LONG_NAME_LENGTH; Index++)
        LongPath[Length++] = Fill;
    LongPath[Length] = UNICODE_NULL;
    return CreateDirectoryW(LongPath, NULL);
}

START_TEST(DeleteLongPath)
{
    WCHAR Temp[MAX_PATH], Root[MAX_PATH], Keep[MAX_PATH], Tree[MAX_PATH], From[MAX_PATH + 1], Saved[MAX_PATH];
    SHFILEOPSTRUCTW Operation;
    DWORD Length;
    int Result;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp) ||
        FAILED(StringCchPrintfW(Root, ARRAYSIZE(Root), L"%lsshlp%lu", Temp, GetCurrentProcessId())) ||
        FAILED(StringCchPrintfW(Keep, ARRAYSIZE(Keep), L"%ls\\keep.txt", Root)) ||
        FAILED(StringCchPrintfW(Tree, ARRAYSIZE(Tree), L"%ls\\tree", Root)) ||
        FAILED(StringCchPrintfW(LongPath, ARRAYSIZE(LongPath), L"\\\\?\\%ls", Tree)))
    {
        skip("The temporary path is too long\n");
        return;
    }

    ok(CreateDirectoryW(Root, NULL), "CreateDirectoryW(%ls) failed with %lu\n", Root, GetLastError());
    ok(CreateEmptyFile(Keep), "Creating %ls failed with %lu\n", Keep, GetLastError());
    ok(CreateDirectoryW(Tree, NULL), "CreateDirectoryW(%ls) failed with %lu\n", Tree, GetLastError());
    ok(AppendLongComponent(L'a'), "Creating the first long directory failed with %lu\n", GetLastError());
    ok(AppendLongComponent(L'b'), "Creating the second long directory failed with %lu\n", GetLastError());
    ok(wcslen(LongPath) - 4 > MAX_PATH, "The tree is only %Iu characters deep\n", wcslen(LongPath) - 4);
    ok(SUCCEEDED(StringCchCatW(LongPath, ARRAYSIZE(LongPath), L"\\f.txt")) && CreateEmptyFile(LongPath),
       "Creating the deep file failed with %lu\n", GetLastError());

    ZeroMemory(From, sizeof(From));
    StringCchCopyW(From, ARRAYSIZE(From) - 1, Tree);
    ZeroMemory(&Operation, sizeof(Operation));
    Operation.wFunc = FO_DELETE;
    Operation.pFrom = From;
    Operation.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;

    Length = GetCurrentDirectoryW(ARRAYSIZE(Saved), Saved);
    ok(Length && Length < ARRAYSIZE(Saved), "GetCurrentDirectoryW failed with %lu\n", GetLastError());
    ok(SetCurrentDirectoryW(Root), "SetCurrentDirectoryW(%ls) failed with %lu\n", Root, GetLastError());
    Result = SHFileOperationW(&Operation);
    SetCurrentDirectoryW(Saved);

    ok(Result == 0, "SHFileOperationW returned %#x\n", Result);
    ok(!Operation.fAnyOperationsAborted, "The deletion was aborted\n");
    ok(GetFileAttributesW(Tree) == INVALID_FILE_ATTRIBUTES, "%ls is still there\n", Tree);
    ok(GetFileAttributesW(Keep) != INVALID_FILE_ATTRIBUTES, "The file next to the deleted tree is gone\n");
    ok(GetFileAttributesW(Root) != INVALID_FILE_ATTRIBUTES, "The directory holding the tree is gone\n");

    StringCchPrintfW(LongPath, ARRAYSIZE(LongPath), L"\\\\?\\%ls", Root);
    RemoveTree(LongPath, ARRAYSIZE(LongPath));
    ok(GetFileAttributesW(Root) == INVALID_FILE_ATTRIBUTES, "Cleaning up %ls failed\n", Root);
}
