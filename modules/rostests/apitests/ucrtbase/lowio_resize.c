/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test low-level file resizing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include "lowio_testlib.h"
#include <errno.h>
#include <fcntl.h>
#include <io.h>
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

static unsigned long DosError(void)
{
    unsigned long Value = 0;
    _get_doserrno(&Value);
    return Value;
}

static void ResetState(void)
{
    errno = 7;
    _set_doserrno(8);
    InvalidParameters = 0;
}

static int CreateFileWithBytes(const char *Path, const char *Bytes, unsigned int Count)
{
    int Fd;

    DeleteFileA(Path);
    Fd = _open(Path, _O_BINARY | _O_CREAT | _O_TRUNC | _O_RDWR, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "%s create failed\n", Path);
    if (Fd >= 0 && Count != 0)
    {
        ok(_write(Fd, Bytes, Count) == (int)Count, "%s initial write failed\n", Path);
        ok(_lseeki64(Fd, 0, SEEK_SET) == 0, "%s initial seek failed\n", Path);
    }
    return Fd;
}

static int FileBytesEqual(const char *Path, const unsigned char *Expected, size_t Count)
{
    unsigned char Actual[32];
    HANDLE File;
    DWORD Length = 0;
    int Result = 0;

    memset(Actual, 0xa5, sizeof(Actual));
    File = CreateFileA(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == LongToHandle(-1))
        return 0;
    if (ReadFile(File, Actual, sizeof(Actual), &Length, NULL) && Length == Count)
        Result = memcmp(Actual, Expected, Count) == 0;
    CloseHandle(File);
    return Result;
}

