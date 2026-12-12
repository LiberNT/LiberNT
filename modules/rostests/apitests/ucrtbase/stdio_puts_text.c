/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate stdout line text translation and validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <wchar.h>
#include "stdio_puts_testlib.h"

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    ++InvalidParameters;
}

START_TEST(stdio_puts_text)
{
    static const unsigned char ExpectedText[] = { 'a', '\r', '\n', 'b', '\r', '\n' };
    STDIO_PUTS_REDIRECT Redirect = { -1, -1, 0, 0, 1 };
    char Path[MAX_PATH];
    unsigned char Output[64] = { 1 };
    int Result = -99;
    int Error = -99;
    int Count = -1;
    _invalid_parameter_handler OldHandler;

    if (CreateStdioPutsPath(Path, sizeof(Path), "text-narrow"))
    {
        Redirect = BeginPutsOutput(Path, 1);
        if (Redirect.Setup)
        {
            errno = 7;
            Result = puts("a\nb");
            Error = errno;
        }
        EndPutsOutput(&Redirect);
        if (Redirect.Setup && Redirect.FlushOk)
            Count = ReadPutsCapture(Path, Output, sizeof(Output));
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "text narrow output setup failed\n");
    ok(Redirect.FlushOk, "text narrow output flush failed\n");
    ok(Redirect.RestoreOk, "text narrow stdout restoration failed\n");
    ok(Count == sizeof(ExpectedText), "text narrow count %d expected %u\n", Count, (unsigned)sizeof(ExpectedText));
    if (Count == sizeof(ExpectedText))
        ok(memcmp(Output, ExpectedText, sizeof(ExpectedText)) == 0, "text narrow bytes differ\n");
    ok(Result == 0, "text narrow result %d\n", Result);
    ok(Error == 7, "text narrow errno %d\n", Error);
    if (!Redirect.RestoreOk)
        return;

    memset(Output, 1, sizeof(Output));
    ResetPutsRedirect(&Redirect);
    Result = -99;
    Error = -99;
    Count = -1;
    if (CreateStdioPutsPath(Path, sizeof(Path), "text-wide"))
    {
        Redirect = BeginPutsOutput(Path, 1);
        if (Redirect.Setup)
        {
            errno = 7;
            Result = _putws(L"a\nb");
            Error = errno;
        }
        EndPutsOutput(&Redirect);
        if (Redirect.Setup && Redirect.FlushOk)
            Count = ReadPutsCapture(Path, Output, sizeof(Output));
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "text wide output setup failed\n");
    ok(Redirect.FlushOk, "text wide output flush failed\n");
    ok(Redirect.RestoreOk, "text wide stdout restoration failed\n");
    ok(Count == sizeof(ExpectedText), "text wide count %d expected %u\n", Count, (unsigned)sizeof(ExpectedText));
    if (Count == sizeof(ExpectedText))
        ok(memcmp(Output, ExpectedText, sizeof(ExpectedText)) == 0, "text wide bytes differ\n");
    ok(Result == 0, "text wide result %d\n", Result);
    ok(Error == 7, "text wide errno %d\n", Error);
    if (!Redirect.RestoreOk)
        return;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    errno = 7;
    // cppcheck-suppress nullPointer
    Result = puts(NULL);
    Error = errno;
    ok(Result == EOF, "null puts result %d expected EOF\n", Result);
    ok(Error == EINVAL, "null puts errno %d\n", Error);
    ok(InvalidParameters == 1, "null puts handlers %u\n", InvalidParameters);

    errno = 7;
    // cppcheck-suppress nullPointer
    Result = _putws(NULL);
    Error = errno;
    ok(Result == (int)WEOF, "null _putws result %d expected WEOF\n", Result);
    ok(Error == EINVAL, "null _putws errno %d\n", Error);
    ok(InvalidParameters == 2, "null _putws handlers %u\n", InvalidParameters);
    _set_invalid_parameter_handler(OldHandler);
}
