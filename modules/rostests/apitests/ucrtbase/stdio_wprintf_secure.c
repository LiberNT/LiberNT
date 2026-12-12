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
#include "stdio_printf_testlib.h"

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
    STDIO_PRINTF_REDIRECT Redirect = { -1, -1, 0, 0, 1 };
    char Path[MAX_PATH];
    unsigned char Output[128] = { 1 };
    unsigned char Expected[128];
    size_t ExpectedCount = 0;
    int Results[2] = { -99, -99 };
    int Errnos[2] = { -99, -99 };
    int InvalidResults[2] = { 99, 99 };
    int InvalidErrnos[2] = { -99, -99 };
    int Count = -1;
    _invalid_parameter_handler OldHandler;

    ExpectedCount += WideBytes(L"abc|-12", Expected + ExpectedCount);
    ExpectedCount += WideBytes(L"-0007|abc", Expected + ExpectedCount);

    if (CreateStdioPrintfPath(Path, sizeof(Path), "secure-wide"))
    {
        Redirect = BeginPrintfOutput(Path);
        if (Redirect.Setup)
        {
            errno = 7;
            Results[0] = wprintf_s(L"%ls|%d", L"abc", -12);
            Errnos[0] = errno;
            errno = 7;
            Results[1] = CallVWprintfS(L"%05d|%.3ls", -7, L"abcdef");
            Errnos[1] = errno;
        }
        EndPrintfOutput(&Redirect);
        if (Redirect.Setup && Redirect.FlushOk)
            Count = ReadPrintfCapture(Path, Output, sizeof(Output));
        _unlink(Path);
    }

    ok(Redirect.Setup == 1, "secure wide output setup failed\n");
    ok(Redirect.FlushOk, "secure wide output flush failed\n");
    ok(Redirect.RestoreOk, "secure wide stdout restoration failed\n");
    ok(Count == (int)ExpectedCount, "secure wide count %d expected %u\n", Count, (unsigned)ExpectedCount);
    if (Count == (int)ExpectedCount)
        ok(memcmp(Output, Expected, ExpectedCount) == 0, "secure wide bytes differ\n");
    ok(Errnos[0] == 7, "secure wide valid errno %d\n", Errnos[0]);
    ok(Errnos[1] == 7, "secure wide vprintf errno %d\n", Errnos[1]);
    ok(Results[0] == 7, "secure wide conversion result %d\n", Results[0]);
    ok(Results[1] == 9, "secure wide vprintf result %d\n", Results[1]);
    if (!Redirect.RestoreOk)
        return;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    ResetPrintfRedirect(&Redirect);
    Count = -1;
    if (CreateStdioPrintfPath(Path, sizeof(Path), "secure-wide-invalid"))
    {
        Redirect = BeginPrintfOutput(Path);
        if (Redirect.Setup)
        {
            errno = 7;
            // cppcheck-suppress nullPointer
            InvalidResults[0] = wprintf_s(NULL);
            InvalidErrnos[0] = errno;
            errno = 7;
            // cppcheck-suppress invalidPrintfArgType
            InvalidResults[1] = wprintf_s(L"%q", 1);
            InvalidErrnos[1] = errno;
        }
        EndPrintfOutput(&Redirect);
        if (Redirect.Setup && Redirect.FlushOk)
            Count = ReadPrintfCapture(Path, Output, sizeof(Output));
        _unlink(Path);
    }
    _set_invalid_parameter_handler(OldHandler);

    ok(Redirect.Setup == 1, "secure wide invalid output setup failed\n");
    ok(Redirect.FlushOk, "secure wide invalid output flush failed\n");
    ok(Redirect.RestoreOk, "secure wide invalid stdout restoration failed\n");
    if (Redirect.Setup)
        ok(Count == 0, "secure wide invalid output count %d\n", Count);
    ok(InvalidResults[0] == -1, "null wprintf_s result %d\n", InvalidResults[0]);
    ok(InvalidErrnos[0] == EINVAL, "null wprintf_s errno %d\n", InvalidErrnos[0]);
    ok(InvalidResults[1] == -1, "bad conversion wprintf_s result %d\n", InvalidResults[1]);
    ok(InvalidErrnos[1] == EINVAL, "bad conversion wprintf_s errno %d\n", InvalidErrnos[1]);
    ok(InvalidParameters == 2, "secure wide handler count %u\n", InvalidParameters);
}
