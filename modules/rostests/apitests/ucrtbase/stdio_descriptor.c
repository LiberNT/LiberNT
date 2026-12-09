/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate descriptor-backed stdio streams
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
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

START_TEST(stdio_descriptor)
{
    FILE *Stream;
    int Fd;
    int Result;
    int Error;

    _unlink("stdio-fdopen-read.bin");
    Fd = _open("stdio-fdopen-read.bin", _O_RDWR | _O_CREAT | _O_TRUNC | _O_BINARY, 0666);
    ok(Fd >= 0, "failed to open the narrow descriptor input\n");
    ok(_write(Fd, "abc", 3) == 3, "failed to write the narrow descriptor input\n");
    ok(_lseek(Fd, 0, SEEK_SET) == 0, "failed to rewind the narrow descriptor input\n");

    errno = 7;
    Stream = _fdopen(Fd, "rb");
    Error = errno;
    ok(Stream != NULL, "_fdopen returned null\n");
    ok(Error == 7, "_fdopen success errno %d\n", Error);
    if (Stream != NULL)
    {
        ok(_fileno(Stream) == Fd, "_fileno returned %d, expected %d\n", _fileno(Stream), Fd);
        ok(fgetc(Stream) == 'a', "first fdopen byte differs\n");
        ok(fgetc(Stream) == 'b', "second fdopen byte differs\n");
        ok(fgetc(Stream) == 'c', "third fdopen byte differs\n");
        ok(fgetc(Stream) == EOF, "fdopen EOF result differs\n");
        ok(fclose(Stream) == 0, "fdopen close failed\n");
    }

    _set_invalid_parameter_handler(CountInvalidParameter);
    errno = 7;
    Result = _close(Fd);
    Error = errno;
    ok(Result == -1, "closing an fdopen-owned descriptor returned %d\n", Result);
    ok(Error == EBADF, "closing an fdopen-owned descriptor errno %d\n", Error);
    ok(InvalidParameters == 1, "closed-descriptor handler count %u\n", InvalidParameters);

    _unlink("stdio-wfdopen-write.bin");
    Fd = _open("stdio-wfdopen-write.bin", _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, 0666);
    ok(Fd >= 0, "failed to open the wide descriptor output\n");
    errno = 7;
    Stream = _wfdopen(Fd, L"wb");
    Error = errno;
    ok(Stream != NULL, "_wfdopen returned null\n");
    ok(Error == 7, "_wfdopen success errno %d\n", Error);
    if (Stream != NULL)
    {
        ok(_fileno(Stream) == Fd, "wide _fileno returned %d, expected %d\n", _fileno(Stream), Fd);
        ok(fputc('x', Stream) == 'x', "wide descriptor write result differs\n");
        ok(fclose(Stream) == 0, "wide descriptor close failed\n");
    }
    Fd = _open("stdio-wfdopen-write.bin", _O_RDONLY | _O_BINARY);
    if (Fd >= 0)
    {
        char Byte = 0;
        ok(_read(Fd, &Byte, 1) == 1 && Byte == 'x', "wide descriptor file bytes differ\n");
        _close(Fd);
    }

    errno = 7;
    // cppcheck-suppress nullPointer
    Stream = _fdopen(-1, NULL);
    Error = errno;
    ok(Stream == NULL, "null-mode _fdopen returned %p\n", Stream);
    ok(Error == EINVAL, "null-mode _fdopen errno %d\n", Error);
    ok(InvalidParameters == 2, "null-mode handler count %u\n", InvalidParameters);

    errno = 7;
    Stream = _fdopen(-1, "rb");
    Error = errno;
    ok(Stream == NULL, "bad-descriptor _fdopen returned %p\n", Stream);
    ok(Error == EBADF, "bad-descriptor _fdopen errno %d\n", Error);
    ok(InvalidParameters == 3, "bad-descriptor handler count %u\n", InvalidParameters);

    errno = 7;
    // cppcheck-suppress nullPointer
    Result = _fileno(NULL);
    Error = errno;
    ok(Result == -1, "null _fileno result %d\n", Result);
    ok(Error == EINVAL, "null _fileno errno %d\n", Error);
    ok(InvalidParameters == 4, "null _fileno handler count %u\n", InvalidParameters);

    _unlink("stdio-fdopen-read.bin");
    _unlink("stdio-wfdopen-write.bin");
}
