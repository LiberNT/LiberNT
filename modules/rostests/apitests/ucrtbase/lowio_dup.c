/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test lowio descriptor duplication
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

static int CreateDataFile(const char *Path, const char *Data)
{
    int Fd;

    _unlink(Path);
    Fd = _open(Path, _O_RDWR | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "failed to create %s\n", Path);
    if (Fd >= 0)
    {
        ok(_write(Fd, Data, (unsigned)strlen(Data)) == (int)strlen(Data), "failed to write %s\n", Path);
        ok(_lseek(Fd, 0, SEEK_SET) == 0, "failed to rewind %s\n", Path);
    }
    return Fd;
}

static void CheckInvalidDup(const char *Name, int Fd)
{
    int Result;

    InvalidParameters = 0;
    errno = 7;
    _doserrno = 5;
    Result = _dup(Fd);
    ok(Result == -1, "%s result %d\n", Name, Result);
    ok(errno == EBADF, "%s errno %d\n", Name, errno);
    ok(_doserrno == 0, "%s doserrno %lu\n", Name, (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "%s handlers %u\n", Name, InvalidParameters);
}

START_TEST(lowio_dup)
{
    int Source;
    int Duplicate;

    _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    Source = CreateDataFile("dup-source.bin", "abcdef");
    ok(_lseek(Source, 2, SEEK_SET) == 2, "initial seek failed\n");

    InvalidParameters = 0;
    errno = 7;
    _doserrno = 0;
    Duplicate = _dup(Source);
    ok(Duplicate >= 0, "valid result %d\n", Duplicate);
    ok(Duplicate != Source, "valid result reused source descriptor\n");
    ok(errno == 7, "valid errno %d\n", errno);
    ok(_doserrno == 0, "valid doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "valid handlers %u\n", InvalidParameters);
    if (Duplicate >= 0)
    {
        ok(_tell(Source) == 2, "source position %ld\n", _tell(Source));
        ok(_tell(Duplicate) == 2, "duplicate position %ld\n", _tell(Duplicate));
        ok(_write(Duplicate, "Q", 1) == 1, "duplicate write failed\n");
        ok(_tell(Source) == 3, "source shared position %ld\n", _tell(Source));
        ok(_tell(Duplicate) == 3, "duplicate shared position %ld\n", _tell(Duplicate));
        ok(_close(Source) == 0, "source close failed\n");
        ok(_tell(Duplicate) == 3, "duplicate invalidated %ld\n", _tell(Duplicate));
        ok(_lseek(Duplicate, 0, SEEK_SET) == 0, "duplicate rewind failed\n");
        char Buffer[16];
        memset(Buffer, 0, sizeof(Buffer));
        ok(_read(Duplicate, Buffer, 6) == 6, "duplicate read failed\n");
        ok(memcmp(Buffer, "abQdef", 6) == 0, "duplicate content mismatch\n");
        ok(_close(Duplicate) == 0, "duplicate close failed\n");
    }
    else if (Source >= 0)
        _close(Source);

    CheckInvalidDup("negative", -1);
    CheckInvalidDup("closed", Source);
    CheckInvalidDup("huge", 99999);
    _unlink("dup-source.bin");
}
