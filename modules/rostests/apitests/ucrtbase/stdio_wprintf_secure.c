/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate secure wide formatted stdout writes
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdarg.h>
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

static int __cdecl CallVWprintfS(const wchar_t *Format, ...)
{
    va_list Arguments;
    int Result;

    va_start(Arguments, Format);
    Result = vwprintf_s(Format, Arguments);
    va_end(Arguments);
    return Result;
}

static OUTPUT_REDIRECT BeginOutput(const char *Path)
{
    OUTPUT_REDIRECT Redirect = { -1, -1, 0 };
    int Mode = _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY;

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

static void EndOutput(OUTPUT_REDIRECT *Redirect)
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

static size_t WideBytes(wchar_t const *Text, unsigned char *Output)
{
    size_t Count = 0;

    while (*Text)
    {
        Output[Count++] = (unsigned char)*Text;
        Output[Count++] = (unsigned char)(*Text >> 8);
        ++Text;
    }
    return Count;
}

START_TEST(stdio_wprintf_secure)
{
    OUTPUT_REDIRECT Redirect;
    unsigned char Output[128] = { 1 };
    unsigned char Expected[128];
    size_t ExpectedCount = 0;
    int Results[2] = { -99, -99 };
    int Errnos[2] = { -99, -99 };
    int InvalidResults[2] = { 99, 99 };
    int InvalidErrnos[2] = { -99, -99 };
    int Count;

    ExpectedCount += WideBytes(L"abc|-12", Expected + ExpectedCount);
    ExpectedCount += WideBytes(L"-0007|abc", Expected + ExpectedCount);

    Redirect = BeginOutput("ucrtbase-wprintf-s.bin");
    errno = 7;
    Results[0] = wprintf_s(L"%ls|%d", L"abc", -12);
    Errnos[0] = errno;
    errno = 7;
    Results[1] = CallVWprintfS(L"%05d|%.3ls", -7, L"abcdef");
    Errnos[1] = errno;
    EndOutput(&Redirect);
    Count = ReadCaptured("ucrtbase-wprintf-s.bin", Output, sizeof(Output));

    ok(Redirect.Setup == 1, "secure wide output setup failed\n");
    ok(Count == (int)ExpectedCount, "secure wide count %d expected %u\n", Count, (unsigned)ExpectedCount);
    if (Count == (int)ExpectedCount)
        ok(memcmp(Output, Expected, ExpectedCount) == 0, "secure wide bytes differ\n");
    ok(Errnos[0] == 7, "secure wide valid errno %d\n", Errnos[0]);
    ok(Errnos[1] == 7, "secure wide vprintf errno %d\n", Errnos[1]);
    ok(Results[0] == 7, "secure wide conversion result %d\n", Results[0]);
    ok(Results[1] == 9, "secure wide vprintf result %d\n", Results[1]);

    _set_invalid_parameter_handler(CountInvalidParameter);
    Redirect = BeginOutput("ucrtbase-wprintf-s-invalid.bin");
    errno = 7;
    // cppcheck-suppress nullPointer
    InvalidResults[0] = wprintf_s(NULL);
    InvalidErrnos[0] = errno;
    errno = 7;
    // cppcheck-suppress invalidPrintfArgType
    InvalidResults[1] = wprintf_s(L"%q", 1);
    InvalidErrnos[1] = errno;
    EndOutput(&Redirect);
    Count = ReadCaptured("ucrtbase-wprintf-s-invalid.bin", Output, sizeof(Output));

    ok(Count == 0, "secure wide invalid output count %d\n", Count);
    ok(InvalidResults[0] == -1, "null wprintf_s result %d\n", InvalidResults[0]);
    ok(InvalidErrnos[0] == EINVAL, "null wprintf_s errno %d\n", InvalidErrnos[0]);
    ok(InvalidResults[1] == -1, "bad conversion wprintf_s result %d\n", InvalidResults[1]);
    ok(InvalidErrnos[1] == EINVAL, "bad conversion wprintf_s errno %d\n", InvalidErrnos[1]);
    ok(InvalidParameters == 2, "secure wide handler count %u\n", InvalidParameters);
}
