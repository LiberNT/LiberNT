/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SetFilePointerEx on a file of a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. Lane needed for each check:
 *   M1a (read path)  - every check in this file: the file is only read.
 *   The checks are: absolute and relative seeks, the reported position, a
 *   seek before the start of the file, a seek past the end of file and the
 *   read at that position.
 */

#include "precomp.h"
#include <uncshare.h>

START_TEST(UncSetFilePointerEx)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    BYTE Buffer[65536];
    HANDLE File;
    LARGE_INTEGER Position, Distance;
    DWORD Read, Error;
    BOOL Result;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    ok(UncJoin(Path, _countof(Path), L"random-1m.bin"), "build the path of random-1m.bin\n");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(random-1m.bin) failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    /* M1a: an absolute seek, then the remaining 48576 bytes of the file */
    Distance.QuadPart = 1000000;
    SetLastError(0xdeadbeef);
    Result = SetFilePointerEx(File, Distance, NULL, FILE_BEGIN);
    Error = GetLastError();
    ok(Result != FALSE, "SetFilePointerEx(1000000, FILE_BEGIN) failed: %lu\n", Error);

    Read = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
    Error = GetLastError();
    ok(Result != FALSE, "ReadFile after the seek failed: %lu\n", Error);
    ok(Read == UNC_RANDOM_1M_SIZE - 1000000, "ReadFile after the seek read %lu, expected %lu\n", Read, (DWORD)(UNC_RANDOM_1M_SIZE - 1000000));

    /* M1a: the position after the read is the end of the file */
    Position.QuadPart = 0xdeadbeef;
    Distance.QuadPart = 0;
    Result = SetFilePointerEx(File, Distance, &Position, FILE_CURRENT);
    ok(Result != FALSE, "SetFilePointerEx(0, FILE_CURRENT) failed: %lu\n", GetLastError());
    ok(Position.QuadPart == UNC_RANDOM_1M_SIZE, "position %I64d, expected %lu\n", Position.QuadPart, (DWORD)UNC_RANDOM_1M_SIZE);

    /* M1a: a relative seek backwards */
    Position.QuadPart = 0;
    Distance.QuadPart = -10;
    Result = SetFilePointerEx(File, Distance, &Position, FILE_CURRENT);
    ok(Result != FALSE, "SetFilePointerEx(-10, FILE_CURRENT) failed: %lu\n", GetLastError());
    ok(Position.QuadPart == UNC_RANDOM_1M_SIZE - 10, "position %I64d, expected %lu\n", Position.QuadPart, (DWORD)(UNC_RANDOM_1M_SIZE - 10));
    Read = 0xdeadbeef;
    Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
    ok(Result != FALSE && Read == 10, "ReadFile after the relative seek: result %d, read %lu, expected 10\n", Result, Read);

    /* M1a: a seek before the start of the file is ERROR_NEGATIVE_SEEK */
    Distance.QuadPart = -1;
    SetLastError(0xdeadbeef);
    Result = SetFilePointerEx(File, Distance, NULL, FILE_BEGIN);
    Error = GetLastError();
    ok(Result == FALSE, "SetFilePointerEx(-1, FILE_BEGIN) succeeded\n");
    ok(Error == ERROR_NEGATIVE_SEEK, "SetFilePointerEx(-1, FILE_BEGIN) returned error %lu, expected ERROR_NEGATIVE_SEEK(131)\n", Error);

    /* M1a: FILE_END reports the file size */
    Position.QuadPart = 0;
    Distance.QuadPart = 0;
    Result = SetFilePointerEx(File, Distance, &Position, FILE_END);
    ok(Result != FALSE, "SetFilePointerEx(0, FILE_END) failed: %lu\n", GetLastError());
    ok(Position.QuadPart == UNC_RANDOM_1M_SIZE, "FILE_END position %I64d, expected %lu\n", Position.QuadPart, (DWORD)UNC_RANDOM_1M_SIZE);

    /* M1a: a seek past the end of file succeeds and reads nothing */
    Position.QuadPart = 0;
    Distance.QuadPart = 1000;
    Result = SetFilePointerEx(File, Distance, &Position, FILE_END);
    ok(Result != FALSE, "SetFilePointerEx(1000, FILE_END) failed: %lu\n", GetLastError());
    ok(Position.QuadPart == UNC_RANDOM_1M_SIZE + 1000, "position past the end %I64d, expected %lu\n", Position.QuadPart, (DWORD)(UNC_RANDOM_1M_SIZE + 1000));
    Read = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
    Error = GetLastError();
    ok(Result != FALSE, "ReadFile past the end of file failed: %lu\n", Error);
    ok(Read == 0, "ReadFile past the end of file read %lu, expected 0\n", Read);

    /* M1a: the position is kept: a seek back to the start reads the file again */
    Distance.QuadPart = 0;
    Result = SetFilePointerEx(File, Distance, NULL, FILE_BEGIN);
    ok(Result != FALSE, "SetFilePointerEx(0, FILE_BEGIN) failed: %lu\n", GetLastError());
    Read = 0;
    Result = ReadFile(File, Buffer, 1000, &Read, NULL);
    ok(Result != FALSE && Read == 1000, "ReadFile after seeking back to the start: result %d, read %lu, expected 1000\n", Result, Read);

    CloseHandle(File);
}
