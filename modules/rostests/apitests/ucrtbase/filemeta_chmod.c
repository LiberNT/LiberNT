/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ucrtbase file permission changes and umask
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

static void CheckModeA(const char *Label, const char *Path, unsigned short ExpectedMode)
{
    struct _stat32 Stat;
    int Result;

    memset(&Stat, 0xaa, sizeof(Stat));
    ResetState();
    Result = _stat32(Path, &Stat);
    ok(Result == 0, "%s stat rc %d\n", Label, Result);
    ok(errno == 0, "%s stat errno %d\n", Label, errno);
    ok(Stat.st_mode == ExpectedMode, "%s mode %04x expected %04x\n",
       Label, Stat.st_mode, ExpectedMode);
}

static void CheckChmodA(const char *Label, const char *Path, int Mode, int ExpectedResult,
                        int ExpectedErrno, unsigned long ExpectedDosErrno, unsigned ExpectedInvalid)
{
    int Result;

    ResetState();
    Result = _chmod(Path, Mode);
    ok(Result == ExpectedResult, "%s chmod %x rc %d expected %d\n",
       Label, Mode, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s chmod %x errno %d expected %d\n",
       Label, Mode, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s chmod %x doserrno %lu expected %lu\n",
       Label, Mode, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(InvalidParameters == ExpectedInvalid, "%s chmod %x invalid %u expected %u\n",
       Label, Mode, InvalidParameters, ExpectedInvalid);
}

static void CheckChmodW(const char *Label, const wchar_t *Path, int Mode, int ExpectedResult,
                        int ExpectedErrno, unsigned long ExpectedDosErrno, unsigned ExpectedInvalid)
{
    int Result;

    ResetState();
    Result = _wchmod(Path, Mode);
    ok(Result == ExpectedResult, "%s wchmod %x rc %d expected %d\n",
       Label, Mode, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s wchmod %x errno %d expected %d\n",
       Label, Mode, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s wchmod %x doserrno %lu expected %lu\n",
       Label, Mode, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(InvalidParameters == ExpectedInvalid, "%s wchmod %x invalid %u expected %u\n",
       Label, Mode, InvalidParameters, ExpectedInvalid);
}

static void CheckUmask(const char *Label, int Mode, int ExpectedOld)
{
    int Result;

    ResetState();
    Result = _umask(Mode);
    ok(Result == ExpectedOld, "%s old %04x expected %04x\n", Label, Result, ExpectedOld);
    ok(errno == 0, "%s errno %d\n", Label, errno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
}

START_TEST(filemeta_chmod)
{
    int SetupOk;
    int SavedUmask;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    SetupOk = FileMetaEnter();
    ok(SetupOk, "fixture directory setup failed\n");
    if (!SetupOk)
    {
        _set_thread_local_invalid_parameter_handler(OldHandler);
        return;
    }
    SavedUmask = _umask(0);

    _unlink("fmchmod-file.tmp");
    _unlink("fmchmod-wide.tmp");
    CreateMetaFile("fmchmod-file.tmp");
    CreateMetaFile("fmchmod-wide.tmp");

    CheckModeA("initial", "fmchmod-file.tmp", _S_IFREG | 0666);
    CheckChmodA("read", "fmchmod-file.tmp", _S_IREAD, 0, 0, 0, 0);
    CheckModeA("read", "fmchmod-file.tmp", _S_IFREG | 0444);
    CheckChmodA("readwrite", "fmchmod-file.tmp", _S_IREAD | _S_IWRITE, 0, 0, 0, 0);
    CheckModeA("readwrite", "fmchmod-file.tmp", _S_IFREG | 0666);
    CheckChmodA("zero", "fmchmod-file.tmp", 0, 0, 0, 0, 0);
    CheckModeA("zero", "fmchmod-file.tmp", _S_IFREG | 0444);
    CheckChmodA("writebit", "fmchmod-file.tmp", _S_IWRITE, 0, 0, 0, 0);
    CheckModeA("writebit", "fmchmod-file.tmp", _S_IFREG | 0666);
    CheckChmodA("execbits", "fmchmod-file.tmp", _S_IREAD | _S_IEXEC, 0, 0, 0, 0);
    CheckModeA("execbits", "fmchmod-file.tmp", _S_IFREG | 0444);

    CheckChmodA("missing", "fmchmod-missing.tmp", _S_IREAD, -1, ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckChmodA("null", NULL, _S_IREAD, -1, EINVAL, 0, 1);

    CheckChmodW("wide-read", L"fmchmod-wide.tmp", _S_IREAD, 0, 0, 0, 0);
    CheckModeA("wide-read", "fmchmod-wide.tmp", _S_IFREG | 0444);
    CheckChmodW("wide-write", L"fmchmod-wide.tmp", _S_IREAD | _S_IWRITE, 0, 0, 0, 0);
    CheckModeA("wide-write", "fmchmod-wide.tmp", _S_IFREG | 0666);
    CheckChmodW("wide-missing", L"fmchmod-missing.tmp", _S_IREAD, -1, ENOENT, ERROR_FILE_NOT_FOUND, 0);
    CheckChmodW("wide-null", NULL, _S_IREAD, -1, EINVAL, 0, 1);

    CheckUmask("set-write", _S_IWRITE, 0);
    CheckUmask("clear-write", 0, _S_IWRITE);
    CheckUmask("set-022", 022, 0);
    CheckUmask("clear-022", 0, 0);
    CheckUmask("set-readwrite", _S_IREAD | _S_IWRITE, 0);
    CheckUmask("clear-readwrite", 0, _S_IREAD | _S_IWRITE);

    _chmod("fmchmod-file.tmp", _S_IREAD | _S_IWRITE);
    _chmod("fmchmod-wide.tmp", _S_IREAD | _S_IWRITE);
    _unlink("fmchmod-file.tmp");
    _unlink("fmchmod-wide.tmp");
    _umask(SavedUmask);
    FileMetaLeave();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
