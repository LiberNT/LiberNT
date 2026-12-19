/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when a listing shows the new times of a folder whose entries changed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <string.h>

static WCHAR Root[MAX_PATH];
static WCHAR Folder[MAX_PATH];
static WCHAR Child[MAX_PATH];
static FILETIME Old;

static HANDLE
OpenFolder(DWORD Access)
{
    HANDLE Handle = CreateFileW(Folder, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);

    ok(Handle != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    return Handle;
}

static BOOL
ListsOldTime(VOID)
{
    WIN32_FIND_DATAW Data = { 0 };
    HANDLE Find = FindFirstFileW(Folder, &Data);

    ok(Find != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    FindClose(Find);
    return !CompareFileTime(&Data.ftLastWriteTime, &Old);
}

static VOID
CheckQuery(PCSTR Step)
{
    WIN32_FILE_ATTRIBUTE_DATA Information = { 0 };
    WIN32_FIND_DATAW Data = { 0 };
    HANDLE Find;

    ok(GetFileAttributesExW(Folder, GetFileExInfoStandard, &Information), "got %lu\n", GetLastError());
    ok(CompareFileTime(&Information.ftLastWriteTime, &Old) > 0, "%s: the folder kept its write time\n", Step);
    Find = FindFirstFileW(Folder, &Data);
    ok(Find != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    FindClose(Find);
    ok(!CompareFileTime(&Data.ftLastWriteTime, &Information.ftLastWriteTime),
       "%s: the listing differs from the folder after a query\n", Step);
}

static VOID
SetOldTime(VOID)
{
    HANDLE Handle = OpenFolder(FILE_WRITE_ATTRIBUTES);

    ok(SetFileTime(Handle, &Old, &Old, &Old), "got %lu\n", GetLastError());
    CloseHandle(Handle);
    ok(ListsOldTime(), "the listing does not show the time that was set\n");
}

static VOID
CreateChild(VOID)
{
    HANDLE File = CreateFileW(Child, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);

    ok(File != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    CloseHandle(File);
}

START_TEST(DirectoryTime)
{
    SYSTEMTIME Time = { 2020, 5, 0, 17, 12, 30, 0, 0 };
    WCHAR Temp[MAX_PATH];
    HANDLE Handle;

    GetTempPathW(ARRAYSIZE(Temp), Temp);
    GetTempFileNameW(Temp, L"dtm", 0, Root);
    DeleteFileW(Root);
    _snwprintf(Folder, ARRAYSIZE(Folder), L"%s\\folder", Root);
    _snwprintf(Child, ARRAYSIZE(Child), L"%s\\child", Folder);
    SystemTimeToFileTime(&Time, &Old);
    ok(CreateDirectoryW(Root, NULL), "got %lu\n", GetLastError());
    ok(CreateDirectoryW(Folder, NULL), "got %lu\n", GetLastError());

    SetOldTime();
    CreateChild();
    CheckQuery("new file");
    SetOldTime();
    ok(DeleteFileW(Child), "got %lu\n", GetLastError());
    CheckQuery("deleted file");
    SetOldTime();
    ok(CreateDirectoryW(Child, NULL), "got %lu\n", GetLastError());
    CheckQuery("new folder");
    SetOldTime();
    ok(RemoveDirectoryW(Child), "got %lu\n", GetLastError());
    CheckQuery("removed folder");

    SetOldTime();
    CreateChild();
    Handle = OpenFolder(FILE_READ_ATTRIBUTES);
    CloseHandle(Handle);
    ok(!ListsOldTime(), "a handle opened after the change left the old time in the listing\n");

    SetOldTime();
    Handle = OpenFolder(FILE_LIST_DIRECTORY);
    ok(DeleteFileW(Child), "got %lu\n", GetLastError());
    CloseHandle(Handle);
    ok(!ListsOldTime(), "a handle opened before the change left the old time in the listing\n");

    ok(RemoveDirectoryW(Folder), "got %lu\n", GetLastError());
    ok(RemoveDirectoryW(Root), "got %lu\n", GetLastError());
}
