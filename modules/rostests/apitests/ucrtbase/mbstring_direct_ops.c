/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate initial-C-locale legacy multibyte comparison and mutation entry points
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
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

static int SignOf(int Value)
{
    return (Value > 0) - (Value < 0);
}

static void CheckCompare(const char *Name, int Result, int Error, int ExpectedSign)
{
    ok(SignOf(Result) == ExpectedSign,
       "%s: expected sign %d, got %d\n", Name, ExpectedSign, Result);
    ok(Error == 7, "%s errno %d\n", Name, Error);
}

#define CHECK_COMPARE(Call, ExpectedSign) \
    do \
    { \
        int Result; \
        int Error; \
        errno = 7; \
        Result = (Call); \
        Error = errno; \
        CheckCompare(#Call, Result, Error, ExpectedSign); \
    } while (0)

static void CheckInvalidCompare(const char *Name, int Result, int Error)
{
    ok(Result == _NLSCMPERROR, "%s result %d\n", Name, Result);
    ok(Error == EINVAL, "%s errno %d\n", Name, Error);
}

#define CHECK_INVALID_COMPARE(Call) \
    do \
    { \
        int Result; \
        int Error; \
        errno = 7; \
        Result = (Call); \
        Error = errno; \
        CheckInvalidCompare(#Call, Result, Error); \
    } while (0)

static void TestMbstringDirectOps(void)
{
    MBSTRING_LEGACY_STATE State;
    unsigned char Buffer[24];
    unsigned char *ResultPointer;
    int Error;

    if (!EnterMbstringLegacyState(&State, CountInvalidParameter, "mbstring_direct_ops"))
    {
        LeaveMbstringLegacyState(&State, "mbstring_direct_ops");
        return;
    }

    CHECK_COMPARE(_mbscmp((const unsigned char *)"abc", (const unsigned char *)"abc"), 0);
    CHECK_COMPARE(_mbscmp((const unsigned char *)"abc", (const unsigned char *)"abd"), -1);
    CHECK_COMPARE(_mbscmp((const unsigned char *)"abd", (const unsigned char *)"abc"), 1);
    CHECK_COMPARE(_mbsicmp((const unsigned char *)"ABC", (const unsigned char *)"abc"), 0);
    CHECK_COMPARE(_mbsicmp((const unsigned char *)"abc", (const unsigned char *)"abd"), -1);
    CHECK_COMPARE(_mbsncmp((const unsigned char *)"abc", (const unsigned char *)"abd", 0), 0);
    CHECK_COMPARE(_mbsncmp((const unsigned char *)"abc", (const unsigned char *)"abd", 2), 0);
    CHECK_COMPARE(_mbsncmp((const unsigned char *)"abc", (const unsigned char *)"abd", 3), -1);
    CHECK_COMPARE(_mbsnicmp((const unsigned char *)"ABC", (const unsigned char *)"abd", 2), 0);
    CHECK_COMPARE(_mbsnicmp((const unsigned char *)"ABC", (const unsigned char *)"abc", 3), 0);

    CHECK_COMPARE(_mbscoll((const unsigned char *)"abc", (const unsigned char *)"abc"), 0);
    CHECK_COMPARE(_mbscoll((const unsigned char *)"abc", (const unsigned char *)"abd"), -1);
    CHECK_COMPARE(_mbsicoll((const unsigned char *)"ABC", (const unsigned char *)"abc"), 0);
    CHECK_COMPARE(_mbsncoll((const unsigned char *)"abc", (const unsigned char *)"abd", 2), 0);
    CHECK_COMPARE(_mbsncoll((const unsigned char *)"abc", (const unsigned char *)"abd", 3), -1);
    CHECK_COMPARE(_mbsnicoll((const unsigned char *)"ABC", (const unsigned char *)"abc", 3), 0);

    CHECK_COMPARE(_mbsnbcmp((const unsigned char *)"abc", (const unsigned char *)"abd", 0), 0);
    CHECK_COMPARE(_mbsnbcmp((const unsigned char *)"abc", (const unsigned char *)"abd", 2), 0);
    CHECK_COMPARE(_mbsnbcmp((const unsigned char *)"abc", (const unsigned char *)"abd", 3), -1);
    CHECK_COMPARE(_mbsnbicmp((const unsigned char *)"ABC", (const unsigned char *)"abc", 3), 0);
    CHECK_COMPARE(_mbsnbicmp((const unsigned char *)"ABC", (const unsigned char *)"abd", 2), 0);

    memset(Buffer, 0xaa, sizeof(Buffer));
    errno = 7;
    ResultPointer = _mbsnbcpy(Buffer, (const unsigned char *)"abcdef", 3);
    Error = errno;
    ok(ResultPointer == Buffer, "_mbsnbcpy count3 return %p/%p\n", ResultPointer, Buffer);
    ok(!memcmp(Buffer, "abc", 3) && Buffer[3] == 0xaa,
       "_mbsnbcpy count3 bytes %02x %02x %02x %02x\n", Buffer[0], Buffer[1], Buffer[2], Buffer[3]);
    ok(Error == 7, "_mbsnbcpy count3 errno %d\n", Error);
    memset(Buffer, 0xaa, sizeof(Buffer));
    ResultPointer = _mbsnbcpy(Buffer, (const unsigned char *)"abcdef", 8);
    ok(ResultPointer == Buffer && !memcmp(Buffer, "abcdef", 6) && Buffer[6] == 0 && Buffer[7] == 0,
       "_mbsnbcpy padded result %s/%02x/%02x\n", Buffer, Buffer[6], Buffer[7]);

    strcpy((char *)Buffer, "ab");
    errno = 7;
    ResultPointer = _mbsnbcat(Buffer, (const unsigned char *)"cdef", 2);
    Error = errno;
    ok(ResultPointer == Buffer && !strcmp((char *)Buffer, "abcd"),
       "_mbsnbcat result %s\n", Buffer);
    ok(Error == 7, "_mbsnbcat errno %d\n", Error);
    strcpy((char *)Buffer, "ab");
    ResultPointer = _mbsnbcat(Buffer, (const unsigned char *)"cdef", 0);
    ok(ResultPointer == Buffer && !strcmp((char *)Buffer, "ab"),
       "_mbsnbcat count0 result %s\n", Buffer);

    strcpy((char *)Buffer, "abcdef");
    errno = 7;
    ResultPointer = _mbsnset(Buffer, 'x', 3);
    Error = errno;
    ok(ResultPointer == Buffer && !strcmp((char *)Buffer, "xxxdef"),
       "_mbsnset count3 result %s\n", Buffer);
    ok(Error == 7, "_mbsnset errno %d\n", Error);
    ResultPointer = _mbsnset(Buffer, 'y', 0);
    ok(ResultPointer == Buffer && !strcmp((char *)Buffer, "xxxdef"),
       "_mbsnset count0 result %s\n", Buffer);
    ResultPointer = _mbsnset(Buffer, 'z', 99);
    ok(ResultPointer == Buffer && !strcmp((char *)Buffer, "zzzzzz"),
       "_mbsnset long count result %s\n", Buffer);

    strcpy((char *)Buffer, "abcdef");
    ResultPointer = _mbsset(Buffer, 'q');
    ok(ResultPointer == Buffer && !strcmp((char *)Buffer, "qqqqqq"),
       "_mbsset result %s\n", Buffer);

    strcpy((char *)Buffer, "abcdef");
    ResultPointer = _mbsnbset(Buffer, 'w', 4);
    ok(ResultPointer == Buffer && !strcmp((char *)Buffer, "wwwwef"),
       "_mbsnbset count4 result %s\n", Buffer);

    errno = 7;
    ok(_mbsspn((const unsigned char *)"ababc", (const unsigned char *)"ab") == 4,
       "_mbsspn matching span\n");
    ok(_mbsspn((const unsigned char *)"xyz", (const unsigned char *)"ab") == 0,
       "_mbsspn empty span\n");
    ok(errno == 7, "_mbsspn errno %d\n", errno);

    CHECK_INVALID_COMPARE(_mbscmp(NULL, (const unsigned char *)"a"));
    CHECK_INVALID_COMPARE(_mbscoll(NULL, (const unsigned char *)"a"));

    errno = 7;
    ok(_mbsnset(NULL, 'x', 0) == NULL, "_mbsnset null count0 result\n");
    ok(errno == 7, "_mbsnset null count0 errno %d\n", errno);
    errno = 7;
    ok(_mbsnset(NULL, 'x', 1) == NULL, "_mbsnset null result\n");
    ok(errno == EINVAL, "_mbsnset null errno %d\n", errno);
    ok(InvalidParameters == 3, "invalid handlers %u expected 3\n", InvalidParameters);
    LeaveMbstringLegacyState(&State, "mbstring_direct_ops");
}

START_TEST(mbstring_direct_ops_child)
{
    if (getenv("UCRTBASE_MBSTRING_LEGACY_ISOLATED") == NULL)
        return;
    TestMbstringDirectOps();
}

START_TEST(mbstring_direct_ops)
{
    RunMbstringLegacyIsolated("mbstring_direct_ops", "mbstring_direct_ops_child");
}
