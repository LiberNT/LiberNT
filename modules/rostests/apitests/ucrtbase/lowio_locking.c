/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test lowio byte-range locking behavior
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include "lowio_testlib.h"
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <stdio.h>
#include <sys/locking.h>

static unsigned HandlerCalls;

static void __cdecl InvalidHandler(const wchar_t *Expression,
                                   const wchar_t *Function,
                                   const wchar_t *File,
                                   unsigned int Line,
                                   uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    ++HandlerCalls;
}

static unsigned long DosError(void)
{
    unsigned long Value = 0;
    _get_doserrno(&Value);
    return Value;
}

static void ResetState(void)
{
    errno = 7;
    _set_doserrno(7);
    HandlerCalls = 0;
}

static int LockingResult(const char *Label, int Descriptor, int Mode, long Bytes,
                         int ExpectedResult, int ExpectedErrno,
                         unsigned long ExpectedDosErrno,
                         unsigned ExpectedHandlerCalls)
{
    int Result;

    ResetState();
    Result = _locking(Descriptor, Mode, Bytes);
    ok(Result == ExpectedResult, "%s returned %d, expected %d\n",
       Label, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s errno is %d, expected %d\n",
       Label, errno, ExpectedErrno);
    ok(DosError() == ExpectedDosErrno,
       "%s doserrno is %lu, expected %lu\n",
       Label, DosError(), ExpectedDosErrno);
    ok(HandlerCalls == ExpectedHandlerCalls,
       "%s invoked the invalid-parameter handler %u times, expected %u\n",
       Label, HandlerCalls, ExpectedHandlerCalls);
    return Result;
}

static void LockingSuccess(const char *Label, int Descriptor, int Mode, long Bytes)
{
    LockingResult(Label, Descriptor, Mode, Bytes, 0, 7, 7, 0);
}

static void LockingFailure(const char *Label, int Descriptor, int Mode, long Bytes,
                           int ExpectedErrno, unsigned long ExpectedDosErrno,
                           unsigned ExpectedHandlerCalls)
{
    LockingResult(Label, Descriptor, Mode, Bytes, -1, ExpectedErrno,
                  ExpectedDosErrno, ExpectedHandlerCalls);
}

static void SeekTo(int Descriptor, __int64 Position)
{
    ok(_lseeki64(Descriptor, Position, SEEK_SET) == Position,
       "seek to %I64d failed with errno %d\n", Position, errno);
}

static void ExpectPosition(int Descriptor, __int64 Expected, const char *Label)
{
    ok(_lseeki64(Descriptor, 0, SEEK_CUR) == Expected,
       "%s position is %I64d, expected %I64d\n",
       Label, _lseeki64(Descriptor, 0, SEEK_CUR), Expected);
}

static void SeedFile(void)
{
    FILE *Stream;

    _unlink("locking_test.bin");
    Stream = fopen("locking_test.bin", "wb");
    ok(Stream != NULL, "failed to seed locking_test.bin\n");
    if (!Stream)
        return;
    fwrite("abcdefgh", 1, 8, Stream);
    fclose(Stream);
}

static int OpenLockFile(int Access)
{
    int Descriptor = _sopen("locking_test.bin", Access, _SH_DENYNO, 0);
    ok(Descriptor >= 0, "open access 0x%x failed with errno %d\n", Access, errno);
    return Descriptor;
}

static void CloseDescriptor(int Descriptor)
{
    if (Descriptor >= 0)
        ok(_close(Descriptor) == 0, "close of %d failed\n", Descriptor);
}

