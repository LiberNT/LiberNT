/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide unlocked stdio character I/O
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <wchar.h>

START_TEST(stdio_nolock_wide)
{
    FILE *Stream = tmpfile();
    int Error;

    ok(Stream != NULL, "tmpfile failed\n");
    if (Stream == NULL)
        return;

    errno = 7;
    ok(_fputwc_nolock(L'A', Stream) == L'A', "fputwc A\n");
    ok(_putwc_nolock(0x20ac, Stream) == 0x20ac, "putwc euro\n");
    Error = errno;
    ok(Error == 7, "write errno %d\n", Error);

    ok(fseek(Stream, 0, SEEK_SET) == 0, "rewind\n");
    errno = 7;
    ok(_fgetwc_nolock(Stream) == L'A', "fgetwc A\n");
    ok(_getwc_nolock(Stream) == 0x20ac, "getwc euro\n");
    Error = errno;
    ok(Error == 7, "read errno %d\n", Error);

    errno = 7;
    ok(_ungetwc_nolock(L'Z', Stream) == L'Z', "ungetwc Z\n");
    ok(_fgetwc_nolock(Stream) == L'Z', "read ungot Z\n");
    ok(_fgetwc_nolock(Stream) == WEOF, "eof after ungot\n");
    ok(feof(Stream) != 0, "eof flag\n");
    ok(_ungetwc_nolock(WEOF, Stream) == WEOF, "ungetwc WEOF\n");
    ok(_ungetwc_nolock(L'Q', Stream) == L'Q', "ungetwc after eof\n");
    ok(feof(Stream) == 0, "eof cleared\n");
    ok(_getwc_nolock(Stream) == L'Q', "read Q\n");
    Error = errno;
    ok(Error == 7, "unget errno %d\n", Error);

    {
        int const CloseResult = fclose(Stream);
        ok(CloseResult == 0, "close\n");
    }
}
