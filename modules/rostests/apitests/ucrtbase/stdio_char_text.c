/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate text-mode stdin and stdout character helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <wchar.h>
#include "stdio_char_testlib.h"

typedef struct
{
    int Narrow[8];
    wint_t Wide[8];
    int Errnos[8];
} TEXT_RESULTS;

static int CaptureTextOutput(int Wide, const void *Chars, size_t Count, TEXT_RESULTS *Results, unsigned char *Output, size_t Capacity, int *FlushOk, int *RestoreOk)
{
    char Path[MAX_PATH];
    int Capture = -1;
    int Saved = -1;
    int ReadFd = -1;
    int ReadCount = -1;
    int Setup = 0;
    size_t Index;

    *FlushOk = 0;
    *RestoreOk = 1;
    if (!CreateStdioCharPath(Path, sizeof(Path), Wide ? "text-wide-out" : "text-narrow-out"))
        return -100;
    Setup = BeginStdoutCapture(Path, _O_TEXT, &Capture, &Saved);
    if (Setup)
    {
        for (Index = 0; Index < Count; ++Index)
        {
            errno = 7;
            if (Wide)
                Results->Wide[Index] = _fputwchar(((const wchar_t *)Chars)[Index]);
            else
                Results->Narrow[Index] = _fputchar(((const int *)Chars)[Index]);
            Results->Errnos[Index] = errno;
        }
        *FlushOk = fflush(stdout) == 0;
    }

    *RestoreOk = EndStdioRedirect(stdout, &Capture, &Saved);

    if (Setup && *FlushOk)
    {
        ReadFd = _open(Path, _O_RDONLY | _O_BINARY);
        if (ReadFd >= 0)
        {
            ReadCount = _read(ReadFd, Output, (unsigned int)Capacity);
            _close(ReadFd);
        }
    }
    _unlink(Path);
    return Setup ? ReadCount : -100;
}

static int FeedTextInput(int Wide, const unsigned char *Bytes, size_t ByteCount, size_t ReadCount, TEXT_RESULTS *Results, int *RestoreOk)
{
    char Path[MAX_PATH];
    int Input = -1;
    int Saved = -1;
    int Setup = 0;
    size_t Index;

    *RestoreOk = 1;
    if (!CreateStdioCharPath(Path, sizeof(Path), Wide ? "text-wide-in" : "text-narrow-in"))
        return 0;
    Input = OpenStdioCharInput(Path, Bytes, ByteCount, _O_TEXT);

    if (Input >= 0)
    {
        Setup = BeginStdinRedirect(Input, &Saved);
        if (Setup)
        {
            if (_close(Input) == 0)
                Input = -1;
            for (Index = 0; Index < ReadCount; ++Index)
            {
                errno = 7;
                if (Wide)
                    Results->Wide[Index] = _fgetwchar();
                else
                    Results->Narrow[Index] = _fgetchar();
                Results->Errnos[Index] = errno;
            }
        }
    }

    *RestoreOk = EndStdioRedirect(stdin, &Input, &Saved);
    _unlink(Path);
    return Setup;
}

