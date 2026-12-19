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
#include "stdio_printf_testlib.h"

static int __cdecl CallVWprintf(const wchar_t *Format, ...)
{
    va_list Arguments;
    int Result;

    va_start(Arguments, Format);
    Result = vwprintf(Format, Arguments);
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
START_TEST(stdio_wprintf)
{
    STDIO_PRINTF_REDIRECT Redirect = { -1, -1, 0, 0, 1 };
    char Path[MAX_PATH];
    unsigned char Output[256] = { 1 };
    unsigned char Expected[256];
    size_t ExpectedCount = 0;
    int Results[5] = { -99, -99, -99, -99, -99 };
    int Errnos[5] = { -99, -99, -99, -99, -99 };
    char *SavedLocale = SaveNumericLocale();
    int LocaleSet = SavedLocale && setlocale(LC_NUMERIC, "C") != NULL;
    int LocaleRestored = 1;
    int Count = -1;
    int i;

    ExpectedCount += WideBytes(L"plain", Expected + ExpectedCount);
    ExpectedCount += WideBytes(L"abc|-12|12|2a|Q|%", Expected + ExpectedCount);
    ExpectedCount += WideBytes(L"-0007|abc", Expected + ExpectedCount);
    ExpectedCount += WideBytes(L"1.23", Expected + ExpectedCount);
    ExpectedCount += WideBytes(L"-1234567890123", Expected + ExpectedCount);

    ok(LocaleSet, "wide printf numeric locale setup failed\n");
    if (CreateStdioPrintfPath(Path, sizeof(Path), "wide"))
    {
        Redirect = BeginPrintfOutput(Path);
        if (LocaleSet && Redirect.Setup)
        {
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
        }
        EndPrintfOutput(&Redirect);
        if (Redirect.Setup && Redirect.FlushOk)
            Count = ReadPrintfCapture(Path, Output, sizeof(Output));
        _unlink(Path);
    }
    if (SavedLocale)
    {
        LocaleRestored = RestoreNumericLocale(SavedLocale);
        free(SavedLocale);
    }
    ok(LocaleRestored, "wide printf numeric locale restoration failed\n");

    ok(Redirect.Setup == 1, "wide printf output setup failed\n");
    ok(Redirect.FlushOk, "wide printf output flush failed\n");
    ok(Redirect.RestoreOk, "wide printf stdout restoration failed\n");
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
