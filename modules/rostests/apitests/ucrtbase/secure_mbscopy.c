/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise secure multibyte string copy validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#include <string.h>

typedef errno_t (__cdecl *FullFn)(unsigned char *, size_t, const unsigned char *);
typedef errno_t (__cdecl *FullLFn)(unsigned char *, size_t, const unsigned char *, _locale_t);
typedef errno_t (__cdecl *CountFn)(unsigned char *, size_t, const unsigned char *, size_t);
typedef errno_t (__cdecl *CountLFn)(unsigned char *, size_t, const unsigned char *, size_t, _locale_t);
typedef errno_t (__cdecl *CopyFn)(unsigned char *, size_t, const unsigned char *, size_t, _locale_t);

static FullFn p_mbscpy_s;
static FullLFn p_mbscpy_s_l;
static CountFn p_mbsncpy_s, p_mbsnbcpy_s;
static CountLFn p_mbsncpy_s_l, p_mbsnbcpy_s_l;
static unsigned InvalidParameters;
static volatile size_t ZeroSize;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static errno_t __cdecl CopyFull(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbscpy_s(d, n, s);
}
static errno_t __cdecl CopyFullL(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbscpy_s_l(d, n, s, l);
}
static errno_t __cdecl CopyN(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbsncpy_s(d, n, s, count);
}
static errno_t __cdecl CopyNL(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbsncpy_s_l(d, n, s, count, l);
}
static errno_t __cdecl CopyNB(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbsnbcpy_s(d, n, s, count);
}
static errno_t __cdecl CopyNBL(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbsnbcpy_s_l(d, n, s, count, l);
}

static unsigned HexValue(char Digit)
{
    if (Digit >= '0' && Digit <= '9')
        return Digit - '0';
    return Digit - 'a' + 10;
}

static int Matches(const unsigned char *Buffer, const char *ExpectedHex)
{
    size_t i;

    for (i = 0; i < 12; ++i)
    {
        unsigned Expected = (HexValue(ExpectedHex[i * 2]) << 4) | HexValue(ExpectedHex[i * 2 + 1]);
        if (Buffer[i] != Expected)
            return 0;
    }
    return 1;
}

static void RunCopy(const char *Name, CopyFn Copy, int NullDestination,
                    size_t Size, const unsigned char *Source, size_t Count,
                    _locale_t Locale, errno_t ExpectedResult, int ExpectedErrno,
                    unsigned ExpectedHandlers, const char *ExpectedHex)
{
    unsigned char Destination[12];
    errno_t Result;
    int Error;

    memset(Destination, 0x55, sizeof(Destination));
    InvalidParameters = 0;
    errno = 7;
    Result = Copy(NullDestination ? NULL : Destination, Size, Source, Count, Locale);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(Matches(Destination, ExpectedHex), "%s produced unexpected destination bytes\n", Name);
}

#define PC(name, fn, nulldst, size, src, count, loc, result, error, handlers, hex) \
    RunCopy(name, fn, nulldst, size, src, count, loc, result, error, handlers, hex)

