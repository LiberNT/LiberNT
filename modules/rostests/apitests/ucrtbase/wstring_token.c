/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test standard wide string tokenization with explicit context
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <wchar.h>

static void
CheckWideToken(const char *Name, wchar_t *Base, wchar_t *Result, int ExpectedOffset,
               const wchar_t *ExpectedText, int Error)
{
    if (ExpectedOffset >= 0)
    {
        int PositionMatches = Result == Base + ExpectedOffset;

        ok(PositionMatches, "%s returned pointer %p, expected offset %d\n",
           Name, (void *)Result, ExpectedOffset);
        if (PositionMatches)
            ok(wcscmp(Result, ExpectedText) == 0, "%s returned the wrong token\n", Name);
    }
    else
    {
        ok(Result == NULL, "%s did not return NULL\n", Name);
    }
    ok(Error == 7, "%s left errno %d\n", Name, Error);
}

static wchar_t *
WideTok(wchar_t *String, const wchar_t *Delimiter, wchar_t **Context, int *Error)
{
    wchar_t *Result;

    errno = 7;
    Result = wcstok(String, Delimiter, Context);
    *Error = errno;
    return Result;
}

static void
TestWideBasic(void)
{
    wchar_t Buffer[] = L";one;;two:three;";
    wchar_t *Context = NULL;
    wchar_t *Result;
    int ContextMatches;
    int Error;

    Result = WideTok(Buffer, L";", &Context, &Error);
    CheckWideToken("wide first", Buffer, Result, 1, L"one", Error);
    ContextMatches = Context == Buffer + 5;
    ok(ContextMatches, "wide first context pointer mismatch\n");
    if (!ContextMatches)
        return;

    Result = WideTok(NULL, L";:", &Context, &Error);
    CheckWideToken("wide second", Buffer, Result, 6, L"two", Error);
    ContextMatches = Context == Buffer + 10;
    ok(ContextMatches, "wide second context pointer mismatch\n");
    if (!ContextMatches)
        return;

    Result = WideTok(NULL, L";", &Context, &Error);
    CheckWideToken("wide third", Buffer, Result, 10, L"three", Error);
    ContextMatches = Context == Buffer + 16;
    ok(ContextMatches, "wide third context pointer mismatch\n");
    if (!ContextMatches)
        return;

    Result = WideTok(NULL, L";", &Context, &Error);
    CheckWideToken("wide end", Buffer, Result, -1, NULL, Error);
    ok(Context != NULL, "wide end context should remain non-NULL\n");

    ok(Buffer[4] == 0 && Buffer[9] == 0 && Buffer[15] == 0,
       "wide tokenization did not write the expected terminators\n");
    ok(Buffer[0] == L';' && Buffer[5] == L';' && Buffer[16] == 0,
       "wide tokenization modified an unexpected character\n");
}

static void
TestWideIndependentContexts(void)
{
    wchar_t First[] = L"aa,bb";
    wchar_t Second[] = L"xx;yy";
    wchar_t *FirstContext = NULL;
    wchar_t *SecondContext = NULL;
    wchar_t *Result;
    int FirstContextMatches;
    int SecondContextMatches;
    int Error;

    Result = WideTok(First, L",", &FirstContext, &Error);
    CheckWideToken("independent first a", First, Result, 0, L"aa", Error);
    Result = WideTok(Second, L";", &SecondContext, &Error);
    CheckWideToken("independent first b", Second, Result, 0, L"xx", Error);
    FirstContextMatches = FirstContext == First + 3;
    SecondContextMatches = SecondContext == Second + 3;
    ok(FirstContextMatches, "independent first context pointer mismatch\n");
    ok(SecondContextMatches, "independent second context pointer mismatch\n");
    if (!FirstContextMatches || !SecondContextMatches)
        return;

    Result = WideTok(NULL, L",", &FirstContext, &Error);
    CheckWideToken("independent second a", First, Result, 3, L"bb", Error);
    Result = WideTok(NULL, L";", &SecondContext, &Error);
    CheckWideToken("independent second b", Second, Result, 3, L"yy", Error);
}

static void
CheckWideSingle(const char *Name, const wchar_t *Text, size_t Length,
                const wchar_t *Delimiter, int ExpectedOffset, const wchar_t *ExpectedToken)
{
    wchar_t Buffer[16];
    wchar_t *Context = NULL;
    wchar_t *Result;
    int Error;
    size_t i;

    for (i = 0; i < Length; ++i)
        Buffer[i] = Text[i];
    Result = WideTok(Buffer, Delimiter, &Context, &Error);
    CheckWideToken(Name, Buffer, Result, ExpectedOffset, ExpectedToken, Error);
}

START_TEST(wstring_token)
{
    static const wchar_t Empty[] = L"";
    static const wchar_t AllDelim[] = L",,";
    static const wchar_t EmptyDelimiter[] = L"ab";
    static const wchar_t NoDelimiter[] = L"abc";
    static const wchar_t Leading[] = L",,x";
    static const wchar_t Trailing[] = L"x,,";
    static const wchar_t HighBit[] = { L'x', 0x80, L'y', 0 };

    TestWideBasic();
    TestWideIndependentContexts();

    CheckWideSingle("wide empty input", Empty, ARRAY_SIZE(Empty), L",", -1, NULL);
    CheckWideSingle("wide all delimiters", AllDelim, ARRAY_SIZE(AllDelim), L",", -1, NULL);
    CheckWideSingle("wide empty delimiter", EmptyDelimiter, ARRAY_SIZE(EmptyDelimiter), L"", 0, L"ab");
    CheckWideSingle("wide no delimiter", NoDelimiter, ARRAY_SIZE(NoDelimiter), L",", 0, L"abc");
    CheckWideSingle("wide leading delimiters", Leading, ARRAY_SIZE(Leading), L",", 2, L"x");
    CheckWideSingle("wide trailing delimiters", Trailing, ARRAY_SIZE(Trailing), L",", 0, L"x");
    CheckWideSingle("wide high-bit delimiter", HighBit, ARRAY_SIZE(HighBit), L"\x80", 0, L"x");
}
