/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain narrow string tokenization
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>

static unsigned int
HexValue(char Digit)
{
    if (Digit >= '0' && Digit <= '9')
        return Digit - '0';
    return Digit - 'a' + 10;
}

static int
BufferMatches(const unsigned char *Buffer, const char *ExpectedHex, size_t Count)
{
    size_t i;

    for (i = 0; i < Count; ++i)
    {
        unsigned int Expected = (HexValue(ExpectedHex[i * 2]) << 4) |
                                HexValue(ExpectedHex[i * 2 + 1]);
        if (Buffer[i] != Expected)
            return 0;
    }

    return 1;
}

static void
CheckToken(const char *Name, char *Base, char *Result, int ExpectedOffset,
           const char *ExpectedText, int Error)
{
    if (ExpectedOffset >= 0)
    {
        int PositionMatches = Result == Base + ExpectedOffset;

        ok(PositionMatches, "%s returned pointer %p, expected offset %d\n",
           Name, (void *)Result, ExpectedOffset);
        if (PositionMatches)
            ok(strcmp(Result, ExpectedText) == 0, "%s returned the wrong token\n", Name);
    }
    else
    {
        ok(Result == NULL, "%s did not return NULL\n", Name);
    }
    ok(Error == 7, "%s left errno %d\n", Name, Error);
}

static void
CheckMutation(const char *Name, const char *Buffer, const char *ExpectedHex, size_t Length)
{
    ok(BufferMatches((const unsigned char *)Buffer, ExpectedHex, Length),
       "%s produced unexpected buffer bytes\n", Name);
}

static char *
Tok(char *String, const char *Delimiter, int *Error)
{
    char *Result;

    errno = 7;
    Result = strtok(String, Delimiter);
    *Error = errno;
    return Result;
}

static void
TestBasic(void)
{
    char Buffer[] = ";one;;two:three;";
    char *Result;
    int Error;

    Result = Tok(Buffer, ";", &Error);
    CheckToken("basic first", Buffer, Result, 1, "one", Error);
    Result = Tok(NULL, ";:", &Error);
    CheckToken("basic second", Buffer, Result, 6, "two", Error);
    Result = Tok(NULL, ";", &Error);
    CheckToken("basic third", Buffer, Result, 10, "three", Error);
    Result = Tok(NULL, ";", &Error);
    CheckToken("basic end", Buffer, Result, -1, NULL, Error);
    Result = Tok(NULL, ";", &Error);
    CheckToken("basic repeated end", Buffer, Result, -1, NULL, Error);
    CheckMutation("basic", Buffer, "3b6f6e65003b74776f0074687265650000", sizeof(Buffer));
}

static void
TestRestart(void)
{
    char First[] = "aa,bb";
    char Second[] = "xx;yy";
    char *Result;
    int Error;

    Result = Tok(First, ",", &Error);
    CheckToken("restart first", First, Result, 0, "aa", Error);
    Result = Tok(Second, ";", &Error);
    CheckToken("restart second", Second, Result, 0, "xx", Error);
    Result = Tok(NULL, ";", &Error);
    CheckToken("restart continuation", Second, Result, 3, "yy", Error);
    CheckMutation("restart first buffer", First, "616100626200", sizeof(First));
    CheckMutation("restart second buffer", Second, "787800797900", sizeof(Second));
}

static void
CheckSingle(const char *Name, const char *Text, const char *Delimiter,
            int ExpectedOffset, const char *ExpectedToken, const char *ExpectedHex,
            size_t Length)
{
    char Buffer[32];
    char *Result;
    int Error;

    memcpy(Buffer, Text, Length);
    Result = Tok(Buffer, Delimiter, &Error);
    CheckToken(Name, Buffer, Result, ExpectedOffset, ExpectedToken, Error);
    CheckMutation(Name, Buffer, ExpectedHex, Length);
}

START_TEST(string_token)
{
    TestBasic();
    TestRestart();

    CheckSingle("empty input", "", ",", -1, NULL, "00", 1);
    CheckSingle("all delimiters", ",,", ",", -1, NULL, "2c2c00", 3);
    CheckSingle("empty delimiter", "ab", "", 0, "ab", "616200", 3);
    CheckSingle("no delimiter", "abc", ",", 0, "abc", "61626300", 4);
    CheckSingle("leading delimiters", ",,x", ",", 2, "x", "2c2c7800", 4);
    CheckSingle("trailing delimiters", "x,,", ",", 0, "x", "78002c00", 4);
    CheckSingle("high-bit delimiter", "x\x80" "y", "\x80", 0, "x", "78007900", 4);
}
