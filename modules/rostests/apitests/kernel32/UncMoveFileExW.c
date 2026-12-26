/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MoveFileExW on a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT.
 *   Two scratch files
 *   are created in the share root, renamed within it and into its
 *   subdirectory, and deleted. The test skips when the share is read-only.
 */

#include "precomp.h"
#include <uncshare.h>

static
DWORD
FileSize(
    _In_z_ LPCWSTR Path)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;

    if (!GetFileAttributesExW(Path, GetFileExInfoStandard, &Data))
        return UNC_SIZE_UNKNOWN;
    return Data.nFileSizeLow;
}

/* a folder of the share may be called like the server, or begin like it */
static
VOID
TestServerName(
    _In_z_ PCWSTR Root)
{
    static const PCWSTR Tails[] = { L"", L"2", L"-backup" };
    WCHAR Server[MAX_PATH], Folder[MAX_PATH], Inner[MAX_PATH], From[MAX_PATH], To[MAX_PATH];
    PCWSTR Share = wcsrchr(Root, L'\\') + 1;
    HANDLE File;
    DWORD i;

    ok(UncServer(Server, _countof(Server)), "no server name\n");
    for (i = 0; i < _countof(Tails); i++)
    {
        StringCchPrintfW(Folder, _countof(Folder), L"%s\\%s%s", Root, Server + 2, Tails[i]);
        StringCchPrintfW(Inner, _countof(Inner), L"%s\\%s", Folder, Share);
        ok(CreateDirectoryW(Folder, NULL), "%ls: error %lu\n", Folder, GetLastError());
        ok(CreateDirectoryW(Inner, NULL), "%ls: error %lu\n", Inner, GetLastError());

        StringCchPrintfW(From, _countof(From), L"%s\\one.tmp", Folder);
        StringCchPrintfW(To, _countof(To), L"%s\\two.tmp", Folder);
        File = CreateFileW(From, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "%ls: error %lu\n", From, GetLastError());
        CloseHandle(File);
        ok(MoveFileExW(From, To, 0), "%ls: a rename in the folder: error %lu\n", Folder, GetLastError());
        ok(GetFileAttributesW(To) != INVALID_FILE_ATTRIBUTES, "%ls: the new name is missing\n", Folder);

        StringCchPrintfW(From, _countof(From), L"%s\\three.tmp", Inner);
        ok(MoveFileExW(To, From, 0), "%ls: a move into the inner folder: error %lu\n", Folder, GetLastError());
        ok(GetFileAttributesW(From) != INVALID_FILE_ATTRIBUTES, "%ls: the moved file is missing\n", Folder);
        StringCchPrintfW(To, _countof(To), L"%s\\three.tmp", Root);
        ok(GetFileAttributesW(To) == INVALID_FILE_ATTRIBUTES, "%ls: the file went to the root of the share\n", Folder);

        DeleteFileW(To);
        DeleteFileW(From);
        StringCchPrintfW(From, _countof(From), L"%s\\one.tmp", Folder);
        DeleteFileW(From);
        StringCchPrintfW(From, _countof(From), L"%s\\two.tmp", Folder);
        DeleteFileW(From);
        ok(RemoveDirectoryW(Inner), "%ls: error %lu\n", Inner, GetLastError());
        ok(RemoveDirectoryW(Folder), "%ls: error %lu\n", Folder, GetLastError());
    }
}

