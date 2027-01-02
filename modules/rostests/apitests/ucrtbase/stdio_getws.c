/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate legacy wide line input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <wchar.h>
#include "stdio_gets_testlib.h"

typedef wchar_t *(CDECL *GETWS)(wchar_t *);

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

START_TEST(stdio_getws)
{
    HMODULE Module = GetModuleHandleA(TEST_DLL_NAME);
    GETWS p_getws = Module ? (GETWS)GetProcAddress(Module, "_getws") : NULL;
    STDIO_GETS_REDIRECT Redirect = { -1, -1, 0, 1 };
    char Path[MAX_PATH];
    unsigned char Input[64];
    size_t InputLength;
    wchar_t Buffer[32];
    wchar_t First[32] = L"";
    wchar_t *Result1 = NULL;
    wchar_t *Result2 = NULL;
    int Error1 = -1;
    int Error2 = -1;
    int Flags1 = -1;
    int Flags2 = -1;
    int Terminated1 = 0;
    int Terminated2 = 0;

    ok(p_getws != NULL, "_getws export missing\n");
    if (!p_getws)
        return;

    InputLength = PackWide(L"abc\nxyz", Input);
    if (CreateStdioGetsPath(Path, sizeof(Path), "wide-two-lines"))
    {
        Redirect = BeginGetsInput(Path, Input, InputLength);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = p_getws(Buffer);
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = WideTerminated(Buffer, ARRAYSIZE(Buffer));
            if (Terminated1)
                wcscpy(First, Buffer);
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result2 = p_getws(Buffer);
            Error2 = errno;
            Flags2 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated2 = WideTerminated(Buffer, ARRAYSIZE(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "wide two-line input setup failed\n");
    ok(Redirect.RestoreOk, "wide two-line stdin restoration failed\n");
    ok(Result1 != NULL, "wide first line returned null\n");
    ok(Terminated1, "wide first line was not terminated in its buffer\n");
    if (Result1 && Terminated1)
        ok(wcscmp(First, L"abc") == 0, "wide first line text %ls\n", First);
    ok(Error1 == 7, "wide first line errno %d\n", Error1);
    ok(Flags1 == 0, "wide first line flags %d\n", Flags1);
    ok(Result2 != NULL, "wide second line returned null\n");
    ok(Terminated2, "wide second line was not terminated in its buffer\n");
    if (Result2 && Terminated2)
        ok(wcscmp(Buffer, L"xyz") == 0, "wide second line text %ls\n", Buffer);
    ok(Error2 == 7, "wide second line errno %d\n", Error2);
    ok(Flags2 == 1, "wide second line flags %d expected eof\n", Flags2);
    if (!Redirect.RestoreOk)
        return;

    InputLength = PackWide(L"\n", Input);
    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Error1 = -1;
    Flags1 = -1;
    Terminated1 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "wide-empty-line"))
    {
        Redirect = BeginGetsInput(Path, Input, InputLength);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = p_getws(Buffer);
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = WideTerminated(Buffer, ARRAYSIZE(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "wide empty-line input setup failed\n");
    ok(Redirect.RestoreOk, "wide empty-line stdin restoration failed\n");
    ok(Result1 != NULL, "wide empty line returned null\n");
    ok(Terminated1, "wide empty line was not terminated in its buffer\n");
    if (Result1 && Terminated1)
        ok(Buffer[0] == 0, "wide empty line first character %u\n", (unsigned)Buffer[0]);
    ok(Error1 == 7, "wide empty line errno %d\n", Error1);
    ok(Flags1 == 0, "wide empty line flags %d\n", Flags1);
    if (!Redirect.RestoreOk)
        return;

    InputLength = PackWide(L"abc", Input);
    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Error1 = -1;
    Flags1 = -1;
    Terminated1 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "wide-no-newline"))
    {
        Redirect = BeginGetsInput(Path, Input, InputLength);
        if (Redirect.Setup)
        {
            memset(Buffer, 'x', sizeof(Buffer));
            errno = 7;
            Result1 = p_getws(Buffer);
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = WideTerminated(Buffer, ARRAYSIZE(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "wide unterminated input setup failed\n");
    ok(Redirect.RestoreOk, "wide unterminated stdin restoration failed\n");
    ok(Result1 != NULL, "wide unterminated line returned null\n");
    ok(Terminated1, "wide unterminated line was not terminated in its buffer\n");
    if (Result1 && Terminated1)
        ok(wcscmp(Buffer, L"abc") == 0, "wide unterminated text %ls\n", Buffer);
    ok(Error1 == 7, "wide unterminated errno %d\n", Error1);
    ok(Flags1 == 1, "wide unterminated flags %d expected eof\n", Flags1);
    if (!Redirect.RestoreOk)
        return;

    ResetGetsRedirect(&Redirect);
    Result1 = NULL;
    Error1 = -1;
    Flags1 = -1;
    Terminated1 = 0;
    if (CreateStdioGetsPath(Path, sizeof(Path), "wide-empty"))
    {
        Redirect = BeginGetsInput(Path, Input, 0);
        if (Redirect.Setup)
        {
            wcscpy(Buffer, L"keep");
            errno = 7;
            Result1 = p_getws(Buffer);
            Error1 = errno;
            Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
            Terminated1 = WideTerminated(Buffer, ARRAYSIZE(Buffer));
        }
        EndGetsInput(&Redirect);
        _unlink(Path);
    }
    ok(Redirect.Setup == 1, "wide empty input setup failed\n");
    ok(Redirect.RestoreOk, "wide empty stdin restoration failed\n");
    ok(Result1 == NULL, "wide empty input result not null\n");
    ok(Terminated1, "wide empty input buffer was not terminated\n");
    if (Terminated1)
        ok(wcscmp(Buffer, L"keep") == 0, "wide empty input changed buffer %ls\n", Buffer);
    ok(Error1 == 7, "wide empty input errno %d\n", Error1);
    ok(Flags1 == 1, "wide empty input flags %d expected eof\n", Flags1);
}
