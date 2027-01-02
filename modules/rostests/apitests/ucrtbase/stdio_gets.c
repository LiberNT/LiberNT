/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate legacy narrow line input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include "stdio_gets_testlib.h"

typedef char *(CDECL *GETS)(char *);

START_TEST(stdio_gets)
{
    static const unsigned char TwoLines[] = "abc\nxyz";
    static const unsigned char EmptyLine[] = "\n";
    static const unsigned char NoNewline[] = "abc";
    HMODULE Module = GetModuleHandleA(TEST_DLL_NAME);
    GETS p_gets = Module ? (GETS)GetProcAddress(Module, "gets") : NULL;
    STDIO_GETS_REDIRECT Redirect = { -1, -1, 0, 1 };
    char Path[MAX_PATH];
    char Buffer[32];
    char First[32] = "";
    char *Result1 = NULL;
    char *Result2 = NULL;
    int Error1 = -1;
    int Error2 = -1;
    int Flags1 = -1;
    int Flags2 = -1;
    int Terminated1 = 0;
    int Terminated2 = 0;

    ok(p_gets != NULL, "gets export missing\n");
    if (!p_gets)
        return;

    if (CreateStdioGetsPath(Path, sizeof(Path), "two-lines"))
    {
        Redirect = BeginGetsInput(Path, TwoLines, sizeof(TwoLines) - 1);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = p_gets(Buffer);
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = NarrowTerminated(Buffer, sizeof(Buffer));
            if (Terminated1)
                strcpy(First, Buffer);
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result2 = p_gets(Buffer);
            Error2 = errno;
            Flags2 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated2 = NarrowTerminated(Buffer, sizeof(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "two-line input setup failed\n");
    ok(Redirect.RestoreOk, "two-line stdin restoration failed\n");
    ok(Result1 != NULL, "first line returned null\n");
    ok(Terminated1, "first line was not terminated in its buffer\n");
    if (Result1 && Terminated1)
        ok(strcmp(First, "abc") == 0, "first line text %s\n", First);
    ok(Error1 == 7, "first line errno %d\n", Error1);
    ok(Flags1 == 0, "first line flags %d\n", Flags1);
    ok(Result2 != NULL, "second line returned null\n");
    ok(Terminated2, "second line was not terminated in its buffer\n");
    if (Result2 && Terminated2)
        ok(strcmp(Buffer, "xyz") == 0, "second line text %s\n", Buffer);
    ok(Error2 == 7, "second line errno %d\n", Error2);
    ok(Flags2 == 1, "second line flags %d expected eof\n", Flags2);
    if (!Redirect.RestoreOk)
        return;

    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Error1 = -1;
    Flags1 = -1;
    Terminated1 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "empty-line"))
    {
        Redirect = BeginGetsInput(Path, EmptyLine, sizeof(EmptyLine) - 1);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = p_gets(Buffer);
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = NarrowTerminated(Buffer, sizeof(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "empty-line input setup failed\n");
    ok(Redirect.RestoreOk, "empty-line stdin restoration failed\n");
    ok(Result1 != NULL, "empty line returned null\n");
    ok(Terminated1, "empty line was not terminated in its buffer\n");
    if (Result1 && Terminated1)
        ok(Buffer[0] == '\0', "empty line first character %d\n", (unsigned char)Buffer[0]);
    ok(Error1 == 7, "empty line errno %d\n", Error1);
    ok(Flags1 == 0, "empty line flags %d\n", Flags1);
    if (!Redirect.RestoreOk)
        return;

    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Error1 = -1;
    Flags1 = -1;
    Terminated1 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "no-newline"))
    {
        Redirect = BeginGetsInput(Path, NoNewline, sizeof(NoNewline) - 1);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = p_gets(Buffer);
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = NarrowTerminated(Buffer, sizeof(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "unterminated input setup failed\n");
    ok(Redirect.RestoreOk, "unterminated stdin restoration failed\n");
    ok(Result1 != NULL, "unterminated line returned null\n");
    ok(Terminated1, "unterminated line was not terminated in its buffer\n");
    if (Result1 && Terminated1)
        ok(strcmp(Buffer, "abc") == 0, "unterminated text %s\n", Buffer);
    ok(Error1 == 7, "unterminated errno %d\n", Error1);
    ok(Flags1 == 1, "unterminated flags %d expected eof\n", Flags1);
    if (!Redirect.RestoreOk)
        return;

    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Error1 = -1;
    Flags1 = -1;
    Terminated1 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "empty"))
    {
        Redirect = BeginGetsInput(Path, NoNewline, 0);
        if (Redirect.Setup)
        {
            strcpy(Buffer, "keep");
            errno = 7;
            Result1 = p_gets(Buffer);
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = NarrowTerminated(Buffer, sizeof(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "empty input setup failed\n");
    ok(Redirect.RestoreOk, "empty stdin restoration failed\n");
    ok(Result1 == NULL, "empty input result not null\n");
    ok(Terminated1, "empty input buffer was not terminated\n");
    if (Terminated1)
        ok(strcmp(Buffer, "keep") == 0, "empty input changed buffer to %s\n", Buffer);
    ok(Error1 == 7, "empty input errno %d\n", Error1);
    ok(Flags1 == 1, "empty input flags %d expected eof\n", Flags1);
}
