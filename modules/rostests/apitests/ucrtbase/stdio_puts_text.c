/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate stdout line text translation and validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <wchar.h>

typedef struct
{
    int Saved;
    int Capture;
    int Setup;
} OUTPUT_REDIRECT;

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static OUTPUT_REDIRECT BeginOutput(const char *Path, int TextMode)
{
    OUTPUT_REDIRECT Redirect = { -1, -1, 0 };
    int Mode = _O_WRONLY | _O_CREAT | _O_TRUNC | (TextMode ? _O_TEXT : _O_BINARY);

    _unlink(Path);
    Redirect.Capture = _open(Path, Mode, 0666);
    if (Redirect.Capture >= 0 && fflush(stdout) == 0)
    {
        Redirect.Saved = _dup(_fileno(stdout));
        if (Redirect.Saved >= 0 && _dup2(Redirect.Capture, _fileno(stdout)) == 0)
        {
            _close(Redirect.Capture);
            Redirect.Capture = -1;
            Redirect.Setup = 1;
        }
    }
    return Redirect;
}

static void EndOutput(const char *Path, OUTPUT_REDIRECT *Redirect)
{
    fflush(stdout);
    if (Redirect->Saved >= 0)
    {
        _dup2(Redirect->Saved, _fileno(stdout));
        _close(Redirect->Saved);
    }
    clearerr(stdout);
    if (Redirect->Capture >= 0)
        _close(Redirect->Capture);
    (void)Path;
}

static int ReadCaptured(const char *Path, unsigned char *Output, size_t Capacity)
{
    int Fd = _open(Path, _O_RDONLY | _O_BINARY);
    int Count = -1;

    if (Fd >= 0)
    {
        Count = _read(Fd, Output, (unsigned int)Capacity);
        _close(Fd);
    }
    _unlink(Path);
    return Count;
}

START_TEST(stdio_puts_text)
{
    static const unsigned char ExpectedText[] = { 'a', '\r', '\n', 'b', '\r', '\n' };
    OUTPUT_REDIRECT Redirect;
    unsigned char Output[64] = { 1 };
    int Result;
    int Error;
    int Count;

    Redirect = BeginOutput("ucrtbase-puts-text.bin", 1);
    errno = 7;
    Result = puts("a\nb");
    Error = errno;
    EndOutput("ucrtbase-puts-text.bin", &Redirect);
    Count = ReadCaptured("ucrtbase-puts-text.bin", Output, sizeof(Output));
    ok(Redirect.Setup == 1, "text narrow output setup failed\n");
    ok(Count == sizeof(ExpectedText), "text narrow count %d expected %u\n", Count, (unsigned)sizeof(ExpectedText));
    if (Count == sizeof(ExpectedText))
        ok(memcmp(Output, ExpectedText, sizeof(ExpectedText)) == 0, "text narrow bytes differ\n");
    ok(Result == 0, "text narrow result %d\n", Result);
    ok(Error == 7, "text narrow errno %d\n", Error);

    memset(Output, 1, sizeof(Output));
    Redirect = BeginOutput("ucrtbase-putws-text.bin", 1);
    errno = 7;
    Result = _putws(L"a\nb");
    Error = errno;
    EndOutput("ucrtbase-putws-text.bin", &Redirect);
    Count = ReadCaptured("ucrtbase-putws-text.bin", Output, sizeof(Output));
    ok(Redirect.Setup == 1, "text wide output setup failed\n");
    ok(Count == sizeof(ExpectedText), "text wide count %d expected %u\n", Count, (unsigned)sizeof(ExpectedText));
    if (Count == sizeof(ExpectedText))
        ok(memcmp(Output, ExpectedText, sizeof(ExpectedText)) == 0, "text wide bytes differ\n");
    ok(Result == 0, "text wide result %d\n", Result);
    ok(Error == 7, "text wide errno %d\n", Error);

    _set_invalid_parameter_handler(CountInvalidParameter);
    errno = 7;
    // cppcheck-suppress nullPointer
    Result = puts(NULL);
    Error = errno;
    ok(Result == EOF, "null puts result %d expected EOF\n", Result);
    ok(Error == EINVAL, "null puts errno %d\n", Error);
    ok(InvalidParameters == 1, "null puts handlers %u\n", InvalidParameters);

    errno = 7;
    // cppcheck-suppress nullPointer
    Result = _putws(NULL);
    Error = errno;
    ok(Result == (int)WEOF, "null _putws result %d expected WEOF\n", Result);
    ok(Error == EINVAL, "null _putws errno %d\n", Error);
    ok(InvalidParameters == 2, "null _putws handlers %u\n", InvalidParameters);
}
