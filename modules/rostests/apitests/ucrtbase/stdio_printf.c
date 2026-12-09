/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate narrow formatted stdout writes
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

static int __cdecl CallVPrintf(const char *Format, ...)
{
    va_list Arguments;
    int Result;

    va_start(Arguments, Format);
    Result = vprintf(Format, Arguments);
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

START_TEST(stdio_printf)
{
    static const char Expected[] = "plainabc|-12|12|2a|Q|%-0007|abc1.23-1234567890123";
    OUTPUT_REDIRECT Redirect;
    unsigned char Output[128] = { 1 };
    int Results[5] = { -99, -99, -99, -99, -99 };
    int Errnos[5] = { -99, -99, -99, -99, -99 };
    int Count;
    int i;

    Redirect = BeginOutput("ucrtbase-printf.bin");
    errno = 7;
    Results[0] = printf("plain");
    Errnos[0] = errno;
    errno = 7;
    Results[1] = printf("%s|%d|%u|%x|%c|%%", "abc", -12, 12u, 42, 'Q');
    Errnos[1] = errno;
    errno = 7;
    Results[2] = CallVPrintf("%05d|%.3s", -7, "abcdef");
    Errnos[2] = errno;
    errno = 7;
    Results[3] = printf("%.2f", 1.234);
    Errnos[3] = errno;
    errno = 7;
    Results[4] = printf("%I64d", (long long)-1234567890123LL);
    Errnos[4] = errno;
    EndOutput(&Redirect);
    Count = ReadCaptured("ucrtbase-printf.bin", Output, sizeof(Output));

    ok(Redirect.Setup == 1, "narrow printf output setup failed\n");
    ok(Count == sizeof(Expected) - 1, "narrow printf count %d expected %u\n", Count, (unsigned)(sizeof(Expected) - 1));
    if (Count == sizeof(Expected) - 1)
        ok(memcmp(Output, Expected, sizeof(Expected) - 1) == 0, "narrow printf bytes differ\n");
    for (i = 0; i < 5; ++i)
        ok(Errnos[i] == 7, "narrow printf errno %d at %d\n", Errnos[i], i);
    ok(Results[0] == 5, "plain result %d\n", Results[0]);
    ok(Results[1] == 17, "conversion result %d\n", Results[1]);
    ok(Results[2] == 9, "vprintf result %d\n", Results[2]);
    ok(Results[3] == 4, "floating result %d\n", Results[3]);
    ok(Results[4] == 14, "I64 result %d\n", Results[4]);
}
