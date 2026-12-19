/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate plain multibyte Japanese conversion and byte collation entry points
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#include <string.h>
#include "mbstring_legacy_testlib.h"

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

typedef struct
{
    unsigned int Input;
    unsigned int Output;
    int Error;
} CONVERSION_ROW;

static const CONVERSION_ROW JisToJmsRows[] =
{
    { 0x2121, 0x8140, 7 },
    { 0x2424, 0x82a2, 7 },
    { 0x2546, 0x8365, 7 },
    { 0x2b21, 0x8640, 7 },
    { 0x7e21, 0xef9f, 7 },
    { 0x7e7e, 0xeffc, 7 },
    { 0x2021, 0, EILSEQ },
    { 0x2120, 0, EILSEQ },
    { 0x7f21, 0, EILSEQ },
    { 0x217f, 0, EILSEQ },
};

static const CONVERSION_ROW JmsToJisRows[] =
{
    { 0x8140, 0x2121, 7 },
    { 0x82a2, 0x2424, 7 },
    { 0x8365, 0x2546, 7 },
    { 0x8640, 0x2b21, 7 },
    { 0xef9f, 0x7e21, 7 },
    { 0xeffc, 0x7e7e, 7 },
    { 0x8040, 0, EILSEQ },
    { 0x8100, 0, EILSEQ },
    { 0x81ff, 0, EILSEQ },
    { 0xfd40, 0, EILSEQ },
    { 0xfc40, 0, EILSEQ },
};

typedef struct
{
    unsigned int Input;
    int Result;
} BYTE_ROW;

static const BYTE_ROW TrailRows[] =
{
    { 0x00, 0 },
    { 0x3f, 0 },
    { 0x40, 1 },
    { 0x41, 1 },
    { 0x7e, 1 },
    { 0x7f, 0 },
    { 0x80, 1 },
    { 0xfc, 1 },
    { 0xfd, 0 },
    { 0xff, 0 },
};

static const BYTE_ROW HiraRows[] =
{
    { 0x0000, 0 },
    { 0x0041, 0 },
    { 0x0082, 0 },
    { 0x829e, 0 },
    { 0x829f, 1 },
    { 0x82a0, 1 },
    { 0x82f1, 1 },
    { 0x82f2, 0 },
    { 0xffff, 0 },
};

static int SignOf(int Value)
{
    return (Value > 0) - (Value < 0);
}

static void CheckCollation(const char *Name, int Result, int Error, int ExpectedSign)
{
    ok(SignOf(Result) == ExpectedSign,
       "%s: expected sign %d, got %d\n", Name, ExpectedSign, Result);
    ok(Error == 7, "%s errno %d\n", Name, Error);
}