START_TEST(secure_mbscopy)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char DbAscii[] = {0x83,0x41,'x',0};
    static const unsigned char LoneLead[] = {0x83,0};
    static const unsigned char LeadEndAscii[] = {'a',0x83,0};
    static const unsigned char MixDb[] = {'a',0x83,0x41,'x',0};
    static const unsigned char MidLoneLead[] = {'a',0x83,0};
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    _locale_t Japanese;

    p_mbscpy_s = (FullFn)GetProcAddress(Ucrt, "_mbscpy_s");
    p_mbscpy_s_l = (FullLFn)GetProcAddress(Ucrt, "_mbscpy_s_l");
    p_mbsncpy_s = (CountFn)GetProcAddress(Ucrt, "_mbsncpy_s");
    p_mbsncpy_s_l = (CountLFn)GetProcAddress(Ucrt, "_mbsncpy_s_l");
    p_mbsnbcpy_s = (CountFn)GetProcAddress(Ucrt, "_mbsnbcpy_s");
    p_mbsnbcpy_s_l = (CountLFn)GetProcAddress(Ucrt, "_mbsnbcpy_s_l");
    ok(p_mbscpy_s != NULL, "_mbscpy_s export is missing\n");
    ok(p_mbscpy_s_l != NULL, "_mbscpy_s_l export is missing\n");
    ok(p_mbsncpy_s != NULL, "_mbsncpy_s export is missing\n");
    ok(p_mbsncpy_s_l != NULL, "_mbsncpy_s_l export is missing\n");
    ok(p_mbsnbcpy_s != NULL, "_mbsnbcpy_s export is missing\n");
    ok(p_mbsnbcpy_s_l != NULL, "_mbsnbcpy_s_l export is missing\n");
    if (!p_mbscpy_s || !p_mbscpy_s_l || !p_mbsncpy_s || !p_mbsncpy_s_l || !p_mbsnbcpy_s || !p_mbsnbcpy_s_l)
        return;
    ok(_setmbcp(932) == 0, "could not select CP932\n");
    Japanese = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(Japanese != NULL, "could not create Japanese CP932 locale\n");
    if (!Japanese)
        return;
    _set_invalid_parameter_handler(CountInvalidParameter);

    PC("cpy-basic", CopyFull, 0, 8, (const unsigned char *)"abc", 0, NULL, 0, 7, 0, "616263005555555555555555");
    PC("cpy-exact", CopyFull, 0, 4, (const unsigned char *)"abc", 0, NULL, 0, 7, 0, "616263005555555555555555");
    PC("cpy-short", CopyFull, 0, 3, (const unsigned char *)"abc", 0, NULL, ERANGE, ERANGE, 1, "006263555555555555555555");
    PC("cpy-empty", CopyFull, 0, 4, Empty, 0, NULL, 0, 7, 0, "005555555555555555555555");
    PC("cpy-nulldst", CopyFull, 1, 4, (const unsigned char *)"abc", 0, NULL, EINVAL, EINVAL, 1, "555555555555555555555555");
    PC("cpy-zerosize", CopyFull, 0, ZeroSize, (const unsigned char *)"abc", 0, NULL, EINVAL, EINVAL, 1, "555555555555555555555555");
    PC("cpy-nullsrc", CopyFull, 0, 4, NULL, 0, NULL, EINVAL, EINVAL, 1, "005555555555555555555555");
    PC("cpy-dbfit", CopyFull, 0, 4, DbAscii, 0, NULL, 0, 7, 0, "834178005555555555555555");
    PC("cpy-dbroom", CopyFull, 0, 8, DbAscii, 0, NULL, 0, 7, 0, "834178005555555555555555");
    PC("cpy-lonelead", CopyFull, 0, 8, LoneLead, 0, NULL, EILSEQ, EILSEQ, 0, "000055555555555555555555");
    PC("cpy-leadend", CopyFull, 0, 8, LeadEndAscii, 0, NULL, EILSEQ, EILSEQ, 0, "610000555555555555555555");
    PC("cpyl-db", CopyFullL, 0, 8, DbAscii, 0, Japanese, 0, 7, 0, "834178005555555555555555");

    PC("ncpy-basic", CopyN, 0, 8, (const unsigned char *)"abcd", 3, NULL, 0, 7, 0, "616263005555555555555555");
    PC("ncpy-exact", CopyN, 0, 4, (const unsigned char *)"abcd", 3, NULL, 0, 7, 0, "616263005555555555555555");
    PC("ncpy-short", CopyN, 0, 3, (const unsigned char *)"abcd", 3, NULL, ERANGE, ERANGE, 1, "006263555555555555555555");
    PC("ncpy-trunc", CopyN, 0, 3, (const unsigned char *)"abcd", _TRUNCATE, NULL, STRUNCATE, 7, 0, "616200555555555555555555");
    PC("ncpy-truncfit", CopyN, 0, 4, (const unsigned char *)"abcd", _TRUNCATE, NULL, STRUNCATE, 7, 0, "616263005555555555555555");
    PC("ncpy-count0", CopyN, 0, 4, (const unsigned char *)"abcd", 0, NULL, 0, 7, 0, "005555555555555555555555");
    PC("ncpy-nullquery", CopyN, 1, 0, (const unsigned char *)"abcd", 0, NULL, 0, 7, 0, "555555555555555555555555");
    PC("ncpy-nulldst", CopyN, 1, 4, (const unsigned char *)"abcd", 3, NULL, EINVAL, EINVAL, 1, "555555555555555555555555");
    PC("ncpy-zerosize", CopyN, 0, ZeroSize, (const unsigned char *)"abcd", 3, NULL, EINVAL, EINVAL, 1, "555555555555555555555555");
    PC("ncpy-nullsrc", CopyN, 0, 4, NULL, 3, NULL, EINVAL, EINVAL, 1, "005555555555555555555555");
    PC("ncpy-dbchar1", CopyN, 0, 8, DbAscii, 1, NULL, 0, 7, 0, "834100555555555555555555");
    PC("ncpy-dbchar2", CopyN, 0, 8, DbAscii, 2, NULL, 0, 7, 0, "834178005555555555555555");
    PC("ncpy-dblimit", CopyN, 0, 3, DbAscii, 2, NULL, ERANGE, ERANGE, 1, "004178555555555555555555");
    PC("ncpy-lonelead", CopyN, 0, 8, LoneLead, 1, NULL, EILSEQ, EILSEQ, 0, "005555555555555555555555");
    PC("ncpy-mixchar1", CopyN, 0, 8, MixDb, 1, NULL, 0, 7, 0, "610055555555555555555555");
    PC("ncpy-mixchar2", CopyN, 0, 8, MixDb, 2, NULL, 0, 7, 0, "618341005555555555555555");
    PC("ncpy-countlarge", CopyN, 0, 8, DbAscii, 10, NULL, 0, 7, 0, "834178005555555555555555");
    PC("ncpy-dbfullshort", CopyN, 0, 2, DbAscii, 1, NULL, ERANGE, ERANGE, 1, "005555555555555555555555");
    PC("ncpy-truncdb2", CopyN, 0, 2, DbAscii, _TRUNCATE, NULL, STRUNCATE, 7, 0, "004155555555555555555555");
    PC("ncpy-truncdb3", CopyN, 0, 3, DbAscii, _TRUNCATE, NULL, STRUNCATE, 7, 0, "834100555555555555555555");
    PC("ncpy-truncmix4", CopyN, 0, 4, MixDb, _TRUNCATE, NULL, STRUNCATE, 7, 0, "618341005555555555555555");
    PC("ncpy-malmid", CopyN, 0, 8, MidLoneLead, 2, NULL, EILSEQ, EILSEQ, 0, "610055555555555555555555");
    PC("ncpyl-db", CopyNL, 0, 8, DbAscii, 2, Japanese, 0, 7, 0, "834178005555555555555555");

    PC("nbcpy-basic", CopyNB, 0, 8, (const unsigned char *)"abcd", 3, NULL, 0, 7, 0, "616263005555555555555555");
    PC("nbcpy-exact", CopyNB, 0, 4, (const unsigned char *)"abcd", 3, NULL, 0, 7, 0, "616263005555555555555555");
    PC("nbcpy-short", CopyNB, 0, 3, (const unsigned char *)"abcd", 3, NULL, ERANGE, ERANGE, 1, "006263555555555555555555");
    PC("nbcpy-trunc", CopyNB, 0, 3, (const unsigned char *)"abcd", _TRUNCATE, NULL, STRUNCATE, 7, 0, "616200555555555555555555");
    PC("nbcpy-truncfit", CopyNB, 0, 4, (const unsigned char *)"abcd", _TRUNCATE, NULL, STRUNCATE, 7, 0, "616263005555555555555555");
    PC("nbcpy-count0", CopyNB, 0, 4, (const unsigned char *)"abcd", 0, NULL, 0, 7, 0, "005555555555555555555555");
    PC("nbcpy-nullquery", CopyNB, 1, 0, (const unsigned char *)"abcd", 0, NULL, 0, 7, 0, "555555555555555555555555");
    PC("nbcpy-nulldst", CopyNB, 1, 4, (const unsigned char *)"abcd", 3, NULL, EINVAL, EINVAL, 1, "555555555555555555555555");
    PC("nbcpy-zerosize", CopyNB, 0, ZeroSize, (const unsigned char *)"abcd", 3, NULL, EINVAL, EINVAL, 1, "555555555555555555555555");
    PC("nbcpy-nullsrc", CopyNB, 0, 4, NULL, 3, NULL, EINVAL, EINVAL, 1, "005555555555555555555555");
    PC("nbcpy-db1", CopyNB, 0, 8, DbAscii, 1, NULL, EILSEQ, EILSEQ, 0, "000055555555555555555555");
    PC("nbcpy-db2", CopyNB, 0, 8, DbAscii, 2, NULL, 0, 7, 0, "834100555555555555555555");
    PC("nbcpy-db3", CopyNB, 0, 8, DbAscii, 3, NULL, 0, 7, 0, "834178005555555555555555");
    PC("nbcpy-dblimit", CopyNB, 0, 3, DbAscii, 3, NULL, ERANGE, ERANGE, 1, "004178555555555555555555");
    PC("nbcpy-lonelead", CopyNB, 0, 8, LoneLead, 1, NULL, EILSEQ, EILSEQ, 0, "000055555555555555555555");
    PC("nbcpy-countlarge", CopyNB, 0, 8, DbAscii, 10, NULL, 0, 7, 0, "834178005555555555555555");
    PC("nbcpy-truncdb2", CopyNB, 0, 2, DbAscii, _TRUNCATE, NULL, STRUNCATE, 7, 0, "004155555555555555555555");
    PC("nbcpy-truncdb3", CopyNB, 0, 3, DbAscii, _TRUNCATE, NULL, STRUNCATE, 7, 0, "834100555555555555555555");
    PC("nbcpyl-db", CopyNBL, 0, 8, DbAscii, 3, Japanese, 0, 7, 0, "834178005555555555555555");
    _free_locale(Japanese);
}
