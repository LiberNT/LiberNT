/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate secure narrow line input
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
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

START_TEST(stdio_gets_secure)
{
    static const unsigned char Line[] = "abc\n";
    static const unsigned char LongLines[] = "abcdef\nnext\n";
    STDIO_GETS_REDIRECT Redirect = { -1, -1, 0, 1 };
    char Path[MAX_PATH];
    char Buffer[8];
    char *Result1 = NULL;
    char *Result2 = NULL;
    int Error1 = -1;
    int Error2 = -1;
    int Flags1 = -1;
    int Flags2 = -1;
    int FirstEmpty = 0;
    int Terminated1 = 0;
    int Terminated2 = 0;
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);

    if (CreateStdioGetsPath(Path, sizeof(Path), "secure"))
    {
        Redirect = BeginGetsInput(Path, Line, sizeof(Line) - 1);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = gets_s(Buffer, sizeof(Buffer));
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = NarrowTerminated(Buffer, sizeof(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "secure input setup failed\n");
    ok(Redirect.RestoreOk, "secure stdin restoration failed\n");
    ok(Result1 == Buffer, "secure success result %p buffer %p\n", Result1, Buffer);
    ok(Terminated1, "secure success text was not terminated in its buffer\n");
    if (Result1 == Buffer && Terminated1)
        ok(strcmp(Buffer, "abc") == 0, "secure success text %s\n", Buffer);
    ok(Error1 == 7, "secure success errno %d\n", Error1);
    ok(Flags1 == 0, "secure success flags %d\n", Flags1);
    if (!Redirect.RestoreOk)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Error1 = -1;
    Terminated1 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "secure-exact"))
    {
        Redirect = BeginGetsInput(Path, Line, sizeof(Line) - 1);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = gets_s(Buffer, 4);
            Error1 = errno;
            Terminated1 = NarrowTerminated(Buffer, sizeof(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "exact input setup failed\n");
    ok(Redirect.RestoreOk, "exact stdin restoration failed\n");
    ok(Result1 == Buffer, "exact success result %p buffer %p\n", Result1, Buffer);
    ok(Terminated1, "exact success text was not terminated in its buffer\n");
    if (Result1 == Buffer && Terminated1)
        ok(strcmp(Buffer, "abc") == 0, "exact success text %s\n", Buffer);
    ok(Error1 == 7, "exact success errno %d\n", Error1);
    if (!Redirect.RestoreOk)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Result2 = NULL;
    Error1 = -1;
    Error2 = -1;
    Flags1 = -1;
    Flags2 = -1;
    Terminated1 = 0;
    Terminated2 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "secure-long"))
    {
        Redirect = BeginGetsInput(Path, LongLines, sizeof(LongLines) - 1);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = gets_s(Buffer, 4);
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            FirstEmpty = (Buffer[0] == 0);
            Terminated1 = NarrowTerminated(Buffer, sizeof(Buffer));
            errno = 7;
            Result2 = gets_s(Buffer, sizeof(Buffer));
            Error2 = errno;
            Flags2 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated2 = NarrowTerminated(Buffer, sizeof(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "long input setup failed\n");
    ok(Redirect.RestoreOk, "long stdin restoration failed\n");
    ok(Result1 == NULL, "long line result not null\n");
    ok(Error1 == ERANGE, "long line errno %d expected ERANGE\n", Error1);
    ok(FirstEmpty == 1, "long line was not reset\n");
    ok(Terminated1, "long line buffer was not terminated\n");
    ok(InvalidParameters == 1, "long line handlers %u expected 1\n", InvalidParameters);
    ok(Flags1 == 0, "long line flags %d\n", Flags1);
    ok(Result2 == Buffer, "next line result %p buffer %p\n", Result2, Buffer);
    ok(Terminated2, "next line text was not terminated in its buffer\n");
    if (Result2 == Buffer && Terminated2)
        ok(strcmp(Buffer, "next") == 0, "next line text %s\n", Buffer);
    ok(Error2 == 7, "next line errno %d\n", Error2);
    ok(Flags2 == 0, "next line flags %d\n", Flags2);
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
    if (CreateStdioGetsPath(Path, sizeof(Path), "secure-empty"))
    {
        Redirect = BeginGetsInput(Path, Line, 0);
        if (Redirect.Setup)
        {
            strcpy(Buffer, "keep");
            errno = 7;
            Result1 = gets_s(Buffer, sizeof(Buffer));
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = NarrowTerminated(Buffer, sizeof(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "secure empty input setup failed\n");
    ok(Redirect.RestoreOk, "secure empty stdin restoration failed\n");
    ok(Result1 == NULL, "secure empty input result not null\n");
    ok(Terminated1, "secure empty input buffer was not terminated\n");
    if (Terminated1)
        ok(Buffer[0] == '\0', "secure empty input first character %d\n", (unsigned char)Buffer[0]);
    ok(Error1 == 7, "secure empty input errno %d\n", Error1);
    ok(Flags1 == 1, "secure empty input flags %d expected eof\n", Flags1);
    if (!Redirect.RestoreOk)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    errno = 7;
    Result1 = gets_s(NULL, 4);
    Error1 = errno;
    ok(Result1 == NULL, "null buffer result not null\n");
    ok(Error1 == EINVAL, "null buffer errno %d\n", Error1);
    ok(InvalidParameters == 2, "null buffer handlers %u\n", InvalidParameters);
    strcpy(Buffer, "keep");
    errno = 7;
    Result1 = gets_s(Buffer, 0);
    Error1 = errno;
    ok(Result1 == NULL, "zero size result not null\n");
    ok(Error1 == EINVAL, "zero size errno %d\n", Error1);
    ok(NarrowTerminated(Buffer, sizeof(Buffer)), "zero size buffer was not terminated\n");
    if (NarrowTerminated(Buffer, sizeof(Buffer)))
        ok(strcmp(Buffer, "keep") == 0, "zero size changed buffer %s\n", Buffer);
    ok(InvalidParameters == 3, "zero size handlers %u\n", InvalidParameters);
    _set_invalid_parameter_handler(OldHandler);
}
