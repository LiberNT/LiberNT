/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate byte-range locking region semantics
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

static int
CheckLock(int fd, long Position, int Mode, long Bytes,
          int ExpectedResult, int ExpectedError, const char *Name)
{
    int Error;
    int Result = LockAt(fd, Position, Mode, Bytes, &Error);

    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedError, "%s errno %d expected %d\n", Name, Error, ExpectedError);
    return Result;
}

START_TEST(locking_regions)
{
    char Data[512];
    char Path[64];
    int fd;
    int fd2;
    int dupfd;
    int CloseResult;
    int UnlinkResult;
    int UnlinkError;

    memset(Data, 'x', sizeof(Data));
    fd = CreateLockingFile("regions", Data, sizeof(Data), Path, sizeof(Path));
    ok(fd >= 0, "fixture creation failed with errno %d\n", errno);
    if (fd < 0)
        return;
    fd2 = _open(Path, _O_RDWR, _S_IREAD | _S_IWRITE);
    ok(fd2 >= 0, "second _open failed with errno %d\n", errno);
    dupfd = _dup(fd);
    ok(dupfd >= 0, "_dup failed with errno %d\n", errno);
    if (fd2 < 0 || dupfd < 0)
        goto cleanup;

    if (CheckLock(fd, 0, _LK_NBLCK, 10, 0, 7, "base lock") != 0)
        goto cleanup;
    CheckLock(fd, 5, _LK_NBLCK, 2, -1, EACCES, "same fd overlap");
    CheckLock(fd, 10, _LK_NBLCK, 2, 0, 7, "same fd adjacent");
    CheckLock(fd, 10, _LK_UNLCK, 2, 0, 7, "same fd adjacent unlock");
    CheckLock(fd, 0, _LK_UNLCK, 10, 0, 7, "base unlock");

    if (CheckLock(fd, 40, _LK_NBLCK, 10, 0, 7, "dup base lock") != 0)
        goto cleanup;
    CheckLock(dupfd, 45, _LK_NBLCK, 2, -1, EACCES, "dup overlap");
    CheckLock(dupfd, 60, _LK_NBLCK, 2, 0, 7, "dup nonoverlap");
    CheckLock(fd, 40, _LK_UNLCK, 10, 0, 7, "dup base unlock");
    CheckLock(dupfd, 60, _LK_UNLCK, 2, 0, 7, "dup nonoverlap unlock");
    if (_close(dupfd) == 0)
        dupfd = -1;

    if (CheckLock(fd, 100, _LK_NBLCK, 10, 0, 7, "independent base lock") != 0)
        goto cleanup;
    CheckLock(fd2, 105, _LK_NBLCK, 2, -1, EACCES, "independent overlap");
    CheckLock(fd2, 120, _LK_NBLCK, 2, 0, 7, "independent nonoverlap");
    CheckLock(fd, 100, _LK_UNLCK, 5, -1, EACCES, "partial unlock");
    CheckLock(fd, 105, _LK_NBLCK, 2, -1, EACCES, "after partial overlap");
    CheckLock(fd, 100, _LK_UNLCK, 10, 0, 7, "exact unlock");
    CheckLock(fd2, 120, _LK_UNLCK, 2, 0, 7, "independent nonoverlap unlock");

    if (CheckLock(fd, 150, _LK_NBLCK, 5, 0, 7, "split first lock") != 0)
        goto cleanup;
    if (CheckLock(fd, 155, _LK_NBLCK, 5, 0, 7, "split second lock") != 0)
        goto cleanup;
    CheckLock(fd, 150, _LK_UNLCK, 10, -1, EACCES, "combined unlock");
    CheckLock(fd, 150, _LK_NBLCK, 10, -1, EACCES, "combined overlap");
    CheckLock(fd, 150, _LK_UNLCK, 5, 0, 7, "split first unlock");
    CheckLock(fd, 155, _LK_UNLCK, 5, 0, 7, "split second unlock");

    if (CheckLock(fd, 200, _LK_NBLCK, 5, 0, 7, "close base lock") != 0)
        goto cleanup;
    CheckLock(fd2, 200, _LK_NBLCK, 5, -1, EACCES, "close overlap before");
    CloseResult = _close(fd);
    ok(CloseResult == 0, "close base descriptor failed\n");
    if (CloseResult != 0)
        goto cleanup;
    fd = -1;
    CheckLock(fd2, 200, _LK_NBLCK, 5, 0, 7, "close overlap after");
    CheckLock(fd2, 200, _LK_UNLCK, 5, 0, 7, "close cleanup unlock");

cleanup:
    if (dupfd >= 0)
        _close(dupfd);
    if (fd2 >= 0)
        _close(fd2);
    if (fd >= 0)
        _close(fd);
    UnlinkResult = _unlink(Path);
    UnlinkError = errno;
    ok(UnlinkResult == 0, "locking_regions fixture deletion failed with errno %d\n", UnlinkError);
}
