/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ReadFile on files of a network share
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. Lane needed for each check:
 *   M1a (read path)  - every check in this file: files are only read.
 *   The checks are: a full read, the end-of-file behaviour of synchronous
 *   and overlapped handles, a name with spaces, a 1 MiB file read in chunks,
 *   and that ReadFile leaves the buffer beyond the bytes read untouched.
 */

#include "precomp.h"
#include <uncshare.h>

static
BOOL
ReadExactly(
    _In_ HANDLE File,
    _Out_writes_(Length) LPBYTE Buffer,
    _In_ DWORD Length,
    _Out_ LPDWORD Read)
{
    *Read = 0;
    return ReadFile(File, Buffer, Length, Read, NULL);
}

START_TEST(UncReadFile)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    BYTE Buffer[65536];
    HANDLE File;
    OVERLAPPED Overlapped;
    DWORD Read, Total, Error;
    BOOL Result;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    /* M1a: hello.txt reads 39 bytes and then reports end of file */
    ok(UncJoin(Path, _countof(Path), L"hello.txt"), "build the path of hello.txt\n");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(hello.txt) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        memset(Buffer, 0xAA, sizeof(Buffer));
        Read = 0xdeadbeef;
        SetLastError(0xdeadbeef);
        Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
        Error = GetLastError();
        ok(Result != FALSE, "ReadFile(hello.txt) failed: %lu\n", Error);
        ok(Read == UNC_HELLO_SIZE, "ReadFile(hello.txt) read %lu, expected %lu\n", Read, (DWORD)UNC_HELLO_SIZE);
        ok(Buffer[UNC_HELLO_SIZE] == 0xAA, "ReadFile touched the buffer beyond the bytes read\n");

        Read = 0xdeadbeef;
        SetLastError(0xdeadbeef);
        Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
        Error = GetLastError();
        ok(Result != FALSE, "ReadFile(hello.txt) at end of file failed: %lu\n", Error);
        ok(Read == 0, "ReadFile(hello.txt) at end of file read %lu, expected 0\n", Read);

        /* M1a: a synchronous handle accepts a NULL byte count */
        SetLastError(0xdeadbeef);
        Result = ReadFile(File, Buffer, 1, NULL, NULL);
        Error = GetLastError();
        ok(Result != FALSE, "ReadFile with a NULL byte count failed: %lu\n", Error);
        CloseHandle(File);
    }

    /* M1a: an overlapped handle reports end of file with ERROR_HANDLE_EOF */
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(hello.txt, OVERLAPPED) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        memset(Buffer, 0xAA, sizeof(Buffer));
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Read = 0xdeadbeef;
        SetLastError(0xdeadbeef);
        Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, &Overlapped);
        Error = GetLastError();
        ok(Result != FALSE, "overlapped ReadFile(hello.txt) failed: %lu\n", Error);
        ok(Read == UNC_HELLO_SIZE, "overlapped ReadFile(hello.txt) read %lu, expected %lu\n", Read, (DWORD)UNC_HELLO_SIZE);

        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.Offset = UNC_HELLO_SIZE;
        Read = 0xdeadbeef;
        SetLastError(0xdeadbeef);
        Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, &Overlapped);
        Error = GetLastError();
        ok(Result == FALSE, "overlapped ReadFile at end of file succeeded\n");
        ok(Error == ERROR_HANDLE_EOF, "overlapped ReadFile at end of file returned error %lu, expected ERROR_HANDLE_EOF(38)\n", Error);

        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.Offset = 10;
        Overlapped.OffsetHigh = 0;
        Read = 0;
        Result = ReadFile(File, Buffer, 5, &Read, &Overlapped);
        ok(Result != FALSE && Read == 5, "overlapped ReadFile at offset 10: result %d, read %lu, expected 5\n", Result, Read);
        CloseHandle(File);
    }

    /* M1a: a name with spaces opens and reads */
    ok(UncJoin(Path, _countof(Path), L"with spaces.txt"), "build the path of with spaces.txt\n");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(with spaces.txt) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Read = 0;
        Result = ReadExactly(File, Buffer, sizeof(Buffer), &Read);
        ok(Result != FALSE && Read != 0, "ReadFile(with spaces.txt): result %d, read %lu\n", Result, Read);
        Read = 0xdeadbeef;
        Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
        ok(Result != FALSE && Read == 0, "second ReadFile(with spaces.txt): result %d, read %lu, expected 0\n", Result, Read);
        CloseHandle(File);
    }

    /* M1a: a 1 MiB file reads completely in 64 KiB chunks */
    ok(UncJoin(Path, _countof(Path), L"random-1m.bin"), "build the path of random-1m.bin\n");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(random-1m.bin) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Total = 0;
        for (;;)
        {
            Read = 0xdeadbeef;
            Result = ReadExactly(File, Buffer, sizeof(Buffer), &Read);
            if (Result == FALSE || Read == 0)
                break;
            Total += Read;
        }
        ok(Result != FALSE, "ReadFile(random-1m.bin) failed after %lu bytes: %lu\n", Total, GetLastError());
        ok(Total == UNC_RANDOM_1M_SIZE, "ReadFile(random-1m.bin) read %lu bytes in total, expected %lu\n", Total, (DWORD)UNC_RANDOM_1M_SIZE);

        Read = 0;
        Result = ReadExactly(File, Buffer, sizeof(Buffer), &Read);
        ok(Result != FALSE && Read == 0, "ReadFile(random-1m.bin) at end of file: result %d, read %lu, expected 0\n", Result, Read);
        CloseHandle(File);
    }

    /* M1a: the subdirectory file opens and reads through its parent */
    ok(UncJoin(Path, _countof(Path), L"sub\\note.txt"), "build the path of sub\\note.txt\n");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(sub\\note.txt) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Read = 0;
        Result = ReadExactly(File, Buffer, sizeof(Buffer), &Read);
        ok(Result != FALSE && Read != 0, "ReadFile(sub\\note.txt): result %d, read %lu\n", Result, Read);
        CloseHandle(File);
    }
}
