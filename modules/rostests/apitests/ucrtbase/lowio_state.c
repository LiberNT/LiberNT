/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test low-level descriptor state operations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include "lowio_testlib.h"
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <sys/stat.h>

static unsigned int InvalidParameters;

static void CountInvalidParameter(const wchar_t *Expression,
                                  const wchar_t *Function,
                                  const wchar_t *File,
                                  unsigned int Line,
                                  uintptr_t Reserved)
{
    InvalidParameters++;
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

static void RunLowioState(void)
{
    const char *Path = "ls_state.tmp";
    const char *OtherPath = "ls_state_other.tmp";
    char Buffer[8];
    int Fd;
    int Fd2;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);

    Fd = CreateFileWithBytes(Path, "abcd", 4);
    if (Fd < 0)
        return;

    ok(_lseeki64(Fd, 0, SEEK_END) == 4, "initial end seek failed\n");

    ResetState();
    ok(_tell(Fd) == 4 && errno == 7 && DosError() == 8, "tell at end failed\n");
    ResetState();
    ok(_telli64(Fd) == 4 && errno == 7 && DosError() == 8, "telli64 at end failed\n");
    ResetState();
    ok(_eof(Fd) == 1 && errno == 7 && DosError() == 8, "eof at end failed\n");
    ResetState();
    ok(_isatty(Fd) == 0 && errno == 7 && DosError() == 8, "isatty file failed\n");
    ResetState();
    ok(_commit(Fd) == 0 && errno == 7 && DosError() == 8, "commit file failed\n");

    ok(_lseeki64(Fd, 2, SEEK_SET) == 2, "middle seek failed\n");
    ResetState();
    ok(_eof(Fd) == 0 && errno == 7 && DosError() == 8, "eof in middle failed\n");
    ResetState();
    ok(_tell(Fd) == 2 && errno == 7 && DosError() == 8, "eof position restore failed\n");

    memset(Buffer, 0, sizeof(Buffer));
    ok(_lseeki64(Fd, 3, SEEK_SET) == 3, "tail seek failed\n");
    ResetState();
    ok(_read(Fd, Buffer, 2) == 1 && errno == 7 && DosError() == 8, "tail read failed\n");
    ok(Buffer[0] == 'd' && Buffer[1] == 0, "tail read bytes failed\n");
    ResetState();
    ok(_tell(Fd) == 4 && errno == 7 && DosError() == 8, "tail position failed\n");
    ResetState();
    ok(_eof(Fd) == 1 && errno == 7 && DosError() == 8, "eof after tail read failed\n");

    ResetState();
    ok(_dup2(Fd, Fd) == 0 && errno == 7 && DosError() == 8, "dup2 same descriptor failed\n");

    Fd2 = CreateFileWithBytes(OtherPath, "x", 1);
    ok(Fd2 >= 0, "dup target create failed\n");
    if (Fd2 >= 0)
    {
        ResetState();
        ok(_dup2(Fd, Fd2) == 0 && errno == 7 && DosError() == 8, "dup2 replacement failed\n");

        ResetState();
        ok(_tell(Fd2) == 4 && errno == 7 && DosError() == 8, "duplicate position failed\n");
        ResetState();
        ok(_write(Fd2, "Z", 1) == 1 && errno == 7 && DosError() == 8, "duplicate write failed\n");
        ResetState();
        ok(_tell(Fd) == 5 && errno == 7 && DosError() == 8, "shared position failed\n");

        ok(_close(Fd) == 0, "original close failed\n");
        ok(_lseeki64(Fd2, 0, SEEK_SET) == 0, "duplicate seek failed\n");
        memset(Buffer, 0, sizeof(Buffer));
        ResetState();
        ok(_read(Fd2, Buffer, 5) == 5 && errno == 7 && DosError() == 8, "duplicate read failed\n");
        ok(memcmp(Buffer, "abcdZ", 5) == 0, "duplicate bytes failed\n");
        ok(_close(Fd2) == 0, "duplicate close failed\n");
    }
    else
    {
        ok(_close(Fd) == 0, "original cleanup close failed\n");
    }

    /* Commit fault rows carried forward from the December transfer and
     * mode/commit branches: a closed descriptor reports EBADF through the
     * invalid-parameter path, while a read-only descriptor fails with
     * ERROR_ACCESS_DENIED in doserrno and no invalid-parameter call. */
    Fd2 = CreateFileWithBytes(OtherPath, "y", 1);
    if (Fd2 >= 0)
    {
        ok(_close(Fd2) == 0, "commit fault seed close failed\n");
        ResetState();
        ok(_commit(Fd2) == -1 && errno == EBADF && DosError() == 8 && InvalidParameters == 1,
           "commit on closed descriptor failed\n");

        Fd2 = _open(OtherPath, _O_RDONLY | _O_BINARY);
        if (Fd2 >= 0)
        {
            ResetState();
            ok(_commit(Fd2) == -1 && errno == EBADF && DosError() == 5 && InvalidParameters == 0,
               "commit on read-only descriptor failed\n");
            ok(_close(Fd2) == 0, "commit read-only close failed\n");
        }
        else
        {
            ok(0, "commit read-only open failed with errno %d\n", errno);
        }
    }

    DeleteFileA(Path);
    DeleteFileA(OtherPath);

    _set_invalid_parameter_handler(OldHandler);
}

START_TEST(lowio_state)
{
    char OriginalDirectory[MAX_PATH];

    if (!StartLowioWorkDir(OriginalDirectory, ARRAYSIZE(OriginalDirectory)))
    {
        ok(0, "failed to create the lowio test directory\n");
        return;
    }
    RunLowioState();
    EndLowioWorkDir(OriginalDirectory);
}
