/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate narrow stdout line writes
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>

typedef struct
{
    int Saved;
    int Capture;
    int Setup;
} OUTPUT_REDIRECT;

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

START_TEST(stdio_puts)
{
    static const char HighBytes[] = { 'A', (char)0xff, 'z', '\0' };
    static const unsigned char ExpectedLines[] = { 'a', 'b', 'c', '\n', '\n' };
    static const unsigned char ExpectedHigh[] = { 'A', 0xff, 'z', '\n' };
    OUTPUT_REDIRECT Redirect;
    unsigned char Output[64] = { 1 };
    int Results[4] = { -99, -99, -99, -99 };
    int Errnos[4] = { -99, -99, -99, -99 };
    int Count;

    Redirect = BeginOutput("ucrtbase-puts.bin", 0);
    errno = 7;
    Results[0] = puts("abc");
    Errnos[0] = errno;
    errno = 7;
    Results[1] = puts("");
    Errnos[1] = errno;
    EndOutput("ucrtbase-puts.bin", &Redirect);
    Count = ReadCaptured("ucrtbase-puts.bin", Output, sizeof(Output));

    ok(Redirect.Setup == 1, "narrow line output setup failed\n");
    ok(Count == sizeof(ExpectedLines), "narrow line count %d expected %u\n", Count, (unsigned)sizeof(ExpectedLines));
    if (Count == sizeof(ExpectedLines))
        ok(memcmp(Output, ExpectedLines, sizeof(ExpectedLines)) == 0, "narrow line bytes differ\n");
    ok(Results[0] == 0, "narrow abc result %d\n", Results[0]);
    ok(Errnos[0] == 7, "narrow abc errno %d\n", Errnos[0]);
    ok(Results[1] == 0, "narrow empty result %d\n", Results[1]);
    ok(Errnos[1] == 7, "narrow empty errno %d\n", Errnos[1]);

    memset(Output, 1, sizeof(Output));
    Redirect = BeginOutput("ucrtbase-puts-high.bin", 0);
    errno = 7;
    Results[2] = puts(HighBytes);
    Errnos[2] = errno;
    EndOutput("ucrtbase-puts-high.bin", &Redirect);
    Count = ReadCaptured("ucrtbase-puts-high.bin", Output, sizeof(Output));

    ok(Redirect.Setup == 1, "narrow high-byte output setup failed\n");
    ok(Count == sizeof(ExpectedHigh), "narrow high-byte count %d expected %u\n", Count, (unsigned)sizeof(ExpectedHigh));
    if (Count == sizeof(ExpectedHigh))
        ok(memcmp(Output, ExpectedHigh, sizeof(ExpectedHigh)) == 0, "narrow high-byte bytes differ\n");
    ok(Results[2] == 0, "narrow high-byte result %d\n", Results[2]);
    ok(Errnos[2] == 7, "narrow high-byte errno %d\n", Errnos[2]);
}
