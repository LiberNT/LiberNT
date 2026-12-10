/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cover secure multibyte case conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>
#include <string.h>

typedef errno_t (__cdecl *MbsCaseFunction)(unsigned char *, size_t, _locale_t);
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

static errno_t __cdecl MbsLower(unsigned char *s, size_t n, _locale_t l) { return _mbslwr_s(s, n); }
static errno_t __cdecl MbsUpper(unsigned char *s, size_t n, _locale_t l) { return _mbsupr_s(s, n); }

static inline unsigned int HexValue(char Value)
{
    if (Value >= '0' && Value <= '9')
        return Value - '0';
    return Value - 'a' + 10;
}

static void CheckBytes(const char *Name, const unsigned char *Got, const char *ExpectedHex)
{
    unsigned char Expected[8];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Expected); ++Index)
        Expected[Index] = (unsigned char)((HexValue(ExpectedHex[Index * 2]) << 4) |
                                          HexValue(ExpectedHex[Index * 2 + 1]));
    ok(memcmp(Got, Expected, sizeof(Expected)) == 0,
       "%s bytes got=%02x%02x%02x%02x%02x%02x%02x%02x expected=%s\n",
       Name, Got[0], Got[1], Got[2], Got[3], Got[4], Got[5], Got[6], Got[7], ExpectedHex);
}

static void RunCase(const char *Name,
                    int NullDestination,
                    const unsigned char *Initial,
                    size_t Size,
                    int Terminate,
                    MbsCaseFunction Convert,
                    _locale_t Locale,
                    errno_t ExpectedResult,
                    int ExpectedErrno,
                    unsigned ExpectedHandlers,
                    const char *ExpectedHex)
{
    unsigned char Destination[12];
    errno_t Result;
    int Error;
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Destination); ++Index)
        Destination[Index] = 0x55;
    for (Index = 0; Initial[Index]; ++Index)
        Destination[Index] = Initial[Index];
    if (Terminate)
        Destination[Index] = 0;
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(NullDestination ? NULL : Destination, Size, Locale);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    CheckBytes(Name, Destination, ExpectedHex);
}

static void RunCases(const char *Name,
                     MbsCaseFunction Convert,
                     _locale_t Locale,
                     const char *ConvertedHex,
                     const char *HighBitsHex)
{
    char Label[64];
#define RM(suffix, nulldest, initial, size, term, loc, result, error, handlers, expected) do { \
    strcpy(Label, Name); strcat(Label, suffix); \
    RunCase(Label, nulldest, initial, size, term, Convert, loc, result, error, handlers, expected); } while (0)
    RM("-basic", 0, (const unsigned char *)"aBc09-!", 12, 1, Locale, 0, 7, 0, ConvertedHex);
    RM("-exact", 0, (const unsigned char *)"aBc09-!", 8, 1, Locale, 0, 7, 0, ConvertedHex);
    RM("-empty", 0, (const unsigned char *)"", 4, 1, Locale, 0, 7, 0, "0055555555555555");
    RM("-size0", 0, (const unsigned char *)"abc", ZeroSize, 1, Locale, EINVAL, EINVAL, 1, "6162630055555555");
    RM("-short", 0, (const unsigned char *)"abc", 3, 1, Locale, EINVAL, EINVAL, 1, "0062630055555555");
    RM("-rawnoterm", 0, (const unsigned char *)"abc", 3, 0, Locale, EINVAL, EINVAL, 1, "0062635555555555");
    RM("-nulldest", 1, (const unsigned char *)"abc", 4, 1, Locale, EINVAL, EINVAL, 1, "6162630055555555");
    RM("-highbits", 0, (const unsigned char *)"\x80\xe9" "Abc", 8, 1, Locale, 0, 7, 0, HighBitsHex);
    RM("-ascii-null-loc", 0, (const unsigned char *)"aBc09-!", 8, 1, NULL, 0, 7, 0, ConvertedHex);
#undef RM
}

START_TEST(secure_mbscase)
{
    _invalid_parameter_handler Previous;
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t English = _create_locale(LC_CTYPE, "en-US");

    ok(CLocale != NULL, "Could not create C locale\n");
    ok(English != NULL, "Could not create English locale\n");
    if (!CLocale || !English)
    {
        if (CLocale) _free_locale(CLocale);
        if (English) _free_locale(English);
        return;
    }
    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    RunCases("lwr-c", MbsLower, CLocale, "61626330392d2100", "80e9616263005555");
    RunCases("upr-c", MbsUpper, CLocale, "41424330392d2100", "80c9414243005555");
    RunCases("lwr-en", MbsLower, English, "61626330392d2100", "80e9616263005555");
    RunCases("upr-en", MbsUpper, English, "41424330392d2100", "80c9414243005555");
    RunCases("lwrl-c", _mbslwr_s_l, CLocale, "61626330392d2100", "80e9616263005555");
    RunCases("uprl-c", _mbsupr_s_l, CLocale, "41424330392d2100", "80e9414243005555");
    RunCases("lwrl-en", _mbslwr_s_l, English, "61626330392d2100", "80e9616263005555");
    RunCases("uprl-en", _mbsupr_s_l, English, "41424330392d2100", "80c9414243005555");
    _set_thread_local_invalid_parameter_handler(Previous);
    _free_locale(English);
    _free_locale(CLocale);
}
