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

START_TEST(stdio_getws_secure)
{
    INPUT_REDIRECT Redirect;
    unsigned char Input[64];
    size_t InputLength;
    wchar_t Buffer[8];
    wchar_t *Result1;
    wchar_t *Result2;
    int Error1;
    int Error2;
    int Flags1;
    int Flags2;
    int FirstEmpty;

    InputLength = PackWide(L"abc\n", Input);
    _set_invalid_parameter_handler(CountInvalidParameter);

    Redirect = BeginInput("ucrtbase-getws-s.bin", Input, InputLength);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = _getws_s(Buffer, ARRAYSIZE(Buffer));
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-getws-s.bin", &Redirect);
    ok(Redirect.Setup == 1, "secure wide input setup failed\n");
    ok(Result1 == Buffer, "secure wide success result %p buffer %p\n", Result1, Buffer);
    ok(wcscmp(Buffer, L"abc") == 0, "secure wide success text %ls\n", Buffer);
    ok(Error1 == 7, "secure wide success errno %d\n", Error1);
    ok(Flags1 == 0, "secure wide success flags %d\n", Flags1);

    Redirect = BeginInput("ucrtbase-getws-exact.bin", Input, InputLength);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = _getws_s(Buffer, 4);
    Error1 = errno;
    EndInput("ucrtbase-getws-exact.bin", &Redirect);
    ok(Redirect.Setup == 1, "exact wide input setup failed\n");
    ok(Result1 == Buffer, "exact wide success result %p buffer %p\n", Result1, Buffer);
    ok(wcscmp(Buffer, L"abc") == 0, "exact wide success text %ls\n", Buffer);
    ok(Error1 == 7, "exact wide success errno %d\n", Error1);

    InputLength = PackWide(L"abcdef\nnext\n", Input);
    Redirect = BeginInput("ucrtbase-getws-long.bin", Input, InputLength);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = _getws_s(Buffer, 4);
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    FirstEmpty = (Buffer[0] == 0);
    errno = 7;
    Result2 = _getws_s(Buffer, ARRAYSIZE(Buffer));
    Error2 = errno;
    Flags2 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-getws-long.bin", &Redirect);
    ok(Redirect.Setup == 1, "long wide input setup failed\n");
    ok(Result1 == NULL, "long wide line result not null\n");
    ok(Error1 == ERANGE, "long wide line errno %d expected ERANGE\n", Error1);
    ok(FirstEmpty == 1, "long wide line was not reset\n");
    ok(InvalidParameters == 1, "long wide line handlers %u expected 1\n", InvalidParameters);
    ok(Flags1 == 0, "long wide line flags %d\n", Flags1);
    ok(Result2 == Buffer, "next wide line result %p buffer %p\n", Result2, Buffer);
    ok(wcscmp(Buffer, L"next") == 0, "next wide line text %ls\n", Buffer);
    ok(Error2 == 7, "next wide line errno %d\n", Error2);
    ok(Flags2 == 0, "next wide line flags %d\n", Flags2);

    Redirect = BeginInput("ucrtbase-getws-emptysecure.bin", Input, 0);
    wcscpy(Buffer, L"keep");
    errno = 7;
    Result1 = _getws_s(Buffer, ARRAYSIZE(Buffer));
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-getws-emptysecure.bin", &Redirect);
    ok(Redirect.Setup == 1, "secure wide empty input setup failed\n");
    ok(Result1 == NULL, "secure wide empty input result not null\n");
    ok(Buffer[0] == 0, "secure wide empty input first character %u\n", (unsigned)Buffer[0]);
    ok(Error1 == 7, "secure wide empty input errno %d\n", Error1);
    ok(Flags1 == 1, "secure wide empty input flags %d expected eof\n", Flags1);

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
    ok(wcscmp(Buffer, L"keep") == 0, "zero wide size changed buffer %ls\n", Buffer);
    ok(InvalidParameters == 3, "zero wide size handlers %u\n", InvalidParameters);
}