static void RunLowioLocking(void)
{
    int Fd;
    int Dup = -1;
    int Other = -1;
    int ReadOnly = -1;
    char Byte = 0;
    static const int Modes[] = { _LK_LOCK, _LK_NBLCK, _LK_RLCK, _LK_NBRLCK };
    static const char *Names[] = { "lock", "nblck", "rlck", "nbrlck" };
    char Label[80];
    int i;

    _set_invalid_parameter_handler(InvalidHandler);
    SeedFile();

    LockingFailure("negative descriptor", -1, _LK_NBLCK, 1, EBADF, 0, 1);
    LockingFailure("unallocated high descriptor", 4096, _LK_NBLCK, 1, EBADF, 0, 1);

    Fd = OpenLockFile(_O_RDWR);
    if (Fd < 0)
        return;

    LockingFailure("negative byte count", Fd, _LK_NBLCK, -1, EINVAL, 0, 1);

    for (i = 0; i < 4; ++i)
    {
        SeekTo(Fd, i);
        sprintf(Label, "%s lock mode", Names[i]);
        LockingSuccess(Label, Fd, Modes[i], 1);
        sprintf(Label, "%s unlock mode", Names[i]);
        LockingSuccess(Label, Fd, _LK_UNLCK, 1);
    }

    SeekTo(Fd, 4);
    LockingSuccess("unknown mode 99 locks", Fd, 99, 1);
    LockingSuccess("unknown mode 99 unlocks", Fd, _LK_UNLCK, 1);
    SeekTo(Fd, 5);
    LockingSuccess("negative mode locks", Fd, -1, 1);
    LockingSuccess("negative mode unlocks", Fd, _LK_UNLCK, 1);

    SeekTo(Fd, 0);
    LockingSuccess("zero-byte lock", Fd, _LK_NBLCK, 0);
    LockingSuccess("zero-byte relock", Fd, _LK_NBLCK, 0);
    LockingSuccess("zero-byte unlock", Fd, _LK_UNLCK, 0);
    SeekTo(Fd, 1);
    LockingFailure("unheld zero-byte unlock", Fd, _LK_UNLCK, 0, EACCES, 158, 0);
    SeekTo(Fd, 0);
    LockingFailure("unheld nonzero unlock", Fd, _LK_UNLCK, 1, EACCES, 158, 0);

    SeekTo(Fd, 0);
    LockingSuccess("positioned lock", Fd, _LK_NBLCK, 2);
    ExpectPosition(Fd, 0, "after lock");
    LockingFailure("failed relock", Fd, _LK_NBLCK, 2, EACCES, 33, 0);
    ExpectPosition(Fd, 0, "after failed relock");
    LockingSuccess("positioned unlock", Fd, _LK_UNLCK, 2);
    ExpectPosition(Fd, 0, "after unlock");

    SeekTo(Fd, 0);
    LockingSuccess("overlap base lock", Fd, _LK_NBLCK, 2);
    LockingFailure("same-handle overlap", Fd, _LK_NBLCK, 1, EACCES, 33, 0);
    Dup = _dup(Fd);
    ok(Dup >= 0, "dup failed with errno %d\n", errno);
    if (Dup >= 0)
    {
        ExpectPosition(Dup, 0, "duplicated descriptor");
        LockingFailure("duplicated-handle overlap", Dup, _LK_NBLCK, 1, EACCES, 33, 0);
    }
    Other = OpenLockFile(_O_RDWR);
    if (Other >= 0)
    {
        LockingFailure("independent-handle overlap", Other, _LK_NBLCK, 1, EACCES, 33, 0);
        SeekTo(Other, 2);
        LockingSuccess("independent-handle disjoint lock", Other, _LK_NBLCK, 1);
        SeekTo(Other, 0);
        ResetState();
        ok(_read(Other, &Byte, 1) == -1, "read through locked range did not fail\n");
        ok(errno == EACCES, "locked read errno is %d, expected %d\n", errno, EACCES);
        ok(DosError() == 33, "locked read doserrno is %lu, expected 33\n", DosError());
        SeekTo(Other, 0);
        ResetState();
        ok(_write(Other, "z", 1) == -1, "write through locked range did not fail\n");
        ok(errno == EACCES, "locked write errno is %d, expected %d\n", errno, EACCES);
        ok(DosError() == 33, "locked write doserrno is %lu, expected 33\n", DosError());
        SeekTo(Other, 2);
        LockingSuccess("independent disjoint unlock", Other, _LK_UNLCK, 1);
    }
    LockingSuccess("base overlap unlock", Fd, _LK_UNLCK, 2);
    CloseDescriptor(Dup);
    Dup = -1;

    if (Other >= 0)
    {
        int Locked;
        int Closed;

        Locked = (LockingResult("lock held by closing descriptor", Other, _LK_NBLCK, 1,
                                0, 7, 7, 0) == 0);
        errno = 7;
        Closed = (_close(Other) == 0);
        ok(Closed, "close of lock-holding descriptor failed\n");
        Other = -1;
        if (Locked && Closed)
        {
            /* Reacquire the same byte through the surviving descriptor: a close
             * that retained the lock makes this fail instead of passing. */
            SeekTo(Fd, 2);
            LockingSuccess("lock after close releases range", Fd, _LK_NBLCK, 1);
            LockingSuccess("unlock after close-release check", Fd, _LK_UNLCK, 1);
        }
    }

    SeekTo(Fd, 0);
    LockingSuccess("four-byte lock", Fd, _LK_NBLCK, 4);
    LockingFailure("first-byte partial unlock", Fd, _LK_UNLCK, 1, EACCES, 158, 0);
    SeekTo(Fd, 1);
    LockingFailure("shifted partial unlock", Fd, _LK_UNLCK, 3, EACCES, 158, 0);
    SeekTo(Fd, 0);
    LockingFailure("longer partial unlock", Fd, _LK_UNLCK, 5, EACCES, 158, 0);
    LockingSuccess("exact four-byte unlock", Fd, _LK_UNLCK, 4);
    LockingFailure("repeated exact unlock", Fd, _LK_UNLCK, 4, EACCES, 158, 0);

    SeekTo(Fd, 20);
    LockingSuccess("beyond-EOF lock", Fd, _LK_NBLCK, 4);
    Other = OpenLockFile(_O_RDWR);
    if (Other >= 0)
    {
        SeekTo(Other, 20);
        LockingFailure("beyond-EOF overlap", Other, _LK_NBLCK, 1, EACCES, 33, 0);
        CloseDescriptor(Other);
        Other = -1;
    }
    SeekTo(Fd, 20);
    LockingSuccess("beyond-EOF unlock", Fd, _LK_UNLCK, 4);
    ok(_filelengthi64(Fd) == 8, "beyond-EOF locking changed size to %I64d\n",
       _filelengthi64(Fd));

    ReadOnly = OpenLockFile(_O_RDONLY);
    if (ReadOnly >= 0)
    {
        LockingSuccess("read-only descriptor lock", ReadOnly, _LK_NBLCK, 1);
        LockingSuccess("read-only descriptor unlock", ReadOnly, _LK_UNLCK, 1);
        LockingSuccess("read-only unknown-mode lock", ReadOnly, 99, 1);
        LockingSuccess("read-only unknown-mode unlock", ReadOnly, _LK_UNLCK, 1);
    }

    CloseDescriptor(Fd);
    CloseDescriptor(Dup);
    CloseDescriptor(Other);
    CloseDescriptor(ReadOnly);
    _unlink("locking_test.bin");
}

START_TEST(lowio_locking)
{
    char OriginalDirectory[MAX_PATH];
    _invalid_parameter_handler OldHandler;

    if (!StartLowioWorkDir(OriginalDirectory, ARRAYSIZE(OriginalDirectory)))
    {
        ok(0, "failed to create the lowio test directory\n");
        return;
    }
    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    RunLowioLocking();
    _set_invalid_parameter_handler(OldHandler);
    EndLowioWorkDir(OriginalDirectory);
}
