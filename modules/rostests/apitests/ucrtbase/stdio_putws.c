/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide stdout line writes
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

START_TEST(stdio_putws)
{
    static const unsigned char ExpectedLines[] = { 'a', 0, 'b', 0, 'c', 0, '\n', 0, '\n', 0 };
    static const unsigned char ExpectedUnicode[] = { 0xac, 0x20, 'A', 0, '\n', 0 };
    OUTPUT_REDIRECT Redirect;
    unsigned char Output[64] = { 1 };
    int Results[4] = { -99, -99, -99, -99 };
    int Errnos[4] = { -99, -99, -99, -99 };
    int Count;

    Redirect = BeginOutput("ucrtbase-putws.bin", 0);
    errno = 7;
    Results[0] = _putws(L"abc");
    Errnos[0] = errno;
    errno = 7;
    Results[1] = _putws(L"");
    Errnos[1] = errno;
    EndOutput("ucrtbase-putws.bin", &Redirect);
    Count = ReadCaptured("ucrtbase-putws.bin", Output, sizeof(Output));

    ok(Redirect.Setup == 1, "wide line output setup failed\n");
    ok(Count == sizeof(ExpectedLines), "wide line count %d expected %u\n", Count, (unsigned)sizeof(ExpectedLines));
    if (Count == sizeof(ExpectedLines))
        ok(memcmp(Output, ExpectedLines, sizeof(ExpectedLines)) == 0, "wide line bytes differ\n");
    ok(Results[0] == 0, "wide abc result %d\n", Results[0]);
    ok(Errnos[0] == 7, "wide abc errno %d\n", Errnos[0]);
    ok(Results[1] == 0, "wide empty result %d\n", Results[1]);
    ok(Errnos[1] == 7, "wide empty errno %d\n", Errnos[1]);

    memset(Output, 1, sizeof(Output));
    Redirect = BeginOutput("ucrtbase-putws-unicode.bin", 0);
    errno = 7;
    Results[2] = _putws(L"\x20ac" L"A");
    Errnos[2] = errno;
    EndOutput("ucrtbase-putws-unicode.bin", &Redirect);
    Count = ReadCaptured("ucrtbase-putws-unicode.bin", Output, sizeof(Output));

    ok(Redirect.Setup == 1, "wide unicode output setup failed\n");
    ok(Count == sizeof(ExpectedUnicode), "wide unicode count %d expected %u\n", Count, (unsigned)sizeof(ExpectedUnicode));
    if (Count == sizeof(ExpectedUnicode))
        ok(memcmp(Output, ExpectedUnicode, sizeof(ExpectedUnicode)) == 0, "wide unicode bytes differ\n");
    ok(Results[2] == 0, "wide unicode result %d\n", Results[2]);
    ok(Errnos[2] == 7, "wide unicode errno %d\n", Errnos[2]);
}
