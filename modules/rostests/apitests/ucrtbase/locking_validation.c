/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate byte-range locking argument handling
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

static unsigned int InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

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

START_TEST(locking_validation)
{
    static const int UnknownModes[] = { -2, -1, 5, 8, 12345 };
    char Data[512];
    char Path[64];
    int fd;
    int Result;
    int Error;
    unsigned int Index;
    _invalid_parameter_handler OldHandler;

    memset(Data, 'x', sizeof(Data));
    fd = CreateLockingFile("validation", Data, sizeof(Data), Path, sizeof(Path));
    ok(fd >= 0, "fixture creation failed with errno %d\n", errno);
    if (fd < 0)
        return;

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    errno = 7;
    InvalidParameters = 0;
    Result = _locking(-1, _LK_NBLCK, 1);
    Error = errno;
    ok(Result == -1, "bad fd result %d expected -1\n", Result);
    ok(Error == EBADF, "bad fd errno %d expected %d\n", Error, EBADF);
    ok(InvalidParameters == 1, "bad fd handlers %u expected 1\n", InvalidParameters);

    errno = 7;
    InvalidParameters = 0;
    Result = _locking(fd, _LK_NBLCK, -1);
    Error = errno;
    ok(Result == -1, "negative bytes result %d expected -1\n", Result);
    ok(Error == EINVAL, "negative bytes errno %d expected %d\n", Error, EINVAL);
    ok(InvalidParameters == 1, "negative bytes handlers %u expected 1\n", InvalidParameters);

    Result = LockAt(fd, 0, _LK_NBLCK, 0, &Error);
    ok(Result == 0, "zero lock result %d expected 0\n", Result);
    ok(Error == 7, "zero lock errno %d expected 7\n", Error);
    if (Result == 0)
    {
        Result = LockAt(fd, 0, _LK_NBLCK, 1, &Error);
        ok(Result == 0, "zero lock conflict result %d expected 0\n", Result);
        ok(Error == 7, "zero lock conflict errno %d expected 7\n", Error);
        Result = LockAt(fd, 0, _LK_UNLCK, 1, &Error);
        ok(Result == 0, "zero lock conflict unlock result %d expected 0\n", Result);
        ok(Error == 7, "zero lock conflict unlock errno %d expected 7\n", Error);
    }

    for (Index = 0; Index < ARRAYSIZE(UnknownModes); ++Index)
    {
        long Position = 100 + (long)Index * 10;

        Result = LockAt(fd, Position, UnknownModes[Index], 2, &Error);
        ok(Result == 0, "mode%d lock result %d expected 0\n", UnknownModes[Index], Result);
        ok(Error == 7, "mode%d lock errno %d expected 7\n", UnknownModes[Index], Error);
        if (Result == 0)
        {
            Result = LockAt(fd, Position, _LK_NBLCK, 2, &Error);
            ok(Result == -1, "mode%d conflict result %d expected -1\n", UnknownModes[Index], Result);
            ok(Error == EACCES, "mode%d conflict errno %d expected %d\n", UnknownModes[Index], Error, EACCES);
            Result = LockAt(fd, Position, _LK_UNLCK, 2, &Error);
            ok(Result == 0, "mode%d unlock result %d expected 0\n", UnknownModes[Index], Result);
            ok(Error == 7, "mode%d unlock errno %d expected 7\n", UnknownModes[Index], Error);
        }
    }

    Result = LockAt(fd, 300, _LK_UNLCK, 2, &Error);
    ok(Result == -1, "unmatched unlock result %d expected -1\n", Result);
    ok(Error == EACCES, "unmatched unlock errno %d expected %d\n", Error, EACCES);

    _close(fd);
    _unlink(Path);
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
