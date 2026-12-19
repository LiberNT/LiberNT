/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate narrow unlocked stdio character I/O
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>

START_TEST(stdio_nolock_narrow)
{
    FILE *Stream = tmpfile();
    int Error;

    ok(Stream != NULL, "tmpfile failed\n");
    if (Stream == NULL)
        return;

    errno = 7;
    ok(_fputc_nolock('A', Stream) == 'A', "fputc A\n");
    ok(_putc_nolock(0x1ff, Stream) == 0xff, "putc truncation\n");
    Error = errno;
    ok(Error == 7, "write errno %d\n", Error);

    ok(fseek(Stream, 0, SEEK_SET) == 0, "rewind\n");
    errno = 7;
    ok(_fgetc_nolock(Stream) == 'A', "fgetc A\n");
    ok(_getc_nolock(Stream) == 0xff, "getc ff\n");
    Error = errno;
    ok(Error == 7, "read errno %d\n", Error);

    errno = 7;
    ok(_ungetc_nolock('Z', Stream) == 'Z', "unget Z\n");
    ok(_fgetc_nolock(Stream) == 'Z', "read ungot Z\n");
    ok(_fgetc_nolock(Stream) == EOF, "eof after ungot\n");
    ok(feof(Stream) != 0, "eof flag\n");
    ok(_ungetc_nolock(EOF, Stream) == EOF, "unget EOF\n");
    ok(_ungetc_nolock('Q', Stream) == 'Q', "unget after eof\n");
    ok(feof(Stream) == 0, "eof cleared\n");
    ok(_getc_nolock(Stream) == 'Q', "read Q\n");
    Error = errno;
    ok(Error == 7, "unget errno %d\n", Error);

    {
        int const CloseResult = fclose(Stream);
        ok(CloseResult == 0, "close\n");
    }
}