START_TEST(UncMoveFileExW)
{
    WCHAR Root[MAX_PATH], Source[MAX_PATH], Target[MAX_PATH], Moved[MAX_PATH], Sub[MAX_PATH];
    BYTE Buffer[256];
    HANDLE File;
    DWORD Error, Written, i;
    BOOL Result;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only for this account\n");
        return;
    }

    ok(UncScratchPath(Source, _countof(Source), L"move-src"), "build the source path\n");
    ok(UncScratchPath(Target, _countof(Target), L"move-dst"), "build the target path\n");
    ok(UncScratchPath(Moved, _countof(Moved), L"move-sub"), "build the subdirectory target path\n");
    ok(UncJoin(Sub, _countof(Sub), L"sub"), "build the path of sub\n");
    StringCchCatW(Sub, _countof(Sub), L"\\");
    StringCchCatW(Sub, _countof(Sub), wcsrchr(Moved, L'\\') + 1);

    for (i = 0; i < sizeof(Buffer); i++)
        Buffer[i] = (BYTE)(i * 3 + 1);
    File = CreateFileW(Source, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(source) failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(File, Buffer, 200, &Written, NULL) && Written == 200, "WriteFile(source) failed: %lu\n", GetLastError());
    CloseHandle(File);
    File = CreateFileW(Target, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(target) failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Source);
        return;
    }
    ok(WriteFile(File, Buffer, 50, &Written, NULL) && Written == 50, "WriteFile(target) failed: %lu\n", GetLastError());
    CloseHandle(File);

    /* a rename onto an existing name is ERROR_ALREADY_EXISTS (183) */
    SetLastError(0xdeadbeef);
    Result = MoveFileExW(Source, Target, 0);
    Error = GetLastError();
    ok(Result == FALSE, "MoveFileExW onto an existing name succeeded\n");
    ok(Error == ERROR_ALREADY_EXISTS, "MoveFileExW onto an existing name returned error %lu, expected ERROR_ALREADY_EXISTS(183)\n", Error);
    ok(FileSize(Source) == 200 && FileSize(Target) == 50, "after the refused rename: source %lu, target %lu\n", FileSize(Source), FileSize(Target));

    /* MOVEFILE_REPLACE_EXISTING replaces the target */
    SetLastError(0xdeadbeef);
    Result = MoveFileExW(Source, Target, MOVEFILE_REPLACE_EXISTING);
    Error = GetLastError();
    ok(Result != FALSE, "MoveFileExW(REPLACE_EXISTING) failed: %lu\n", Error);
    ok(GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES, "the source name still exists after the rename\n");
    ok(FileSize(Target) == 200, "the target is %lu bytes after the rename, expected 200\n", FileSize(Target));

    /* a missing source is ERROR_FILE_NOT_FOUND (2) */
    SetLastError(0xdeadbeef);
    Result = MoveFileExW(Source, Target, 0);
    Error = GetLastError();
    ok(Result == FALSE, "MoveFileExW(missing source) succeeded\n");
    ok(Error == ERROR_FILE_NOT_FOUND, "MoveFileExW(missing source) returned error %lu, expected ERROR_FILE_NOT_FOUND(2)\n", Error);

    /* a plain rename keeps the data */
    ok(UncScratchPath(Source, _countof(Source), L"move-plain"), "build the new target path\n");
    SetLastError(0xdeadbeef);
    Result = MoveFileExW(Target, Source, 0);
    ok(Result != FALSE, "MoveFileExW(plain) failed: %lu\n", GetLastError());
    ok(GetFileAttributesW(Target) == INVALID_FILE_ATTRIBUTES, "the old name still exists after the plain rename\n");
    ok(FileSize(Source) == 200, "the renamed file is %lu bytes, expected 200\n", FileSize(Source));

    /* a rename into a subdirectory of the share */
    SetLastError(0xdeadbeef);
    Result = MoveFileExW(Source, Sub, 0);
    ok(Result != FALSE, "MoveFileExW into sub\\ failed: %lu\n", GetLastError());
    ok(GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES, "the old name still exists after the rename into sub\\\n");
    ok(FileSize(Sub) == 200, "the file in sub\\ is %lu bytes, expected 200\n", FileSize(Sub));

    /* a rename out of a missing directory is ERROR_PATH_NOT_FOUND (3) */
    ok(UncScratchPath(Target, _countof(Target), L"move-missing"), "build a path below a missing directory\n");
    StringCchPrintfW(Target, _countof(Target), L"%s\\apitest-no-such-dir\\%s", Root, wcsrchr(Target, L'\\') + 1);
    SetLastError(0xdeadbeef);
    Result = MoveFileExW(Sub, Target, 0);
    Error = GetLastError();
    ok(Result == FALSE, "MoveFileExW into a missing directory succeeded\n");
    ok(Error == ERROR_PATH_NOT_FOUND, "MoveFileExW into a missing directory returned error %lu, expected ERROR_PATH_NOT_FOUND(3)\n", Error);

    DeleteFileW(Source);
    DeleteFileW(Target);
    DeleteFileW(Sub);

    TestServerName(Root);
}
