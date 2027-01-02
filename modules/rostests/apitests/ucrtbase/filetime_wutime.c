/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ucrtbase wide path timestamp mutation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <sys/utime.h>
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

static void CheckTimes(const char *Label, const char *StatPath, __time64_t InputAccess,
                       __time64_t ExpectedModify)
{
    struct _stat64 Stat;
    long long AccessDelta;

    memset(&Stat, 0xaa, sizeof(Stat));
    ResetState();
    {
        int StatResult = _stat64(StatPath, &Stat);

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

static void CheckWutime32(const char *Label, const wchar_t *Path, const char *StatPath)
{
    struct __utimbuf32 Times;
    int Result;

    Times.actime = 981201600;
    Times.modtime = 1118147696;
    ResetState();
    Result = _wutime32(Path, &Times);
    ok(Result == 0, "%s rc %d\n", Label, Result);
    ok(errno == 0, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
    CheckTimes(Label, StatPath, Times.actime, 1118147696);
}

static void CheckWutime64(const char *Label, const wchar_t *Path, const char *StatPath)
{
    struct __utimbuf64 Times;
    int Result;

    Times.actime = 981201601;
    Times.modtime = 1118147697;
    ResetState();
    Result = _wutime64(Path, &Times);
    ok(Result == 0, "%s rc %d\n", Label, Result);
    ok(errno == 0, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
    CheckTimes(Label, StatPath, Times.actime,
               FileTimeFilesystemIsFat() ? 1118147698 : 1118147697);
}

static void CheckWutimeError(const char *Label, const wchar_t *Path, int ExpectedErrno,
                             unsigned long ExpectedDosErrno, unsigned ExpectedInvalid)
{
    int Result;

    ResetState();
    Result = _wutime32(Path, NULL);
    ok(Result == -1, "%s rc %d\n", Label, Result);
    ok(errno == ExpectedErrno, "%s errno %d expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s doserrno %lu expected %lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(InvalidParameters == ExpectedInvalid, "%s invalid %u expected %u\n",
       Label, InvalidParameters, ExpectedInvalid);
}

START_TEST(filetime_wutime)
{
    int SetupOk;
    int FixtureOk;
    int Result;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    SetupOk = FileTimeEnter();
    ok(SetupOk, "fixture directory setup failed\n");
    if (!SetupOk)
    {
        _set_thread_local_invalid_parameter_handler(OldHandler);
        return;
    }

    FixtureOk = CreateTimeFile("ftwutime-file.tmp");
    if (FixtureOk)
    {
        CheckWutime32("wide32", L"ftwutime-file.tmp", "ftwutime-file.tmp");
        CheckWutime64("wide64", L"ftwutime-file.tmp", "ftwutime-file.tmp");
    }

    CheckWutimeError("missing", L"ftwutime-missing.tmp", ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckWutimeError("empty", L"", ENOENT, ERROR_PATH_NOT_FOUND, 0);
    CheckWutimeError("null", NULL, EINVAL, 0, 1);
    Result = _mkdir("ftwutime-dir");
    ok(Result == 0, "wide directory setup errno %d\n", errno);
    if (Result == 0)
        CheckWutimeError("directory", L"ftwutime-dir", EACCES, ERROR_ACCESS_DENIED, 0);

    FixtureOk = CreateTimeFile("ftwutime-readonly.tmp");
    if (FixtureOk)
    {
        Result = _wchmod(L"ftwutime-readonly.tmp", _S_IREAD);
        ok(Result == 0, "wide readonly chmod errno %d\n", errno);
        if (Result == 0)
        {
            CheckWutimeError("readonly", L"ftwutime-readonly.tmp", EACCES, ERROR_ACCESS_DENIED, 0);
            ok(_wchmod(L"ftwutime-readonly.tmp", _S_IREAD | _S_IWRITE) == 0,
               "wide restore chmod errno %d\n", errno);
        }
    }

    _unlink("ftwutime-file.tmp");
    _unlink("ftwutime-readonly.tmp");
    _rmdir("ftwutime-dir");
    FileTimeLeave();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
