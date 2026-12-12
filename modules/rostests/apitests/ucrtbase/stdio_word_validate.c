/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate binary word stream round trips and validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

START_TEST(stdio_word_validate)
{
    static const int Values[] = { 0, 1, -1, 0x01020304, (int)0x80000000, 0x7fffffff };
    FILE *Stream;
    _invalid_parameter_handler OldHandler;
    unsigned int Index;
    int Result;
    int Error;
    int CloseResult;
    int WritesOk = 1;
    int RewindResult = 0;

    errno = 7;
    Stream = tmpfile();
    Error = errno;
    ok(Stream != NULL, "tmpfile failed\n");
    ok(Error == 7, "tmpfile errno %d\n", Error);
    if (!Stream)
        return;

    for (Index = 0; Index < ARRAYSIZE(Values); ++Index)
    {
        errno = 7;
        Result = _putw(Values[Index], Stream);
        Error = errno;
        ok(Result == Values[Index], "write %u result %d expected %d\n", Index, Result, Values[Index]);
        ok(Error == 7, "write %u errno %d\n", Index, Error);
        if (Result != Values[Index])
            WritesOk = 0;
    }
    ok(ferror(Stream) == 0, "round-trip write error flag %d\n", ferror(Stream));
    if (ferror(Stream) != 0)
        WritesOk = 0;
    if (WritesOk)
    {
        RewindResult = fseek(Stream, 0, SEEK_SET);
        ok(RewindResult == 0, "round-trip rewind failed\n");
    }

    if (WritesOk && RewindResult == 0)
    {
        for (Index = 0; Index < ARRAYSIZE(Values); ++Index)
        {
            errno = 7;
            Result = _getw(Stream);
            Error = errno;
            ok(Result == Values[Index], "read %u result %d expected %d\n", Index, Result, Values[Index]);
            ok(Error == 7, "read %u errno %d\n", Index, Error);
            ok(feof(Stream) == 0, "read %u eof flag %d\n", Index, feof(Stream));
        }

        errno = 7;
        Result = _getw(Stream);
        Error = errno;
        ok(Result == EOF, "final read result %d expected EOF\n", Result);
        ok(Error == 7, "final read errno %d\n", Error);
        ok(feof(Stream) != 0, "final read eof flag clear\n");
        clearerr(Stream);
    }

    CloseResult = fclose(Stream);
    ok(CloseResult == 0, "round-trip close %d\n", CloseResult);

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    errno = 7;
    Result = _getw(NULL);
    Error = errno;
    ok(Result == EOF, "null getw result %d expected EOF\n", Result);
    ok(Error == EINVAL, "null getw errno %d\n", Error);
    ok(InvalidParameters == 1, "null getw handlers %u expected 1\n", InvalidParameters);

    errno = 7;
    Result = _putw(0, NULL);
    Error = errno;
    ok(Result == EOF, "null putw result %d expected EOF\n", Result);
    ok(Error == EINVAL, "null putw errno %d\n", Error);
    ok(InvalidParameters == 2, "null putw handlers %u expected 2\n", InvalidParameters);
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
