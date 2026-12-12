/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate binary word stream reads
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>

typedef struct
{
    unsigned char Bytes[4];
    int Value;
} READ_ROW;

static const READ_ROW Rows[] =
{
    { { 0x00, 0x00, 0x00, 0x00 }, 0 },
    { { 0x01, 0x00, 0x00, 0x00 }, 1 },
    { { 0x04, 0x03, 0x02, 0x01 }, 0x01020304 },
    { { 0xff, 0xff, 0xff, 0x7f }, 0x7fffffff },
    { { 0x00, 0x00, 0x00, 0x80 }, (int)0x80000000 },
    { { 0xff, 0xff, 0xff, 0xff }, -1 },
};

static FILE *MakeFile(const unsigned char *Bytes, size_t Size)
{
    FILE *Stream = tmpfile();

    ok(Stream != NULL, "tmpfile failed\n");
    if (!Stream)
        return NULL;
    size_t Written = fwrite(Bytes, 1, Size, Stream);
    int SeekResult;

    ok(Written == Size, "input write failed\n");
    if (Written != Size)
    {
        fclose(Stream);
        return NULL;
    }
    SeekResult = fseek(Stream, 0, SEEK_SET);
    ok(SeekResult == 0, "input rewind failed\n");
    if (SeekResult != 0)
    {
        fclose(Stream);
        return NULL;
    }
    return Stream;
}

START_TEST(stdio_word_read)
{
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
    {
        FILE *Stream = MakeFile(Rows[Index].Bytes, sizeof(Rows[Index].Bytes));
        int Result;
        int Error;
        int CloseResult;

        if (!Stream)
            continue;
        errno = 7;
        Result = _getw(Stream);
        Error = errno;
        ok(Result == Rows[Index].Value, "row %u result %d expected %d\n", Index, Result, Rows[Index].Value);
        ok(Error == 7, "row %u errno %d\n", Index, Error);
        ok(ftell(Stream) == 4, "row %u position %ld expected 4\n", Index, ftell(Stream));
        ok(feof(Stream) == 0, "row %u eof after exact read %d\n", Index, feof(Stream));
        ok(ferror(Stream) == 0, "row %u error after exact read %d\n", Index, ferror(Stream));

        errno = 7;
        Result = _getw(Stream);
        Error = errno;
        ok(Result == EOF, "row %u end result %d expected EOF\n", Index, Result);
        ok(Error == 7, "row %u end errno %d\n", Index, Error);
        ok(feof(Stream) != 0, "row %u end eof flag clear\n", Index);
        ok(ferror(Stream) == 0, "row %u end error flag %d\n", Index, ferror(Stream));

        CloseResult = fclose(Stream);
        ok(CloseResult == 0, "row %u close %d\n", Index, CloseResult);
    }

    {
        static const unsigned char Partial[] = { 0x78, 0x56 };
        FILE *Stream = MakeFile(Partial, sizeof(Partial));
        int Result;
        int Error;
        int CloseResult;

        if (Stream)
        {
            errno = 7;
            Result = _getw(Stream);
            Error = errno;
            ok(Result == EOF, "partial result %d expected EOF\n", Result);
            ok(Error == 7, "partial errno %d\n", Error);
            ok(ftell(Stream) == 2, "partial position %ld expected 2\n", ftell(Stream));
            ok(feof(Stream) != 0, "partial eof flag clear\n");
            ok(ferror(Stream) == 0, "partial error flag %d\n", ferror(Stream));
            CloseResult = fclose(Stream);
            ok(CloseResult == 0, "partial close %d\n", CloseResult);
        }
    }
}
