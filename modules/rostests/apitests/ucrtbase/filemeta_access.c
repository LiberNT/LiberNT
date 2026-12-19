/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ucrtbase file access checks
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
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

static void CreateMetaFile(const char *Path)
{
    int Fd = _open(Path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);

    ok(Fd >= 0, "create %s fd %d errno %d\n", Path, Fd, errno);
    if (Fd >= 0)
    {
        ok(_write(Fd, "abc", 3) == 3, "write %s errno %d\n", Path, errno);
        ok(_close(Fd) == 0, "close %s errno %d\n", Path, errno);
    }
}

static void CheckAccessA(const char *Label, const char *Path, int Mode, int ExpectedResult,
                         int ExpectedErrno, unsigned long ExpectedDosErrno, unsigned ExpectedInvalid)
{
    int Result;

    ResetState();
    Result = _access(Path, Mode);
    ok(Result == ExpectedResult, "%s rc %d expected %d\n", Label, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s errno %d expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s doserrno %lu expected %lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(InvalidParameters == ExpectedInvalid, "%s invalid %u expected %u\n",
       Label, InvalidParameters, ExpectedInvalid);
}

static void CheckAccessW(const wchar_t *Label, const wchar_t *Path, int Mode, int ExpectedResult,
                         int ExpectedErrno, unsigned long ExpectedDosErrno, unsigned ExpectedInvalid)
{
    int Result;

    ResetState();
    Result = _waccess(Path, Mode);
    ok(Result == ExpectedResult, "%ls rc %d expected %d\n", Label, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%ls errno %d expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%ls doserrno %lu expected %lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(InvalidParameters == ExpectedInvalid, "%ls invalid %u expected %u\n",
       Label, InvalidParameters, ExpectedInvalid);
}

START_TEST(filemeta_access)
{
    static const int ValidModes[] = {0, 2, 4, 6};
    static const int InvalidModes[] = {-1, 1, 3, 5, 7, 8};
    unsigned int i;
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

    _unlink("fmaccess-file.tmp");
    _unlink("fmaccess-wide.tmp");
    CreateMetaFile("fmaccess-file.tmp");
    CreateMetaFile("fmaccess-wide.tmp");

    for (i = 0; i < ARRAY_SIZE(ValidModes); i++)
        CheckAccessA("initial-valid", "fmaccess-file.tmp", ValidModes[i], 0, 0, 0, 0);
    for (i = 0; i < ARRAY_SIZE(InvalidModes); i++)
        CheckAccessA("initial-invalid", "fmaccess-file.tmp", InvalidModes[i], -1, EINVAL, 0, 1);

    CheckAccessA("null", NULL, 0, -1, EINVAL, 0, 1);
    CheckAccessA("missing0", "fmaccess-missing.tmp", 0, -1, ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckAccessA("missing2", "fmaccess-missing.tmp", 2, -1, ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckAccessA("missing4", "fmaccess-missing.tmp", 4, -1, ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckAccessA("missing6", "fmaccess-missing.tmp", 6, -1, ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckAccessA("missing-invalid", "fmaccess-missing.tmp", 7, -1, EINVAL, 0, 1);

    ok(_chmod("fmaccess-file.tmp", _S_IREAD) == 0, "chmod readonly errno %d\n", errno);
    CheckAccessA("readonly0", "fmaccess-file.tmp", 0, 0, 0, 0, 0);
    CheckAccessA("readonly2", "fmaccess-file.tmp", 2, -1, EACCES, ERROR_ACCESS_DENIED, 0);
    CheckAccessA("readonly4", "fmaccess-file.tmp", 4, 0, 0, 0, 0);
    CheckAccessA("readonly6", "fmaccess-file.tmp", 6, -1, EACCES, ERROR_ACCESS_DENIED, 0);
    CheckAccessA("readonly-invalid", "fmaccess-file.tmp", 1, -1, EINVAL, 0, 1);
    ok(_chmod("fmaccess-file.tmp", _S_IREAD | _S_IWRITE) == 0, "chmod writable errno %d\n", errno);

    for (i = 0; i < ARRAY_SIZE(ValidModes); i++)
        CheckAccessW(L"wide-valid", L"fmaccess-wide.tmp", ValidModes[i], 0, 0, 0, 0);
    for (i = 0; i < ARRAY_SIZE(InvalidModes); i++)
        CheckAccessW(L"wide-invalid", L"fmaccess-wide.tmp", InvalidModes[i], -1, EINVAL, 0, 1);
    CheckAccessW(L"wide-null", NULL, 0, -1, EINVAL, 0, 1);
    CheckAccessW(L"wide-missing", L"fmaccess-missing.tmp", 0, -1, ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckAccessW(L"wide-missing-invalid", L"fmaccess-missing.tmp", 7, -1, EINVAL, 0, 1);

    ok(_wchmod(L"fmaccess-wide.tmp", _S_IREAD) == 0, "wide chmod readonly errno %d\n", errno);
    CheckAccessW(L"wide-readonly2", L"fmaccess-wide.tmp", 2, -1, EACCES, ERROR_ACCESS_DENIED, 0);
    CheckAccessW(L"wide-readonly4", L"fmaccess-wide.tmp", 4, 0, 0, 0, 0);
    ok(_wchmod(L"fmaccess-wide.tmp", _S_IREAD | _S_IWRITE) == 0, "wide chmod writable errno %d\n", errno);

    _unlink("fmaccess-file.tmp");
    _unlink("fmaccess-wide.tmp");
    FileMetaLeave();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