START_TEST(stdio_char_text)
{
    static const int NarrowOut[] = { 'A', '\n', '\r', '\n' };
    static const wchar_t WideOut[] = { L'A', L'\n' };
    static const unsigned char ExpectedNarrowOut[] = { 'A', '\r', '\n', '\r', '\r', '\n' };
    static const unsigned char ExpectedWideOut[] = { 'A', '\r', '\n' };
    static const unsigned char InputBytes[] = { 'A', '\r', '\n', 'B', '\r', 'C', '\n' };
    static const int ExpectedNarrowIn[] = { 'A', '\n', 'B', '\r', 'C', '\n', EOF };
    static const wint_t ExpectedWideIn[] = { L'A', L'\n', L'B', L'\r', L'C', L'\n', WEOF };
    TEXT_RESULTS Results;
    unsigned char Output[32] = { 1 };
    int FlushOk = 0;
    int RestoreOk = 1;
    int Count;
    unsigned int Index;

    memset(&Results, 0, sizeof(Results));
    Count = CaptureTextOutput(0, NarrowOut, ARRAYSIZE(NarrowOut), &Results, Output, sizeof(Output), &FlushOk, &RestoreOk);
    ok(Count == sizeof(ExpectedNarrowOut), "text narrow output count %d expected %u\n", Count, (unsigned)sizeof(ExpectedNarrowOut));
    if (Count == sizeof(ExpectedNarrowOut))
        ok(memcmp(Output, ExpectedNarrowOut, sizeof(ExpectedNarrowOut)) == 0, "text narrow output bytes differ\n");
    for (Index = 0; Index < ARRAYSIZE(NarrowOut); ++Index)
    {
        ok(Results.Narrow[Index] == NarrowOut[Index], "text narrow output %u result %d expected %d\n", Index, Results.Narrow[Index], NarrowOut[Index]);
        ok(Results.Errnos[Index] == 7, "text narrow output %u errno %d\n", Index, Results.Errnos[Index]);
    }
    ok(FlushOk, "text narrow output flush failed\n");
    ok(RestoreOk, "text narrow stdout restoration failed\n");
    if (!RestoreOk)
        return;

    memset(&Results, 0, sizeof(Results));
    memset(Output, 1, sizeof(Output));
    Count = CaptureTextOutput(1, WideOut, ARRAYSIZE(WideOut), &Results, Output, sizeof(Output), &FlushOk, &RestoreOk);
    ok(Count == sizeof(ExpectedWideOut), "text wide output count %d expected %u\n", Count, (unsigned)sizeof(ExpectedWideOut));
    if (Count == sizeof(ExpectedWideOut))
        ok(memcmp(Output, ExpectedWideOut, sizeof(ExpectedWideOut)) == 0, "text wide output bytes differ\n");
    for (Index = 0; Index < ARRAYSIZE(WideOut); ++Index)
    {
        ok(Results.Wide[Index] == WideOut[Index], "text wide output %u result %u expected %u\n", Index, (unsigned)Results.Wide[Index], (unsigned)WideOut[Index]);
        ok(Results.Errnos[Index] == 7, "text wide output %u errno %d\n", Index, Results.Errnos[Index]);
    }
    ok(FlushOk, "text wide output flush failed\n");
    ok(RestoreOk, "text wide stdout restoration failed\n");
    if (!RestoreOk)
        return;

    memset(&Results, 0, sizeof(Results));
    Count = FeedTextInput(0, InputBytes, sizeof(InputBytes), ARRAYSIZE(ExpectedNarrowIn), &Results, &RestoreOk);
    ok(Count == 1, "text narrow input setup %d expected 1\n", Count);
    for (Index = 0; Index < ARRAYSIZE(ExpectedNarrowIn); ++Index)
    {
        ok(Results.Narrow[Index] == ExpectedNarrowIn[Index], "text narrow input %u result %d expected %d\n", Index, Results.Narrow[Index], ExpectedNarrowIn[Index]);
        ok(Results.Errnos[Index] == 7, "text narrow input %u errno %d\n", Index, Results.Errnos[Index]);
    }
    ok(RestoreOk, "text narrow stdin restoration failed\n");
    if (!RestoreOk)
        return;

    memset(&Results, 0, sizeof(Results));
    Count = FeedTextInput(1, InputBytes, sizeof(InputBytes), ARRAYSIZE(ExpectedWideIn), &Results, &RestoreOk);
    ok(Count == 1, "text wide input setup %d expected 1\n", Count);
    for (Index = 0; Index < ARRAYSIZE(ExpectedWideIn); ++Index)
    {
        ok(Results.Wide[Index] == ExpectedWideIn[Index], "text wide input %u result %u expected %u\n", Index, (unsigned)Results.Wide[Index], (unsigned)ExpectedWideIn[Index]);
        ok(Results.Errnos[Index] == 7, "text wide input %u errno %d\n", Index, Results.Errnos[Index]);
    }
    ok(RestoreOk, "text wide stdin restoration failed\n");
}
