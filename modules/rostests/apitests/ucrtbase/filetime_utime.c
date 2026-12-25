/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ucrtbase narrow path timestamp mutation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <sys/utime.h>
#include <time.h>
#include <wchar.h>

#include "filetime_testlib.h"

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

static int CreateTimeFile(const char *Path)
{
    int Fd;
    int WriteResult;
    int CloseResult;

    Fd = _open(Path, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "create %s fd %d errno %d\n", Path, Fd, errno);
    if (Fd < 0)
        return 0;
    WriteResult = _write(Fd, "time", 4);
    ok(WriteResult == 4, "write %s errno %d\n", Path, errno);
    CloseResult = _close(Fd);
    ok(CloseResult == 0, "close %s errno %d\n", Path, errno);
    return WriteResult == 4 && CloseResult == 0;
}

static void CheckTimes(const char *Label, const char *Path, __time64_t InputAccess,
                       __time64_t ExpectedModify)
{
    struct _stat64 Stat;
    long long AccessDelta;

    memset(&Stat, 0xaa, sizeof(Stat));
    ResetState();
    {
        int StatResult = _stat64(Path, &Stat);

        ok(StatResult == 0, "%s stat errno %d\n", Label, errno);
        if (StatResult != 0)
            return;
    }
    ok(Stat.st_mode == (_S_IFREG | 0666), "%s mode %04x\n", Label, Stat.st_mode);
    ok(Stat.st_mtime == ExpectedModify, "%s mtime %lld expected %lld\n",
       Label, (long long)Stat.st_mtime, (long long)ExpectedModify);
    AccessDelta = (long long)InputAccess - (long long)Stat.st_atime;
    ok(Stat.st_atime <= InputAccess && AccessDelta >= 0 && AccessDelta < 86400,
       "%s atime %lld input %lld\n", Label, (long long)Stat.st_atime, (long long)InputAccess);
    ok(Stat.st_ctime != 0, "%s ctime zero\n", Label);
}

