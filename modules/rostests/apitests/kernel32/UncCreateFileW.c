/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CreateFileW on a network share and its error paths
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. Lane needed for each check:
 *   M1a (read path)  - every check in this file: only existing files are
 *                      opened for reading, nothing is created or written.
 *   The checks are: open for read, open with a share mode, directory handles,
 *   the file type, and the error paths ERROR_FILE_NOT_FOUND (2),
 *   ERROR_BAD_NETPATH (53), ERROR_ACCESS_DENIED (5) and
 *   ERROR_SHARING_VIOLATION (32). ERROR_LOGON_FAILURE (1326) needs explicit
 *   credentials, so it is produced by the mpr apitest (WNetAddConnection2W
 *   with a wrong password).
 */

#include "precomp.h"
#include <uncshare.h>

START_TEST(UncCreateFileW)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Server[MAX_PATH];
    HANDLE File, Second, Directory;
    BY_HANDLE_FILE_INFORMATION Information;
    DWORD Error, Read, Type;
    BOOL Result;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    /* M1a: an existing file opens for reading and reports a disk file */
    ok(UncJoin(Path, _countof(Path), L"hello.txt"), "build the path of hello.txt\n");
    SetLastError(0xdeadbeef);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(hello.txt, GENERIC_READ) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Type = GetFileType(File);
        ok(Type == FILE_TYPE_DISK, "GetFileType returned %lu, expected FILE_TYPE_DISK\n", Type);

        SetLastError(0xdeadbeef);
        Result = WriteFile(File, Path, 1, &Read, NULL);
        Error = GetLastError();
        ok(Result == FALSE, "WriteFile on a read-only handle succeeded\n");
        ok(Error == ERROR_ACCESS_DENIED, "WriteFile on a read-only handle returned error %lu, expected ERROR_ACCESS_DENIED(5)\n", Error);

        Read = 0xdeadbeef;
        SetLastError(0xdeadbeef);
        Result = ReadFile(File, Path, 0, &Read, NULL);
        Error = GetLastError();
        ok(Result != FALSE, "ReadFile of zero bytes failed: %lu\n", Error);
        ok(Read == 0, "ReadFile of zero bytes read %lu, expected 0\n", Read);
        CloseHandle(File);
    }

    /* M1a: the share root and its subdirectory open as directories */
    SetLastError(0xdeadbeef);
    Directory = CreateFileW(Root, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                            FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(Directory != INVALID_HANDLE_VALUE, "CreateFileW(share root, BACKUP_SEMANTICS) failed: %lu\n", GetLastError());
    if (Directory != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(&Information, sizeof(Information));
        ok(GetFileInformationByHandle(Directory, &Information) != FALSE, "GetFileInformationByHandle(share root) failed: %lu\n", GetLastError());
        ok((Information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, "share root attributes %lx, expected FILE_ATTRIBUTE_DIRECTORY\n", Information.dwFileAttributes);

        SetLastError(0xdeadbeef);
        Result = ReadFile(Directory, Path, 1, &Read, NULL);
        ok(Result == FALSE, "ReadFile on a directory handle succeeded\n");
        CloseHandle(Directory);
    }

    ok(UncJoin(Path, _countof(Path), L"sub"), "build the path of sub\n");
    Directory = CreateFileW(Path, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                            FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(Directory != INVALID_HANDLE_VALUE, "CreateFileW(sub, BACKUP_SEMANTICS) failed: %lu\n", GetLastError());
    if (Directory != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(&Information, sizeof(Information));
        ok(GetFileInformationByHandle(Directory, &Information) != FALSE, "GetFileInformationByHandle(sub) failed: %lu\n", GetLastError());
        ok((Information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, "sub attributes %lx, expected FILE_ATTRIBUTE_DIRECTORY\n", Information.dwFileAttributes);
        CloseHandle(Directory);
    }

    /* M1a: a directory does not open as a plain file */
    ok(UncJoin(Path, _countof(Path), L"sub"), "build the path of sub\n");
    SetLastError(0xdeadbeef);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    Error = (File == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
    ok(File == INVALID_HANDLE_VALUE, "CreateFileW(sub) without BACKUP_SEMANTICS succeeded\n");
    ok(Error == ERROR_ACCESS_DENIED, "CreateFileW(sub) without BACKUP_SEMANTICS returned error %lu, expected ERROR_ACCESS_DENIED(5)\n", Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    /* M1a: the share mode is enforced for a second open of the same file */
    ok(UncJoin(Path, _countof(Path), L"hello.txt"), "build the path of hello.txt\n");
    File = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(hello.txt, no sharing) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        SetLastError(0xdeadbeef);
        Second = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        Error = (Second == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
        ok(Second == INVALID_HANDLE_VALUE, "second CreateFileW(hello.txt) succeeded although the first allows no sharing\n");
        ok(Error == ERROR_SHARING_VIOLATION, "second CreateFileW(hello.txt) returned error %lu, expected ERROR_SHARING_VIOLATION(32)\n", Error);
        if (Second != INVALID_HANDLE_VALUE)
            CloseHandle(Second);
        CloseHandle(File);
    }

    /* M1a: a missing file is ERROR_FILE_NOT_FOUND (2) */
    ok(UncJoin(Path, _countof(Path), L"apitest-no-such-file.txt"), "build the path of a missing file\n");
    SetLastError(0xdeadbeef);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    Error = (File == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
    ok(File == INVALID_HANDLE_VALUE, "CreateFileW(missing file) succeeded\n");
    ok(Error == ERROR_FILE_NOT_FOUND, "CreateFileW(missing file) returned error %lu, expected ERROR_FILE_NOT_FOUND(2)\n", Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    /* M1a: a missing share on the same server is ERROR_BAD_NETPATH (53) */
    ok(UncServer(Server, _countof(Server)), "build the server part\n");
    StringCchPrintfW(Path, _countof(Path), L"%s\\apitest-no-such-share-%lu", Server, (DWORD)GetCurrentProcessId());
    SetLastError(0xdeadbeef);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    Error = (File == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
    ok(File == INVALID_HANDLE_VALUE, "CreateFileW(missing share) succeeded\n");
    ok(Error == ERROR_BAD_NETPATH, "CreateFileW(missing share) returned error %lu, expected ERROR_BAD_NETPATH(53)\n", Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}
