/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate legacy narrow line input
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>

typedef char *(CDECL *GETS)(char *);

typedef struct
{
    int Saved;
    int Input;
    int Setup;
} INPUT_REDIRECT;

static INPUT_REDIRECT BeginInput(const char *Path, const unsigned char *Bytes, size_t Count)
{
    INPUT_REDIRECT Redirect = { -1, -1, 0 };

    _unlink(Path);
    Redirect.Input = _open(Path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, 0666);
    if (Redirect.Input >= 0)
    {
        if (_write(Redirect.Input, Bytes, (unsigned int)Count) == (int)Count)
        {
            _close(Redirect.Input);
            Redirect.Input = _open(Path, _O_RDONLY | _O_BINARY);
        }
        else
        {
            _close(Redirect.Input);
            Redirect.Input = -1;
        }
    }
    if (Redirect.Input >= 0)
    {
        Redirect.Saved = _dup(_fileno(stdin));
        if (Redirect.Saved >= 0 && _dup2(Redirect.Input, _fileno(stdin)) == 0)
        {
            _close(Redirect.Input);
            Redirect.Input = -1;
            Redirect.Setup = 1;
        }
    }
    return Redirect;
}

static void EndInput(const char *Path, INPUT_REDIRECT *Redirect)
{
    if (Redirect->Saved >= 0)
    {
        _dup2(Redirect->Saved, _fileno(stdin));
        _close(Redirect->Saved);
    }
    clearerr(stdin);
    if (Redirect->Input >= 0)
        _close(Redirect->Input);
    _unlink(Path);
}

START_TEST(stdio_gets)
{
    static const unsigned char TwoLines[] = "abc\nxyz";
    static const unsigned char EmptyLine[] = "\n";
    static const unsigned char NoNewline[] = "abc";
    HMODULE Module = GetModuleHandleA(TEST_DLL_NAME);
    GETS p_gets = Module ? (GETS)GetProcAddress(Module, "gets") : NULL;
    INPUT_REDIRECT Redirect;
    char Buffer[32];
    char First[32];
    char *Result1;
    char *Result2;
    int Error1;
    int Error2;
    int Flags1;
    int Flags2;

    ok(p_gets != NULL, "gets export missing\n");
    if (!p_gets)
        return;

    Redirect = BeginInput("ucrtbase-gets-two.bin", TwoLines, sizeof(TwoLines) - 1);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = p_gets(Buffer);
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    strcpy(First, Buffer);
    errno = 7;
    Result2 = p_gets(Buffer);
    Error2 = errno;
    Flags2 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-gets-two.bin", &Redirect);
    ok(Redirect.Setup == 1, "two-line input setup failed\n");
    ok(Result1 != NULL, "first line returned null\n");
    ok(strcmp(First, "abc") == 0, "first line text %s\n", First);
    ok(Error1 == 7, "first line errno %d\n", Error1);
    ok(Flags1 == 0, "first line flags %d\n", Flags1);
    ok(Result2 != NULL, "second line returned null\n");
    ok(strcmp(Buffer, "xyz") == 0, "second line text %s\n", Buffer);
    ok(Error2 == 7, "second line errno %d\n", Error2);
    ok(Flags2 == 1, "second line flags %d expected eof\n", Flags2);

    Redirect = BeginInput("ucrtbase-gets-emptyline.bin", EmptyLine, sizeof(EmptyLine) - 1);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = p_gets(Buffer);
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-gets-emptyline.bin", &Redirect);
    ok(Redirect.Setup == 1, "empty-line input setup failed\n");
    ok(Result1 != NULL, "empty line returned null\n");
    ok(Buffer[0] == '\0', "empty line first character %d\n", (unsigned char)Buffer[0]);
    ok(Error1 == 7, "empty line errno %d\n", Error1);
    ok(Flags1 == 0, "empty line flags %d\n", Flags1);

    Redirect = BeginInput("ucrtbase-gets-nonewline.bin", NoNewline, sizeof(NoNewline) - 1);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = p_gets(Buffer);
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-gets-nonewline.bin", &Redirect);
    ok(Redirect.Setup == 1, "unterminated input setup failed\n");
    ok(Result1 != NULL, "unterminated line returned null\n");
    ok(strcmp(Buffer, "abc") == 0, "unterminated text %s\n", Buffer);
    ok(Error1 == 7, "unterminated errno %d\n", Error1);
    ok(Flags1 == 1, "unterminated flags %d expected eof\n", Flags1);

    Redirect = BeginInput("ucrtbase-gets-empty.bin", NoNewline, 0);
    strcpy(Buffer, "keep");
    errno = 7;
    Result1 = p_gets(Buffer);
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-gets-empty.bin", &Redirect);
    ok(Redirect.Setup == 1, "empty input setup failed\n");
    ok(Result1 == NULL, "empty input result not null\n");
    ok(strcmp(Buffer, "keep") == 0, "empty input changed buffer to %s\n", Buffer);
    ok(Error1 == 7, "empty input errno %d\n", Error1);
    ok(Flags1 == 1, "empty input flags %d expected eof\n", Flags1);
}
