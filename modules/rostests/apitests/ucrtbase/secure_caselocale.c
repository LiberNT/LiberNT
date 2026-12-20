/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Probe secure locale-aware case conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <string.h>
#include <wchar.h>

typedef errno_t (__cdecl *NarrowLocaleCase)(char *, size_t, _locale_t);
typedef errno_t (__cdecl *WideLocaleCase)(wchar_t *, size_t, _locale_t);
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

static void FillBytes(unsigned char *Destination, const unsigned char *Initial, int Terminate)
{
    size_t Index;

    for (Index = 0; Index < 12; ++Index)
        Destination[Index] = 0x55;
    for (Index = 0; Initial[Index] != '\0'; ++Index)
        Destination[Index] = Initial[Index];
    if (Terminate)
        Destination[Index] = '\0';
}

static void FillWords(wchar_t *Destination, const wchar_t *Initial, int Terminate)
{
    size_t Index;

    for (Index = 0; Index < 12; ++Index)
        Destination[Index] = 0x5555;
    for (Index = 0; Initial[Index] != L'\0'; ++Index)
        Destination[Index] = Initial[Index];
    if (Terminate)
        Destination[Index] = L'\0';
}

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

static void CheckWords(const char *Name, const wchar_t *Got, const char *ExpectedHex)
{
    wchar_t Expected[8];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Expected); ++Index)
        Expected[Index] = (wchar_t)((HexValue(ExpectedHex[Index * 4]) << 12) |
                                    (HexValue(ExpectedHex[Index * 4 + 1]) << 8) |
                                    (HexValue(ExpectedHex[Index * 4 + 2]) << 4) |
                                    HexValue(ExpectedHex[Index * 4 + 3]));
    ok(memcmp(Got, Expected, sizeof(Expected)) == 0,
       "%s words got=%04x%04x%04x%04x%04x%04x%04x%04x expected=%s\n",
       Name, (unsigned int)Got[0], (unsigned int)Got[1], (unsigned int)Got[2], (unsigned int)Got[3],
       (unsigned int)Got[4], (unsigned int)Got[5], (unsigned int)Got[6], (unsigned int)Got[7], ExpectedHex);
}

static void RunNarrowCase(const char *Name,
                          int NullDestination,
                          const unsigned char *Initial,
                          size_t Size,
                          int Terminate,
                          NarrowLocaleCase Convert,
                          _locale_t Locale,
                          errno_t ExpectedResult,
                          int ExpectedErrno,
                          unsigned ExpectedHandlers,
                          const char *ExpectedHex)
{
    unsigned char Destination[12];
    errno_t Result;
    int Error;

    FillBytes(Destination, Initial, Terminate);
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(NullDestination ? NULL : (char *)Destination, Size, Locale);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    CheckBytes(Name, Destination, ExpectedHex);
}

static void RunWideCase(const char *Name,
                        int NullDestination,
                        const wchar_t *Initial,
                        size_t Size,
                        int Terminate,
                        WideLocaleCase Convert,
                        _locale_t Locale,
                        errno_t ExpectedResult,
                        int ExpectedErrno,
                        unsigned ExpectedHandlers,
                        const char *ExpectedHex)
{
    wchar_t Destination[12];
    errno_t Result;
    int Error;

    FillWords(Destination, Initial, Terminate);
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(NullDestination ? NULL : Destination, Size, Locale);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    CheckWords(Name, Destination, ExpectedHex);
}

