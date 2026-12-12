/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test low-level file input
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include "lowio_testlib.h"
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>

static const unsigned char MixedInput[] = { 'a', '\r', '\n', 'b', '\r', 'c', '\n', '\032', 'z' };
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
}

static void CreateInput(const char *Path)
{
    HANDLE File;
    DWORD Written = 0;

    DeleteFileA(Path);
    File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != LongToHandle(-1), "input file creation failed\n");
    if (File == LongToHandle(-1))
        return;
    ok(WriteFile(File, MixedInput, sizeof(MixedInput), &Written, NULL) && Written == sizeof(MixedInput),
       "input file write failed\n");
    CloseHandle(File);
}

static void RunReadMode(int Flags, unsigned Count, const unsigned char *Expected,
                        size_t ExpectedCount, const char *Name)
{
    const char *Path = Flags & _O_TEXT ? "lr_read_text.tmp" : "lr_read_binary.tmp";
    unsigned char Buffer[32];
    int Fd;
    int Result;

    CreateInput(Path);
    Fd = _open(Path, Flags | _O_RDONLY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "%s open failed\n", Name);
    if (Fd < 0)
    {
        DeleteFileA(Path);
        return;
    }

    memset(Buffer, 0xa5, sizeof(Buffer));
    ResetState();
    Result = _read(Fd, Buffer, Count);
    ok(Result == (int)ExpectedCount && errno == 7 && DosError() == 8,
       "%s read result failed\n", Name);
    ok(Result >= 0 && memcmp(Buffer, Expected, ExpectedCount) == 0, "%s read bytes failed\n", Name);
    ok(_close(Fd) == 0, "%s close failed\n", Name);
    DeleteFileA(Path);
}

static void RunLowioRead(void)
{
    static const unsigned char TextOutput[] = { 'a', '\n', 'b', '\r', 'c', '\n' };
    static const unsigned char ShortOutput[] = { 'a', '\n', 'b' };
    const char *Path = "lr_read_valid.tmp";
    int Fd;

    RunReadMode(_O_BINARY, sizeof(MixedInput), MixedInput, sizeof(MixedInput), "binary");
    RunReadMode(_O_TEXT, sizeof(MixedInput), TextOutput, sizeof(TextOutput), "text");
    RunReadMode(_O_TEXT, 4, ShortOutput, sizeof(ShortOutput), "text-short");

    CreateInput(Path);
    Fd = _open(Path, _O_WRONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "write-only open failed\n");
    if (Fd >= 0)
    {
        ResetState();
        char Buffer[8];
        int Result = _read(Fd, Buffer, 1);
        ok(Result == -1 && errno == EBADF && DosError() == ERROR_ACCESS_DENIED,
           "write-only read failed\n");
        ok(_close(Fd) == 0, "write-only close failed\n");
    }
    DeleteFileA(Path);
}

START_TEST(lowio_read)
{
    char OriginalDirectory[MAX_PATH];

    if (!StartLowioWorkDir(OriginalDirectory, ARRAYSIZE(OriginalDirectory)))
    {
        ok(0, "failed to create the lowio test directory\n");
        return;
    }
    RunLowioRead();
    EndLowioWorkDir(OriginalDirectory);
}
