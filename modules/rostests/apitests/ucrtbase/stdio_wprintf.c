/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide formatted stdout writes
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

static int __cdecl CallVWprintf(const wchar_t *Format, ...)
{
    va_list Arguments;
    int Result;

    va_start(Arguments, Format);
    Result = vwprintf(Format, Arguments);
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

START_TEST(stdio_wprintf)
{
    OUTPUT_REDIRECT Redirect;
    unsigned char Output[256] = { 1 };
    unsigned char Expected[256];
    size_t ExpectedCount = 0;
    int Results[5] = { -99, -99, -99, -99, -99 };
    int Errnos[5] = { -99, -99, -99, -99, -99 };
    int Count;
    int i;

    ExpectedCount += WideBytes(L"plain", Expected + ExpectedCount);
    ExpectedCount += WideBytes(L"abc|-12|12|2a|Q|%", Expected + ExpectedCount);
    ExpectedCount += WideBytes(L"-0007|abc", Expected + ExpectedCount);
    ExpectedCount += WideBytes(L"1.23", Expected + ExpectedCount);
    ExpectedCount += WideBytes(L"-1234567890123", Expected + ExpectedCount);

    Redirect = BeginOutput("ucrtbase-wprintf.bin");
    errno = 7;
    Results[0] = wprintf(L"plain");
    Errnos[0] = errno;
    errno = 7;
    // cppcheck-suppress invalidPrintfArgType_uint
    Results[1] = wprintf(L"%ls|%d|%u|%x|%lc|%%", L"abc", -12, 12u, 42, L'Q');
    Errnos[1] = errno;
    errno = 7;
    Results[2] = CallVWprintf(L"%05d|%.3ls", -7, L"abcdef");
    Errnos[2] = errno;
    errno = 7;
    Results[3] = wprintf(L"%.2f", 1.234);
    Errnos[3] = errno;
    errno = 7;
    Results[4] = wprintf(L"%I64d", (long long)-1234567890123LL);
    Errnos[4] = errno;
    EndOutput(&Redirect);
    Count = ReadCaptured("ucrtbase-wprintf.bin", Output, sizeof(Output));

    ok(Redirect.Setup == 1, "wide printf output setup failed\n");
    ok(Count == (int)ExpectedCount, "wide printf count %d expected %u\n", Count, (unsigned)ExpectedCount);
    if (Count == (int)ExpectedCount)
        ok(memcmp(Output, Expected, ExpectedCount) == 0, "wide printf bytes differ\n");
    for (i = 0; i < 5; ++i)
        ok(Errnos[i] == 7, "wide printf errno %d at %d\n", Errnos[i], i);
    ok(Results[0] == 5, "wide plain result %d\n", Results[0]);
    ok(Results[1] == 17, "wide conversion result %d\n", Results[1]);
    ok(Results[2] == 9, "vwprintf result %d\n", Results[2]);
    ok(Results[3] == 4, "wide floating result %d\n", Results[3]);
    ok(Results[4] == 14, "wide I64 result %d\n", Results[4]);
}
