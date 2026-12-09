/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate legacy wide line input
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <wchar.h>

typedef wchar_t *(CDECL *GETWS)(wchar_t *);

typedef struct
{
    int Saved;
    int Input;
    int Setup;
} INPUT_REDIRECT;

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

START_TEST(stdio_getws)
{
    HMODULE Module = GetModuleHandleA(TEST_DLL_NAME);
    GETWS p_getws = Module ? (GETWS)GetProcAddress(Module, "_getws") : NULL;
    INPUT_REDIRECT Redirect;
    unsigned char Input[64];
    size_t InputLength;
    wchar_t Buffer[32];
    wchar_t First[32];
    wchar_t *Result1;
    wchar_t *Result2;
    int Error1;
    int Error2;
    int Flags1;
    int Flags2;

    ok(p_getws != NULL, "_getws export missing\n");
    if (!p_getws)
        return;

    InputLength = PackWide(L"abc\nxyz", Input);
    Redirect = BeginInput("ucrtbase-getws-two.bin", Input, InputLength);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = p_getws(Buffer);
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    wcscpy(First, Buffer);
    errno = 7;
    Result2 = p_getws(Buffer);
    Error2 = errno;
    Flags2 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-getws-two.bin", &Redirect);
    ok(Redirect.Setup == 1, "wide two-line input setup failed\n");
    ok(Result1 != NULL, "wide first line returned null\n");
    ok(wcscmp(First, L"abc") == 0, "wide first line text %ls\n", First);
    ok(Error1 == 7, "wide first line errno %d\n", Error1);
    ok(Flags1 == 0, "wide first line flags %d\n", Flags1);
    ok(Result2 != NULL, "wide second line returned null\n");
    ok(wcscmp(Buffer, L"xyz") == 0, "wide second line text %ls\n", Buffer);
    ok(Error2 == 7, "wide second line errno %d\n", Error2);
    ok(Flags2 == 1, "wide second line flags %d expected eof\n", Flags2);

    InputLength = PackWide(L"\n", Input);
    Redirect = BeginInput("ucrtbase-getws-emptyline.bin", Input, InputLength);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = p_getws(Buffer);
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-getws-emptyline.bin", &Redirect);
    ok(Redirect.Setup == 1, "wide empty-line input setup failed\n");
    ok(Result1 != NULL, "wide empty line returned null\n");
    ok(Buffer[0] == 0, "wide empty line first character %u\n", (unsigned)Buffer[0]);
    ok(Error1 == 7, "wide empty line errno %d\n", Error1);
    ok(Flags1 == 0, "wide empty line flags %d\n", Flags1);

    InputLength = PackWide(L"abc", Input);
    Redirect = BeginInput("ucrtbase-getws-nonewline.bin", Input, InputLength);
    memset(Buffer, 'x', sizeof(Buffer));
    errno = 7;
    Result1 = p_getws(Buffer);
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-getws-nonewline.bin", &Redirect);
    ok(Redirect.Setup == 1, "wide unterminated input setup failed\n");
    ok(Result1 != NULL, "wide unterminated line returned null\n");
    ok(wcscmp(Buffer, L"abc") == 0, "wide unterminated text %ls\n", Buffer);
    ok(Error1 == 7, "wide unterminated errno %d\n", Error1);
    ok(Flags1 == 1, "wide unterminated flags %d expected eof\n", Flags1);

    Redirect = BeginInput("ucrtbase-getws-empty.bin", Input, 0);
    wcscpy(Buffer, L"keep");
    errno = 7;
    Result1 = p_getws(Buffer);
    Error1 = errno;
    Flags1 = (feof(stdin) ? 1 : 0) | (ferror(stdin) ? 2 : 0);
    EndInput("ucrtbase-getws-empty.bin", &Redirect);
    ok(Redirect.Setup == 1, "wide empty input setup failed\n");
    ok(Result1 == NULL, "wide empty input result not null\n");
    ok(wcscmp(Buffer, L"keep") == 0, "wide empty input changed buffer %ls\n", Buffer);
    ok(Error1 == 7, "wide empty input errno %d\n", Error1);
    ok(Flags1 == 1, "wide empty input flags %d expected eof\n", Flags1);
}
