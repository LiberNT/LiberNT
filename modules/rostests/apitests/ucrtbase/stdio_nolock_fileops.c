/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate unlocked stdio block, positioning, flush, and close operations
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>

START_TEST(stdio_nolock_fileops)
{
    static const char Data[] = "abcdef";
    FILE *Stream = tmpfile();
    int Error;

    ok(Stream != NULL, "tmpfile failed\n");
    if (Stream == NULL)
        return;

    errno = 7;
    ok(_fwrite_nolock(Data, 2, 3, Stream) == 3, "fwrite elements\n");
    ok(_ftell_nolock(Stream) == 6, "ftell after write\n");
    ok(_fwrite_nolock(Data, 0, 4, Stream) == 0, "fwrite zero size\n");
    ok(_fwrite_nolock(Data, 2, 0, Stream) == 0, "fwrite zero count\n");
    ok(_ftell_nolock(Stream) == 6, "ftell unchanged\n");
    ok(_fflush_nolock(Stream) == 0, "fflush\n");
    Error = errno;
    ok(Error == 7, "write errno %d\n", Error);

    errno = 7;
    ok(_fseek_nolock(Stream, -2, SEEK_CUR) == 0, "fseek cur\n");
    ok(_ftell_nolock(Stream) == 4, "ftell cur\n");
    ok(_fseek_nolock(Stream, 0, SEEK_END) == 0, "fseek end\n");
    ok(_ftell_nolock(Stream) == 6, "ftell end\n");
    ok(_fseek_nolock(Stream, -1, SEEK_END) == 0, "fseek before end\n");
    ok(_ftell_nolock(Stream) == 5, "ftell before end\n");
    Error = errno;
    ok(Error == 7, "seek errno %d\n", Error);

    errno = 7;
    ok(_fseek_nolock(Stream, -20, SEEK_SET) == -1, "negative seek result\n");
    Error = errno;
    ok(Error == EINVAL, "negative seek errno %d\n", Error);
    ok(_ftell_nolock(Stream) == 5, "negative seek position unchanged\n");

    errno = 7;
    ok(_fflush_nolock(Stream) == 0, "second fflush\n");
    ok(_fclose_nolock(Stream) == 0, "fclose nolock\n");
    Error = errno;
    ok(Error == 7, "close errno %d\n", Error);
}
