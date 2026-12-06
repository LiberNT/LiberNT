/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test secure file status validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <wchar.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void RunAccess8(const char *Name, const char *Path, int Mode,
                       errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers)
{
    errno_t Result;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Result = _access_s(Path, Mode);
    Error = errno;
    ok(Result == ExpectedResult, "a8-%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "a8-%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "a8-%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
}
static void RunAccessW(const char *Name, const wchar_t *Path, int Mode,
                       errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers)
{
    errno_t Result;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Result = _waccess_s(Path, Mode);
    Error = errno;
    ok(Result == ExpectedResult, "aw-%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "aw-%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "aw-%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
}
static void RunAccessPair(const char *Name, const char *Path, const wchar_t *WidePath, int Mode,
                          errno_t ExpectedResult8, int ExpectedErrno8, unsigned ExpectedHandlers8,
                          errno_t ExpectedResultW, int ExpectedErrnoW, unsigned ExpectedHandlersW)
{
    RunAccess8(Name, Path, Mode, ExpectedResult8, ExpectedErrno8, ExpectedHandlers8);
    RunAccessW(Name, WidePath, Mode, ExpectedResultW, ExpectedErrnoW, ExpectedHandlersW);
}
static void RunClearerr(const char *Name, int NullStream, int ConsumeAll,
                        errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers,
                        int ExpectedBeforeEof, int ExpectedBeforeError,
                        int ExpectedAfterEof, int ExpectedAfterError)
{
    FILE *Stream = NULL;
    errno_t Result;
    int Error;
    int BeforeEof = -1;
    int BeforeError = -1;
    int AfterEof = -1;
    int AfterError = -1;

    if (!NullStream)
    {
        Stream = fopen("fmisc-clear.tmp", "rb");
        if (Stream && ConsumeAll)
        {
            while (fgetc(Stream) != EOF)
            {
            }
        }
        if (Stream)
        {
            BeforeEof = feof(Stream) != 0;
            BeforeError = ferror(Stream) != 0;
        }
    }

    InvalidParameters = 0;
    errno = 7;
    Result = clearerr_s(Stream);
    Error = errno;
    if (Stream)
    {
        AfterEof = feof(Stream) != 0;
        AfterError = ferror(Stream) != 0;
        fclose(Stream);
    }
    ok(Result == ExpectedResult, "ce-%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "ce-%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "ce-%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(BeforeEof == ExpectedBeforeEof, "ce-%s before-eof %d expected %d\n", Name, BeforeEof, ExpectedBeforeEof);
    ok(BeforeError == ExpectedBeforeError, "ce-%s before-error %d expected %d\n", Name, BeforeError, ExpectedBeforeError);
    ok(AfterEof == ExpectedAfterEof, "ce-%s after-eof %d expected %d\n", Name, AfterEof, ExpectedAfterEof);
    ok(AfterError == ExpectedAfterError, "ce-%s after-error %d expected %d\n", Name, AfterError, ExpectedAfterError);
}
static void WriteInputFile(const char *Path)
{
    FILE *File = fopen(Path, "wb");

    if (File)
    {
        fwrite("abcdef", 1, 6, File);
        fclose(File);
    }
}

static void HexFile(const char *Path, char Out[17])
{
    static const char Hex[] = "0123456789abcdef";
    unsigned char Bytes[8];
    FILE *File;
    size_t Count = 0;
    int i;

    memset(Bytes, 0x55, sizeof(Bytes));
    File = fopen(Path, "rb");
    if (File)
    {
        Count = fread(Bytes, 1, sizeof(Bytes), File);
        fclose(File);
    }
    (void)Count;
    for (i = 0; i < 8; ++i)
    {
        Out[i * 2] = Hex[Bytes[i] >> 4];
        Out[i * 2 + 1] = Hex[Bytes[i] & 15];
    }
    Out[16] = 0;
}

static void RunChsize(const char *Name, int Writable, __int64 Position,
                      __int64 Size, int CloseFirst, int Descriptor,
                      errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers,
                      long long ExpectedPosition, long long ExpectedLength, const char *ExpectedHex)
{
    const char *Path = "fmisc-chsize.tmp";
    char Hex[17];
    errno_t Result;
    int Error;
    int fd = -1;
    long long AfterPosition = -99;
    long long AfterLength = -99;
    int UsedDescriptor;

    WriteInputFile(Path);
    if (Descriptor == -999)
    {
        fd = _open(Path, (Writable ? _O_RDWR : _O_RDONLY) | _O_BINARY);
        if (fd >= 0)
        {
            _lseeki64(fd, Position, SEEK_SET);
            if (CloseFirst)
                _close(fd);
        }
        UsedDescriptor = fd;
    }
    else
    {
        UsedDescriptor = Descriptor;
    }

    InvalidParameters = 0;
    errno = 7;
    Result = _chsize_s(UsedDescriptor, Size);
    Error = errno;
    if (fd >= 0 && !CloseFirst)
    {
        AfterPosition = _lseeki64(fd, 0, SEEK_CUR);
        AfterLength = _filelengthi64(fd);
        _close(fd);
    }
    HexFile(Path, Hex);
    remove(Path);
    ok(Result == ExpectedResult, "cs-%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "cs-%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "cs-%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(AfterPosition == ExpectedPosition, "cs-%s position %I64d expected %I64d\n", Name, AfterPosition, ExpectedPosition);
    ok(AfterLength == ExpectedLength, "cs-%s length %I64d expected %I64d\n", Name, AfterLength, ExpectedLength);
    ok(strcmp(Hex, ExpectedHex) == 0, "cs-%s file bytes mismatch\n", Name);
}
START_TEST(secure_filemisc)
{
    FILE *File;

    _set_invalid_parameter_handler(CountInvalidParameter);
    WriteInputFile("fmisc-access.tmp");
    _mkdir("fmisc-dir");
    File = fopen("fmisc-clear.tmp", "wb");
    if (File)
    {
        fwrite("abcdef", 1, 6, File);
        fclose(File);
    }
    RunAccessPair("file0", "fmisc-access.tmp", L"fmisc-access.tmp", 0, 0, 7, 0, 0, 7, 0);
    RunAccessPair("file2", "fmisc-access.tmp", L"fmisc-access.tmp", 2, 0, 7, 0, 0, 7, 0);
    RunAccessPair("file4", "fmisc-access.tmp", L"fmisc-access.tmp", 4, 0, 7, 0, 0, 7, 0);
    RunAccessPair("file6", "fmisc-access.tmp", L"fmisc-access.tmp", 6, 0, 7, 0, 0, 7, 0);
    RunAccessPair("missing0", "fmisc-missing.tmp", L"fmisc-missing.tmp", 0, ENOENT, ENOENT, 0, ENOENT, ENOENT, 0);
    RunAccessPair("missing6", "fmisc-missing.tmp", L"fmisc-missing.tmp", 6, ENOENT, ENOENT, 0, ENOENT, ENOENT, 0);
    RunAccessPair("dir0", "fmisc-dir", L"fmisc-dir", 0, 0, 7, 0, 0, 7, 0);
    RunAccessPair("dir2", "fmisc-dir", L"fmisc-dir", 2, 0, 7, 0, 0, 7, 0);
    RunAccessPair("dir4", "fmisc-dir", L"fmisc-dir", 4, 0, 7, 0, 0, 7, 0);
    RunAccessPair("dir6", "fmisc-dir", L"fmisc-dir", 6, 0, 7, 0, 0, 7, 0);
    RunAccessPair("empty", "", L"", 0, ENOENT, ENOENT, 0, ENOENT, ENOENT, 0);
    RunAccessPair("null", NULL, NULL, 0, EINVAL, EINVAL, 1, EINVAL, EINVAL, 1);
    RunAccessPair("mode1", "fmisc-access.tmp", L"fmisc-access.tmp", 1, EINVAL, EINVAL, 1, EINVAL, EINVAL, 1);
    RunAccessPair("mode3", "fmisc-access.tmp", L"fmisc-access.tmp", 3, EINVAL, EINVAL, 1, EINVAL, EINVAL, 1);
    RunAccessPair("mode5", "fmisc-access.tmp", L"fmisc-access.tmp", 5, EINVAL, EINVAL, 1, EINVAL, EINVAL, 1);
    RunAccessPair("mode7", "fmisc-access.tmp", L"fmisc-access.tmp", 7, EINVAL, EINVAL, 1, EINVAL, EINVAL, 1);
    RunAccessPair("mode8", "fmisc-access.tmp", L"fmisc-access.tmp", 8, EINVAL, EINVAL, 1, EINVAL, EINVAL, 1);
    RunAccessPair("modeneg", "fmisc-access.tmp", L"fmisc-access.tmp", -1, EINVAL, EINVAL, 1, EINVAL, EINVAL, 1);
    RunClearerr("eof", 0, 1, 0, 7, 0, 1, 0, 0, 0);
    RunClearerr("middle", 0, 0, 0, 7, 0, 0, 0, 0, 0);
    RunClearerr("null", 1, 0, EINVAL, EINVAL, 1, -1, -1, -1, -1);
    RunChsize("extend", 1, 2, 10, 0, -999, 0, 7, 0, 2, 10, "6162636465660000");
    RunChsize("truncate", 1, 2, 3, 0, -999, 0, 7, 0, 2, 3, "6162635555555555");
    RunChsize("same", 1, 2, 6, 0, -999, 0, 7, 0, 2, 6, "6162636465665555");
    RunChsize("zero", 1, 2, 0, 0, -999, 0, 7, 0, 2, 0, "5555555555555555");
    RunChsize("negative", 1, 2, -1, 0, -999, EINVAL, EINVAL, 1, 2, 6, "6162636465665555");
    RunChsize("readonly", 0, 2, 3, 0, -999, EACCES, EACCES, 0, 2, 6, "6162636465665555");
    RunChsize("badneg", 1, 0, 3, 0, -1, EBADF, EBADF, 1, -99, -99, "6162636465665555");
    RunChsize("badlarge", 1, 0, 3, 0, 999, EBADF, EBADF, 1, -99, -99, "6162636465665555");
    RunChsize("closed", 1, 2, 3, 1, -999, EBADF, EBADF, 1, -99, -99, "6162636465665555");

    remove("fmisc-access.tmp");
    remove("fmisc-clear.tmp");
    _rmdir("fmisc-dir");
}
