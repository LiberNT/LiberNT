/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise secure multibyte string append validation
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
typedef errno_t (__cdecl *CatFn)(unsigned char *, size_t, const unsigned char *, size_t, _locale_t);

static FullFn p_mbscat_s;
static FullLFn p_mbscat_s_l;
static CountFn p_mbsncat_s, p_mbsnbcat_s;
static CountLFn p_mbsncat_s_l, p_mbsnbcat_s_l;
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

static errno_t __cdecl CatFull(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbscat_s(d, n, s);
}
static errno_t __cdecl CatFullL(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbscat_s_l(d, n, s, l);
}
static errno_t __cdecl CatN(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbsncat_s(d, n, s, count);
}
static errno_t __cdecl CatNL(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbsncat_s_l(d, n, s, count, l);
}
static errno_t __cdecl CatNB(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbsnbcat_s(d, n, s, count);
}
static errno_t __cdecl CatNBL(unsigned char *d, size_t n, const unsigned char *s, size_t count, _locale_t l)
{
    return p_mbsnbcat_s_l(d, n, s, count, l);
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

static void RunCat(const char *Name, CatFn Cat, const unsigned char *Initial,
                   size_t InitialLength, int Terminate, int NullDestination,
                   size_t Size, const unsigned char *Source, size_t Count,
                   _locale_t Locale, errno_t ExpectedResult, int ExpectedErrno,
                   unsigned ExpectedHandlers, const char *ExpectedHex)
{
    unsigned char Destination[12];
    errno_t Result;
    int Error;

    memset(Destination, 0x55, sizeof(Destination));
    memcpy(Destination, Initial, InitialLength);
    if (Terminate)
        Destination[InitialLength] = 0;
    InvalidParameters = 0;
    errno = 7;
    Result = Cat(NullDestination ? NULL : Destination, Size, Source, Count, Locale);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(Matches(Destination, ExpectedHex), "%s produced unexpected destination bytes\n", Name);
}

#define PC(name, fn, initial, len, term, nulldst, size, src, count, loc, result, error, handlers, hex) \
    RunCat(name, fn, initial, len, term, nulldst, size, src, count, loc, result, error, handlers, hex)

START_TEST(secure_mbscat)
{
    static const unsigned char Ab[] = {'a','b'};
    static const unsigned char DestLead[] = {'a',0x83};
    static const unsigned char Empty[] = {0};
    static const unsigned char DbAscii[] = {0x83,0x41,'x',0};
    static const unsigned char LoneLead[] = {0x83,0};
    static const unsigned char MidLoneLead[] = {'x',0x83,0};
    static const unsigned char MixDb[] = {'x',0x83,0x41,'y',0};
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    _locale_t Japanese;

    p_mbscat_s = (FullFn)GetProcAddress(Ucrt, "_mbscat_s");
    p_mbscat_s_l = (FullLFn)GetProcAddress(Ucrt, "_mbscat_s_l");
    p_mbsncat_s = (CountFn)GetProcAddress(Ucrt, "_mbsncat_s");
    p_mbsncat_s_l = (CountLFn)GetProcAddress(Ucrt, "_mbsncat_s_l");
    p_mbsnbcat_s = (CountFn)GetProcAddress(Ucrt, "_mbsnbcat_s");
    p_mbsnbcat_s_l = (CountLFn)GetProcAddress(Ucrt, "_mbsnbcat_s_l");
    ok(p_mbscat_s != NULL, "_mbscat_s export is missing\n");
    ok(p_mbscat_s_l != NULL, "_mbscat_s_l export is missing\n");
    ok(p_mbsncat_s != NULL, "_mbsncat_s export is missing\n");
    ok(p_mbsncat_s_l != NULL, "_mbsncat_s_l export is missing\n");
    ok(p_mbsnbcat_s != NULL, "_mbsnbcat_s export is missing\n");
    ok(p_mbsnbcat_s_l != NULL, "_mbsnbcat_s_l export is missing\n");
    if (!p_mbscat_s || !p_mbscat_s_l || !p_mbsncat_s || !p_mbsncat_s_l || !p_mbsnbcat_s || !p_mbsnbcat_s_l)
        return;
    ok(_setmbcp(932) == 0, "could not select CP932\n");
    Japanese = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(Japanese != NULL, "could not create Japanese CP932 locale\n");
    if (!Japanese)
        return;
    _set_invalid_parameter_handler(CountInvalidParameter);

    PC("cat-basic", CatFull, Ab, 2, 1, 0, 8, (const unsigned char *)"cd", 0, NULL, 0, 7, 0, "616263640055555555555555");
    PC("cat-exact", CatFull, Ab, 2, 1, 0, 5, (const unsigned char *)"cd", 0, NULL, 0, 7, 0, "616263640055555555555555");
    PC("cat-short", CatFull, Ab, 2, 1, 0, 4, (const unsigned char *)"cd", 0, NULL, ERANGE, ERANGE, 1, "006263645555555555555555");
    PC("cat-empty", CatFull, Ab, 2, 1, 0, 8, Empty, 0, NULL, 0, 7, 0, "616200555555555555555555");
    PC("cat-nulldst", CatFull, Ab, 2, 1, 1, 8, (const unsigned char *)"cd", 0, NULL, EINVAL, EINVAL, 1, "616200555555555555555555");
    PC("cat-zerosize", CatFull, Ab, 2, 1, 0, ZeroSize, (const unsigned char *)"cd", 0, NULL, EINVAL, EINVAL, 1, "616200555555555555555555");
    PC("cat-nullsrc", CatFull, Ab, 2, 1, 0, 8, NULL, 0, NULL, EINVAL, EINVAL, 1, "006200555555555555555555");
    PC("cat-noterm", CatFull, Ab, 2, 0, 0, 4, (const unsigned char *)"cd", 0, NULL, EINVAL, EINVAL, 1, "006255555555555555555555");
    PC("cat-db", CatFull, Ab, 2, 1, 0, 8, DbAscii, 0, NULL, 0, 7, 0, "616283417800555555555555");
    PC("cat-dbtight", CatFull, Ab, 2, 1, 0, 6, DbAscii, 0, NULL, 0, 7, 0, "616283417800555555555555");
    PC("cat-dbshort", CatFull, Ab, 2, 1, 0, 5, DbAscii, 0, NULL, ERANGE, ERANGE, 1, "006283417855555555555555");
    PC("cat-lonelead", CatFull, Ab, 2, 1, 0, 8, LoneLead, 0, NULL, EILSEQ, EILSEQ, 0, "616200005555555555555555");
    PC("cat-midlead", CatFull, Ab, 2, 1, 0, 8, MidLoneLead, 0, NULL, EILSEQ, EILSEQ, 0, "616278000055555555555555");
    PC("cat-destlead", CatFull, DestLead, 2, 1, 0, 8, (const unsigned char *)"x", 0, NULL, EILSEQ, EILSEQ, 0, "617800555555555555555555");
    PC("catl-db", CatFullL, Ab, 2, 1, 0, 8, DbAscii, 0, Japanese, 0, 7, 0, "616283417800555555555555");

    PC("ncat-basic", CatN, Ab, 2, 1, 0, 8, (const unsigned char *)"cde", 2, NULL, 0, 7, 0, "616263640055555555555555");
    PC("ncat-exact", CatN, Ab, 2, 1, 0, 5, (const unsigned char *)"cde", 2, NULL, 0, 7, 0, "616263640055555555555555");
    PC("ncat-short", CatN, Ab, 2, 1, 0, 4, (const unsigned char *)"cde", 2, NULL, ERANGE, ERANGE, 1, "006263645555555555555555");
    PC("ncat-trunc", CatN, Ab, 2, 1, 0, 4, (const unsigned char *)"cde", _TRUNCATE, NULL, STRUNCATE, 7, 0, "616263005555555555555555");
    PC("ncat-truncfit", CatN, Ab, 2, 1, 0, 5, (const unsigned char *)"cde", _TRUNCATE, NULL, STRUNCATE, 7, 0, "616263640055555555555555");
    PC("ncat-count0", CatN, Ab, 2, 1, 0, 8, (const unsigned char *)"cde", 0, NULL, 0, 7, 0, "616200555555555555555555");
    PC("ncat-nullquery", CatN, Ab, 2, 1, 1, 0, (const unsigned char *)"cde", 0, NULL, 0, 7, 0, "616200555555555555555555");
    PC("ncat-nulldst", CatN, Ab, 2, 1, 1, 8, (const unsigned char *)"cde", 2, NULL, EINVAL, EINVAL, 1, "616200555555555555555555");
    PC("ncat-zerosize", CatN, Ab, 2, 1, 0, ZeroSize, (const unsigned char *)"cde", 2, NULL, EINVAL, EINVAL, 1, "616200555555555555555555");
    PC("ncat-nullsrc", CatN, Ab, 2, 1, 0, 8, NULL, 2, NULL, EINVAL, EINVAL, 1, "006200555555555555555555");
    PC("ncat-nullsrc0", CatN, Ab, 2, 1, 0, 8, NULL, 0, NULL, 0, 7, 0, "616200555555555555555555");
    PC("ncat-dbchar1", CatN, Ab, 2, 1, 0, 8, DbAscii, 1, NULL, 0, 7, 0, "616283410055555555555555");
    PC("ncat-dbchar2", CatN, Ab, 2, 1, 0, 8, DbAscii, 2, NULL, 0, 7, 0, "616283417800555555555555");
    PC("ncat-dbtight", CatN, Ab, 2, 1, 0, 6, DbAscii, 2, NULL, 0, 7, 0, "616283417800555555555555");
    PC("ncat-dbshort", CatN, Ab, 2, 1, 0, 5, DbAscii, 2, NULL, ERANGE, ERANGE, 1, "006283417855555555555555");
    PC("ncat-lonelead", CatN, Ab, 2, 1, 0, 8, LoneLead, 1, NULL, EILSEQ, EILSEQ, 0, "616200555555555555555555");
    PC("ncat-mixchar2", CatN, Ab, 2, 1, 0, 8, MixDb, 2, NULL, 0, 7, 0, "616278834100555555555555");
    PC("ncat-countlarge", CatN, Ab, 2, 1, 0, 8, DbAscii, 10, NULL, 0, 7, 0, "616283417800555555555555");
    PC("ncat-truncdb4", CatN, Ab, 2, 1, 0, 4, DbAscii, _TRUNCATE, NULL, STRUNCATE, 7, 0, "616200415555555555555555");
    PC("ncat-truncdb5", CatN, Ab, 2, 1, 0, 5, DbAscii, _TRUNCATE, NULL, STRUNCATE, 7, 0, "616283410055555555555555");
    PC("ncat-malmid", CatN, Ab, 2, 1, 0, 8, MidLoneLead, 2, NULL, EILSEQ, EILSEQ, 0, "616278005555555555555555");
    PC("ncatl-db", CatNL, Ab, 2, 1, 0, 8, DbAscii, 2, Japanese, 0, 7, 0, "616283417800555555555555");

    PC("nbcat-basic", CatNB, Ab, 2, 1, 0, 8, (const unsigned char *)"cde", 2, NULL, 0, 7, 0, "616263640055555555555555");
    PC("nbcat-exact", CatNB, Ab, 2, 1, 0, 5, (const unsigned char *)"cde", 2, NULL, 0, 7, 0, "616263640055555555555555");
    PC("nbcat-short", CatNB, Ab, 2, 1, 0, 4, (const unsigned char *)"cde", 2, NULL, ERANGE, ERANGE, 1, "006263645555555555555555");
    PC("nbcat-trunc", CatNB, Ab, 2, 1, 0, 4, (const unsigned char *)"cde", _TRUNCATE, NULL, STRUNCATE, 7, 0, "616263005555555555555555");
    PC("nbcat-count0", CatNB, Ab, 2, 1, 0, 8, (const unsigned char *)"cde", 0, NULL, 0, 7, 0, "616200555555555555555555");
    PC("nbcat-nullquery", CatNB, Ab, 2, 1, 1, 0, (const unsigned char *)"cde", 0, NULL, 0, 7, 0, "616200555555555555555555");
    PC("nbcat-nulldst", CatNB, Ab, 2, 1, 1, 8, (const unsigned char *)"cde", 2, NULL, EINVAL, EINVAL, 1, "616200555555555555555555");
    PC("nbcat-zerosize", CatNB, Ab, 2, 1, 0, ZeroSize, (const unsigned char *)"cde", 2, NULL, EINVAL, EINVAL, 1, "616200555555555555555555");
    PC("nbcat-nullsrc", CatNB, Ab, 2, 1, 0, 8, NULL, 2, NULL, EINVAL, EINVAL, 1, "006200555555555555555555");
    PC("nbcat-nullsrc0", CatNB, Ab, 2, 1, 0, 8, NULL, 0, NULL, 0, 7, 0, "616200555555555555555555");
    PC("nbcat-db1", CatNB, Ab, 2, 1, 0, 8, DbAscii, 1, NULL, EILSEQ, EILSEQ, 0, "616200005555555555555555");
    PC("nbcat-db2", CatNB, Ab, 2, 1, 0, 8, DbAscii, 2, NULL, 0, 7, 0, "616283410055555555555555");
    PC("nbcat-db3", CatNB, Ab, 2, 1, 0, 8, DbAscii, 3, NULL, 0, 7, 0, "616283417800555555555555");
    PC("nbcat-dbtight", CatNB, Ab, 2, 1, 0, 6, DbAscii, 3, NULL, 0, 7, 0, "616283417800555555555555");
    PC("nbcat-dbshort", CatNB, Ab, 2, 1, 0, 5, DbAscii, 3, NULL, ERANGE, ERANGE, 1, "006283417855555555555555");
    PC("nbcat-lonelead", CatNB, Ab, 2, 1, 0, 8, LoneLead, 1, NULL, EILSEQ, EILSEQ, 0, "616200005555555555555555");
    PC("nbcat-countlarge", CatNB, Ab, 2, 1, 0, 8, DbAscii, 10, NULL, 0, 7, 0, "616283417800555555555555");
    PC("nbcat-truncdb4", CatNB, Ab, 2, 1, 0, 4, DbAscii, _TRUNCATE, NULL, STRUNCATE, 7, 0, "616200415555555555555555");
    PC("nbcat-truncdb5", CatNB, Ab, 2, 1, 0, 5, DbAscii, _TRUNCATE, NULL, STRUNCATE, 7, 0, "616283410055555555555555");
    PC("nbcatl-db", CatNBL, Ab, 2, 1, 0, 8, DbAscii, 3, Japanese, 0, 7, 0, "616283417800555555555555");
    _free_locale(Japanese);
}
