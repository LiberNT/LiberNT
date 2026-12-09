/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate secure stdio stream reopening
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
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

static void WriteTextFile(const char *Path, const char *Text)
{
    FILE *Stream = fopen(Path, "wb");
    if (Stream != NULL)
    {
        fputs(Text, Stream);
        fclose(Stream);
    }
}

static int FileIs(const char *Path, const char *Text)
{
    char Buffer[8] = { 0 };
    FILE *Stream = fopen(Path, "rb");
    size_t Count = 0;

    if (Stream == NULL)
        return 0;
    Count = fread(Buffer, 1, sizeof(Buffer), Stream);
    fclose(Stream);
    return Count == strlen(Text) && memcmp(Buffer, Text, Count) == 0;
}

START_TEST(stdio_reopen_secure)
{
    FILE *Stream;
    FILE *Result;
    errno_t Error;
    int SavedErrno;

    _unlink("stdio-reopen-s-a.bin");
    _unlink("stdio-reopen-s-b.bin");
    Stream = fopen("stdio-reopen-s-a.bin", "wb");
    ok(Stream != NULL, "failed to open the narrow reopen input\n");
    ok(fputc('a', Stream) == 'a', "failed to write the narrow reopen input\n");

    Result = NULL;
    errno = 7;
    Error = freopen_s(&Result, "stdio-reopen-s-b.bin", "wb", Stream);
    SavedErrno = errno;
    ok(Error == 0, "freopen_s error %d\n", Error);
    ok(Result == Stream, "freopen_s result %p stream %p\n", Result, Stream);
    ok(SavedErrno == 7, "freopen_s success errno %d\n", SavedErrno);
    ok(fputc('b', Result) == 'b', "failed to write the narrow reopen target\n");
    ok(fclose(Result) == 0, "failed to close the narrow reopen target\n");
    ok(FileIs("stdio-reopen-s-a.bin", "a"), "narrow reopen source bytes differ\n");
    ok(FileIs("stdio-reopen-s-b.bin", "b"), "narrow reopen target bytes differ\n");

    _unlink("stdio-wreopen-s-a.bin");
    _unlink("stdio-wreopen-s-b.bin");
    Stream = fopen("stdio-wreopen-s-a.bin", "wb");
    ok(Stream != NULL, "failed to open the wide reopen input\n");
    ok(fputc('w', Stream) == 'w', "failed to write the wide reopen input\n");

    Result = NULL;
    errno = 7;
    Error = _wfreopen_s(&Result, L"stdio-wreopen-s-b.bin", L"wb", Stream);
    SavedErrno = errno;
    ok(Error == 0, "_wfreopen_s error %d\n", Error);
    ok(Result == Stream, "_wfreopen_s result %p stream %p\n", Result, Stream);
    ok(SavedErrno == 7, "_wfreopen_s success errno %d\n", SavedErrno);
    ok(fputc('x', Result) == 'x', "failed to write the wide reopen target\n");
    ok(fclose(Result) == 0, "failed to close the wide reopen target\n");
    ok(FileIs("stdio-wreopen-s-a.bin", "w"), "wide reopen source bytes differ\n");
    ok(FileIs("stdio-wreopen-s-b.bin", "x"), "wide reopen target bytes differ\n");

    _set_invalid_parameter_handler(CountInvalidParameter);
    WriteTextFile("stdio-reopen-valid.bin", "v");
    Stream = fopen("stdio-reopen-valid.bin", "rb");
    ok(Stream != NULL, "failed to open the validation stream\n");

    Result = (FILE *)(uintptr_t)1;
    errno = 7;
    // cppcheck-suppress nullPointer
    Error = freopen_s(&Result, NULL, "rb", Stream);
    SavedErrno = errno;
    ok(Error == EBADF, "null-name freopen_s error %d\n", Error);
    ok(Result == NULL, "null-name freopen_s result %p\n", Result);
    ok(SavedErrno == EBADF, "null-name freopen_s errno %d\n", SavedErrno);
    ok(InvalidParameters == 0, "null-name handler count %u\n", InvalidParameters);

    Result = (FILE *)(uintptr_t)1;
    errno = 7;
    Error = freopen_s(&Result, "", "rb", Stream);
    SavedErrno = errno;
    ok(Error == EINVAL, "empty-name freopen_s error %d\n", Error);
    ok(Result == NULL, "empty-name freopen_s result %p\n", Result);
    ok(SavedErrno == EINVAL, "empty-name freopen_s errno %d\n", SavedErrno);
    ok(InvalidParameters == 0, "empty-name handler count %u\n", InvalidParameters);

    Result = (FILE *)(uintptr_t)1;
    errno = 7;
    // cppcheck-suppress nullPointer
    Error = freopen_s(&Result, "stdio-reopen-valid.bin", NULL, Stream);
    SavedErrno = errno;
    ok(Error == EINVAL, "null-mode freopen_s error %d\n", Error);
    ok(Result == NULL, "null-mode freopen_s result %p\n", Result);
    ok(SavedErrno == EINVAL, "null-mode freopen_s errno %d\n", SavedErrno);
    ok(InvalidParameters == 1, "null-mode handler count %u\n", InvalidParameters);

    ok(fclose(Stream) == 0, "validation stream did not remain open\n");

    Stream = fopen("stdio-reopen-valid.bin", "rb");
    ok(Stream != NULL, "failed to reopen the validation stream\n");
    Result = (FILE *)(uintptr_t)1;
    errno = 7;
    Error = freopen_s(&Result, "no-such-directory\\missing.bin", "rb", Stream);
    SavedErrno = errno;
    ok(Error == ENOENT, "missing-file freopen_s error %d\n", Error);
    ok(Result == NULL, "missing-file freopen_s result %p\n", Result);
    ok(SavedErrno == ENOENT, "missing-file freopen_s errno %d\n", SavedErrno);
    ok(InvalidParameters == 1, "missing-file handler count %u\n", InvalidParameters);

    errno = 7;
    // cppcheck-suppress nullPointer
    Error = freopen_s(NULL, "stdio-reopen-valid.bin", "rb", NULL);
    SavedErrno = errno;
    ok(Error == EINVAL, "null-result freopen_s error %d\n", Error);
    ok(SavedErrno == EINVAL, "null-result freopen_s errno %d\n", SavedErrno);
    ok(InvalidParameters == 2, "null-result handler count %u\n", InvalidParameters);

    _unlink("stdio-reopen-s-a.bin");
    _unlink("stdio-reopen-s-b.bin");
    _unlink("stdio-wreopen-s-a.bin");
    _unlink("stdio-wreopen-s-b.bin");
    _unlink("stdio-reopen-valid.bin");
}
