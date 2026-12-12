/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate narrow stdout line writes
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include "stdio_puts_testlib.h"

START_TEST(stdio_puts)
{
    static const char HighBytes[] = { 'A', (char)0xff, 'z', '\0' };
    static const unsigned char ExpectedLines[] = { 'a', 'b', 'c', '\n', '\n' };
    static const unsigned char ExpectedHigh[] = { 'A', 0xff, 'z', '\n' };
    STDIO_PUTS_REDIRECT Redirect = { -1, -1, 0, 0, 1 };
    char Path[MAX_PATH];
    unsigned char Output[64] = { 1 };
    int Results[4] = { -99, -99, -99, -99 };
    int Errnos[4] = { -99, -99, -99, -99 };
    int Count = -1;

    if (CreateStdioPutsPath(Path, sizeof(Path), "lines"))
    {
        Redirect = BeginPutsOutput(Path, 0);
        if (Redirect.Setup)
        {
            errno = 7;
            Results[0] = puts("abc");
            Errnos[0] = errno;
            errno = 7;
            Results[1] = puts("");
            Errnos[1] = errno;
        }
        EndPutsOutput(&Redirect);
        if (Redirect.Setup && Redirect.FlushOk)
            Count = ReadPutsCapture(Path, Output, sizeof(Output));
        _unlink(Path);
    }

    ok(Redirect.Setup == 1, "narrow line output setup failed\n");
    ok(Redirect.FlushOk, "narrow line output flush failed\n");
    ok(Redirect.RestoreOk, "narrow line stdout restoration failed\n");
    ok(Count == sizeof(ExpectedLines), "narrow line count %d expected %u\n", Count, (unsigned)sizeof(ExpectedLines));
    if (Count == sizeof(ExpectedLines))
        ok(memcmp(Output, ExpectedLines, sizeof(ExpectedLines)) == 0, "narrow line bytes differ\n");
    ok(Results[0] == 0, "narrow abc result %d\n", Results[0]);
    ok(Errnos[0] == 7, "narrow abc errno %d\n", Errnos[0]);
    ok(Results[1] == 0, "narrow empty result %d\n", Results[1]);
    ok(Errnos[1] == 7, "narrow empty errno %d\n", Errnos[1]);
    if (!Redirect.RestoreOk)
        return;

    memset(Output, 1, sizeof(Output));
    ResetPutsRedirect(&Redirect);
    Count = -1;
    if (CreateStdioPutsPath(Path, sizeof(Path), "high"))
    {
        Redirect = BeginPutsOutput(Path, 0);
        if (Redirect.Setup)
        {
            errno = 7;
            Results[2] = puts(HighBytes);
            Errnos[2] = errno;
        }
        EndPutsOutput(&Redirect);
        if (Redirect.Setup && Redirect.FlushOk)
            Count = ReadPutsCapture(Path, Output, sizeof(Output));
        _unlink(Path);
    }

    ok(Redirect.Setup == 1, "narrow high-byte output setup failed\n");
    ok(Redirect.FlushOk, "narrow high-byte output flush failed\n");
    ok(Redirect.RestoreOk, "narrow high-byte stdout restoration failed\n");
    ok(Count == sizeof(ExpectedHigh), "narrow high-byte count %d expected %u\n", Count, (unsigned)sizeof(ExpectedHigh));
    if (Count == sizeof(ExpectedHigh))
        ok(memcmp(Output, ExpectedHigh, sizeof(ExpectedHigh)) == 0, "narrow high-byte bytes differ\n");
    ok(Results[2] == 0, "narrow high-byte result %d\n", Results[2]);
    ok(Errnos[2] == 7, "narrow high-byte errno %d\n", Errnos[2]);
}
