/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide stdout line writes
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <wchar.h>
#include "stdio_puts_testlib.h"

START_TEST(stdio_putws)
{
    static const unsigned char ExpectedLines[] = { 'a', 0, 'b', 0, 'c', 0, '\n', 0, '\n', 0 };
    static const unsigned char ExpectedUnicode[] = { 0xac, 0x20, 'A', 0, '\n', 0 };
    STDIO_PUTS_REDIRECT Redirect = { -1, -1, 0, 0, 1 };
    char Path[MAX_PATH];
    unsigned char Output[64] = { 1 };
    int Results[4] = { -99, -99, -99, -99 };
    int Errnos[4] = { -99, -99, -99, -99 };
    int Count = -1;

    if (CreateStdioPutsPath(Path, sizeof(Path), "wide-lines"))
    {
        Redirect = BeginPutsOutput(Path, 0);
        if (Redirect.Setup)
        {
            errno = 7;
            Results[0] = _putws(L"abc");
            Errnos[0] = errno;
            errno = 7;
            Results[1] = _putws(L"");
            Errnos[1] = errno;
        }
        EndPutsOutput(&Redirect);
        if (Redirect.Setup && Redirect.FlushOk)
            Count = ReadPutsCapture(Path, Output, sizeof(Output));
        _unlink(Path);
    }

    ok(Redirect.Setup == 1, "wide line output setup failed\n");
    ok(Redirect.FlushOk, "wide line output flush failed\n");
    ok(Redirect.RestoreOk, "wide line stdout restoration failed\n");
    ok(Count == sizeof(ExpectedLines), "wide line count %d expected %u\n", Count, (unsigned)sizeof(ExpectedLines));
    if (Count == sizeof(ExpectedLines))
        ok(memcmp(Output, ExpectedLines, sizeof(ExpectedLines)) == 0, "wide line bytes differ\n");
    ok(Results[0] == 0, "wide abc result %d\n", Results[0]);
    ok(Errnos[0] == 7, "wide abc errno %d\n", Errnos[0]);
    ok(Results[1] == 0, "wide empty result %d\n", Results[1]);
    ok(Errnos[1] == 7, "wide empty errno %d\n", Errnos[1]);
    if (!Redirect.RestoreOk)
        return;

    memset(Output, 1, sizeof(Output));
    ResetPutsRedirect(&Redirect);
    Count = -1;
    if (CreateStdioPutsPath(Path, sizeof(Path), "wide-unicode"))
    {
        Redirect = BeginPutsOutput(Path, 0);
        if (Redirect.Setup)
        {
            errno = 7;
            Results[2] = _putws(L"\x20ac" L"A");
            Errnos[2] = errno;
        }
        EndPutsOutput(&Redirect);
        if (Redirect.Setup && Redirect.FlushOk)
            Count = ReadPutsCapture(Path, Output, sizeof(Output));
        _unlink(Path);
    }

    ok(Redirect.Setup == 1, "wide unicode output setup failed\n");
    ok(Redirect.FlushOk, "wide unicode output flush failed\n");
    ok(Redirect.RestoreOk, "wide unicode stdout restoration failed\n");
    ok(Count == sizeof(ExpectedUnicode), "wide unicode count %d expected %u\n", Count, (unsigned)sizeof(ExpectedUnicode));
    if (Count == sizeof(ExpectedUnicode))
        ok(memcmp(Output, ExpectedUnicode, sizeof(ExpectedUnicode)) == 0, "wide unicode bytes differ\n");
    ok(Results[2] == 0, "wide unicode result %d\n", Results[2]);
    ok(Errnos[2] == 7, "wide unicode errno %d\n", Errnos[2]);
}
