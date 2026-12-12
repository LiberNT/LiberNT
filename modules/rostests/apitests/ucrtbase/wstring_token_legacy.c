/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test legacy two-argument wide string tokenization
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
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
LegacyTok(wchar_t *String, const wchar_t *Delimiter, int *Error)
{
    wchar_t *Result;

    errno = 7;
    Result = _wcstok(String, Delimiter);
    *Error = errno;
    return Result;
}

START_TEST(wstring_token_legacy)
{
    wchar_t Buffer[] = L";one;;two:three;";
    wchar_t First[] = L"aa,bb";
    wchar_t Second[] = L"xx;yy";
    wchar_t CrossWide[] = L"w1;w2";
    char CrossNarrow[] = "n1,n2";
    wchar_t *Result;
    char *NarrowResult;
    int Error;

    Result = LegacyTok(Buffer, L";", &Error);
    CheckWideToken("legacy first", Buffer, Result, 1, L"one", Error);
    Result = LegacyTok(NULL, L";:", &Error);
    CheckWideToken("legacy second", Buffer, Result, 6, L"two", Error);
    Result = LegacyTok(NULL, L";", &Error);
    CheckWideToken("legacy third", Buffer, Result, 10, L"three", Error);
    Result = LegacyTok(NULL, L";", &Error);
    CheckWideToken("legacy end", Buffer, Result, -1, NULL, Error);
    Result = LegacyTok(NULL, L";", &Error);
    CheckWideToken("legacy repeated end", Buffer, Result, -1, NULL, Error);
    ok(Buffer[4] == 0 && Buffer[9] == 0 && Buffer[15] == 0,
       "legacy tokenization did not write the expected terminators\n");

    Result = LegacyTok(First, L",", &Error);
    CheckWideToken("legacy restart first", First, Result, 0, L"aa", Error);
    Result = LegacyTok(Second, L";", &Error);
    CheckWideToken("legacy restart second", Second, Result, 0, L"xx", Error);
    Result = LegacyTok(NULL, L";", &Error);
    CheckWideToken("legacy restart continuation", Second, Result, 3, L"yy", Error);

    errno = 7;
    NarrowResult = strtok(CrossNarrow, ",");
    Error = errno;
    ok(NarrowResult == CrossNarrow && strcmp(NarrowResult, "n1") == 0 && Error == 7,
       "narrow cross-state first token mismatch\n");
    Result = LegacyTok(CrossWide, L";", &Error);
    CheckWideToken("wide cross-state first", CrossWide, Result, 0, L"w1", Error);
    errno = 7;
    NarrowResult = strtok(NULL, ",");
    Error = errno;
    ok(NarrowResult == CrossNarrow + 3 && strcmp(NarrowResult, "n2") == 0 && Error == 7,
       "narrow cross-state continuation mismatch\n");
    Result = LegacyTok(NULL, L";", &Error);
    CheckWideToken("wide cross-state continuation", CrossWide, Result, 3, L"w2", Error);
}
