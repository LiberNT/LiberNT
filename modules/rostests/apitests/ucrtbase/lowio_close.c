/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test lowio descriptor close validation and lifetime
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <string.h>
#include <sys/stat.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void CheckCloseFailure(const char *Name, int Fd)
{
    int Result;

    InvalidParameters = 0;
    errno = 7;
    _doserrno = 5;
    Result = _close(Fd);
    ok(Result == -1, "%s result %d\n", Name, Result);
    ok(errno == EBADF, "%s errno %d\n", Name, errno);
    ok(_doserrno == 0, "%s doserrno %lu\n", Name, (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "%s handlers %u\n", Name, InvalidParameters);
}

START_TEST(lowio_close)
{
    int Fd;
    int Duplicate;

    _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    _unlink("close-test.bin");
    Fd = _open("close-test.bin", _O_RDWR | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "create failed\n");
    ok(_write(Fd, "close", 5) == 5, "write failed\n");

    InvalidParameters = 0;
    errno = 7;
    _doserrno = 0;
    ok(_close(Fd) == 0, "valid close failed\n");
    ok(errno == 7, "valid close errno %d\n", errno);
    ok(_doserrno == 0, "valid close doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "valid close handlers %u\n", InvalidParameters);

    CheckCloseFailure("close-again", Fd);
    CheckCloseFailure("negative", -1);
    CheckCloseFailure("huge", 99999);

    Fd = _open("close-test.bin", _O_RDWR | _O_BINARY);
    ok(Fd >= 0, "reopen failed\n");
    Duplicate = _dup(Fd);
    ok(Duplicate >= 0, "duplicate failed\n");
    if (Duplicate >= 0)
    {
        errno = 7;
        ok(_close(Fd) == 0, "source close failed\n");
        ok(errno == 7, "source close errno %d\n", errno);
        ok(_tell(Duplicate) == 0, "duplicate position after close %ld\n", _tell(Duplicate));
        ok(_lseek(Duplicate, 0, SEEK_SET) == 0, "duplicate seek after close failed\n");
        char Buffer[8];
        memset(Buffer, 0, sizeof(Buffer));
        ok(_read(Duplicate, Buffer, 5) == 5, "duplicate read after close failed\n");
        ok(memcmp(Buffer, "close", 5) == 0, "duplicate content mismatch\n");
        ok(_close(Duplicate) == 0, "duplicate close failed\n");
    }
    else if (Fd >= 0)
        _close(Fd);

    _unlink("close-test.bin");
}
