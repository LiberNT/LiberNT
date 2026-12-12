/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ucrtbase lowio file size mutation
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

static void CreateSizeFile(void)
{
    int Fd;

    _unlink("liochsize.tmp");
    Fd = _open("liochsize.tmp", _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "create fd %d errno %d\n", Fd, errno);
    if (Fd >= 0)
    {
        ok(_write(Fd, "abcdefghij", 10) == 10, "write errno %d\n", errno);
        ok(_close(Fd) == 0, "close errno %d\n", errno);
    }
}

static void CheckLength(int Fd, __int64 Expected)
{
    __int64 Result;

    ResetState();
    Result = _filelengthi64(Fd);
    ok(Result == Expected, "length %lld expected %lld\n", (long long)Result, (long long)Expected);
    ok(errno == 0, "length errno %d\n", errno);
    ok(InvalidParameters == 0, "length invalid %u\n", InvalidParameters);
}

static void CheckChsize(const char *Label, int Fd, long Size, __int64 ExpectedPosition,
                        __int64 ExpectedLength)
{
    int Result;
    __int64 Position;

    ResetState();
    Result = _chsize(Fd, Size);
    Position = _lseeki64(Fd, 0, SEEK_CUR);
    ok(Result == 0, "%s rc %d\n", Label, Result);
    ok(errno == 0, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s invalid %u\n", Label, InvalidParameters);
    ok(Position == ExpectedPosition, "%s position %lld expected %lld\n",
       Label, (long long)Position, (long long)ExpectedPosition);
    CheckLength(Fd, ExpectedLength);
}

static void CheckChsizeError(const char *Label, int Fd, long Size, int ExpectedErrno,
                             unsigned long ExpectedDosErrno, unsigned ExpectedInvalid)
{
    int Result;

    ResetState();
    Result = _chsize(Fd, Size);
    ok(Result == -1, "%s rc %d\n", Label, Result);
    ok(errno == ExpectedErrno, "%s errno %d expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s doserrno %lu expected %lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(InvalidParameters == ExpectedInvalid, "%s invalid %u expected %u\n",
       Label, InvalidParameters, ExpectedInvalid);
}

START_TEST(lowio_chsize)
{
    char Buffer[10];
    int Fd;
    int ReadFd;
    int Result;
    int i;

    _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    CreateSizeFile();

    Fd = _open("liochsize.tmp", _O_RDWR | _O_BINARY);
    ok(Fd >= 0, "open fd %d errno %d\n", Fd, errno);
    ok(_lseeki64(Fd, 7, SEEK_SET) == 7, "extend seek errno %d\n", errno);
    CheckChsize("extend", Fd, 20, 7, 20);

    ok(_lseeki64(Fd, 10, SEEK_SET) == 10, "read seek errno %d\n", errno);
    memset(Buffer, 0xcc, sizeof(Buffer));
    ResetState();
    Result = _read(Fd, Buffer, sizeof(Buffer));
    ok(Result == 10, "extended read rc %d\n", Result);
    for (i = 0; i < 10; i++)
        ok((unsigned char)Buffer[i] == 0, "extended byte %d %02x\n", i, (unsigned char)Buffer[i]);

    ok(_lseeki64(Fd, 18, SEEK_SET) == 18, "truncate seek errno %d\n", errno);
    CheckChsize("truncate", Fd, 6, 18, 6);
    CheckChsizeError("negative", Fd, -1, EINVAL, 0, 1);
    CheckLength(Fd, 6);
    CheckChsizeError("badfd", -1, 5, EBADF, 0, 1);

    ReadFd = _open("liochsize.tmp", _O_RDONLY | _O_BINARY);
    ok(ReadFd >= 0, "readonly open fd %d errno %d\n", ReadFd, errno);
    CheckChsizeError("readonlyfd", ReadFd, 8, EACCES, ERROR_ACCESS_DENIED, 0);
    ok(_close(ReadFd) == 0, "readonly close errno %d\n", errno);
    CheckLength(Fd, 6);

    ok(_close(Fd) == 0, "close errno %d\n", errno);
    CheckChsizeError("closed", Fd, 8, EBADF, 0, 1);
    _unlink("liochsize.tmp");
}
