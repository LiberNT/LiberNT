/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate narrow stdin and stdout character helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>

static int CaptureOutput(const int *Chars, size_t Count, int *Results, int *Errnos, unsigned char *Output, size_t Capacity, int *EndFlags)
{
    const char *Path = "ucrtbase-char-out.bin";
    int Capture = -1;
    int Saved = -1;
    int ReadFd = -1;
    int ReadCount = -1;
    int Setup = 0;
    size_t Index;

    _unlink(Path);
    Capture = _open(Path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, 0666);
    if (Capture >= 0 && fflush(stdout) == 0)
    {
        Saved = _dup(_fileno(stdout));
        if (Saved >= 0 && _dup2(Capture, _fileno(stdout)) == 0)
        {
            _close(Capture);
            Capture = -1;
            Setup = 1;
            for (Index = 0; Index < Count; ++Index)
            {
                errno = 7;
                Results[Index] = _fputchar(Chars[Index]);
                Errnos[Index] = errno;
            }
            fflush(stdout);
            *EndFlags = (feof(stdout) ? 1 : 0) | (ferror(stdout) ? 2 : 0);
        }
    }

    if (Saved >= 0)
    {
        _dup2(Saved, _fileno(stdout));
        _close(Saved);
    }
    clearerr(stdout);
    if (Capture >= 0)
        _close(Capture);

    if (Setup)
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

static int FeedInput(const unsigned char *Bytes, size_t ByteCount, size_t ReadCount, int *Results, int *Errnos, int *EndFlags)
{
    const char *Path = "ucrtbase-char-in.bin";
    int Input = -1;
    int Saved = -1;
    int Setup = 0;
    size_t Index;

    _unlink(Path);
    Input = _open(Path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, 0666);
    if (Input >= 0)
    {
        if (_write(Input, Bytes, (unsigned int)ByteCount) == (int)ByteCount)
        {
            _close(Input);
            Input = _open(Path, _O_RDONLY | _O_BINARY);
        }
        else
        {
            _close(Input);
            Input = -1;
        }
    }

    if (Input >= 0)
    {
        Saved = _dup(_fileno(stdin));
        if (Saved >= 0 && _dup2(Input, _fileno(stdin)) == 0)
        {
            _close(Input);
            Input = -1;
            Setup = 1;
            for (Index = 0; Index < ReadCount; ++Index)
            {
                errno = 7;
                Results[Index] = _fgetchar();
                Errnos[Index] = errno;
            }
            *EndFlags = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
        }
    }

    if (Saved >= 0)
    {
        _dup2(Saved, _fileno(stdin));
        _close(Saved);
    }
    clearerr(stdin);
    if (Input >= 0)
        _close(Input);
    _unlink(Path);
    return Setup;
}

START_TEST(stdio_char_narrow)
{
    static const int OutChars[] = { 'A', 0, 0xff, 0x142 };
    static const unsigned char ExpectedOut[] = { 'A', 0, 0xff, 'B' };
    static const int ExpectedOutResults[] = { 'A', 0, 0xff, 'B' };
    static const unsigned char InBytes[] = { 'A', 0, 0xff, 'z' };
    static const int ExpectedInResults[] = { 'A', 0, 0xff, 'z', EOF };
    int Results[8] = { -99 };
    int Errnos[8] = { -99 };
    unsigned char Output[32] = { 1 };
    int EndFlags = -1;
    int Count;
    unsigned int Index;

    Count = CaptureOutput(OutChars, ARRAYSIZE(OutChars), Results, Errnos, Output, sizeof(Output), &EndFlags);
    ok(Count == sizeof(ExpectedOut), "narrow output count %d expected %u\n", Count, (unsigned)sizeof(ExpectedOut));
    if (Count == sizeof(ExpectedOut))
        ok(memcmp(Output, ExpectedOut, sizeof(ExpectedOut)) == 0, "narrow output bytes differ\n");
    for (Index = 0; Index < ARRAYSIZE(OutChars); ++Index)
    {
        ok(Results[Index] == ExpectedOutResults[Index], "narrow output %u result %d expected %d\n", Index, Results[Index], ExpectedOutResults[Index]);
        ok(Errnos[Index] == 7, "narrow output %u errno %d\n", Index, Errnos[Index]);
    }
    ok(EndFlags == 0, "narrow output flags %d expected 0\n", EndFlags);

    memset(Results, -99, sizeof(Results));
    memset(Errnos, -99, sizeof(Errnos));
    EndFlags = -1;
    Count = FeedInput(InBytes, sizeof(InBytes), ARRAYSIZE(ExpectedInResults), Results, Errnos, &EndFlags);
    ok(Count == 1, "narrow input setup %d expected 1\n", Count);
    for (Index = 0; Index < ARRAYSIZE(ExpectedInResults); ++Index)
    {
        ok(Results[Index] == ExpectedInResults[Index], "narrow input %u result %d expected %d\n", Index, Results[Index], ExpectedInResults[Index]);
        ok(Errnos[Index] == 7, "narrow input %u errno %d\n", Index, Errnos[Index]);
    }
    ok(EndFlags == 1, "narrow input flags %d expected eof only\n", EndFlags);
}
