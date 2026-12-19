/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ucrtbase descriptor metadata queries
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <wchar.h>

#include "filemeta_testlib.h"

static unsigned InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void ResetState(void)
{
    InvalidParameters = 0;
    errno = 0;
    _doserrno = 0;
}

static int WriteExact(int Fd, int Size)
{
    char Buffer[257];
    int Written = 0;

    memset(Buffer, 'F', sizeof(Buffer));
    while (Written < Size)
    {
        int Count = Size - Written;
        int Result;

        if (Count > (int)sizeof(Buffer))
            Count = (int)sizeof(Buffer);
        Result = _write(Fd, Buffer, Count);
        if (Result <= 0)
            return -1;
        Written += Result;
    }
    return 0;
}

static void CheckFstat32(const char *Label, int Fd, long ExpectedSize)
{
    struct _stat32 Stat;
    int Result;

    memset(&Stat, 0xaa, sizeof(Stat));
    ResetState();
    Result = _fstat32(Fd, &Stat);
    ok(Result == 0, "%s rc %d\n", Label, Result);
    ok(errno == 0, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
    ok(Stat.st_dev == 0, "%s dev %u\n", Label, Stat.st_dev);
    ok(Stat.st_rdev == 0, "%s rdev %u\n", Label, Stat.st_rdev);
    ok(Stat.st_ino == 0, "%s ino %u\n", Label, Stat.st_ino);
    ok(Stat.st_mode == (_S_IFREG | 0666), "%s mode %04x\n", Label, Stat.st_mode);
    ok(Stat.st_nlink == 1, "%s nlink %d\n", Label, Stat.st_nlink);
    ok(Stat.st_uid == 0, "%s uid %d\n", Label, Stat.st_uid);
    ok(Stat.st_gid == 0, "%s gid %d\n", Label, Stat.st_gid);
    ok(Stat.st_size == ExpectedSize, "%s size %ld expected %ld\n",
       Label, (long)Stat.st_size, ExpectedSize);
    ok(Stat.st_atime != 0, "%s atime zero\n", Label);
    ok(Stat.st_mtime != 0, "%s mtime zero\n", Label);
    ok(Stat.st_ctime != 0, "%s ctime zero\n", Label);
    ok(Stat.st_ctime <= Stat.st_mtime, "%s ctime %ld after mtime %ld\n",
       Label, (long)Stat.st_ctime, (long)Stat.st_mtime);
}

static void CheckFstatVariants(const char *Label, int Fd, __int64 ExpectedSize)
{
    struct _stat32 Stat32;
    struct _stat32i64 Stat32i64;
    struct _stat64i32 Stat64i32;
    struct _stat64 Stat64;

    memset(&Stat32, 0xaa, sizeof(Stat32));
    memset(&Stat32i64, 0xaa, sizeof(Stat32i64));
    memset(&Stat64i32, 0xaa, sizeof(Stat64i32));
    memset(&Stat64, 0xaa, sizeof(Stat64));

    ResetState();
    ok(_fstat32(Fd, &Stat32) == 0 && errno == 0, "%s fstat32 failed errno %d\n", Label, errno);
    ResetState();
    ok(_fstat32i64(Fd, &Stat32i64) == 0 && errno == 0, "%s fstat32i64 failed errno %d\n", Label, errno);
    ResetState();
    ok(_fstat64i32(Fd, &Stat64i32) == 0 && errno == 0, "%s fstat64i32 failed errno %d\n", Label, errno);
    ResetState();
    ok(_fstat64(Fd, &Stat64) == 0 && errno == 0, "%s fstat64 failed errno %d\n", Label, errno);
    ok(Stat32.st_mode == (_S_IFREG | 0666) && Stat32i64.st_mode == (_S_IFREG | 0666) &&
       Stat64i32.st_mode == (_S_IFREG | 0666) && Stat64.st_mode == (_S_IFREG | 0666),
       "%s modes %04x %04x %04x %04x\n", Label, Stat32.st_mode, Stat32i64.st_mode,
       Stat64i32.st_mode, Stat64.st_mode);
    ok(Stat32.st_size == (long)ExpectedSize && Stat32i64.st_size == ExpectedSize &&
       Stat64i32.st_size == (long)ExpectedSize && Stat64.st_size == ExpectedSize,
       "%s sizes %ld %lld %ld %lld expected %lld\n", Label, (long)Stat32.st_size,
       (long long)Stat32i64.st_size, (long)Stat64i32.st_size,
       (long long)Stat64.st_size, (long long)ExpectedSize);
    ok((long long)Stat64i32.st_mtime == Stat64.st_mtime &&
       (long long)Stat64i32.st_ctime == Stat64.st_ctime,
       "%s time variant mismatch\n", Label);
}

static void CheckFstatError(const char *Label, int Fd, int ExpectedErrno, unsigned ExpectedInvalid)
{
    struct _stat32 Stat;
    int Result;

    memset(&Stat, 0xaa, sizeof(Stat));
    ResetState();
    Result = _fstat32(Fd, &Stat);
    ok(Result == -1, "%s rc %d\n", Label, Result);
    ok(errno == ExpectedErrno, "%s errno %d expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == ExpectedInvalid, "%s invalid %u expected %u\n",
       Label, InvalidParameters, ExpectedInvalid);
    ok(Stat.st_mode == 0 && Stat.st_size == 0 && Stat.st_mtime == 0,
       "%s output mode %04x size %ld mtime %ld\n", Label,
       Stat.st_mode, (long)Stat.st_size, (long)Stat.st_mtime);
}

START_TEST(filemeta_fstat)
{
    int Fd;
    int PipeFds[2] = {-1, -1};
    int Result;
    int SetupOk;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    SetupOk = FileMetaEnter();
    ok(SetupOk, "fixture directory setup failed\n");
    if (!SetupOk)
    {
        _set_thread_local_invalid_parameter_handler(OldHandler);
        return;
    }

    _unlink("fmfstat-file.tmp");
    Fd = _open("fmfstat-file.tmp", _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "create fd %d errno %d\n", Fd, errno);
    ok(WriteExact(Fd, 12345) == 0, "initial write failed errno %d\n", errno);

    CheckFstat32("file32", Fd, 12345);
    CheckFstatVariants("file", Fd, 12345);
    ok(WriteExact(Fd, 55) == 0, "extension write failed errno %d\n", errno);
    CheckFstatVariants("extended", Fd, 12400);

    CheckFstatError("badfd", -1, EBADF, 1);
    ResetState();
    Result = _fstat32(Fd, NULL);
    ok(Result == -1, "null output rc %d\n", Result);
    ok(errno == EINVAL, "null output errno %d\n", errno);
    ok(InvalidParameters == 1, "null output invalid %u\n", InvalidParameters);

    ResetState();
    Result = _pipe(PipeFds, 4096, _O_BINARY);
    ok(Result == 0, "pipe rc %d errno %d\n", Result, errno);
    if (Result == 0)
    {
        struct _stat32 PipeStat;

        memset(&PipeStat, 0xaa, sizeof(PipeStat));
        ResetState();
        Result = _fstat32(PipeFds[0], &PipeStat);
        ok(Result == 0, "pipe stat rc %d\n", Result);
        ok(errno == 0, "pipe stat errno %d\n", errno);
        ok(PipeStat.st_mode == _S_IFIFO, "pipe mode %04x\n", PipeStat.st_mode);
        ok(PipeStat.st_size == 0, "pipe size %ld\n", (long)PipeStat.st_size);
        _close(PipeFds[0]);
        _close(PipeFds[1]);
    }

    ok(_close(Fd) == 0, "close failed errno %d\n", errno);
    CheckFstatError("closed", Fd, EBADF, 1);
    _unlink("fmfstat-file.tmp");
    FileMetaLeave();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
