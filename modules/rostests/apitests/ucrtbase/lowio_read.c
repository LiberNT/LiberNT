/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test low-level file input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <sys/stat.h>

static const unsigned char MixedInput[] = { 'a', '\r', '\n', 'b', '\r', 'c', '\n', '\032', 'z' };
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

static void Lowio_readBody(void)
{
    static const unsigned char TextOutput[] = { 'a', '\n', 'b', '\r', 'c', '\n' };
    static const unsigned char ShortOutput[] = { 'a', '\n', 'b' };
    const char *Path = "lr_read_valid.tmp";
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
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

    /* Fault rows carried forward from the December transfer branch. */
    CreateInput(Path);
    Fd = _open(Path, _O_RDONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "fault open failed\n");
    if (Fd >= 0)
    {
        unsigned char Buffer[16];
        int Result;

        ResetState();
        Result = _read(Fd, NULL, 0);
        ok(Result == 0 && errno == 7 && DosError() == 8, "zero-length null read failed\n");
        ResetState();
        Result = _read(Fd, NULL, 1);
        ok(Result == -1 && errno == EINVAL && DosError() == 0 && InvalidParameters == 1,
           "null buffer read failed\n");
        ResetState();
        Result = _read(Fd, Buffer, 0x80000000u);
        ok(Result == -1 && errno == EINVAL && DosError() == 0 && InvalidParameters == 1,
           "oversize read failed\n");

        /* End-of-file rows carried forward from the December transfer
         * branch: a read at the end returns zero, leaves the buffer
         * untouched, and sets the eof state. */
        ok(_lseek(Fd, 0, SEEK_END) >= 0, "end seek failed\n");
        memset(Buffer, 0xcc, sizeof(Buffer));
        ResetState();
        Result = _read(Fd, Buffer, 4);
        ok(Result == 0 && errno == 7 && DosError() == 8, "read at end failed\n");
        ok(Buffer[0] == 0xcc && Buffer[1] == 0xcc, "read at end bytes failed\n");
        ResetState();
        ok(_eof(Fd) != 0 && errno == 7 && DosError() == 8, "eof after end read failed\n");
        ok(_close(Fd) == 0, "fault close failed\n");

        /* Closed and out-of-range descriptor rows. */
        ResetState();
        Result = _read(Fd, Buffer, 1);
        ok(Result == -1 && errno == EBADF && DosError() == 0 && InvalidParameters == 1,
           "closed read failed\n");
        ResetState();
        Result = _read(0x40000000, Buffer, 1);
        ok(Result == -1 && errno == EBADF && DosError() == 0 && InvalidParameters == 1,
           "high descriptor read failed\n");
    }
    DeleteFileA(Path);
    _set_invalid_parameter_handler(OldHandler);
}

static void RunInPrivateDirectory(void (*Body)(void), const char *Tag)
{
    char Original[MAX_PATH];
    char Temp[MAX_PATH];
    char Work[MAX_PATH];
    DWORD Length;
    unsigned int Attempt;

    Length = GetCurrentDirectoryA(ARRAY_SIZE(Original), Original);
    ok(Length && Length < ARRAY_SIZE(Original), "Cannot save working directory\n");
    if (!Length || Length >= ARRAY_SIZE(Original))
        return;
    Length = GetTempPathA(ARRAY_SIZE(Temp), Temp);
    ok(Length && Length + 30 < sizeof(Temp), "Invalid temp path length %lu\n", Length);
    if (!Length || Length + 30 >= sizeof(Temp))
        return;
    for (Attempt = 0; ; ++Attempt)
    {
        snprintf(Work, sizeof(Work), "%s%s-%lx-%u", Temp, Tag, GetCurrentProcessId(), Attempt);
        if (CreateDirectoryA(Work, NULL))
            break;
        if (GetLastError() != ERROR_ALREADY_EXISTS || Attempt == 255)
        {
            ok(0, "Cannot create a private test directory, error %lu\n", GetLastError());
            return;
        }
    }
    if (!SetCurrentDirectoryA(Work))
    {
        ok(0, "Cannot enter private test directory, error %lu\n", GetLastError());
    }
    else
    {
        Body();
        ok(SetCurrentDirectoryA(Original), "Cannot restore working directory, error %lu\n",
           GetLastError());
    }
    ok(RemoveDirectoryA(Work), "Private test directory still contains files, error %lu\n",
       GetLastError());
}

START_TEST(lowio_read)
{
    RunInPrivateDirectory(Lowio_readBody, "lowioread");
}