static void RunNarrowCases(const char *Name,
                           NarrowLocaleCase Convert,
                           _locale_t Locale,
                           const char *ConvertedHex,
                           const char *HighBitsHex)
{
    char Label[64];

#define RN(suffix, nulldest, initial, size, term, loc, result, error, handlers, expected) \
    do { strcpy(Label, Name); strcat(Label, suffix); \
         RunNarrowCase(Label, nulldest, initial, size, term, Convert, loc, result, error, handlers, expected); } while (0)
    RN("-basic", 0, (const unsigned char *)"aBc09-!", 12, 1, Locale, 0, 7, 0, ConvertedHex);
    RN("-exact", 0, (const unsigned char *)"aBc09-!", 8, 1, Locale, 0, 7, 0, ConvertedHex);
    RN("-empty", 0, (const unsigned char *)"", 4, 1, Locale, 0, 7, 0, "0055555555555555");
    RN("-size0", 0, (const unsigned char *)"abc", ZeroSize, 1, Locale, EINVAL, EINVAL, 1, "0062630055555555");
    RN("-short", 0, (const unsigned char *)"abc", 3, 1, Locale, EINVAL, EINVAL, 1, "0062630055555555");
    RN("-rawnoterm", 0, (const unsigned char *)"abc", 3, 0, Locale, EINVAL, EINVAL, 1, "0062635555555555");
    RN("-nulldest", 1, (const unsigned char *)"abc", 4, 1, Locale, EINVAL, EINVAL, 1, "6162630055555555");
    RN("-highbits", 0, (const unsigned char *)"\x80\xe9" "Abc", 8, 1, Locale, 0, 7, 0, HighBitsHex);
    RN("-ascii-null-loc", 0, (const unsigned char *)"aBc09-!", 8, 1, NULL, 0, 7, 0, ConvertedHex);
#undef RN
}

static void RunWideCases(const char *Name,
                         WideLocaleCase Convert,
                         _locale_t Locale,
                         const char *ConvertedHex,
                         const char *UnicodeHex)
{
    char Label[64];

#define RW(suffix, nulldest, initial, size, term, loc, result, error, handlers, expected) \
    do { strcpy(Label, Name); strcat(Label, suffix); \
         RunWideCase(Label, nulldest, initial, size, term, Convert, loc, result, error, handlers, expected); } while (0)
    RW("-basic", 0, L"aBc09-!", 12, 1, Locale, 0, 7, 0, ConvertedHex);
    RW("-exact", 0, L"aBc09-!", 8, 1, Locale, 0, 7, 0, ConvertedHex);
    RW("-empty", 0, L"", 4, 1, Locale, 0, 7, 0, "00005555555555555555555555555555");
    RW("-size0", 0, L"abc", ZeroSize, 1, Locale, EINVAL, EINVAL, 1, "00000062006300005555555555555555");
    RW("-short", 0, L"abc", 3, 1, Locale, EINVAL, EINVAL, 1, "00000062006300005555555555555555");
    RW("-rawnoterm", 0, L"abc", 3, 0, Locale, EINVAL, EINVAL, 1, "00000062006355555555555555555555");
    RW("-nulldest", 1, L"abc", 4, 1, Locale, EINVAL, EINVAL, 1, "00610062006300005555555555555555");
    RW("-unicode", 0, L"\x00e9" L"Abc\x03b1", 8, 1, Locale, 0, 7, 0, UnicodeHex);
    RW("-ascii-null-loc", 0, L"aBc09-!", 8, 1, NULL, 0, 7, 0, ConvertedHex);
#undef RW
}

START_TEST(secure_caselocale)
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

    RunNarrowCases("nlwr-c", _strlwr_s_l, CLocale, "61626330392d2100", "80e9616263005555");
    RunNarrowCases("nupr-c", _strupr_s_l, CLocale, "41424330392d2100", "80e9414243005555");
    RunWideCases("wlwr-c", _wcslwr_s_l, CLocale, "00610062006300300039002d00210000",
                 "00e900610062006303b1000055555555");
    RunWideCases("wupr-c", _wcsupr_s_l, CLocale, "00410042004300300039002d00210000",
                 "00e900410042004303b1000055555555");
    RunNarrowCases("nlwr-en", _strlwr_s_l, English, "61626330392d2100", "80e9616263005555");
    RunNarrowCases("nupr-en", _strupr_s_l, English, "41424330392d2100", "80c9414243005555");
    RunWideCases("wlwr-en", _wcslwr_s_l, English, "00610062006300300039002d00210000",
                 "00e900610062006303b1000055555555");
    RunWideCases("wupr-en", _wcsupr_s_l, English, "00410042004300300039002d00210000",
                 "00c90041004200430391000055555555");

    _set_thread_local_invalid_parameter_handler(Previous);
    _free_locale(English);
    _free_locale(CLocale);
}
