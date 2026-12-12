/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate binary word stream writes
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>

typedef struct
{
    int Value;
    unsigned char Bytes[4];
} WRITE_ROW;

static const WRITE_ROW Rows[] =
{
    { 0, { 0x00, 0x00, 0x00, 0x00 } },
    { 1, { 0x01, 0x00, 0x00, 0x00 } },
    { 0x01020304, { 0x04, 0x03, 0x02, 0x01 } },
    { 0x7fffffff, { 0xff, 0xff, 0xff, 0x7f } },
    { (int)0x80000000, { 0x00, 0x00, 0x00, 0x80 } },
    { -1, { 0xff, 0xff, 0xff, 0xff } },
};

START_TEST(stdio_word_write)
{
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
    {
        FILE *Stream;
        unsigned char Actual[4] = { 0, 0, 0, 0 };
        size_t ReadCount;
        int Result;
        int Error;
        int CloseResult;
        int FixtureReady;
        unsigned int Byte;

        errno = 7;
        Stream = tmpfile();
        Error = errno;
        ok(Stream != NULL, "row %u tmpfile failed\n", Index);
        ok(Error == 7, "row %u tmpfile errno %d\n", Index, Error);
        if (!Stream)
            continue;

        errno = 7;
        Result = _putw(Rows[Index].Value, Stream);
        Error = errno;
        ok(Result == Rows[Index].Value, "row %u result %d expected %d\n", Index, Result, Rows[Index].Value);
        ok(Error == 7, "row %u errno %d\n", Index, Error);
        ok(ftell(Stream) == 4, "row %u position %ld expected 4\n", Index, ftell(Stream));
        ok(feof(Stream) == 0, "row %u eof after write %d\n", Index, feof(Stream));
        ok(ferror(Stream) == 0, "row %u error after write %d\n", Index, ferror(Stream));

        FixtureReady = Result == Rows[Index].Value && ferror(Stream) == 0;
        if (FixtureReady)
        {
            FixtureReady = fflush(Stream) == 0;
            ok(FixtureReady, "row %u flush failed\n", Index);
        }
        if (FixtureReady)
        {
            FixtureReady = fseek(Stream, 0, SEEK_SET) == 0;
            ok(FixtureReady, "row %u rewind failed\n", Index);
        }
        if (FixtureReady)
        {
            ReadCount = fread(Actual, 1, sizeof(Actual), Stream);
            ok(ReadCount == sizeof(Actual), "row %u read count %lu expected 4\n", Index, (unsigned long)ReadCount);
            if (ReadCount == sizeof(Actual))
            {
                for (Byte = 0; Byte < 4; ++Byte)
                    ok(Actual[Byte] == Rows[Index].Bytes[Byte], "row %u byte %u %u expected %u\n", Index, Byte, Actual[Byte], Rows[Index].Bytes[Byte]);
            }
        }

        CloseResult = fclose(Stream);
        ok(CloseResult == 0, "row %u close %d\n", Index, CloseResult);
    }
}