static void CheckUtime32(const char *Label, const char *Path, __time32_t AccessTime,
                         __time32_t ModifyTime, __time64_t ExpectedModify)
{
    struct __utimbuf32 Times;
    int Result;

    Times.actime = AccessTime;
    Times.modtime = ModifyTime;
    ResetState();
    Result = _utime32(Path, &Times);
    ok(Result == 0, "%s rc %d\n", Label, Result);
    ok(errno == 0, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
    CheckTimes(Label, Path, AccessTime, ExpectedModify);
}

static void CheckUtime64(const char *Label, const char *Path, __time64_t AccessTime,
                         __time64_t ModifyTime, __time64_t ExpectedModify)
{
    struct __utimbuf64 Times;
    int Result;

    Times.actime = AccessTime;
    Times.modtime = ModifyTime;
    ResetState();
    Result = _utime64(Path, &Times);
    ok(Result == 0, "%s rc %d\n", Label, Result);
    ok(errno == 0, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
    CheckTimes(Label, Path, AccessTime, ExpectedModify);
}

static void CheckUtimeError(const char *Label, const char *Path, int ExpectedErrno,
                            unsigned long ExpectedDosErrno, unsigned ExpectedInvalid)
{
    int Result;

    ResetState();
    Result = _utime32(Path, NULL);
    ok(Result == -1, "%s rc %d\n", Label, Result);
    ok(errno == ExpectedErrno, "%s errno %d expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s doserrno %lu expected %lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(InvalidParameters == ExpectedInvalid, "%s invalid %u expected %u\n",
       Label, InvalidParameters, ExpectedInvalid);
}

static void CheckRejectedTimes(const char *Label, const char *Path, __time64_t Value,
                               __time64_t UnchangedModify)
{
    struct __utimbuf64 Times;
    struct _stat64 Stat;
    int Result;

    Times.actime = Value;
    Times.modtime = Value;
    ResetState();
    Result = _utime64(Path, &Times);
    ok(Result == -1, "%s rc %d\n", Label, Result);
    ok(errno == EINVAL, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
    memset(&Stat, 0, sizeof(Stat));
    ResetState();
    {
        int StatResult = _stat64(Path, &Stat);

        ok(StatResult == 0, "%s stat errno %d\n", Label, errno);
        if (StatResult != 0)
            return;
    }
    ok(Stat.st_mtime == UnchangedModify, "%s mtime %lld expected unchanged %lld\n",
       Label, (long long)Stat.st_mtime, (long long)UnchangedModify);
}

START_TEST(filetime_utime)
{
    struct _stat64 Before;
    struct _stat64 After;
    __time64_t Start;
    __time64_t End;
    int Result;
    int SetupOk;
    int FixtureOk;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    SetupOk = FileTimeEnter();
    ok(SetupOk, "fixture directory setup failed\n");
    if (!SetupOk)
    {
        _set_thread_local_invalid_parameter_handler(OldHandler);
        return;
    }

    FixtureOk = CreateTimeFile("ftutime-file.tmp");
    if (FixtureOk)
    {
        CheckUtime32("even32", "ftutime-file.tmp", 981201600, 1118147696, 1118147696);
        CheckUtime32("odd32", "ftutime-file.tmp", 981201601, 1118147697,
                     FileTimeFilesystemIsFat() ? 1118147698 : 1118147697);
        CheckUtime64("even64", "ftutime-file.tmp", 981201600, 1118147696, 1118147696);

        Start = _time64(NULL);
        ResetState();
        Result = _utime32("ftutime-file.tmp", NULL);
        End = _time64(NULL);
        ok(Result == 0, "nulltime rc %d\n", Result);
        ok(errno == 0, "nulltime errno %d\n", errno);
        ok((unsigned long)_doserrno == 0, "nulltime doserrno %lu\n", (unsigned long)_doserrno);
        ok(InvalidParameters == 0, "nulltime invalid %u\n", InvalidParameters);
        {
            struct _stat64 Stat;
            int StatResult;

            memset(&Stat, 0, sizeof(Stat));
            ResetState();
            StatResult = _stat64("ftutime-file.tmp", &Stat);
            ok(StatResult == 0, "nulltime stat errno %d\n", errno);
            if (StatResult == 0)
            {
                ok(Stat.st_mtime + 4 >= Start && Stat.st_mtime <= End + 4,
                   "nulltime mtime %lld outside %lld..%lld\n", (long long)Stat.st_mtime,
                   (long long)Start, (long long)End);
                ok(Stat.st_atime != 0, "nulltime atime zero\n");
                ok(Stat.st_ctime != 0, "nulltime ctime zero\n");
            }
        }

        CheckUtime32("restore", "ftutime-file.tmp", 981201600, 1118147696, 1118147696);
        if (FileTimeFilesystemIsFat())
        {
            CheckRejectedTimes("zero", "ftutime-file.tmp", 0, 1118147696);
            CheckRejectedTimes("negative", "ftutime-file.tmp", -1, 1118147696);
        }
    }

    CheckUtimeError("missing", "ftutime-missing.tmp", ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckUtimeError("empty", "", ENOENT, ERROR_PATH_NOT_FOUND, 0);
    CheckUtimeError("null", NULL, EINVAL, 0, 1);
    Result = _mkdir("ftutime-dir");
    ok(Result == 0, "directory setup errno %d\n", errno);
    if (Result == 0)
        CheckUtimeError("directory", "ftutime-dir", EACCES, ERROR_ACCESS_DENIED, 0);

    FixtureOk = CreateTimeFile("ftutime-readonly.tmp");
    if (FixtureOk)
    {
        int ChmodResult;

        memset(&Before, 0, sizeof(Before));
        Result = _stat64("ftutime-readonly.tmp", &Before);
        ok(Result == 0, "readonly initial stat errno %d\n", errno);
        ChmodResult = _chmod("ftutime-readonly.tmp", _S_IREAD);
        ok(ChmodResult == 0, "readonly chmod errno %d\n", errno);
        if (Result == 0 && ChmodResult == 0)
        {
            CheckUtimeError("readonly", "ftutime-readonly.tmp", EACCES, ERROR_ACCESS_DENIED, 0);
            memset(&After, 0, sizeof(After));
            Result = _stat64("ftutime-readonly.tmp", &After);
            ok(Result == 0, "readonly final stat errno %d\n", errno);
            if (Result == 0)
            {
                ok(After.st_mtime == Before.st_mtime, "readonly mtime changed %lld to %lld\n",
                   (long long)Before.st_mtime, (long long)After.st_mtime);
                ok(After.st_mode == (_S_IFREG | 0444), "readonly mode %04x\n", After.st_mode);
            }
        }
    }

    _chmod("ftutime-readonly.tmp", _S_IREAD | _S_IWRITE);
    _unlink("ftutime-file.tmp");
    _unlink("ftutime-readonly.tmp");
    _rmdir("ftutime-dir");
    FileTimeLeave();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
