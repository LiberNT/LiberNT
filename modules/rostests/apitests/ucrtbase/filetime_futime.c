/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ucrtbase descriptor timestamp mutation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <sys/utime.h>
#include <time.h>
#include <wchar.h>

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

static void CreateTimeFile(const char *Path)
{
    int Fd;

    _unlink(Path);
    Fd = _open(Path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "create %s fd %d errno %d\n", Path, Fd, errno);
    if (Fd >= 0)
    {
        ok(_write(Fd, "time", 4) == 4, "write %s errno %d\n", Path, errno);
        ok(_close(Fd) == 0, "close %s errno %d\n", Path, errno);
    }
}

static void CheckTimes(const char *Label, const char *Path, __time64_t InputAccess,
                       __time64_t ExpectedModify)
{
    struct _stat64 Stat;
    long long AccessDelta;

    memset(&Stat, 0xaa, sizeof(Stat));
    ResetState();
    ok(_stat64(Path, &Stat) == 0, "%s stat errno %d\n", Label, errno);
    ok(Stat.st_mode == (_S_IFREG | 0666), "%s mode %04x\n", Label, Stat.st_mode);
    ok(Stat.st_mtime == ExpectedModify, "%s mtime %lld expected %lld\n",
       Label, (long long)Stat.st_mtime, (long long)ExpectedModify);
    AccessDelta = (long long)InputAccess - (long long)Stat.st_atime;
    ok(Stat.st_atime <= InputAccess && AccessDelta >= 0 && AccessDelta < 86400,
       "%s atime %lld input %lld\n", Label, (long long)Stat.st_atime, (long long)InputAccess);
    ok(Stat.st_ctime != 0, "%s ctime zero\n", Label);
}

static int OpenTimeFile(const char *Path, int Flags)
{
    int Fd = _open(Path, Flags | _O_BINARY);

    ok(Fd >= 0, "open %s flags %x fd %d errno %d\n", Path, Flags, Fd, errno);
    return Fd;
}

static void CheckFutime32(int Fd)
{
    struct __utimbuf32 Times;
    int Result;

    Times.actime = 981201600;
    Times.modtime = 1118147696;
    ResetState();
    Result = _futime32(Fd, &Times);
    ok(Result == 0, "futime32 rc %d\n", Result);
    ok(errno == 0, "futime32 errno %d\n", errno);
    ok((unsigned long)_doserrno == 0, "futime32 doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "futime32 invalid %u\n", InvalidParameters);
    CheckTimes("futime32", "ftfutime-file.tmp", Times.actime, 1118147696);
}

static void CheckFutime64(int Fd)
{
    struct __utimbuf64 Times;
    int Result;

    Times.actime = 981201601;
    Times.modtime = 1118147697;
    ResetState();
    Result = _futime64(Fd, &Times);
    ok(Result == 0, "futime64 rc %d\n", Result);
    ok(errno == 0, "futime64 errno %d\n", errno);
    ok((unsigned long)_doserrno == 0, "futime64 doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "futime64 invalid %u\n", InvalidParameters);
    CheckTimes("futime64", "ftfutime-file.tmp", Times.actime, 1118147698);
}

static void CheckRejectedTimes(const char *Label, int Fd, __time64_t Value,
                               __time64_t UnchangedModify)
{
    struct __utimbuf64 Times;
    struct _stat64 Stat;
    int Result;

    Times.actime = Value;
    Times.modtime = Value;
    ResetState();
    Result = _futime64(Fd, &Times);
    ok(Result == -1, "%s rc %d\n", Label, Result);
    ok(errno == EINVAL, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
    memset(&Stat, 0, sizeof(Stat));
    ResetState();
    ok(_stat64("ftfutime-file.tmp", &Stat) == 0, "%s stat errno %d\n", Label, errno);
    ok(Stat.st_mtime == UnchangedModify, "%s mtime %lld expected unchanged %lld\n",
       Label, (long long)Stat.st_mtime, (long long)UnchangedModify);
}

static void CheckBadDescriptor(const char *Label, int Fd)
{
    struct __utimbuf32 Times;
    int Result;

    Times.actime = 981201600;
    Times.modtime = 1118147696;
    ResetState();
    Result = _futime32(Fd, &Times);
    ok(Result == -1, "%s rc %d\n", Label, Result);
    ok(errno == EBADF, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "%s invalid %u\n", Label, InvalidParameters);
}

START_TEST(filetime_futime)
{
    struct __utimbuf32 Times;
    __time64_t Start;
    __time64_t End;
    int Fd;
    int Result;

    _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    CreateTimeFile("ftfutime-file.tmp");
    Fd = OpenTimeFile("ftfutime-file.tmp", _O_RDWR);
    CheckFutime32(Fd);
    CheckFutime64(Fd);

    Start = _time64(NULL);
    ResetState();
    Result = _futime32(Fd, NULL);
    End = _time64(NULL);
    ok(Result == 0, "nulltime rc %d\n", Result);
    ok(errno == 0, "nulltime errno %d\n", errno);
    ok((unsigned long)_doserrno == 0, "nulltime doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "nulltime invalid %u\n", InvalidParameters);
    {
        struct _stat64 Stat;

        memset(&Stat, 0, sizeof(Stat));
        ResetState();
        ok(_stat64("ftfutime-file.tmp", &Stat) == 0, "nulltime stat errno %d\n", errno);
        ok(Stat.st_mtime + 4 >= Start && Stat.st_mtime <= End + 4,
           "nulltime mtime %lld outside %lld..%lld\n", (long long)Stat.st_mtime,
           (long long)Start, (long long)End);
        ok(Stat.st_atime != 0, "nulltime atime zero\n");
    }

    CheckFutime32(Fd);
    CheckRejectedTimes("zero", Fd, 0, 1118147696);
    CheckRejectedTimes("negative", Fd, -1, 1118147696);
    ok(_close(Fd) == 0, "close write fd errno %d\n", errno);

    Fd = OpenTimeFile("ftfutime-file.tmp", _O_RDONLY);
    Times.actime = 981201600;
    Times.modtime = 1118147696;
    ResetState();
    Result = _futime32(Fd, &Times);
    ok(Result == -1, "readonly fd rc %d\n", Result);
    ok(errno == EINVAL, "readonly fd errno %d\n", errno);
    ok((unsigned long)_doserrno == 0, "readonly fd doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "readonly fd invalid %u\n", InvalidParameters);
    ok(_close(Fd) == 0, "close readonly fd errno %d\n", errno);

    CheckBadDescriptor("badfd", -1);
    CheckBadDescriptor("closed", Fd);
    _unlink("ftfutime-file.tmp");
}
