/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise secure multibyte character copy validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#include <string.h>

typedef errno_t (__cdecl *CopyFn)(unsigned char *, size_t, int *, const unsigned char *);
typedef errno_t (__cdecl *CopyLFn)(unsigned char *, size_t, int *, const unsigned char *, _locale_t);

static CopyFn p_mbccpy_s;
static CopyLFn p_mbccpy_s_l;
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

static errno_t __cdecl CopyPlain(unsigned char *d, size_t n, int *c, const unsigned char *s, _locale_t l)
{
    return p_mbccpy_s(d, n, c, s);
}
static errno_t __cdecl CopyLocale(unsigned char *d, size_t n, int *c, const unsigned char *s, _locale_t l)
{
    return p_mbccpy_s_l(d, n, c, s, l);
}

typedef errno_t (__cdecl *GenericCopyFn)(unsigned char *, size_t, int *, const unsigned char *, _locale_t);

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

static void RunCopy(const char *Name, GenericCopyFn Copy, int NullDestination,
                    size_t Size, int NullCopied, const unsigned char *Source,
                    _locale_t Locale, errno_t ExpectedResult, int ExpectedErrno,
                    unsigned ExpectedHandlers, int ExpectedCopied, const char *ExpectedHex)
{
    unsigned char Destination[12];
    int Copied = 99;
    errno_t Result;
    int Error;

    memset(Destination, 0x55, sizeof(Destination));
    InvalidParameters = 0;
    errno = 7;
    Result = Copy(NullDestination ? NULL : Destination, Size,
                  NullCopied ? NULL : &Copied, Source, Locale);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(Copied == ExpectedCopied, "%s copied %d expected %d\n", Name, Copied, ExpectedCopied);
    ok(Matches(Destination, ExpectedHex), "%s produced unexpected destination bytes\n", Name);
}

#define PC(name, fn, nulldst, size, nullcopied, src, loc, result, error, handlers, copied, hex) \
    RunCopy(name, fn, nulldst, size, nullcopied, src, loc, result, error, handlers, copied, hex)

START_TEST(secure_mbccpy)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Db[] = {0x83,0x41,0};
    static const unsigned char LoneLead[] = {0x83,0};
    static const unsigned char BadTrail[] = {0x83,0x20,0};
    static const unsigned char TrailByte[] = {0xa0,0};
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    _locale_t Japanese, CLocale;

    p_mbccpy_s = (CopyFn)GetProcAddress(Ucrt, "_mbccpy_s");
    p_mbccpy_s_l = (CopyLFn)GetProcAddress(Ucrt, "_mbccpy_s_l");
    ok(p_mbccpy_s != NULL, "_mbccpy_s export is missing\n");
    ok(p_mbccpy_s_l != NULL, "_mbccpy_s_l export is missing\n");
    if (!p_mbccpy_s || !p_mbccpy_s_l)
        return;
    ok(_setmbcp(932) == 0, "could not select CP932\n");
    Japanese = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(Japanese != NULL, "could not create Japanese CP932 locale\n");
    ok(CLocale != NULL, "could not create C locale\n");
    if (!Japanese || !CLocale)
    {
        if (Japanese) _free_locale(Japanese);
        if (CLocale) _free_locale(CLocale);
        return;
    }
    _set_invalid_parameter_handler(CountInvalidParameter);

    PC("ascii", CopyPlain, 0, 4, 0, (const unsigned char *)"a", NULL, 0, 7, 0, 1, "615555555555555555555555");
    PC("ascii-size1", CopyPlain, 0, 1, 0, (const unsigned char *)"a", NULL, 0, 7, 0, 1, "615555555555555555555555");
    PC("empty", CopyPlain, 0, 4, 0, Empty, NULL, 0, 7, 0, 1, "005555555555555555555555");
    PC("db", CopyPlain, 0, 4, 0, Db, NULL, 0, 7, 0, 2, "834155555555555555555555");
    PC("db-exact", CopyPlain, 0, 2, 0, Db, NULL, 0, 7, 0, 2, "834155555555555555555555");
    PC("db-short", CopyPlain, 0, 1, 0, Db, NULL, ERANGE, ERANGE, 1, 0, "005555555555555555555555");
    PC("nulldst", CopyPlain, 1, 4, 0, (const unsigned char *)"a", NULL, EINVAL, EINVAL, 1, 0, "555555555555555555555555");
    PC("zerosize", CopyPlain, 0, ZeroSize, 0, (const unsigned char *)"a", NULL, EINVAL, EINVAL, 1, 0, "555555555555555555555555");
    PC("nullsrc", CopyPlain, 0, 4, 0, NULL, NULL, EINVAL, EINVAL, 1, 0, "005555555555555555555555");
    PC("lonelead", CopyPlain, 0, 4, 0, LoneLead, NULL, EILSEQ, EILSEQ, 0, 1, "005555555555555555555555");
    PC("nocopied", CopyPlain, 0, 4, 1, Db, NULL, 0, 7, 0, 99, "834155555555555555555555");
    PC("nocopied-ascii", CopyPlain, 0, 4, 1, (const unsigned char *)"a", NULL, 0, 7, 0, 99, "615555555555555555555555");
    PC("nulldst-zero", CopyPlain, 1, 0, 0, (const unsigned char *)"a", NULL, EINVAL, EINVAL, 1, 0, "555555555555555555555555");
    PC("zerosize-empty", CopyPlain, 0, ZeroSize, 0, Empty, NULL, EINVAL, EINVAL, 1, 0, "555555555555555555555555");
    PC("nullsrc-nocopied", CopyPlain, 0, 4, 1, NULL, NULL, EINVAL, EINVAL, 1, 99, "005555555555555555555555");
    PC("badtrail", CopyPlain, 0, 4, 0, BadTrail, NULL, 0, 7, 0, 2, "832055555555555555555555");
    PC("trailbyte", CopyPlain, 0, 4, 0, TrailByte, NULL, 0, 7, 0, 1, "a05555555555555555555555");
    PC("dbloc", CopyLocale, 0, 4, 0, Db, Japanese, 0, 7, 0, 2, "834155555555555555555555");
    PC("dbc-loc", CopyLocale, 0, 4, 0, Db, CLocale, 0, 7, 0, 1, "835555555555555555555555");
    _free_locale(CLocale);
    _free_locale(Japanese);
}
