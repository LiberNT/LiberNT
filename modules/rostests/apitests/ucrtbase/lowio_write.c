/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test low-level file output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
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

static void RunWriteMode(int Flags, const unsigned char *Expected, size_t ExpectedCount, const char *Name)
{
    const char *Path = Flags & _O_TEXT ? "lw_write_text.tmp" : "lw_write_binary.tmp";
    int Fd;
    int Result;

    DeleteFileA(Path);
    Fd = _open(Path, Flags | _O_CREAT | _O_TRUNC | _O_WRONLY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "%s open failed\n", Name);
    if (Fd < 0)
        return;

    ResetState();
    Result = _write(Fd, "a\n", 2);
    ok(Result == 2 && errno == 7 && DosError() == 8,
       "%s write failed\n", Name);
    ok(_close(Fd) == 0, "%s close failed\n", Name);
    ok(FileBytesEqual(Path, Expected, ExpectedCount), "%s file bytes failed\n", Name);
    DeleteFileA(Path);
}

static void Lowio_writeBody(void)
{
    static const unsigned char BinaryBytes[] = { 'a', '\n' };
    static const unsigned char TextBytes[] = { 'a', '\r', '\n' };
    const char *Path = "lw_write_valid.tmp";
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    int Fd;

    RunWriteMode(_O_BINARY, BinaryBytes, sizeof(BinaryBytes), "binary");
    RunWriteMode(_O_TEXT, TextBytes, sizeof(TextBytes), "text");

    DeleteFileA(Path);
    Fd = _open(Path, _O_BINARY | _O_CREAT | _O_TRUNC | _O_WRONLY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "write-only create failed\n");
    if (Fd >= 0)
        ok(_close(Fd) == 0, "write-only create close failed\n");

    Fd = _open(Path, _O_RDONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "read-only open failed\n");
    if (Fd >= 0)
    {
        errno = 7;
        _set_doserrno(8);
        int Result = _write(Fd, "x", 1);
        ok(Result == -1 && errno == EBADF && DosError() == ERROR_ACCESS_DENIED,
           "read-only write failed\n");
        ok(_close(Fd) == 0, "read-only close failed\n");
    }
    DeleteFileA(Path);

    /* Fault rows carried forward from the December transfer branch. */
    DeleteFileA(Path);
    Fd = _open(Path, _O_BINARY | _O_CREAT | _O_TRUNC | _O_RDWR, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "fault open failed\n");
    if (Fd >= 0)
    {
        int Result;

        ResetState();
        Result = _write(Fd, NULL, 0);
        ok(Result == 0 && errno == 7 && DosError() == 8, "zero-length null write failed\n");
        ResetState();
        Result = _write(Fd, NULL, 1);
        ok(Result == -1 && errno == EINVAL && DosError() == 0 && InvalidParameters == 1,
           "null buffer write failed\n");
        ok(_close(Fd) == 0, "fault close failed\n");

        /* Closed-descriptor row carried forward from the December
         * transfer branch. */
        ResetState();
        Result = _write(Fd, "x", 1);
        ok(Result == -1 && errno == EBADF && DosError() == 0 && InvalidParameters == 1,
           "closed write failed\n");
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

START_TEST(lowio_write)
{
    RunInPrivateDirectory(Lowio_writeBody, "lowiowrite");
}
