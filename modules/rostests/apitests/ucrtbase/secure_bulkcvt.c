/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test secure bulk multibyte conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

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

static void PrintWide(const wchar_t *Buffer, char Out[36])
{
    sprintf(Out, "%04x%04x%04x%04x", (unsigned short)Buffer[0],
            (unsigned short)Buffer[1], (unsigned short)Buffer[2], (unsigned short)Buffer[3]);
}

static void PrintBytes(const unsigned char *Buffer, char Out[17])
{
    static const char Hex[] = "0123456789abcdef";
    int i;

    for (i = 0; i < 8; ++i)
    {
        Out[i * 2] = Hex[Buffer[i] >> 4];
        Out[i * 2 + 1] = Hex[Buffer[i] & 15];
    }
    Out[16] = 0;
}

static void RunMbs(const char *Name, int UseLocale, _locale_t Locale,
                   int NullReturn, int NullDestination, size_t Size,
                   const char *Source, size_t Count,
                   errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers,
                   size_t ExpectedConverted, size_t ExpectedLength, const char *ExpectedWide)
{
    size_t Converted = 777;
    wchar_t Buffer[12];
    char Wide[36];
    errno_t Result;
    int Error;
    size_t Length;
    int i;

    for (i = 0; i < 12; ++i)
        Buffer[i] = 0x5555;
    InvalidParameters = 0;
    errno = 7;
    if (UseLocale)
        Result = _mbstowcs_s_l(NullReturn ? NULL : &Converted,
                               NullDestination ? NULL : Buffer, Size,
                               Source, Count, Locale);
    else
        Result = mbstowcs_s(NullReturn ? NULL : &Converted,
                            NullDestination ? NULL : Buffer, Size,
                            Source, Count);
    Error = errno;
    Length = wcsnlen(Buffer, 12);
    PrintWide(Buffer, Wide);
    ok(Result == ExpectedResult, "mbs-%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "mbs-%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "mbs-%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    if (!NullReturn)
        ok(Converted == ExpectedConverted, "mbs-%s converted %I64u expected %I64u\n", Name,
           (unsigned long long)Converted, (unsigned long long)ExpectedConverted);
    ok(Length == ExpectedLength, "mbs-%s length %lu expected %lu\n", Name,
       (unsigned long)Length, (unsigned long)ExpectedLength);
    ok(strcmp(Wide, ExpectedWide) == 0, "mbs-%s wide output mismatch\n", Name);
}
static void RunWcs(const char *Name, int UseLocale, _locale_t Locale,
                   int NullReturn, int NullDestination, size_t Size,
                   const wchar_t *Source, size_t Count,
                   errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers,
                   size_t ExpectedConverted, size_t ExpectedLength, const char *ExpectedBytes)
{
    size_t Converted = 777;
    char Buffer[12];
    char Bytes[17];
    errno_t Result;
    int Error;
    size_t Length;

    memset(Buffer, 0x55, sizeof(Buffer));
    InvalidParameters = 0;
    errno = 7;
    if (UseLocale)
        Result = _wcstombs_s_l(NullReturn ? NULL : &Converted,
                               NullDestination ? NULL : Buffer, Size,
                               Source, Count, Locale);
    else
        Result = wcstombs_s(NullReturn ? NULL : &Converted,
                            NullDestination ? NULL : Buffer, Size,
                            Source, Count);
    Error = errno;
    Length = strnlen(Buffer, sizeof(Buffer));
    PrintBytes((const unsigned char *)Buffer, Bytes);
    ok(Result == ExpectedResult, "wcs-%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "wcs-%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "wcs-%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    if (!NullReturn)
        ok(Converted == ExpectedConverted, "wcs-%s converted %I64u expected %I64u\n", Name,
           (unsigned long long)Converted, (unsigned long long)ExpectedConverted);
    ok(Length == ExpectedLength, "wcs-%s length %lu expected %lu\n", Name,
       (unsigned long)Length, (unsigned long)ExpectedLength);
    ok(strcmp(Bytes, ExpectedBytes) == 0, "wcs-%s output bytes mismatch\n", Name);
}
static void RunMbsr(const char *Name, int NullReturn, int NullDestination,
                    size_t Size, const char *Source, size_t Count,
                    int NullSource, int NullState,
                    errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers,
                    size_t ExpectedReturn, long ExpectedPosition, size_t ExpectedLength,
                    unsigned long ExpectedWchar, unsigned short ExpectedByte,
                    unsigned short ExpectedState, const char *ExpectedWide)
{
    size_t ReturnValue = 777;
    wchar_t Buffer[12];
    const char *Input = Source;
    const char *Pointer = Source;
    mbstate_t State;
    char Wide[36];
    errno_t Result;
    int Error;
    long Position;
    size_t Length;
    int i;

    for (i = 0; i < 12; ++i)
        Buffer[i] = 0x5555;
    State._Wchar = 123;
    State._Byte = 0xaaaa;
    State._State = 0xbbbb;
    InvalidParameters = 0;
    errno = 7;
    Result = mbsrtowcs_s(NullReturn ? NULL : &ReturnValue,
                         NullDestination ? NULL : Buffer, Size,
                         NullSource ? NULL : &Pointer, Count,
                         NullState ? NULL : &State);
    Error = errno;
    Position = Pointer == NULL ? -1L : (long)(Pointer - Input);
    Length = wcsnlen(Buffer, 12);
    PrintWide(Buffer, Wide);
    ok(Result == ExpectedResult, "mbr-%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "mbr-%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "mbr-%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    if (!NullReturn)
        ok(ReturnValue == ExpectedReturn, "mbr-%s return-value %I64u expected %I64u\n", Name,
           (unsigned long long)ReturnValue, (unsigned long long)ExpectedReturn);
    ok(Position == ExpectedPosition, "mbr-%s source-position %ld expected %ld\n", Name, Position, ExpectedPosition);
    ok(Length == ExpectedLength, "mbr-%s length %lu expected %lu\n", Name,
       (unsigned long)Length, (unsigned long)ExpectedLength);
    if (!NullState)
        ok(State._Wchar == ExpectedWchar && State._Byte == ExpectedByte && State._State == ExpectedState,
           "mbr-%s state mismatch\n", Name);
    ok(strcmp(Wide, ExpectedWide) == 0, "mbr-%s wide output mismatch\n", Name);
}
START_TEST(secure_bulkcvt)
{
    static const char C932Double[] = {'\x82', '\xa0', 0};
    static const char C932LeadEnd[] = {'\x82', 0};
    static const wchar_t W932Double[] = {0x3042, 0};
    _locale_t Japanese;
    _locale_t CLocale;

    setlocale(LC_CTYPE, "C");
    _set_invalid_parameter_handler(CountInvalidParameter);
    Japanese = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(Japanese != NULL, "could not create Japanese CP932 locale\n");
    ok(CLocale != NULL, "could not create C locale\n");
    if (!Japanese || !CLocale)
        return;

    RunMbs("queryfull", 0, NULL, 0, 1, 0, "abc", 8, 0, 7, 0, 4, 12, "5555555555555555");
    RunMbs("queryn0", 0, NULL, 0, 1, 0, "abc", 0, 0, 7, 0, 4, 12, "5555555555555555");
    RunMbs("exact", 0, NULL, 0, 0, 8, "abc", 8, 0, 7, 0, 4, 3, "0061006200630000");
    RunMbs("exactcap4", 0, NULL, 0, 0, 4, "abc", 8, 0, 7, 0, 4, 3, "0061006200630000");
    RunMbs("limited2", 0, NULL, 0, 0, 8, "abc", 2, 0, 7, 0, 3, 2, "0061006200005555");
    RunMbs("limited0", 0, NULL, 0, 0, 8, "abc", 0, 0, 7, 0, 1, 0, "0000555555555555");
    RunMbs("shortcap3", 0, NULL, 0, 0, 3, "abc", 8, ERANGE, ERANGE, 1, 0, 0, "0000006200635555");
    RunMbs("trunc-cap3", 0, NULL, 0, 0, 3, "abc", _TRUNCATE, STRUNCATE, 7, 0, 3, 2, "0061006200005555");
    RunMbs("trunc-cap4", 0, NULL, 0, 0, 4, "abc", _TRUNCATE, 0, 7, 0, 4, 3, "0061006200630000");
    RunMbs("empty", 0, NULL, 0, 0, 8, "", 8, 0, 7, 0, 1, 0, "0000555555555555");
    RunMbs("byteff", 0, NULL, 0, 0, 8, "\xff", 8, 0, 7, 0, 2, 1, "00ff000055555555");
    RunMbs("nullret", 0, NULL, 1, 0, 8, "abc", 8, 0, 7, 0, 777, 3, "0061006200630000");
    RunMbs("nullsrc", 0, NULL, 0, 0, 8, NULL, 8, EINVAL, EINVAL, 1, 0, 0, "0000555555555555");
    RunMbs("nulldestcount", 0, NULL, 0, 1, 5, "abc", 8, EINVAL, EINVAL, 1, 777, 12, "5555555555555555");
    RunMbs("count0dest", 0, NULL, 0, 0, ZeroSize, "abc", 8, EINVAL, EINVAL, 1, 777, 12, "5555555555555555");
    RunMbs("jdouble", 1, Japanese, 0, 0, 8, C932Double, 8, 0, 7, 0, 2, 1, "3042000055555555");
    RunMbs("jleadend", 1, Japanese, 0, 0, 8, C932LeadEnd, 8, EILSEQ, EILSEQ, 0, 0, 0, "0000555555555555");
    RunMbs("jshortcap1", 1, Japanese, 0, 0, 1, C932Double, 8, ERANGE, ERANGE, 1, 0, 0, "0000555555555555");
    RunMbs("jtrunc-cap1", 1, Japanese, 0, 0, 1, C932Double, _TRUNCATE, STRUNCATE, 7, 0, 1, 0, "0000555555555555");
    RunMbs("jnull-locale", 1, NULL, 0, 0, 8, "abc", 8, 0, 7, 0, 4, 3, "0061006200630000");
    RunMbs("clocale", 1, CLocale, 0, 0, 8, "abc", 8, 0, 7, 0, 4, 3, "0061006200630000");

    RunWcs("queryfull", 0, NULL, 0, 1, 0, L"abc", 8, 0, 7, 0, 4, 12, "5555555555555555");
    RunWcs("queryn0", 0, NULL, 0, 1, 0, L"abc", 0, 0, 7, 0, 4, 12, "5555555555555555");
    RunWcs("exact", 0, NULL, 0, 0, 8, L"abc", 8, 0, 7, 0, 4, 3, "6162630055555555");
    RunWcs("exactcap4", 0, NULL, 0, 0, 4, L"abc", 8, 0, 7, 0, 4, 3, "6162630055555555");
    RunWcs("limited2", 0, NULL, 0, 0, 8, L"abc", 2, 0, 7, 0, 3, 2, "6162005555555555");
    RunWcs("limited0", 0, NULL, 0, 0, 8, L"abc", 0, 0, 7, 0, 1, 0, "0055555555555555");
    RunWcs("shortcap3", 0, NULL, 0, 0, 3, L"abc", 8, ERANGE, ERANGE, 1, 0, 0, "0062635555555555");
    RunWcs("trunc-cap3", 0, NULL, 0, 0, 3, L"abc", _TRUNCATE, STRUNCATE, 7, 0, 3, 2, "6162005555555555");
    RunWcs("trunc-cap4", 0, NULL, 0, 0, 4, L"abc", _TRUNCATE, 0, 7, 0, 4, 3, "6162630055555555");
    RunWcs("empty", 0, NULL, 0, 0, 8, L"", 8, 0, 7, 0, 1, 0, "0055555555555555");
    RunWcs("highfirst", 0, NULL, 0, 0, 8, L"\x100x", 8, EILSEQ, EILSEQ, 0, 0, 0, "0055555555555555");
    RunWcs("highnotreached", 0, NULL, 0, 0, 8, L"ab\x100x", 2, 0, 7, 0, 3, 2, "6162005555555555");
    RunWcs("nullret", 0, NULL, 1, 0, 8, L"abc", 8, 0, 7, 0, 777, 3, "6162630055555555");
    RunWcs("nullsrc", 0, NULL, 0, 0, 8, NULL, 8, EINVAL, EINVAL, 1, 0, 0, "0055555555555555");
    RunWcs("nulldestcount", 0, NULL, 0, 1, 5, L"abc", 8, EINVAL, EINVAL, 1, 777, 12, "5555555555555555");
    RunWcs("count0dest", 0, NULL, 0, 0, ZeroSize, L"abc", 8, EINVAL, EINVAL, 1, 777, 12, "5555555555555555");
    RunWcs("jdouble", 1, Japanese, 0, 0, 8, W932Double, 8, 0, 7, 0, 3, 2, "82a0005555555555");
    RunWcs("jlimited1", 1, Japanese, 0, 0, 8, W932Double, 1, 0, 7, 0, 1, 0, "0055555555555555");
    RunWcs("jshortcap2", 1, Japanese, 0, 0, 2, W932Double, 8, ERANGE, ERANGE, 1, 0, 0, "00a0555555555555");
    RunWcs("jtrunc-cap2", 1, Japanese, 0, 0, 2, W932Double, _TRUNCATE, STRUNCATE, 7, 0, 2, 1, "8200555555555555");
    RunWcs("jnull-locale", 1, NULL, 0, 0, 8, L"abc", 8, 0, 7, 0, 4, 3, "6162630055555555");
    RunWcs("clocale", 1, CLocale, 0, 0, 8, L"abc", 8, 0, 7, 0, 4, 3, "6162630055555555");
    RunMbsr("queryfull", 0, 1, 0, "abc", 8, 0, 0, 0, 7, 0, 4, 0, 12, 123, 0xaaaa, 0xbbbb, "5555555555555555");
    RunMbsr("exact", 0, 0, 8, "abc", 8, 0, 0, 0, 7, 0, 4, -1, 3, 123, 0xaaaa, 0xbbbb, "0061006200630000");
    RunMbsr("exactcap4", 0, 0, 4, "abc", 8, 0, 0, 0, 7, 0, 4, -1, 3, 123, 0xaaaa, 0xbbbb, "0061006200630000");
    RunMbsr("limited2", 0, 0, 8, "abc", 2, 0, 0, 0, 7, 0, 3, 2, 2, 123, 0xaaaa, 0xbbbb, "0061006200005555");
    RunMbsr("limited0", 0, 0, 8, "abc", 0, 0, 0, 0, 7, 0, 1, 0, 0, 123, 0xaaaa, 0xbbbb, "0000555555555555");
    RunMbsr("shortcap3", 0, 0, 3, "abc", 8, 0, 0, 0, 7, 0, 4, 3, 0, 123, 0xaaaa, 0xbbbb, "0000006200635555");
    RunMbsr("trunc-cap3", 0, 0, 3, "abc", _TRUNCATE, 0, 0, 0, 7, 0, 4, 3, 0, 123, 0xaaaa, 0xbbbb, "0000006200635555");
    RunMbsr("empty", 0, 0, 8, "", 8, 0, 0, 0, 7, 0, 1, -1, 0, 123, 0xaaaa, 0xbbbb, "0000555555555555");
    RunMbsr("nullret", 1, 0, 8, "abc", 8, 0, 0, 0, 7, 0, 777, -1, 3, 123, 0xaaaa, 0xbbbb, "0061006200630000");
    RunMbsr("nullps", 0, 0, 8, "abc", 8, 1, 0, EINVAL, EINVAL, 1, (size_t)-1, 0, 0, 123, 0xaaaa, 0xbbbb, "0000555555555555");
    RunMbsr("nulldestcount", 0, 1, 5, "abc", 8, 0, 0, EINVAL, EINVAL, 1, (size_t)-1, 0, 12, 123, 0xaaaa, 0xbbbb, "5555555555555555");
    RunMbsr("count0dest", 0, 0, ZeroSize, "abc", 8, 0, 0, EINVAL, EINVAL, 1, (size_t)-1, 0, 12, 123, 0xaaaa, 0xbbbb, "5555555555555555");
    RunMbsr("nullstate", 0, 0, 8, "abc", 8, 0, 1, 0, 7, 0, 4, -1, 3, 123, 0xaaaa, 0xbbbb, "0061006200630000");

    if (Japanese)
        _free_locale(Japanese);
    if (CLocale)
        _free_locale(CLocale);
}
