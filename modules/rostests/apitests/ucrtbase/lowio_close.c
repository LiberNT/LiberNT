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
#include "lowio_dup_testlib.h"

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
    char Path[64];
    int Fd;
    int Duplicate;
    int FdOpen = 0;
    int DuplicateOpen = 0;
    int CloseResult;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    Fd = CreateLowioDupDataFile("close", "close", Path, sizeof(Path));
    ok(Fd >= 0, "fixture creation failed with errno %d\n", errno);
    if (Fd < 0)
    {
        _set_thread_local_invalid_parameter_handler(OldHandler);
        return;
    }
    FdOpen = 1;

    InvalidParameters = 0;
    errno = 7;
    _doserrno = 0;
    CloseResult = _close(Fd);
    ok(CloseResult == 0, "valid close failed\n");
    ok(errno == 7, "valid close errno %d\n", errno);
    ok(_doserrno == 0, "valid close doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "valid close handlers %u\n", InvalidParameters);
    if (CloseResult == 0)
        FdOpen = 0;

    if (!FdOpen)
        CheckCloseFailure("close-again", Fd);
    CheckCloseFailure("negative", -1);
    CheckCloseFailure("huge", 99999);

    if (!FdOpen)
    {
        Fd = OpenLowioDupDataFile(Path, "close");
        ok(Fd >= 0, "reopen failed\n");
        if (Fd >= 0)
        {
            FdOpen = 1;
            Duplicate = _dup(Fd);
            ok(Duplicate >= 0, "duplicate failed\n");
            if (Duplicate >= 0)
            {
                int SourceClose;
                int RewindResult;
                int DuplicateClose;

                DuplicateOpen = 1;
                errno = 7;
                SourceClose = _close(Fd);
                ok(SourceClose == 0, "source close failed\n");
                ok(errno == 7, "source close errno %d\n", errno);
                if (SourceClose == 0)
                    FdOpen = 0;
                ok(_tell(Duplicate) == 0, "duplicate position after close %ld\n", _tell(Duplicate));
                RewindResult = (int)_lseek(Duplicate, 0, SEEK_SET);
                ok(RewindResult == 0, "duplicate seek after close failed\n");
                if (RewindResult == 0)
                {
                    char Buffer[8];

                    memset(Buffer, 0, sizeof(Buffer));
                    ok(_read(Duplicate, Buffer, 5) == 5, "duplicate read after close failed\n");
                    ok(memcmp(Buffer, "close", 5) == 0, "duplicate content mismatch\n");
                }
                DuplicateClose = _close(Duplicate);
                ok(DuplicateClose == 0, "duplicate close failed\n");
                if (DuplicateClose == 0)
                    DuplicateOpen = 0;
            }
        }
    }

    if (DuplicateOpen)
        _close(Duplicate);
    if (FdOpen)
        _close(Fd);
    _unlink(Path);
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
