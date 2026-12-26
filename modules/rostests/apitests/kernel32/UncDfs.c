/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Folders of a DFS namespace that are kept on other servers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <uncshare.h>

/*
 * APITEST_UNC_DFS names the root of a namespace, \\server\share, that holds
 *   root.txt      "root"
 *   sub\          an ordinary folder
 *   sub\deep      a link to a writable share, which holds hello.txt (39 bytes)
 *   target        a link to the same share
 *   two           a link to a server that does not answer and to the same share
 *   gone          a link to a share that does not exist
 * The account must be signed in to the servers of the links.
 */

static WCHAR DfsRoot[MAX_PATH];

static LPCWSTR
At(_In_ LPCWSTR Name)
{
    static WCHAR Paths[4][MAX_PATH];
    static ULONG Next;
    LPWSTR Path = Paths[Next++ % _countof(Paths)];

    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", DfsRoot, Name);
    return Path;
}

static DWORD
SizeOf(_In_ LPCWSTR Path, _Out_ PDWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);

    *Size = 0;
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    *Size = GetFileSize(File, NULL);
    CloseHandle(File);
    return ERROR_SUCCESS;
}

static DWORD
Attributes(_In_ LPCWSTR Path)
{
    SetLastError(0xdeadbeef);
    return GetFileAttributesW(Path);
}

static void
Test_Open(void)
{
    static const struct { LPCWSTR Name; DWORD Size; } Files[] =
    {
        { L"root.txt", 4 }, { L"target\\hello.txt", 39 }, { L"sub\\deep\\hello.txt", 39 }, { L"TARGET\\HELLO.TXT", 39 },
        { L"two\\hello.txt", 39 }, { L"target\\hello.txt", 39 },
    };
    DWORD Error, Size, Value;
    ULONG i;

    for (i = 0; i < _countof(Files); i++)
    {
        Error = SizeOf(At(Files[i].Name), &Size);
        ok(Error == ERROR_SUCCESS && Size == Files[i].Size, "%S: error %lu, %lu bytes\n", Files[i].Name, Error, Size);
    }
    Error = SizeOf(At(L"target\\nothing.txt"), &Size);
    ok(Error == ERROR_FILE_NOT_FOUND, "error %lu\n", Error);
    Error = SizeOf(At(L"target\\nothing\\nothing.txt"), &Size);
    ok(Error == ERROR_PATH_NOT_FOUND, "error %lu\n", Error);
    Error = SizeOf(At(L"nothing\\hello.txt"), &Size);
    ok(Error == ERROR_PATH_NOT_FOUND, "error %lu\n", Error);
    Error = SizeOf(At(L"gone\\hello.txt"), &Size);
    ok(Error != ERROR_SUCCESS, "opened\n");
    trace("a link to a share that is gone: error %lu\n", Error);

    Value = Attributes(At(L"target"));
    ok(Value != INVALID_FILE_ATTRIBUTES && (Value & FILE_ATTRIBUTE_DIRECTORY), "attributes 0x%lx, error %lu\n", Value,
       GetLastError());
    trace("the link itself: attributes 0x%lx\n", Value);
    Value = Attributes(At(L"sub"));
    ok(Value != INVALID_FILE_ATTRIBUTES && (Value & FILE_ATTRIBUTE_DIRECTORY), "attributes 0x%lx, error %lu\n", Value,
       GetLastError());
}

static void
Test_List(void)
{
    static const LPCWSTR Links[] = { L"target", L"two", L"gone" };
    WIN32_FIND_DATAW Data;
    ULONG i, Found = 0, Files = 0;
    HANDLE Find;

    Find = FindFirstFileW(At(L"*"), &Data);
    ok(Find != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            for (i = 0; i < _countof(Links); i++)
            {
                if (lstrcmpiW(Data.cFileName, Links[i]))
                    continue;
                Found++;
                ok(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY, "%S: attributes 0x%lx\n", Links[i], Data.dwFileAttributes);
            }
            Files += !lstrcmpiW(Data.cFileName, L"root.txt");
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    ok(Found == _countof(Links) && Files == 1, "%lu links, %lu files\n", Found, Files);

    Find = FindFirstFileW(At(L"target\\hello.*"), &Data);
    ok(Find != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Find != INVALID_HANDLE_VALUE)
    {
        ok(!lstrcmpiW(Data.cFileName, L"hello.txt") && Data.nFileSizeLow == 39, "%S, %lu bytes\n", Data.cFileName,
           Data.nFileSizeLow);
        FindClose(Find);
    }
}

static void
Test_Change(void)
{
    WCHAR Folder[MAX_PATH], File[MAX_PATH], Moved[MAX_PATH];
    DWORD Written, Error, Size;
    HANDLE Handle;
    BOOL Ret;

    StringCchPrintfW(Folder, _countof(Folder), L"%s\\target\\apitest-unc-dfs-%lu.tmp", DfsRoot, GetCurrentProcessId());
    StringCchPrintfW(File, _countof(File), L"%s\\new.txt", Folder);
    StringCchPrintfW(Moved, _countof(Moved), L"%s\\moved.txt", Folder);
    ok(CreateDirectoryW(Folder, NULL), "error %lu\n", GetLastError());
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
    {
        Ret = WriteFile(Handle, "content", 7, &Written, NULL);
        ok(Ret && Written == 7, "error %lu\n", GetLastError());
        CloseHandle(Handle);
    }
    ok(MoveFileW(File, Moved), "error %lu\n", GetLastError());
    Error = SizeOf(Moved, &Size);
    ok(Error == ERROR_SUCCESS && Size == 7, "error %lu, %lu bytes\n", Error, Size);
    ok(Attributes(File) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND, "error %lu\n", GetLastError());
    ok(CopyFileW(Moved, File, TRUE), "error %lu\n", GetLastError());
    ok(DeleteFileW(File) && DeleteFileW(Moved), "error %lu\n", GetLastError());

    /* between the namespace's own share and a link's */
    StringCchCopyW(Moved, _countof(Moved), At(L"sub\\apitest-unc-dfs.tmp"));
    ok(CopyFileW(At(L"root.txt"), File, TRUE), "error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = MoveFileExW(File, Moved, 0);
    ok(!Ret && GetLastError() == ERROR_NOT_SAME_DEVICE, "ret %d, error %lu\n", Ret, GetLastError());
    Ret = MoveFileExW(File, Moved, MOVEFILE_COPY_ALLOWED);
    ok(Ret, "error %lu\n", GetLastError());
    ok(DeleteFileW(Moved), "error %lu\n", GetLastError());

    ok(MoveFileW(At(L"root.txt"), At(L"moved.txt")), "error %lu\n", GetLastError());
    Error = SizeOf(At(L"moved.txt"), &Size);
    ok(Error == ERROR_SUCCESS && Size == 4, "error %lu, %lu bytes\n", Error, Size);
    ok(MoveFileW(At(L"moved.txt"), At(L"root.txt")), "error %lu\n", GetLastError());
    ok(RemoveDirectoryW(Folder), "error %lu\n", GetLastError());
}

START_TEST(UncDfs)
{
    if (!GetEnvironmentVariableW(L"APITEST_UNC_DFS", DfsRoot, _countof(DfsRoot)) || DfsRoot[0] == 0)
    {
        skip("APITEST_UNC_DFS names no namespace\n");
        return;
    }
    Test_Open();
    Test_List();
    Test_Change();
}
