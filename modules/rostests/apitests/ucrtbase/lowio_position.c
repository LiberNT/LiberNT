/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test low-level descriptor positioning operations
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

enum InvalidDescriptorOperation
{
    InvalidFilelength,
    InvalidFilelength64,
    InvalidDup,
    InvalidEof
};

static void ExpectInvalidDescriptor(const char *Name, enum InvalidDescriptorOperation Operation, int Fd)
{
    long long Result;

    ResetState();
    if (Operation == InvalidFilelength)
        Result = _filelength(Fd);
    else if (Operation == InvalidFilelength64)
        Result = _filelengthi64(Fd);
    else if (Operation == InvalidEof)
        Result = _eof(Fd);
    else
        Result = _dup(Fd);
    ok(Result == -1 && errno == EBADF && DosError() == 0 && InvalidParameters == 1,
       "%s invalid descriptor failed\n", Name);
}

static void RunLowioPosition(void)
{
    static const unsigned char ModeBytes[] = { 'a', '\r', '\n', 'b', '\n' };
    const char *Path = "lp_position.tmp";
    const char *ModePath = "lp_position_mode.tmp";
    _invalid_parameter_handler OldHandler;
    int Fd;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);

    Fd = CreateFileWithBytes(Path, "abcdefghi", 9);
    if (Fd >= 0)
    {
        ok(_lseeki64(Fd, 2, SEEK_SET) == 2, "length initial seek failed\n");
        ResetState();
        ok(_filelength(Fd) == 9 && errno == 7 && DosError() == 8 && InvalidParameters == 0,
           "filelength failed\n");
        ResetState();
        ok(_tell(Fd) == 2 && errno == 7 && DosError() == 8, "filelength position restore failed\n");
        ResetState();
        ok(_filelengthi64(Fd) == 9 && errno == 7 && DosError() == 8 && InvalidParameters == 0,
           "filelengthi64 failed\n");
        ResetState();
        ok(_telli64(Fd) == 2 && errno == 7 && DosError() == 8, "filelengthi64 position restore failed\n");


        ResetState();
        ok(_lseek(Fd, 0, SEEK_SET) == 0 && errno == 7 && DosError() == 8, "seek set failed\n");
        ResetState();
        ok(_lseek(Fd, 2, SEEK_CUR) == 2 && errno == 7 && DosError() == 8, "seek current failed\n");
        ResetState();
        ok(_lseek(Fd, -1, SEEK_CUR) == 1 && errno == 7 && DosError() == 8, "seek current backward failed\n");
        ResetState();
        ok(_lseek(Fd, 0, SEEK_END) == 9 && errno == 7 && DosError() == 8, "seek end failed\n");
        ResetState();
        ok(_lseek(Fd, -2, SEEK_END) == 7 && errno == 7 && DosError() == 8, "seek end backward failed\n");
        ResetState();
        ok(_lseeki64(Fd, 3, SEEK_SET) == 3 && errno == 7 && DosError() == 8, "seek64 set failed\n");
        ResetState();
        ok(_lseeki64(Fd, 4, SEEK_CUR) == 7 && errno == 7 && DosError() == 8, "seek64 current failed\n");
        ResetState();
        ok(_lseeki64(Fd, -3, SEEK_END) == 6 && errno == 7 && DosError() == 8, "seek64 end backward failed\n");

        /* Large-position rows carried forward from the December position
         * branch: the 64-bit seek reaches 4 GiB, while the 32-bit seek at
         * that position fails EINVAL and leaves the position untouched. */
        ResetState();
        ok(_lseeki64(Fd, 0x100000000ll, SEEK_SET) == 0x100000000ll && errno == 7 && DosError() == 8,
           "large seek64 failed\n");
        ResetState();
        ok(_telli64(Fd) == 0x100000000ll && errno == 7 && DosError() == 8, "large tell64 failed\n");
        ResetState();
        ok(_lseek(Fd, 0, SEEK_CUR) == -1 && errno == EINVAL && DosError() == 8 && InvalidParameters == 0,
           "32-bit seek at large position failed\n");
        ResetState();
        ok(_telli64(Fd) == 0x100000000ll && errno == 7 && DosError() == 8,
           "position after failed 32-bit seek failed\n");
        ok(_lseeki64(Fd, 0, SEEK_SET) == 0, "large position restore failed\n");

        ok(_lseeki64(Fd, 2, SEEK_SET) == 2, "error initial seek failed\n");
        ResetState();
        ok(_lseek(Fd, -1, SEEK_SET) == -1 && errno == EINVAL && DosError() == ERROR_NEGATIVE_SEEK &&
           InvalidParameters == 0, "negative seek failed\n");
        ResetState();
        ok(_lseeki64(Fd, 0, SEEK_CUR) == 2 && errno == 7 && DosError() == 8,
           "negative seek position failed\n");
        ResetState();
        ok(_lseek(Fd, 0, 99) == -1 && errno == EINVAL && DosError() == ERROR_INVALID_PARAMETER &&
           InvalidParameters == 0, "bad origin seek failed\n");
        ResetState();
        ok(_lseeki64(Fd, 0, SEEK_CUR) == 2 && errno == 7 && DosError() == 8,
           "bad origin position failed\n");

        ExpectInvalidDescriptor("filelength", InvalidFilelength, -1);
        ExpectInvalidDescriptor("filelengthi64", InvalidFilelength64, -1);
        ExpectInvalidDescriptor("dup", InvalidDup, -1);
        ExpectInvalidDescriptor("eof", InvalidEof, -1);

        ok(_lseeki64(Fd, 4, SEEK_SET) == 4, "dup initial seek failed\n");
        ResetState();
        int Fd2 = _dup(Fd);
        ok(Fd2 >= 0 && errno == 7 && DosError() == 8 && InvalidParameters == 0, "dup failed\n");
        if (Fd2 >= 0)
        {
            ResetState();
            ok(_telli64(Fd2) == 4 && errno == 7 && DosError() == 8, "duplicate position failed\n");
            ResetState();
            ok(_write(Fd2, "Z", 1) == 1 && errno == 7 && DosError() == 8, "duplicate write failed\n");
            ResetState();
            ok(_telli64(Fd) == 5 && errno == 7 && DosError() == 8, "shared duplicate position failed\n");
            ok(_close(Fd2) == 0, "duplicate close failed\n");

            ResetState();
            int Fd3 = _dup(Fd);
            ok(Fd3 == Fd2 && errno == 7 && DosError() == 8 && InvalidParameters == 0,
               "duplicate lowest descriptor reuse failed\n");
            if (Fd3 >= 0)
                ok(_close(Fd3) == 0, "reused duplicate close failed\n");
        }
        ok(_close(Fd) == 0, "position file close failed\n");
    }
    DeleteFileA(Path);

    Fd = CreateFileWithBytes(ModePath, "", 0);
    if (Fd >= 0)
    {
        ResetState();
        ok(_setmode(Fd, _O_TEXT) == _O_BINARY && errno == 7 && DosError() == 8 &&
           InvalidParameters == 0, "setmode text failed\n");
        ResetState();
        ok(_write(Fd, "a\n", 2) == 2 && errno == 7 && DosError() == 8, "text write failed\n");
        ResetState();
        ok(_setmode(Fd, _O_BINARY) == _O_TEXT && errno == 7 && DosError() == 8 &&
           InvalidParameters == 0, "setmode binary failed\n");
        ResetState();
        ok(_write(Fd, "b\n", 2) == 2 && errno == 7 && DosError() == 8, "binary write failed\n");
        ok(_close(Fd) == 0, "mode file close failed\n");
        ok(FileBytesEqual(ModePath, ModeBytes, sizeof(ModeBytes)), "setmode translated bytes failed\n");
    }
    DeleteFileA(ModePath);

    Fd = CreateFileWithBytes(ModePath, "", 0);
    if (Fd >= 0)
    {
        ResetState();
        ok(_setmode(Fd, 0) == -1 && errno == EINVAL && DosError() == 8 && InvalidParameters == 1,
           "setmode invalid mode failed\n");
        ResetState();
        ok(_setmode(Fd, -1) == -1 && errno == EINVAL && DosError() == 8 && InvalidParameters == 1,
           "setmode negative mode failed\n");
        ResetState();
        ok(_setmode(-1, _O_BINARY) == -1 && errno == EBADF && DosError() == 8 && InvalidParameters == 1,
           "setmode invalid descriptor failed\n");
        ResetState();
        ok(_setmode(Fd, _O_TEXT) == _O_BINARY && errno == 7 && DosError() == 8 &&
           InvalidParameters == 0, "setmode unchanged after invalid mode failed\n");
        ok(_close(Fd) == 0, "invalid mode file close failed\n");
    }
    DeleteFileA(ModePath);

    /* Read-only and post-write length rows carried forward from the
     * December transfer branch: _filelength tracks the size after a write
     * and answers on a descriptor without write access. */
    Fd = CreateFileWithBytes(ModePath, "abcdefghi", 9);
    if (Fd >= 0)
    {
        ok(_lseeki64(Fd, 0, SEEK_END) == 9, "length end seek failed\n");
        ResetState();
        ok(_write(Fd, "j", 1) == 1 && errno == 7 && DosError() == 8, "length write failed\n");
        ResetState();
        ok(_filelength(Fd) == 10 && errno == 7 && DosError() == 8 && InvalidParameters == 0,
           "filelength after write failed\n");
        ok(_close(Fd) == 0, "length file close failed\n");

        Fd = _open(ModePath, _O_RDONLY | _O_BINARY);
        ok(Fd >= 0, "read-only length open failed with errno %d\n", errno);
        if (Fd >= 0)
        {
            ResetState();
            ok(_filelength(Fd) == 10 && errno == 7 && DosError() == 8 && InvalidParameters == 0,
               "filelength on read-only descriptor failed\n");
            ok(_close(Fd) == 0, "read-only length close failed\n");
        }
    }
    DeleteFileA(ModePath);

    /* Wide-text transition carried forward from the December mode-commit
     * branch: from text mode, _setmode(_O_WTEXT) succeeds and reads back
     * _O_TEXT as the previous mode. */
    Fd = CreateFileWithBytes(ModePath, "", 0);
    if (Fd >= 0)
    {
        ResetState();
        ok(_setmode(Fd, _O_TEXT) == _O_BINARY && errno == 7 && DosError() == 8 &&
           InvalidParameters == 0, "wtext initial setmode failed\n");
        ResetState();
        ok(_setmode(Fd, _O_WTEXT) == _O_TEXT && errno == 7 && DosError() == 8 &&
           InvalidParameters == 0, "wtext transition failed\n");
        ok(_close(Fd) == 0, "wtext file close failed\n");
    }
    DeleteFileA(ModePath);

    _set_invalid_parameter_handler(OldHandler);
}

START_TEST(lowio_position)
{
    char OriginalDirectory[MAX_PATH];
    _invalid_parameter_handler OldHandler;

    if (!StartLowioWorkDir(OriginalDirectory, ARRAYSIZE(OriginalDirectory)))
    {
        ok(0, "failed to create the lowio test directory\n");
        return;
    }
    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    RunLowioPosition();
    _set_invalid_parameter_handler(OldHandler);
    EndLowioWorkDir(OriginalDirectory);
}
