/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide stdin and stdout character helpers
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
    wint_t Results[8];
    int Errnos[8];
    int EndFlags;
} WSTATE;

static int CaptureWideOutput(const wchar_t *Chars, size_t Count, WSTATE *State, unsigned char *Output, size_t Capacity)
{
    const char *Path = "ucrtbase-wchar-out.bin";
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
                State->Results[Index] = _fputwchar(Chars[Index]);
                State->Errnos[Index] = errno;
            }
            fflush(stdout);
            State->EndFlags = (feof(stdout) ? 1 : 0) | (ferror(stdout) ? 2 : 0);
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

static int FeedWideInput(const unsigned char *Bytes, size_t ByteCount, size_t ReadCount, WSTATE *State)
{
    const char *Path = "ucrtbase-wchar-in.bin";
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
                State->Results[Index] = _fgetwchar();
                State->Errnos[Index] = errno;
            }
            State->EndFlags = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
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

START_TEST(stdio_char_wide)
{
    static const wchar_t OutChars[] = { L'A', 0, 0x20ac, 0xfffe };
    static const unsigned char ExpectedOut[] = { 'A', 0, 0, 0, 0xac, 0x20, 0xfe, 0xff };
    static const unsigned char InBytes[] = { 'z', 0, 0, 0, 0xac, 0x20, 'q' };
    static const wint_t ExpectedIn[] = { L'z', 0, 0x20ac, WEOF };
    WSTATE State;
    unsigned char Output[32] = { 1 };
    int Count;
    unsigned int Index;

    memset(&State, 0, sizeof(State));
    Count = CaptureWideOutput(OutChars, ARRAYSIZE(OutChars), &State, Output, sizeof(Output));
    ok(Count == sizeof(ExpectedOut), "wide output count %d expected %u\n", Count, (unsigned)sizeof(ExpectedOut));
    if (Count == sizeof(ExpectedOut))
        ok(memcmp(Output, ExpectedOut, sizeof(ExpectedOut)) == 0, "wide output bytes differ\n");
    for (Index = 0; Index < ARRAYSIZE(OutChars); ++Index)
    {
        ok(State.Results[Index] == OutChars[Index], "wide output %u result %u expected %u\n", Index, (unsigned)State.Results[Index], (unsigned)OutChars[Index]);
        ok(State.Errnos[Index] == 7, "wide output %u errno %d\n", Index, State.Errnos[Index]);
    }
    ok(State.EndFlags == 0, "wide output flags %d expected 0\n", State.EndFlags);

    memset(&State, 0, sizeof(State));
    Count = FeedWideInput(InBytes, sizeof(InBytes), ARRAYSIZE(ExpectedIn), &State);
    ok(Count == 1, "wide input setup %d expected 1\n", Count);
    for (Index = 0; Index < ARRAYSIZE(ExpectedIn); ++Index)
    {
        ok(State.Results[Index] == ExpectedIn[Index], "wide input %u result %u expected %u\n", Index, (unsigned)State.Results[Index], (unsigned)ExpectedIn[Index]);
        ok(State.Errnos[Index] == 7, "wide input %u errno %d\n", Index, State.Errnos[Index]);
    }
    ok(State.EndFlags == 1, "wide input flags %d expected eof only\n", State.EndFlags);
}
