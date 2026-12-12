/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test targeted lowio descriptor duplication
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

static void CheckDup2Failure(const char *Name, int Source, int Target)
{
    int Result;

    InvalidParameters = 0;
    errno = 7;
    _doserrno = 5;
    Result = _dup2(Source, Target);
    ok(Result == -1, "%s result %d\n", Name, Result);
    ok(errno == EBADF, "%s errno %d\n", Name, errno);
    ok(_doserrno == 0, "%s doserrno %lu\n", Name, (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "%s handlers %u\n", Name, InvalidParameters);
}

START_TEST(lowio_dup2)
{
    int Source;
    int Target;
    int FreeTarget;
    int HighTarget;
    char Buffer[16];

    _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    Source = CreateDataFile("dup2-source.bin", "abcdef");
    Target = CreateDataFile("dup2-target.bin", "XYZ");
    ok(_lseek(Source, 3, SEEK_SET) == 3, "source seek failed\n");

    InvalidParameters = 0;
    errno = 7;
    _doserrno = 0;
    ok(_dup2(Source, Source) == 0, "same-fd result failed\n");
    ok(errno == 7, "same-fd errno %d\n", errno);
    ok(_doserrno == 0, "same-fd doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "same-fd handlers %u\n", InvalidParameters);
    ok(_tell(Source) == 3, "same-fd position changed\n");

    FreeTarget = Target;
    ok(_close(FreeTarget) == 0, "free-target preparation close failed\n");
    errno = 7;
    ok(_dup2(Source, FreeTarget) == 0, "free-target result failed\n");
    ok(errno == 7, "free-target errno %d\n", errno);
    ok(_tell(Source) == 3, "free-target source position %ld\n", _tell(Source));
    ok(_tell(FreeTarget) == 3, "free-target position %ld\n", _tell(FreeTarget));
    ok(_write(FreeTarget, "Q", 1) == 1, "free-target write failed\n");
    ok(_tell(Source) == 4, "free-target shared source position %ld\n", _tell(Source));
    ok(_close(FreeTarget) == 0, "free-target close failed\n");

    Target = CreateDataFile("dup2-target.bin", "XYZ");
    ok(_lseek(Target, 1, SEEK_SET) == 1, "target seek failed\n");
    errno = 7;
    ok(_dup2(Source, Target) == 0, "open-target result failed\n");
    ok(errno == 7, "open-target errno %d\n", errno);
    ok(_tell(Target) == 4, "open-target position %ld\n", _tell(Target));
    ok(_write(Target, "R", 1) == 1, "open-target write failed\n");
    ok(_tell(Source) == 5, "open-target shared source position %ld\n", _tell(Source));
    ok(_close(Target) == 0, "open-target close failed\n");
    ok(_lseek(Source, 0, SEEK_SET) == 0, "source rewind failed\n");
    memset(Buffer, 0, sizeof(Buffer));
    ok(_read(Source, Buffer, 6) == 6, "source read failed\n");
    ok(memcmp(Buffer, "abcQRf", 6) == 0, "duplicated content mismatch\n");

    Target = CreateDataFile("dup2-target.bin", "XYZ");
    ok(_lseek(Target, 1, SEEK_SET) == 1, "bad-source target seek failed\n");
    CheckDup2Failure("bad-source", -1, Target);
    ok(_tell(Target) == 1, "bad-source closed or moved target\n");
    ok(_close(Target) == 0, "bad-source target close failed\n");

    CheckDup2Failure("negative-target", Source, -1);
    CheckDup2Failure("huge-target", Source, 99999);
    CheckDup2Failure("closed-source", FreeTarget, Target);

    errno = 7;
    HighTarget = 2048;
    ok(_dup2(Source, HighTarget) == 0, "high-target result failed\n");
    ok(errno == 7, "high-target errno %d\n", errno);
    ok(_tell(HighTarget) == _tell(Source), "high-target position mismatch\n");
    ok(_close(HighTarget) == 0, "high-target close failed\n");

    _close(Source);
    _unlink("dup2-source.bin");
    _unlink("dup2-target.bin");
}
