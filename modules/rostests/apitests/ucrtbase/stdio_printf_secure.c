/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate secure narrow formatted stdout writes
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdarg.h>
#include <stdio.h>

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

static int __cdecl CallVPrintfS(const char *Format, ...)
{
    va_list Arguments;
    int Result;

    va_start(Arguments, Format);
    Result = vprintf_s(Format, Arguments);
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

START_TEST(stdio_printf_secure)
{
    static const char Expected[] = "abc|-12-0007|abc";
    OUTPUT_REDIRECT Redirect;
    unsigned char Output[128] = { 1 };
    int Results[2] = { -99, -99 };
    int Errnos[2] = { -99, -99 };
    int InvalidResults[2] = { 99, 99 };
    int InvalidErrnos[2] = { -99, -99 };
    int Count;

    Redirect = BeginOutput("ucrtbase-printf-s.bin");
    errno = 7;
    Results[0] = printf_s("%s|%d", "abc", -12);
    Errnos[0] = errno;
    errno = 7;
    Results[1] = CallVPrintfS("%05d|%.3s", -7, "abcdef");
    Errnos[1] = errno;
    EndOutput(&Redirect);
    Count = ReadCaptured("ucrtbase-printf-s.bin", Output, sizeof(Output));

    ok(Redirect.Setup == 1, "secure narrow output setup failed\n");
    ok(Count == sizeof(Expected) - 1, "secure narrow count %d expected %u\n", Count, (unsigned)(sizeof(Expected) - 1));
    if (Count == sizeof(Expected) - 1)
        ok(memcmp(Output, Expected, sizeof(Expected) - 1) == 0, "secure narrow bytes differ\n");
    ok(Errnos[0] == 7, "secure narrow valid errno %d\n", Errnos[0]);
    ok(Errnos[1] == 7, "secure narrow vprintf errno %d\n", Errnos[1]);
    ok(Results[0] == 7, "secure narrow conversion result %d\n", Results[0]);
    ok(Results[1] == 9, "secure narrow vprintf result %d\n", Results[1]);

    _set_invalid_parameter_handler(CountInvalidParameter);
    Redirect = BeginOutput("ucrtbase-printf-s-invalid.bin");
    errno = 7;
    // cppcheck-suppress nullPointer
    InvalidResults[0] = printf_s(NULL);
    InvalidErrnos[0] = errno;
    errno = 7;
    // cppcheck-suppress invalidPrintfArgType
    InvalidResults[1] = printf_s("%q", 1);
    InvalidErrnos[1] = errno;
    EndOutput(&Redirect);
    Count = ReadCaptured("ucrtbase-printf-s-invalid.bin", Output, sizeof(Output));

    ok(Count == 0, "secure narrow invalid output count %d\n", Count);
    ok(InvalidResults[0] == -1, "null printf_s result %d\n", InvalidResults[0]);
    ok(InvalidErrnos[0] == EINVAL, "null printf_s errno %d\n", InvalidErrnos[0]);
    ok(InvalidResults[1] == -1, "bad conversion printf_s result %d\n", InvalidResults[1]);
    ok(InvalidErrnos[1] == EINVAL, "bad conversion printf_s errno %d\n", InvalidErrnos[1]);
    ok(InvalidParameters == 2, "secure narrow handler count %u\n", InvalidParameters);
}
