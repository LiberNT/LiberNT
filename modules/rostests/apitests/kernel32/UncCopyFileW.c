/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CopyFileW to and from a network share
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. Lane needed for each check:
 *   M1a (read path)       - copying from the share to the local disk and the
 *                           missing-source error path.
 *   lane A (M1b, write)   - copying a local file to the share, the
 *                           bFailIfExists check there, and a copy within the
 *                           share. Those checks skip when the share is
 *                           read-only.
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

START_TEST(UncCopyFileW)
{
    WCHAR Root[MAX_PATH], Remote[MAX_PATH], Local[MAX_PATH], LocalDir[MAX_PATH], Temp[MAX_PATH];
    BYTE Buffer[256];
    HANDLE File;
    DWORD Error, Read, Written, i;
    BOOL Result;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    if (!GetTempPathW(_countof(LocalDir), LocalDir) || LocalDir[0] == 0)
    {
        skip("No temporary directory\n");
        return;
    }
    StringCchPrintfW(Local, _countof(Local), L"%sapitest-unc-copy-%lu-%lu.tmp", LocalDir,
                     (DWORD)GetCurrentProcessId(), (DWORD)GetTickCount());

    /* M1a: copy hello.txt from the share to the local disk */
    ok(UncJoin(Remote, _countof(Remote), L"hello.txt"), "build the path of hello.txt\n");
    SetLastError(0xdeadbeef);
    Result = CopyFileW(Remote, Local, TRUE);
    Error = GetLastError();
    ok(Result != FALSE, "CopyFileW(hello.txt to local) failed: %lu\n", Error);
    ok(FileSize(Local) == UNC_HELLO_SIZE, "the local copy is %lu bytes, expected %lu\n", FileSize(Local), (DWORD)UNC_HELLO_SIZE);

    /* M1a: the copy has the content of the original */
    File = CreateFileW(Local, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(local copy) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Read = 0;
        Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
        ok(Result != FALSE && Read == UNC_HELLO_SIZE, "ReadFile(local copy): result %d, read %lu, expected %lu\n", Result, Read, (DWORD)UNC_HELLO_SIZE);
        CloseHandle(File);
    }

    /* M1a: a missing source is ERROR_FILE_NOT_FOUND (2) */
    ok(UncJoin(Remote, _countof(Remote), L"apitest-no-such-file.txt"), "build the path of a missing file\n");
    SetLastError(0xdeadbeef);
    Result = CopyFileW(Remote, Local, TRUE);
    Error = GetLastError();
    ok(Result == FALSE, "CopyFileW(missing source) succeeded\n");
    ok(Error == ERROR_FILE_NOT_FOUND, "CopyFileW(missing source) returned error %lu, expected ERROR_FILE_NOT_FOUND(2)\n", Error);

    /* M1a: the local destination exists: ERROR_ALREADY_EXISTS (183) */
    ok(UncJoin(Remote, _countof(Remote), L"hello.txt"), "build the path of hello.txt\n");
    SetLastError(0xdeadbeef);
    Result = CopyFileW(Remote, Local, TRUE);
    Error = GetLastError();
    ok(Result == FALSE, "CopyFileW onto an existing local file succeeded\n");
    ok(Error == ERROR_ALREADY_EXISTS, "CopyFileW onto an existing local file returned error %lu, expected ERROR_ALREADY_EXISTS(183)\n", Error);

    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only for this account\n");
        DeleteFileW(Local);
        return;
    }

    /* lane A: copy the local file to the share */
    ok(UncScratchPath(Remote, _countof(Remote), L"copy-in"), "build the remote target path\n");
    SetLastError(0xdeadbeef);
    Result = CopyFileW(Local, Remote, TRUE);
    Error = GetLastError();
    ok(Result != FALSE, "CopyFileW(local to share) failed: %lu\n", Error);
    ok(FileSize(Remote) == UNC_HELLO_SIZE, "the remote copy is %lu bytes, expected %lu\n", FileSize(Remote), (DWORD)UNC_HELLO_SIZE);

    /* lane A: the existing remote destination is ERROR_ALREADY_EXISTS (183) */
    SetLastError(0xdeadbeef);
    Result = CopyFileW(Local, Remote, TRUE);
    Error = GetLastError();
    ok(Result == FALSE, "CopyFileW onto an existing remote file succeeded\n");
    ok(Error == ERROR_ALREADY_EXISTS, "CopyFileW onto an existing remote file returned error %lu, expected ERROR_ALREADY_EXISTS(183)\n", Error);

    /* lane A: a 200 byte local file written to the share copies byte for byte */
    for (i = 0; i < sizeof(Buffer); i++)
        Buffer[i] = (BYTE)(i * 5 + 2);
    File = CreateFileW(Local, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(local scratch) failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Remote);
        return;
    }
    WriteFile(File, Buffer, 200, &Written, NULL);
    CloseHandle(File);
    SetLastError(0xdeadbeef);
    Result = CopyFileW(Local, Remote, FALSE);
    ok(Result != FALSE, "CopyFileW(local to share, overwrite) failed: %lu\n", GetLastError());
    ok(FileSize(Remote) == 200, "the overwritten remote copy is %lu bytes, expected 200\n", FileSize(Remote));
    File = CreateFileW(Remote, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(remote copy) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        memset(Buffer, 0xAA, sizeof(Buffer));
        Read = 0;
        Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
        ok(Result != FALSE && Read == 200, "ReadFile(remote copy): result %d, read %lu, expected 200\n", Result, Read);
        for (i = 0; i < 200; i++)
        {
            if (Buffer[i] != (BYTE)(i * 5 + 2))
                break;
        }
        ok(i == 200, "the remote copy differs from the local file at byte %lu\n", i);
        CloseHandle(File);
    }

    /* lane A: copy within the share */
    ok(UncScratchPath(Temp, _countof(Temp), L"copy-within"), "build the second remote path\n");
    SetLastError(0xdeadbeef);
    Result = CopyFileW(Remote, Temp, TRUE);
    ok(Result != FALSE, "CopyFileW(within the share) failed: %lu\n", GetLastError());
    ok(FileSize(Temp) == 200, "the copy within the share is %lu bytes, expected 200\n", FileSize(Temp));

    DeleteFileW(Local);
    DeleteFileW(Remote);
    DeleteFileW(Temp);
}
