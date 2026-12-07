/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise secure locale-aware multibyte validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>
#include <string.h>

typedef unsigned char *(__cdecl *TokFn)(unsigned char *, const unsigned char *, unsigned char **, _locale_t);
typedef errno_t (__cdecl *SetFn)(unsigned char *, size_t, unsigned int, _locale_t);
typedef errno_t (__cdecl *NSetFn)(unsigned char *, size_t, unsigned int, size_t, _locale_t);

static TokFn p_mbstok_s_l;
static SetFn p_mbsset_s_l;
static NSetFn p_mbsnset_s_l, p_mbsnbset_s_l;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static unsigned HexValue(char Digit)
{
    if (Digit >= '0' && Digit <= '9')
        return Digit - '0';
    return Digit - 'a' + 10;
}

static int Matches(const unsigned char *Buffer, const char *ExpectedHex)
{
    for (size_t i = 0; i < 12; ++i)
    {
        unsigned Expected = (HexValue(ExpectedHex[i * 2]) << 4) | HexValue(ExpectedHex[i * 2 + 1]);
        if (Buffer[i] != Expected)
            return 0;
    }
    return 1;
}

static int OffsetInBuffer(const unsigned char *Buffer, const unsigned char *Pointer)
{
    if (!Pointer)
        return -1;
    for (size_t i = 0; i < 12; ++i)
    {
        if (Pointer == Buffer + i)
            return (int)i;
    }
    return -2;
}

static void RunTok(const char *Name, const unsigned char *Text, size_t TextSize,
                   const unsigned char *Control, _locale_t Locale,
                   int ExpectedResult, int ExpectedContext, int ExpectedErrno,
                   unsigned ExpectedHandlers, const char *ExpectedHex)
{
    unsigned char Buffer[12], *Context = NULL;
    const unsigned char *Result;
    int Error, ResultIndex, ContextIndex;

    memset(Buffer, 0x55, sizeof(Buffer));
    memcpy(Buffer, Text, TextSize);
    InvalidParameters = 0;
    errno = 7;
    Result = p_mbstok_s_l(Buffer, Control, &Context, Locale);
    Error = errno;
    ResultIndex = OffsetInBuffer(Buffer, Result);
    ContextIndex = OffsetInBuffer(Buffer, Context);
    ok(ResultIndex == ExpectedResult, "%s result offset %d expected %d\n", Name, ResultIndex, ExpectedResult);
    ok(ContextIndex == ExpectedContext, "%s context offset %d expected %d\n", Name, ContextIndex, ExpectedContext);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(Matches(Buffer, ExpectedHex), "%s produced unexpected buffer bytes\n", Name);
}

static void RunSet(const char *Name, int Which, const unsigned char *Text, size_t TextSize,
                   size_t Size, unsigned Value, size_t Count, _locale_t Locale,
                   errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers,
                   const char *ExpectedHex)
{
    unsigned char Buffer[12];
    errno_t Result;
    int Error;

    memset(Buffer, 0x55, sizeof(Buffer));
    memcpy(Buffer, Text, TextSize);
    InvalidParameters = 0;
    errno = 7;
    if (Which == 0)
        Result = p_mbsset_s_l(Buffer, Size, Value, Locale);
    else if (Which == 1)
        Result = p_mbsnset_s_l(Buffer, Size, Value, Count, Locale);
    else
        Result = p_mbsnbset_s_l(Buffer, Size, Value, Count, Locale);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(Matches(Buffer, ExpectedHex), "%s produced unexpected buffer bytes\n", Name);
}

START_TEST(secure_mbslocale)
{
    static const unsigned char Abcd[] = {'a','b','c','d',0};
    static const unsigned char TrailA[] = {'x',0x83,0x41,'A','z',0};
    static const unsigned char DoubleDelimText[] = {'x',0x83,0x41,'z',0};
    static const unsigned char DoubleDelim[] = {0x83,0x41,0};
    static const unsigned char LeadEnd[] = {'x',0x83,0};
    static const unsigned char LoneLeadDelim[] = {0x83,0};
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    _locale_t Japanese;

    p_mbstok_s_l = (TokFn)GetProcAddress(Ucrt, "_mbstok_s_l");
    p_mbsset_s_l = (SetFn)GetProcAddress(Ucrt, "_mbsset_s_l");
    p_mbsnset_s_l = (NSetFn)GetProcAddress(Ucrt, "_mbsnset_s_l");
    p_mbsnbset_s_l = (NSetFn)GetProcAddress(Ucrt, "_mbsnbset_s_l");
    ok(p_mbstok_s_l != NULL, "_mbstok_s_l export is missing\n");
    ok(p_mbsset_s_l != NULL, "_mbsset_s_l export is missing\n");
    ok(p_mbsnset_s_l != NULL, "_mbsnset_s_l export is missing\n");
    ok(p_mbsnbset_s_l != NULL, "_mbsnbset_s_l export is missing\n");
    if (!p_mbstok_s_l || !p_mbsset_s_l || !p_mbsnset_s_l || !p_mbsnbset_s_l)
        return;
    Japanese = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(Japanese != NULL, "could not create Japanese CP932 locale\n");
    if (!Japanese)
        return;
    _set_invalid_parameter_handler(CountInvalidParameter);

    RunTok("toktraila", TrailA, sizeof(TrailA), (const unsigned char *)"A", Japanese,
           0, 4, 7, 0, "788341007a00555555555555");
    RunTok("tokdbdelim", DoubleDelimText, sizeof(DoubleDelimText), DoubleDelim, Japanese,
           0, 3, 7, 0, "7800007a0055555555555555");
    RunTok("tokleadend", LeadEnd, sizeof(LeadEnd), (const unsigned char *)",", Japanese,
           0, 1, 7, 0, "780000555555555555555555");
    RunTok("tokloneleadctl", Abcd, sizeof(Abcd), LoneLeadDelim, Japanese,
           0, 4, EILSEQ, 0, "616263640055555555555555");
    RunSet("setdb", 0, Abcd, sizeof(Abcd), 8, 0x8341, 0, Japanese,
           0, 7, 0, "834183410055555555555555");
    RunSet("setdbtight", 0, Abcd, sizeof(Abcd), 4, 0x8341, 0, Japanese,
           EINVAL, EINVAL, 1, "004183640055555555555555");
    RunSet("setleadbyte", 0, Abcd, sizeof(Abcd), 8, 0x83, 0, Japanese,
           EILSEQ, EILSEQ, 0, "006263640055555555555555");
    RunSet("nsetdb1", 1, Abcd, sizeof(Abcd), 8, 0x8341, 1, Japanese,
           0, 7, 0, "834163640055555555555555");
    RunSet("nsetdb2", 1, Abcd, sizeof(Abcd), 8, 0x8341, 2, Japanese,
           0, 7, 0, "834183410055555555555555");
    RunSet("nbsetdb3", 2, Abcd, sizeof(Abcd), 8, 0x8341, 3, Japanese,
           EILSEQ, EILSEQ, 0, "834163640055555555555555");
    RunSet("nbsetdb4", 2, Abcd, sizeof(Abcd), 8, 0x8341, 4, Japanese,
           0, 7, 0, "834183410055555555555555");
    _free_locale(Japanese);
}