static void RunLowioResize(void)
{
    static const unsigned char TruncatedBytes[] = { 'a', 'b', 'c' };
    static const unsigned char ExtendedBytes[] = { 'a', 'b', 'c', 0, 0, 0 };
    const char *Path = "lr_resize.tmp";
    _invalid_parameter_handler OldHandler;
    int Fd;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);

    Fd = CreateFileWithBytes(Path, "abcdef", 6);
    if (Fd >= 0)
    {
        ok(_lseeki64(Fd, 4, SEEK_SET) == 4, "truncate initial seek failed\n");
        ResetState();
        ok(_chsize(Fd, 3) == 0 && errno == 7 && DosError() == 8 && InvalidParameters == 0,
           "truncate failed\n");
        ResetState();
        ok(_lseeki64(Fd, 0, SEEK_CUR) == 4 && errno == 7 && DosError() == 8,
           "truncate position failed\n");
        ResetState();
        ok(_filelengthi64(Fd) == 3 && errno == 7 && DosError() == 8,
           "truncate length failed\n");
        ok(_close(Fd) == 0, "truncate close failed\n");
        ok(FileBytesEqual(Path, TruncatedBytes, sizeof(TruncatedBytes)), "truncate bytes failed\n");
    }

    Fd = _open(Path, _O_BINARY | _O_RDWR);
    ok(Fd >= 0, "extend open failed\n");
    if (Fd >= 0)
    {
        ok(_lseeki64(Fd, 2, SEEK_SET) == 2, "extend initial seek failed\n");
        ResetState();
        ok(_chsize(Fd, 6) == 0 && errno == 7 && DosError() == 8 && InvalidParameters == 0,
           "extend failed\n");
        ResetState();
        ok(_lseeki64(Fd, 0, SEEK_CUR) == 2 && errno == 7 && DosError() == 8,
           "extend position failed\n");
        ResetState();
        ok(_filelengthi64(Fd) == 6 && errno == 7 && DosError() == 8,
           "extend length failed\n");
        ok(_close(Fd) == 0, "extend close failed\n");
        ok(FileBytesEqual(Path, ExtendedBytes, sizeof(ExtendedBytes)), "extend zero bytes failed\n");
    }

    Fd = _open(Path, _O_BINARY | _O_RDWR);
    ok(Fd >= 0, "zero open failed\n");
    if (Fd >= 0)
    {
        ok(_lseeki64(Fd, 5, SEEK_SET) == 5, "zero initial seek failed\n");
        ResetState();
        ok(_chsize(Fd, 0) == 0 && errno == 7 && DosError() == 8 && InvalidParameters == 0,
           "zero resize failed\n");
        ResetState();
        ok(_lseeki64(Fd, 0, SEEK_CUR) == 5 && errno == 7 && DosError() == 8,
           "zero resize position failed\n");
        ResetState();
        ok(_filelengthi64(Fd) == 0 && errno == 7 && DosError() == 8,
           "zero resize length failed\n");
        ResetState();
        ok(_chsize(Fd, -1) == -1 && errno == EINVAL && DosError() == 0 && InvalidParameters == 1,
           "negative resize failed\n");
        ResetState();
        ok(_lseeki64(Fd, 0, SEEK_CUR) == 5 && errno == 7 && DosError() == 8,
           "negative resize position failed\n");
        ResetState();
        ok(_filelengthi64(Fd) == 0 && errno == 7 && DosError() == 8,
           "negative resize length failed\n");
        ok(_close(Fd) == 0, "zero close failed\n");
    }

    Fd = _open(Path, _O_BINARY | _O_RDONLY);
    ok(Fd >= 0, "read-only open failed\n");
    if (Fd >= 0)
    {
        ResetState();
        ok(_chsize(Fd, 2) == -1 && errno == EACCES && DosError() == ERROR_ACCESS_DENIED &&
           InvalidParameters == 0, "read-only resize failed\n");
        ResetState();
        ok(_filelengthi64(Fd) == 0 && errno == 7 && DosError() == 8,
           "read-only resize length failed\n");
        ResetState();
        ok(_chsize_s(Fd, 2) == EACCES && errno == EACCES && DosError() == ERROR_ACCESS_DENIED &&
           InvalidParameters == 0, "secure read-only resize failed\n");
        ok(_close(Fd) == 0, "read-only close failed\n");
    }

    /* Secure-variant rows carried forward from the December transfer branch:
     * _chsize_s returns the error code directly instead of -1. */
    Fd = _open(Path, _O_BINARY | _O_RDWR);
    ok(Fd >= 0, "secure open failed\n");
    if (Fd >= 0)
    {
        ResetState();
        ok(_chsize_s(Fd, 2) == 0 && errno == 7 && DosError() == 8 && InvalidParameters == 0,
           "secure truncate failed\n");
        ResetState();
        ok(_filelengthi64(Fd) == 2 && errno == 7 && DosError() == 8,
           "secure truncate length failed\n");
        ResetState();
        ok(_chsize_s(Fd, 4) == 0 && errno == 7 && DosError() == 8 && InvalidParameters == 0,
           "secure extend failed\n");
        ResetState();
        ok(_filelengthi64(Fd) == 4 && errno == 7 && DosError() == 8,
           "secure extend length failed\n");
        ResetState();
        ok(_chsize_s(Fd, -1) == EINVAL && errno == EINVAL && DosError() == 0 && InvalidParameters == 1,
           "secure negative resize failed\n");
        ResetState();
        ok(_filelengthi64(Fd) == 4 && errno == 7 && DosError() == 8,
           "secure negative length failed\n");
        ok(_close(Fd) == 0, "secure close failed\n");
    }

    ResetState();
    ok(_chsize_s(-1, 2) == EBADF && errno == EBADF && DosError() == 0 && InvalidParameters == 1,
       "secure bad descriptor resize failed\n");

    ResetState();
    ok(_chsize(-1, 2) == -1 && errno == EBADF && DosError() == 0 && InvalidParameters == 1,
       "bad descriptor resize failed\n");

    DeleteFileA(Path);
    _set_invalid_parameter_handler(OldHandler);
}

START_TEST(lowio_resize)
{
    char OriginalDirectory[MAX_PATH];
    _invalid_parameter_handler OldHandler;

    if (!StartLowioWorkDir(OriginalDirectory, ARRAYSIZE(OriginalDirectory)))
    {
        ok(0, "failed to create the lowio test directory\n");
        return;
    }
    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    RunLowioResize();
    _set_invalid_parameter_handler(OldHandler);
    EndLowioWorkDir(OriginalDirectory);
}