#define CHECK_COLLATION(Call, ExpectedSign) \
    do \
    { \
        int Result; \
        int Error; \
        errno = 7; \
        Result = (Call); \
        Error = errno; \
        CheckCollation(#Call, Result, Error, ExpectedSign); \
    } while (0)

static void CheckInvalidCollation(const char *Name, int Result, int Error)
{
    ok(Result == _NLSCMPERROR, "%s result %d\n", Name, Result);
    ok(Error == EINVAL, "%s errno %d\n", Name, Error);
}

#define CHECK_INVALID_COLLATION(Call) \
    do \
    { \
        int Result; \
        int Error; \
        errno = 7; \
        Result = (Call); \
        Error = errno; \
        CheckInvalidCollation(#Call, Result, Error); \
    } while (0)

static void CheckConversion(const char *Name, unsigned int Input, unsigned int Expected, int ExpectedError)
{
    unsigned int Result;
    int Error;

    errno = 7;
    if (!strcmp(Name, "_mbcjistojms"))
        Result = _mbcjistojms(Input);
    else
        Result = _mbcjmstojis(Input);
    Error = errno;
    ok(Result == Expected, "%s input %#x: expected %#x, got %#x\n",
       Name, Input, Expected, Result);
    ok(Error == ExpectedError, "%s input %#x: expected errno %d, got %d\n",
       Name, Input, ExpectedError, Error);
}

static void CheckTrail(unsigned int Byte, int Expected)
{
    int Result;
    int Error;

    errno = 7;
    Result = _ismbbtrail(Byte);
    Error = errno;
    ok(Result == Expected, "_ismbbtrail byte %#x: expected %d, got %d\n",
       Byte, Expected, Result);
    ok(Error == 7, "_ismbbtrail byte %#x errno %d\n", Byte, Error);
}

static void CheckHira(unsigned int Input, int Expected)
{
    int Result;
    int Error;

    errno = 7;
    Result = _ismbchira(Input);
    Error = errno;
    ok(Result == Expected, "_ismbchira input %#x: expected %d, got %d\n",
       Input, Expected, Result);
    ok(Error == 7, "_ismbchira input %#x errno %d\n", Input, Error);
}

static void TestMbstringPlainjis(void)
{
    MBSTRING_LEGACY_STATE State;
    const char *LocaleName;
    int Original;
    int SetResult;
    int Current;
    size_t Index;

    if (!EnterMbstringLegacyState(&State, CountInvalidParameter, "mbstring_plainjis"))
    {
        LeaveMbstringLegacyState(&State, "mbstring_plainjis");
        return;
    }

    CHECK_COLLATION(_mbsnbcoll(NULL, NULL, 0), 0);
    CHECK_COLLATION(_mbsnbicoll(NULL, NULL, 0), 0);
    CHECK_COLLATION(_mbsnbcoll((const unsigned char *)"abc", (const unsigned char *)"abd", 2), 0);
    CHECK_COLLATION(_mbsnbcoll((const unsigned char *)"abc", (const unsigned char *)"abd", 3), -1);
    CHECK_COLLATION(_mbsnbcoll((const unsigned char *)"abd", (const unsigned char *)"abc", 3), 1);
    CHECK_COLLATION(_mbsnbicoll((const unsigned char *)"ABC", (const unsigned char *)"abc", 3), 0);
    CHECK_COLLATION(_mbsnbicoll((const unsigned char *)"ABC", (const unsigned char *)"abd", 3), -1);

    CHECK_INVALID_COLLATION(_mbsnbcoll(NULL, (const unsigned char *)"a", 1));
    CHECK_INVALID_COLLATION(_mbsnbcoll((const unsigned char *)"a", NULL, 1));
    CHECK_INVALID_COLLATION(_mbsnbcoll((const unsigned char *)"a", (const unsigned char *)"a", (size_t)INT_MAX + 1));
    CHECK_INVALID_COLLATION(_mbsnbicoll(NULL, (const unsigned char *)"a", 1));
    CHECK_INVALID_COLLATION(_mbsnbicoll((const unsigned char *)"a", NULL, 1));
    CHECK_INVALID_COLLATION(_mbsnbicoll((const unsigned char *)"a", (const unsigned char *)"a", (size_t)INT_MAX + 1));
    ok(InvalidParameters == 6, "collation invalid handlers %u expected 6\n", InvalidParameters);

    errno = 7;
    ok(_mbcjistojms(0x2121) == 0x2121, "inactive mbcp JIS conversion\n");
    ok(errno == 7, "inactive mbcp JIS conversion errno %d\n", errno);
    errno = 7;
    ok(_mbcjmstojis(0x8140) == 0x8140, "inactive mbcp Shift-JIS conversion\n");
    ok(errno == 7, "inactive mbcp Shift-JIS conversion errno %d\n", errno);
    for (Index = 0; Index < ARRAYSIZE(TrailRows); ++Index)
        CheckTrail(TrailRows[Index].Input, 0);
    for (Index = 0; Index < ARRAYSIZE(HiraRows); ++Index)
        CheckHira(HiraRows[Index].Input, 0);

    LocaleName = setlocale(LC_CTYPE, "Japanese_Japan.932");
    ok(LocaleName != NULL && strcmp(LocaleName, "Japanese_Japan.932") == 0,
       "Could not select the Japanese character locale: %s\n", LocaleName ? LocaleName : "null");
    Original = _getmbcp();
    SetResult = _setmbcp(932);
    Current = _getmbcp();
    ok(Original == 0 && SetResult == 0 && Current == 932,
       "Expected original/set/current MBCP 0/0/932, got %d/%d/%d\n",
       Original, SetResult, Current);
    if (!LocaleName || strcmp(LocaleName, "Japanese_Japan.932") != 0 ||
        Original != 0 || SetResult != 0 || Current != 932)
    {
        LeaveMbstringLegacyState(&State, "mbstring_plainjis");
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(JisToJmsRows); ++Index)
        CheckConversion("_mbcjistojms", JisToJmsRows[Index].Input,
                        JisToJmsRows[Index].Output, JisToJmsRows[Index].Error);
    for (Index = 0; Index < ARRAYSIZE(JmsToJisRows); ++Index)
        CheckConversion("_mbcjmstojis", JmsToJisRows[Index].Input,
                        JmsToJisRows[Index].Output, JmsToJisRows[Index].Error);
    for (Index = 0; Index < ARRAYSIZE(TrailRows); ++Index)
        CheckTrail(TrailRows[Index].Input, TrailRows[Index].Result);
    for (Index = 0; Index < ARRAYSIZE(HiraRows); ++Index)
        CheckHira(HiraRows[Index].Input, HiraRows[Index].Result);

    LeaveMbstringLegacyState(&State, "mbstring_plainjis");
}

START_TEST(mbstring_plainjis_child)
{
    if (getenv("UCRTBASE_MBSTRING_LEGACY_ISOLATED") == NULL)
        return;
    TestMbstringPlainjis();
}

START_TEST(mbstring_plainjis)
{
    RunMbstringLegacyIsolated("mbstring_plainjis", "mbstring_plainjis_child");
}
