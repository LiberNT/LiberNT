/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ucrtbase lowio mode switching and commit
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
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

static void CreateModeFile(void)
{
    static const char Data[7] = {'a','\r','\n','b','\r','\n','c'};
    int Fd;

    _unlink("liomodecommit.tmp");
    Fd = _open("liomodecommit.tmp", _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "create fd %d errno %d\n", Fd, errno);
    if (Fd >= 0)
    {
        ok(_write(Fd, Data, sizeof(Data)) == (int)sizeof(Data), "write errno %d\n", errno);
        ok(_close(Fd) == 0, "close errno %d\n", errno);
    }
}

static void CheckSetmode(const char *Label, int Fd, int Mode, int ExpectedResult)
{
    int Result;

    ResetState();
    Result = _setmode(Fd, Mode);
    ok(Result == ExpectedResult, "%s rc %x expected %x\n", Label, Result, ExpectedResult);
    ok(errno == 0, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
}

static void CheckSetmodeError(const char *Label, int Fd, int Mode, int ExpectedErrno,
                              unsigned ExpectedInvalid)
{
    int Result;

    ResetState();
    Result = _setmode(Fd, Mode);
    ok(Result == -1, "%s rc %d\n", Label, Result);
    ok(errno == ExpectedErrno, "%s errno %d expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == ExpectedInvalid, "%s invalid %u expected %u\n",
       Label, InvalidParameters, ExpectedInvalid);
}

static void CheckCommitError(const char *Label, int Fd, int ExpectedErrno,
                             unsigned long ExpectedDosErrno, unsigned ExpectedInvalid)
{
    int Result;

    ResetState();
    Result = _commit(Fd);
    ok(Result == -1, "%s rc %d\n", Label, Result);
    ok(errno == ExpectedErrno, "%s errno %d expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s doserrno %lu expected %lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(InvalidParameters == ExpectedInvalid, "%s invalid %u expected %u\n",
       Label, InvalidParameters, ExpectedInvalid);
}

START_TEST(lowio_mode_commit)
{
    char Buffer[8];
    int Fd;
    int Result;

    _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    CreateModeFile();

    Fd = _open("liomodecommit.tmp", _O_RDONLY);
    ok(Fd >= 0, "text open fd %d errno %d\n", Fd, errno);
    CheckSetmode("set-binary", Fd, _O_BINARY, _O_TEXT);
    memset(Buffer, 0, sizeof(Buffer));
    ResetState();
    Result = _read(Fd, Buffer, 8);
    ok(Result == 7, "binary read rc %d\n", Result);
    ok(memcmp(Buffer, "a\r\nb\r\nc", 7) == 0, "binary bytes %02x %02x %02x %02x %02x %02x %02x\n",
       (unsigned char)Buffer[0], (unsigned char)Buffer[1], (unsigned char)Buffer[2],
       (unsigned char)Buffer[3], (unsigned char)Buffer[4], (unsigned char)Buffer[5],
       (unsigned char)Buffer[6]);
    ok(errno == 0, "binary read errno %d\n", errno);
    ok(_close(Fd) == 0, "binary close errno %d\n", errno);

    Fd = _open("liomodecommit.tmp", _O_RDONLY | _O_BINARY);
    ok(Fd >= 0, "binary open fd %d errno %d\n", Fd, errno);
    CheckSetmode("set-text", Fd, _O_TEXT, _O_BINARY);
    memset(Buffer, 0, sizeof(Buffer));
    ResetState();
    Result = _read(Fd, Buffer, 8);
    ok(Result == 5, "text read rc %d\n", Result);
    ok(memcmp(Buffer, "a\nb\nc", 5) == 0, "text bytes %02x %02x %02x %02x %02x\n",
       (unsigned char)Buffer[0], (unsigned char)Buffer[1], (unsigned char)Buffer[2],
       (unsigned char)Buffer[3], (unsigned char)Buffer[4]);
    ok(errno == 0, "text read errno %d\n", errno);
    CheckSetmodeError("mode-zero", Fd, 0, EINVAL, 1);
    CheckSetmodeError("mode-negative", Fd, -1, EINVAL, 1);
    CheckSetmodeError("mode-badfd", -1, _O_BINARY, EBADF, 1);
    CheckSetmode("set-wtext", Fd, _O_WTEXT, _O_TEXT);
    ok(_close(Fd) == 0, "text close errno %d\n", errno);

    Fd = _open("liomodecommit.tmp", _O_RDWR | _O_BINARY);
    ok(Fd >= 0, "commit open fd %d errno %d\n", Fd, errno);
    ResetState();
    Result = _commit(Fd);
    ok(Result == 0, "commit rc %d\n", Result);
    ok(errno == 0, "commit errno %d\n", errno);
    ok((unsigned long)_doserrno == 0, "commit doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "commit invalid %u\n", InvalidParameters);
    CheckCommitError("commit-badfd", -1, EBADF, 0, 1);
    ok(_close(Fd) == 0, "commit close errno %d\n", errno);

    Fd = _open("liomodecommit.tmp", _O_RDONLY | _O_BINARY);
    ok(Fd >= 0, "commit readonly fd %d errno %d\n", Fd, errno);
    CheckCommitError("commit-readonly", Fd, EBADF, ERROR_ACCESS_DENIED, 0);
    ok(_close(Fd) == 0, "commit readonly close errno %d\n", errno);

    _unlink("liomodecommit.tmp");
}
