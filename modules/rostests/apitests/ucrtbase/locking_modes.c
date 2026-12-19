/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate byte-range locking mode behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/locking.h>
#include <sys/stat.h>
#include <string.h>
#include "locking_testlib.h"

static int
LockAt(int fd, long Position, int Mode, long Bytes, int *Error)
{
    int Result;

    if (_lseek(fd, Position, SEEK_SET) != Position)
    {
        *Error = errno;
        return -2;
    }
    errno = 7;
    Result = _locking(fd, Mode, Bytes);
    *Error = errno;
    return Result;
}

START_TEST(locking_modes)
{
    static const int Modes[] = { -1, _LK_LOCK, _LK_NBLCK, _LK_RLCK, _LK_NBRLCK, 5 };
    static const int Errors[] = { EACCES, EDEADLOCK, EACCES, EDEADLOCK, EACCES, EACCES };
    char Data[64];
    char Path[64];
    int fd;
    int Error;
    int Result;
    unsigned int Index;

    memset(Data, 'x', sizeof(Data));
    fd = CreateLockingFile("modes", Data, sizeof(Data), Path, sizeof(Path));
    ok(fd >= 0, "fixture creation failed with errno %d\n", errno);
    if (fd < 0)
        return;

    Result = LockAt(fd, 0, _LK_NBLCK, 10, &Error);
    ok(Result == 0, "base lock result %d expected 0\n", Result);
    ok(Error == 7, "base lock errno %d expected 7\n", Error);
    if (Result != 0)
    {
        _close(fd);
        _unlink(Path);
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Modes); ++Index)
    {
        Result = LockAt(fd, 0, Modes[Index], 10, &Error);
        ok(Result == -1, "mode%d conflict result %d expected -1\n", Modes[Index], Result);
        ok(Error == Errors[Index], "mode%d conflict errno %d expected %d\n", Modes[Index], Error, Errors[Index]);
    }

    Result = LockAt(fd, 0, _LK_UNLCK, 10, &Error);
    ok(Result == 0, "base unlock result %d expected 0\n", Result);
    ok(Error == 7, "base unlock errno %d expected 7\n", Error);

    _close(fd);
    _unlink(Path);
}
