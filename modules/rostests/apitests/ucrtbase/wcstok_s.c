/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise independent wcstok_s contexts
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

typedef wchar_t *(__cdecl *TokenFn)(wchar_t *, const wchar_t *, wchar_t **);

static unsigned int InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

static unsigned int
HexValue(char Digit)
{
    if (Digit >= '0' && Digit <= '9')
        return Digit - '0';
    return Digit - 'a' + 10;
}

static int
BufferMatches(const wchar_t *Buffer, const char *ExpectedHex, size_t Count)
{
    for (size_t i = 0; i < Count; ++i)
    {
        unsigned int Expected = 0;
        for (unsigned int Digit = 0; Digit < 4; ++Digit)
            Expected = (Expected << 4) | HexValue(ExpectedHex[i * 4 + Digit]);
        if ((unsigned int)Buffer[i] != Expected)
            return 0;
    }
    return 1;
}

static void
RunValidationCase(TokenFn Token, const char *Name, const wchar_t *Text, const wchar_t *Control,
                  int NullString, int NullControl, int NullContext,
                  int TerminatorIndex, int SeedIndex,
                  int ResultIndex, int ContextIndex,
                  int ExpectedError, unsigned int ExpectedHandlers,
                  const char *ExpectedHex)
{
    wchar_t Buffer[10];
    wchar_t *Context = NULL;
    wchar_t *Result;
    int Error;

    for (size_t i = 0; i < ARRAYSIZE(Buffer); ++i)
        Buffer[i] = 0x5555;
    wcscpy(Buffer, Text);
    if (TerminatorIndex >= 0)
        Buffer[TerminatorIndex] = 0;
    if (SeedIndex >= 0)
        Context = Buffer + SeedIndex;

    InvalidParameters = 0;
    errno = 7;
    Result = Token(NullString ? NULL : Buffer,
                   NullControl ? NULL : Control,
                   NullContext ? NULL : &Context);
    Error = errno;

    if (ResultIndex >= 0)
        ok(Result == Buffer + ResultIndex, "%s returned the wrong token\n", Name);
    else
        ok(Result == NULL, "%s did not return NULL\n", Name);

    if (ContextIndex != -2)
    {
        if (ContextIndex >= 0)
            ok(Context == Buffer + ContextIndex, "%s left the wrong context\n", Name);
        else
            ok(Context == NULL, "%s did not leave a NULL context\n", Name);
    }
    ok(Error == ExpectedError, "%s left errno %d\n", Name, Error);
    ok(InvalidParameters == ExpectedHandlers, "%s invoked the handler %u times\n", Name, InvalidParameters);
    ok(BufferMatches(Buffer, ExpectedHex, ARRAYSIZE(Buffer)), "%s produced unexpected buffer words\n", Name);
}

static void
RunValidationCases(TokenFn Token)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    RunValidationCase(Token, "basic", L";;ab,cd;", L";,", 0, 0, 0, -1, -1,
                      2, 5, 7, 0, "003b003b00610062000000630064003b00005555");
    RunValidationCase(Token, "seeded", L"ab,cd", L",", 1, 0, 0, 2, 3,
                      3, 5, 7, 0, "0061006200000063006400005555555555555555");
    RunValidationCase(Token, "empty", L"", L",", 0, 0, 0, -1, -1,
                      -1, 0, 7, 0, "0000555555555555555555555555555555555555");
    RunValidationCase(Token, "alldelim", L";;", L";", 0, 0, 0, -1, -1,
                      -1, 2, 7, 0, "003b003b00005555555555555555555555555555");
    RunValidationCase(Token, "emptyctl", L"ab", L"", 0, 0, 0, -1, -1,
                      0, 2, 7, 0, "0061006200005555555555555555555555555555");
    RunValidationCase(Token, "unicode", L"x\x03b1" L"y", L"\x03b1", 0, 0, 0, -1, -1,
                      0, 2, 7, 0, "0078000000790000555555555555555555555555");
    RunValidationCase(Token, "nullctx", L"ab", L",", 0, 0, 1, -1, -1,
                      -1, -2, EINVAL, 1, "0061006200005555555555555555555555555555");
    RunValidationCase(Token, "nullctl", L"ab", L",", 0, 1, 0, -1, -1,
                      -1, -1, EINVAL, 1, "0061006200005555555555555555555555555555");
    RunValidationCase(Token, "nullstart", L"ab", L",", 1, 0, 0, -1, -1,
                      -1, -1, EINVAL, 1, "0061006200005555555555555555555555555555");

    _set_thread_local_invalid_parameter_handler(Previous);
}

START_TEST(wcstok_s)
{
    TokenFn Token = (TokenFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "wcstok_s");
    wchar_t First[] = { L';', L';', 0x03b1, L',', 0x03b2, L';', L';', 0x03b3, L':', 0x03b4, 0 };
    wchar_t Second[] = L"left|right";
    wchar_t *FirstContext = NULL;
    wchar_t *SecondContext = NULL;

    ok(Token != NULL, "wcstok_s export is missing\n");
    if (!Token)
        return;

    ok_ptr(Token(First, L";,", &FirstContext), First + 2);
    ok_int(First[3], 0);
    ok_ptr(Token(Second, L"|", &SecondContext), Second);
    ok_int(Second[4], 0);
    ok_ptr(Token(NULL, L";", &FirstContext), First + 4);
    ok_int(First[5], 0);
    ok_ptr(Token(NULL, L"|", &SecondContext), Second + 5);
    ok_ptr(Token(NULL, L";:", &FirstContext), First + 7);
    ok_int(First[8], 0);
    ok_ptr(Token(NULL, L";:", &FirstContext), First + 9);
    ok_ptr(Token(NULL, L";:", &FirstContext), NULL);
    ok_ptr(Token(NULL, L"|", &SecondContext), NULL);

    RunValidationCases(Token);
}
