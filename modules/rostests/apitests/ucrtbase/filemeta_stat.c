/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ucrtbase path metadata queries
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <direct.h>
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

static int WriteTestFile(const char *Path, int Size)
{
    char Buffer[251];
    int Fd;
    int Written = 0;

    memset(Buffer, 'M', sizeof(Buffer));
    Fd = _open(Path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
    if (Fd < 0)
        return -1;
    while (Written < Size)
    {
        int Count = Size - Written;
        int Result;

        if (Count > (int)sizeof(Buffer))
            Count = (int)sizeof(Buffer);
        Result = _write(Fd, Buffer, Count);
        if (Result <= 0)
            break;
        Written += Result;
    }
    if (_close(Fd) != 0)
        return -1;
    return Written == Size ? 0 : -1;
}

static void CheckStat32(const char *Label, const char *Path, unsigned short ExpectedMode, long ExpectedSize)
{
    struct _stat32 Stat;
    int Result;
    int Drive = _getdrive() - 1;

    memset(&Stat, 0xaa, sizeof(Stat));
    ResetState();
    Result = _stat32(Path, &Stat);
    ok(Result == 0, "%s rc %d\n", Label, Result);
    ok(errno == 0, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
    ok((int)Stat.st_dev == Drive, "%s dev %u drive %d\n", Label, Stat.st_dev, Drive);
    ok((int)Stat.st_rdev == Drive, "%s rdev %u drive %d\n", Label, Stat.st_rdev, Drive);
    ok(Stat.st_ino == 0, "%s ino %u\n", Label, Stat.st_ino);
    ok(Stat.st_mode == ExpectedMode, "%s mode %04x expected %04x\n",
       Label, Stat.st_mode, ExpectedMode);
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

static void CheckStatVariants(const char *Label, const char *Path, unsigned short ExpectedMode, __int64 ExpectedSize)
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
    ok(_stat32(Path, &Stat32) == 0 && errno == 0, "%s stat32 failed errno %d\n", Label, errno);
    ResetState();
    ok(_stat32i64(Path, &Stat32i64) == 0 && errno == 0, "%s stat32i64 failed errno %d\n", Label, errno);
    ResetState();
    ok(_stat64i32(Path, &Stat64i32) == 0 && errno == 0, "%s stat64i32 failed errno %d\n", Label, errno);
    ResetState();
    ok(_stat64(Path, &Stat64) == 0 && errno == 0, "%s stat64 failed errno %d\n", Label, errno);

    ok(Stat32i64.st_mode == ExpectedMode && Stat64i32.st_mode == ExpectedMode && Stat64.st_mode == ExpectedMode,
       "%s modes %04x %04x %04x expected %04x\n", Label, Stat32i64.st_mode,
       Stat64i32.st_mode, Stat64.st_mode, ExpectedMode);
    ok(Stat32i64.st_size == ExpectedSize, "%s size32i64 %lld expected %lld\n",
       Label, (long long)Stat32i64.st_size, (long long)ExpectedSize);
    ok(Stat64i32.st_size == (long)ExpectedSize, "%s size64i32 %ld expected %ld\n",
       Label, (long)Stat64i32.st_size, (long)ExpectedSize);
    ok(Stat64.st_size == ExpectedSize, "%s size64 %lld expected %lld\n",
       Label, (long long)Stat64.st_size, (long long)ExpectedSize);
    ok(Stat32i64.st_ctime <= Stat32i64.st_mtime, "%s stat32i64 time order\n", Label);
    ok((long long)Stat64i32.st_mtime == Stat64.st_mtime &&
       (long long)Stat64i32.st_ctime == Stat64.st_ctime,
       "%s time variant mismatch\n", Label);
    ok(Stat64.st_nlink == 1 && Stat64.st_uid == 0 && Stat64.st_gid == 0 && Stat64.st_ino == 0,
       "%s stat64 ownership/link fields %d %d %d %u\n", Label,
       Stat64.st_nlink, Stat64.st_uid, Stat64.st_gid, Stat64.st_ino);
}

static void CheckWideVariants(const wchar_t *Path)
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
    ok(_wstat32(Path, &Stat32) == 0 && errno == 0, "wstat32 failed errno %d\n", errno);
    ResetState();
    ok(_wstat32i64(Path, &Stat32i64) == 0 && errno == 0, "wstat32i64 failed errno %d\n", errno);
    ResetState();
    ok(_wstat64i32(Path, &Stat64i32) == 0 && errno == 0, "wstat64i32 failed errno %d\n", errno);
    ResetState();
    ok(_wstat64(Path, &Stat64) == 0 && errno == 0, "wstat64 failed errno %d\n", errno);
    ok(Stat32.st_mode == (_S_IFREG | 0666) && Stat32i64.st_mode == (_S_IFREG | 0666) &&
       Stat64i32.st_mode == (_S_IFREG | 0666) && Stat64.st_mode == (_S_IFREG | 0666),
       "wide modes %04x %04x %04x %04x\n", Stat32.st_mode, Stat32i64.st_mode,
       Stat64i32.st_mode, Stat64.st_mode);
    ok(Stat32.st_size == 12345 && Stat32i64.st_size == 12345 &&
       Stat64i32.st_size == 12345 && Stat64.st_size == 12345,
       "wide sizes %ld %lld %ld %lld\n", (long)Stat32.st_size,
       (long long)Stat32i64.st_size, (long)Stat64i32.st_size, (long long)Stat64.st_size);
}

static void CheckStatError(const char *Label, const char *Path, int ExpectedErrno,
                           unsigned long ExpectedDosErrno, unsigned ExpectedInvalid)
{
    struct _stat32 Stat;
    int Result;

    memset(&Stat, 0xaa, sizeof(Stat));
    ResetState();
    Result = _stat32(Path, &Stat);
    ok(Result == -1, "%s rc %d\n", Label, Result);
    ok(errno == ExpectedErrno, "%s errno %d expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s doserrno %lu expected %lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(InvalidParameters == ExpectedInvalid, "%s invalid %u expected %u\n",
       Label, InvalidParameters, ExpectedInvalid);
    ok(Stat.st_mode == 0 && Stat.st_size == 0 && Stat.st_mtime == 0,
       "%s output mode %04x size %ld mtime %ld\n", Label,
       Stat.st_mode, (long)Stat.st_size, (long)Stat.st_mtime);
}

START_TEST(filemeta_stat)
{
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

    _unlink("fmstat-file.tmp");
    _rmdir("fmstat-dir");
    ok(WriteTestFile("fmstat-file.tmp", 12345) == 0, "failed to create test file\n");
    ok(_mkdir("fmstat-dir") == 0, "failed to create test directory errno %d\n", errno);

    CheckStat32("file32", "fmstat-file.tmp", _S_IFREG | 0666, 12345);
    CheckStatVariants("file", "fmstat-file.tmp", _S_IFREG | 0666, 12345);
    CheckStat32("dir32", "fmstat-dir", _S_IFDIR | 0777, 0);
    CheckStatVariants("dir", "fmstat-dir", _S_IFDIR | 0777, 0);
    CheckStatVariants("dir-slash", "fmstat-dir/", _S_IFDIR | 0777, 0);
    CheckWideVariants(L"fmstat-file.tmp");

    CheckStatError("file-slash", "fmstat-file.tmp/", ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckStatError("empty", "", ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckStatError("missing", "fmstat-missing.tmp", ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckStatError("null-path", NULL, EINVAL, 0, 1);

    ResetState();
    Result = _stat32("fmstat-file.tmp", NULL);
    ok(Result == -1, "null output rc %d\n", Result);
    ok(errno == EINVAL, "null output errno %d\n", errno);
    ok((unsigned long)_doserrno == 0, "null output doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "null output invalid %u\n", InvalidParameters);

    {
        struct _stat64 Stat;
        memset(&Stat, 0xaa, sizeof(Stat));
        ResetState();
        Result = _wstat64(NULL, &Stat);
        ok(Result == -1, "wide null rc %d\n", Result);
        ok(errno == EINVAL, "wide null errno %d\n", errno);
        ok(InvalidParameters == 1, "wide null invalid %u\n", InvalidParameters);
        ok(Stat.st_mode == 0 && Stat.st_size == 0, "wide null output mode %04x size %lld\n",
           Stat.st_mode, (long long)Stat.st_size);
    }

    _unlink("fmstat-file.tmp");
    _rmdir("fmstat-dir");
    FileMetaLeave();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
