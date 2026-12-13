/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate legacy multibyte string entry points in the initial C locale
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <mbctype.h>
#include <mbstring.h>
#include <stdlib.h>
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

static void CheckNinc(const unsigned char *String, size_t Count, size_t ExpectedOffset)
{
    const unsigned char *Result;
    int Error;

    errno = 7;
    Result = _mbsninc(String, Count);
    Error = errno;
    ok(Result == String + ExpectedOffset,
       "_mbsninc count %lu: expected offset %lu, got %ld\n",
       (unsigned long)Count, (unsigned long)ExpectedOffset,
       Result ? (long)(Result - String) : -1L);
    ok(Error == 7, "_mbsninc count %lu errno %d\n", (unsigned long)Count, Error);
}

static void CheckLength(const char *String, size_t Count, size_t Expected)
{
    size_t Result;
    int Error;

    errno = 7;
    Result = _mbstrnlen(String, Count);
    Error = errno;
    ok(Result == Expected,
       "_mbstrnlen count %lu: expected %lu, got %lu\n",
       (unsigned long)Count, (unsigned long)Expected, (unsigned long)Result);
    ok(Error == 7, "_mbstrnlen count %lu errno %d\n", (unsigned long)Count, Error);
}

static void TestMbstringDirect(void)
{
    static const unsigned char Text[] = "abcdef";
    static const unsigned char Empty[] = "";
    MBSTRING_LEGACY_STATE State;
    unsigned char Copy[4];
    unsigned char Reverse[16];
    unsigned char Tokens[] = " alpha,beta;;gamma";
    unsigned char *Token;
    size_t Result;
    int Error;

    if (!EnterMbstringLegacyState(&State, CountInvalidParameter, "mbstring_direct"))
    {
        LeaveMbstringLegacyState(&State, "mbstring_direct");
        return;
    }

    errno = 7;
    ok(_mbsninc(NULL, 3) == NULL, "_mbsninc null string did not return null\n");
    ok(errno == 7, "_mbsninc null errno %d\n", errno);
    CheckNinc(Text, 0, 0);
    CheckNinc(Text, 1, 1);
    CheckNinc(Text, 5, 5);
    CheckNinc(Text, 6, 6);
    CheckNinc(Text, 99, 6);
    CheckNinc(Empty, 2, 0);

    errno = 7;
    ok(_mbbtype('A', _MBC_SINGLE) == _MBC_SINGLE, "_mbbtype single\n");
    ok(_mbbtype('A', _MBC_TRAIL) == _MBC_SINGLE, "_mbbtype after trail\n");
    ok(_mbbtype('A', _MBC_LEAD) == _MBC_ILLEGAL, "_mbbtype after lead\n");
    ok(_mbbtype(0x80, _MBC_SINGLE) == _MBC_ILLEGAL, "_mbbtype high C-locale byte\n");
    ok(errno == 7, "_mbbtype errno %d\n", errno);

    errno = 7;
    ok(_mbsbtype(Text, 0) == _MBC_SINGLE, "_mbsbtype first byte\n");
    ok(_mbsbtype(Text, 5) == _MBC_SINGLE, "_mbsbtype last byte\n");
    ok(errno == 7, "_mbsbtype errno %d\n", errno);

    errno = 7;
    ok(_mbctolower('A') == 'a', "_mbctolower A\n");
    ok(_mbctolower('z') == 'z', "_mbctolower z\n");
    ok(_mbctolower('0') == '0', "_mbctolower digit\n");
    ok(_mbctolower(0x80) == 0x80, "_mbctolower high byte\n");
    ok(_mbctolower(0x82a0) == 0x82a0, "_mbctolower C-locale wide input\n");
    ok(errno == 7, "_mbctolower errno %d\n", errno);

    errno = 7;
    ok(_mbctoupper('a') == 'A', "_mbctoupper a\n");
    ok(_mbctoupper('Z') == 'Z', "_mbctoupper Z\n");
    ok(_mbctoupper('0') == '0', "_mbctoupper digit\n");
    ok(_mbctoupper(0x80) == 0x80, "_mbctoupper high byte\n");
    ok(_mbctoupper(0x82a0) == 0x82a0, "_mbctoupper C-locale wide input\n");
    ok(errno == 7, "_mbctoupper errno %d\n", errno);

    errno = 7;
    ok(_mbstrlen("") == 0, "_mbstrlen empty\n");
    ok(_mbstrlen("abcdef") == 6, "_mbstrlen text\n");
    ok(errno == 7, "_mbstrlen errno %d\n", errno);
    CheckLength("abcdef", 0, 0);
    CheckLength("abcdef", 3, 3);
    CheckLength("abcdef", 99, 6);
    CheckLength("", 4, 0);

    memset(Copy, 0xaa, sizeof(Copy));
    errno = 7;
    _mbccpy(Copy, (const unsigned char *)"A");
    Error = errno;
    ok(Copy[0] == 'A' && Copy[1] == 0xaa,
       "_mbccpy narrow byte %02x/%02x\n", Copy[0], Copy[1]);
    ok(Error == 7, "_mbccpy errno %d\n", Error);

    strcpy((char *)Reverse, "abcdef");
    errno = 7;
    ok(_mbsrev(Reverse) == Reverse, "_mbsrev return\n");
    ok(strcmp((char *)Reverse, "fedcba") == 0, "_mbsrev result %s\n", Reverse);
    ok(errno == 7, "_mbsrev errno %d\n", errno);
    strcpy((char *)Reverse, "a");
    ok(_mbsrev(Reverse) == Reverse && strcmp((char *)Reverse, "a") == 0,
       "_mbsrev one byte %s\n", Reverse);
    Reverse[0] = '\0';
    ok(_mbsrev(Reverse) == Reverse && Reverse[0] == '\0', "_mbsrev empty\n");

    errno = 7;
    Token = _mbstok(Tokens, (const unsigned char *)" ,");
    ok(Token != NULL && strcmp((char *)Token, "alpha") == 0,
       "_mbstok first %s\n", Token ? (char *)Token : "(null)");
    Token = _mbstok(NULL, (const unsigned char *)";");
    ok(Token != NULL && strcmp((char *)Token, "beta") == 0,
       "_mbstok second %s\n", Token ? (char *)Token : "(null)");
    Token = _mbstok(NULL, (const unsigned char *)";");
    ok(Token != NULL && strcmp((char *)Token, "gamma") == 0,
       "_mbstok third %s\n", Token ? (char *)Token : "(null)");
    Token = _mbstok(NULL, (const unsigned char *)";");
    ok(Token == NULL, "_mbstok final %s\n", Token ? (char *)Token : "(null)");
    ok(errno == 7, "_mbstok errno %d\n", errno);

    errno = 7;
    Result = _mbstrnlen(NULL, 1);
    Error = errno;
    ok(Result == (size_t)-1, "_mbstrnlen null result %lu\n", (unsigned long)Result);
    ok(Error == EINVAL, "_mbstrnlen null errno %d\n", Error);
    errno = 7;
    Result = _mbstrnlen("abcdef", (size_t)INT_MAX + 1);
    Error = errno;
    ok(Result == (size_t)-1, "_mbstrnlen oversized count result %lu\n", (unsigned long)Result);
    ok(Error == EINVAL, "_mbstrnlen oversized count errno %d\n", Error);
    errno = 7;
    ok(_mbsbtype(NULL, 0) == _MBC_ILLEGAL, "_mbsbtype null result\n");
    ok(errno == EINVAL, "_mbsbtype null errno %d\n", errno);
    memset(Copy, 0xaa, sizeof(Copy));
    errno = 7;
    _mbccpy(Copy, NULL);
    Error = errno;
    ok(Copy[0] == '\0' && Copy[1] == 0xaa,
       "_mbccpy null source byte %02x/%02x\n", Copy[0], Copy[1]);
    ok(Error == EINVAL, "_mbccpy null source errno %d\n", Error);
    errno = 7;
    _mbccpy(NULL, (const unsigned char *)"A");
    Error = errno;
    ok(Error == EINVAL, "_mbccpy null destination errno %d\n", Error);
    ok(InvalidParameters == 5, "invalid handlers %u expected 5\n", InvalidParameters);
    LeaveMbstringLegacyState(&State, "mbstring_direct");
}

START_TEST(mbstring_direct_child)
{
    if (getenv("UCRTBASE_MBSTRING_LEGACY_ISOLATED") == NULL)
        return;
    TestMbstringDirect();
}

START_TEST(mbstring_direct)
{
    RunMbstringLegacyIsolated("mbstring_direct", "mbstring_direct_child");
}
