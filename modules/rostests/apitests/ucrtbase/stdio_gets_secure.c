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

typedef struct
{
    int Saved;
    int Input;
    int Setup;
} INPUT_REDIRECT;

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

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

START_TEST(stdio_gets_secure)
{
    static const unsigned char Line[] = "abc\n";
    static const unsigned char LongLines[] = "abcdef\nnext\n";
    INPUT_REDIRECT Redirect;
    char Buffer[8];
    char *Result1;
    char *Result2;
    int Error1;
    int Error2;
    int Flags1;
    int Flags2;
    int FirstEmpty;

    _set_invalid_parameter_handler(CountInvalidParameter);

    Redirect = BeginInput("ucrtbase-gets-s.bin", Line, sizeof(Line) - 1);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = gets_s(Buffer, sizeof(Buffer));
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-gets-s.bin", &Redirect);
    ok(Redirect.Setup == 1, "secure input setup failed\n");
    ok(Result1 == Buffer, "secure success result %p buffer %p\n", Result1, Buffer);
    ok(strcmp(Buffer, "abc") == 0, "secure success text %s\n", Buffer);
    ok(Error1 == 7, "secure success errno %d\n", Error1);
    ok(Flags1 == 0, "secure success flags %d\n", Flags1);

    Redirect = BeginInput("ucrtbase-gets-exact.bin", Line, sizeof(Line) - 1);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = gets_s(Buffer, 4);
    Error1 = errno;
    EndInput("ucrtbase-gets-exact.bin", &Redirect);
    ok(Redirect.Setup == 1, "exact input setup failed\n");
    ok(Result1 == Buffer, "exact success result %p buffer %p\n", Result1, Buffer);
    ok(strcmp(Buffer, "abc") == 0, "exact success text %s\n", Buffer);
    ok(Error1 == 7, "exact success errno %d\n", Error1);

    Redirect = BeginInput("ucrtbase-gets-long.bin", LongLines, sizeof(LongLines) - 1);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = gets_s(Buffer, 4);
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    FirstEmpty = (Buffer[0] == 0);
    errno = 7;
    Result2 = gets_s(Buffer, sizeof(Buffer));
    Error2 = errno;
    Flags2 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-gets-long.bin", &Redirect);
    ok(Redirect.Setup == 1, "long input setup failed\n");
    ok(Result1 == NULL, "long line result not null\n");
    ok(Error1 == ERANGE, "long line errno %d expected ERANGE\n", Error1);
    ok(FirstEmpty == 1, "long line was not reset\n");
    ok(InvalidParameters == 1, "long line handlers %u expected 1\n", InvalidParameters);
    ok(Flags1 == 0, "long line flags %d\n", Flags1);
    ok(Result2 == Buffer, "next line result %p buffer %p\n", Result2, Buffer);
    ok(strcmp(Buffer, "next") == 0, "next line text %s\n", Buffer);
    ok(Error2 == 7, "next line errno %d\n", Error2);
    ok(Flags2 == 0, "next line flags %d\n", Flags2);

    Redirect = BeginInput("ucrtbase-gets-emptysecure.bin", Line, 0);
    strcpy(Buffer, "keep");
    errno = 7;
    Result1 = gets_s(Buffer, sizeof(Buffer));
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-gets-emptysecure.bin", &Redirect);
    ok(Redirect.Setup == 1, "secure empty input setup failed\n");
    ok(Result1 == NULL, "secure empty input result not null\n");
    ok(Buffer[0] == '\0', "secure empty input first character %d\n", (unsigned char)Buffer[0]);
    ok(Error1 == 7, "secure empty input errno %d\n", Error1);
    ok(Flags1 == 1, "secure empty input flags %d expected eof\n", Flags1);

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
    ok(strcmp(Buffer, "keep") == 0, "zero size changed buffer %s\n", Buffer);
    ok(InvalidParameters == 3, "zero size handlers %u\n", InvalidParameters);
}
