/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate secure wide line input
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <wchar.h>
#include "stdio_gets_testlib.h"

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static size_t PackWide(const wchar_t *Text, unsigned char *Bytes)
{
    size_t Index;

    for (Index = 0; Text[Index] != 0; ++Index)
    {
        Bytes[Index * 2] = (unsigned char)(Text[Index] & 0xff);
        Bytes[Index * 2 + 1] = (unsigned char)(Text[Index] >> 8);
    }
    return Index * 2;
}

START_TEST(stdio_getws_secure)
{
    STDIO_GETS_REDIRECT Redirect = { -1, -1, 0, 1 };
    char Path[MAX_PATH];
    unsigned char Input[64];
    size_t InputLength;
    wchar_t Buffer[8];
    wchar_t *Result1 = NULL;
    wchar_t *Result2 = NULL;
    int Error1 = -1;
    int Error2 = -1;
    int Flags1 = -1;
    int Flags2 = -1;
    int FirstEmpty = 0;
    int Terminated1 = 0;
    int Terminated2 = 0;
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);

    InputLength = PackWide(L"abc\n", Input);
    if (CreateStdioGetsPath(Path, sizeof(Path), "secure-wide"))
    {
        Redirect = BeginGetsInput(Path, Input, InputLength);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = _getws_s(Buffer, ARRAYSIZE(Buffer));
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = WideTerminated(Buffer, ARRAYSIZE(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "secure wide input setup failed\n");
    ok(Redirect.RestoreOk, "secure wide stdin restoration failed\n");
    ok(Result1 == Buffer, "secure wide success result %p buffer %p\n", Result1, Buffer);
    ok(Terminated1, "secure wide success text was not terminated in its buffer\n");
    if (Result1 == Buffer && Terminated1)
        ok(wcscmp(Buffer, L"abc") == 0, "secure wide success text %ls\n", Buffer);
    ok(Error1 == 7, "secure wide success errno %d\n", Error1);
    ok(Flags1 == 0, "secure wide success flags %d\n", Flags1);
    if (!Redirect.RestoreOk)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Error1 = -1;
    Terminated1 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "secure-wide-exact"))
    {
        Redirect = BeginGetsInput(Path, Input, InputLength);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = _getws_s(Buffer, 4);
            Error1 = errno;
            Terminated1 = WideTerminated(Buffer, ARRAYSIZE(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "exact wide input setup failed\n");
    ok(Redirect.RestoreOk, "exact wide stdin restoration failed\n");
    ok(Result1 == Buffer, "exact wide success result %p buffer %p\n", Result1, Buffer);
    ok(Terminated1, "exact wide success text was not terminated in its buffer\n");
    if (Result1 == Buffer && Terminated1)
        ok(wcscmp(Buffer, L"abc") == 0, "exact wide success text %ls\n", Buffer);
    ok(Error1 == 7, "exact wide success errno %d\n", Error1);
    if (!Redirect.RestoreOk)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    InputLength = PackWide(L"abcdef\nnext\n", Input);
    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Result2 = NULL;
    Error1 = -1;
    Error2 = -1;
    Flags1 = -1;
    Flags2 = -1;
    Terminated1 = 0;
    Terminated2 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "secure-wide-long"))
    {
        Redirect = BeginGetsInput(Path, Input, InputLength);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = _getws_s(Buffer, 4);
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            FirstEmpty = (Buffer[0] == 0);
            Terminated1 = WideTerminated(Buffer, ARRAYSIZE(Buffer));
            errno = 7;
            Result2 = _getws_s(Buffer, ARRAYSIZE(Buffer));
            Error2 = errno;
            Flags2 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated2 = WideTerminated(Buffer, ARRAYSIZE(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "long wide input setup failed\n");
    ok(Redirect.RestoreOk, "long wide stdin restoration failed\n");
    ok(Result1 == NULL, "long wide line result not null\n");
    ok(Error1 == ERANGE, "long wide line errno %d expected ERANGE\n", Error1);
    ok(FirstEmpty == 1, "long wide line was not reset\n");
    ok(Terminated1, "long wide line buffer was not terminated\n");
    ok(InvalidParameters == 1, "long wide line handlers %u expected 1\n", InvalidParameters);
    ok(Flags1 == 0, "long wide line flags %d\n", Flags1);
    ok(Result2 == Buffer, "next wide line result %p buffer %p\n", Result2, Buffer);
    ok(Terminated2, "next wide line text was not terminated in its buffer\n");
    if (Result2 == Buffer && Terminated2)
        ok(wcscmp(Buffer, L"next") == 0, "next wide line text %ls\n", Buffer);
    ok(Error2 == 7, "next wide line errno %d\n", Error2);
    ok(Flags2 == 0, "next wide line flags %d\n", Flags2);
    if (!Redirect.RestoreOk)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Error1 = -1;
    Flags1 = -1;
    Terminated1 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "secure-wide-empty"))
    {
        Redirect = BeginGetsInput(Path, Input, 0);
        if (Redirect.Setup)
        {
            wcscpy(Buffer, L"keep");
            errno = 7;
            Result1 = _getws_s(Buffer, ARRAYSIZE(Buffer));
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = WideTerminated(Buffer, ARRAYSIZE(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "secure wide empty input setup failed\n");
    ok(Redirect.RestoreOk, "secure wide empty stdin restoration failed\n");
    ok(Result1 == NULL, "secure wide empty input result not null\n");
    ok(Terminated1, "secure wide empty input buffer was not terminated\n");
    if (Terminated1)
        ok(Buffer[0] == 0, "secure wide empty input first character %u\n", (unsigned)Buffer[0]);
    ok(Error1 == 7, "secure wide empty input errno %d\n", Error1);
    ok(Flags1 == 1, "secure wide empty input flags %d expected eof\n", Flags1);
    if (!Redirect.RestoreOk)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    errno = 7;
    Result1 = _getws_s(NULL, 4);
    Error1 = errno;
    ok(Result1 == NULL, "null wide buffer result not null\n");
    ok(Error1 == EINVAL, "null wide buffer errno %d\n", Error1);
    ok(InvalidParameters == 2, "null wide buffer handlers %u\n", InvalidParameters);
    wcscpy(Buffer, L"keep");
    errno = 7;
    Result1 = _getws_s(Buffer, 0);
    Error1 = errno;
    ok(Result1 == NULL, "zero wide size result not null\n");
    ok(Error1 == EINVAL, "zero wide size errno %d\n", Error1);
    ok(WideTerminated(Buffer, ARRAYSIZE(Buffer)), "zero wide size buffer was not terminated\n");
    if (WideTerminated(Buffer, ARRAYSIZE(Buffer)))
        ok(wcscmp(Buffer, L"keep") == 0, "zero wide size changed buffer %ls\n", Buffer);
    ok(InvalidParameters == 3, "zero wide size handlers %u\n", InvalidParameters);
    _set_invalid_parameter_handler(OldHandler);
}
