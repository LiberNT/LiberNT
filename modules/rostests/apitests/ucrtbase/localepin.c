/*
 * PROJECT:     LiberNT ucrtbase apitests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin setlocale/localeconv behavior of Windows 11.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <errno.h>
#include <limits.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <winnls.h>

#include "locale_testlib.h"

/* The empty-locale expectations deliberately come from the guest's user
   locale through Win32 NLS.  The explicit en-US rows below pin the CRT
   transformation independently of that guest setting. */

typedef struct _LCONV_EXPECTATION
{
    char decimal_point[32];
    char thousands_sep[32];
    char grouping[32];
    char int_curr_symbol[32];
    char currency_symbol[32];
    char mon_decimal_point[32];
    char mon_thousands_sep[32];
    char mon_grouping[32];
    char positive_sign[32];
    char negative_sign[32];
    int int_frac_digits;
    int frac_digits;
    int p_cs_precedes;
    int p_sep_by_space;
    int n_cs_precedes;
    int n_sep_by_space;
    int p_sign_posn;
    int n_sign_posn;
} LCONV_EXPECTATION;

static unsigned int InvalidParameterCount;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned int Line,
                                          uintptr_t Reserved)
{
    InvalidParameterCount++;
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
}

static void CheckString(const char *Label, const char *Actual, const char *Expected)
{
    int Match = Expected ? (Actual && strcmp(Actual, Expected) == 0) : (Actual == NULL);

    ok(Match, "%s was [%s], expected [%s]\n",
       Label, Actual ? Actual : "(null)", Expected ? Expected : "NULL");
}

static void CheckInt(const char *Label, int Actual, int Expected)
{
    ok(Actual == Expected, "%s was %d, expected %d\n", Label, Actual, Expected);
}

static void StepSet(const char *Tag, int Category, const char *Name, const char *ExpectedReturn,
                    int ExpectedErrno, unsigned int ExpectedHandlers)
{
    char *Return;
    int Error;
    unsigned int Handlers;

    errno = 0;
    InvalidParameterCount = 0;
    Return = setlocale(Category, Name);
    Error = errno;
    Handlers = InvalidParameterCount;

    CheckString(Tag, Return, ExpectedReturn);
    CheckInt("setlocale errno", Error, ExpectedErrno);
    ok(Handlers == ExpectedHandlers, "%s invalid-parameter handlers %u, expected %u\n",
       Tag, Handlers, ExpectedHandlers);
}

static void StepQuery(const char *Tag, int Category, const char *ExpectedReturn,
                      int ExpectedErrno, unsigned int ExpectedHandlers)
{
    char *Return;
    int Error;
    unsigned int Handlers;

    errno = 0;
    InvalidParameterCount = 0;
    Return = setlocale(Category, NULL);
    Error = errno;
    Handlers = InvalidParameterCount;

    CheckString(Tag, Return, ExpectedReturn);
    CheckInt("setlocale query errno", Error, ExpectedErrno);
    ok(Handlers == ExpectedHandlers, "%s invalid-parameter handlers %u, expected %u\n",
       Tag, Handlers, ExpectedHandlers);
}

static void StepWide(const char *Tag, int Category, const wchar_t *Name, const wchar_t *ExpectedReturn,
                     int ExpectedErrno)
{
    wchar_t *Return;
    int Error;

    errno = 0;
    Return = _wsetlocale(Category, Name);
    Error = errno;

    if (!ExpectedReturn)
        ok(Return == NULL, "%s was not NULL\n", Tag);
    else
        ok(Return != NULL && wcscmp(Return, ExpectedReturn) == 0, "%s differed\n", Tag);
    CheckInt("_wsetlocale errno", Error, ExpectedErrno);
}

static void CheckLconvString(const char *Name, const char *Actual, const char *Expected)
{
    ok(Actual != NULL && strcmp(Actual, Expected) == 0, "lconv %s differed\n", Name);
}

static void CheckLconvInt(const char *Name, char Actual, int Expected)
{
    ok((int)(unsigned char)Actual == Expected, "lconv %s was %u, expected %d\n",
       Name, (unsigned char)Actual, Expected);
}

static void CheckLconv(const char *Label, const LCONV_EXPECTATION *Expected)
{
    struct lconv *Info = localeconv();

    ok(Info != NULL, "%s localeconv returned NULL\n", Label);
    if (!Info)
        return;

    CheckLconvString("decimal_point", Info->decimal_point, Expected->decimal_point);
    CheckLconvString("thousands_sep", Info->thousands_sep, Expected->thousands_sep);
    CheckLconvString("grouping", Info->grouping, Expected->grouping);
    CheckLconvString("int_curr_symbol", Info->int_curr_symbol, Expected->int_curr_symbol);
    CheckLconvString("currency_symbol", Info->currency_symbol, Expected->currency_symbol);
    CheckLconvString("mon_decimal_point", Info->mon_decimal_point, Expected->mon_decimal_point);
    CheckLconvString("mon_thousands_sep", Info->mon_thousands_sep, Expected->mon_thousands_sep);
    CheckLconvString("mon_grouping", Info->mon_grouping, Expected->mon_grouping);
    CheckLconvString("positive_sign", Info->positive_sign, Expected->positive_sign);
    CheckLconvString("negative_sign", Info->negative_sign, Expected->negative_sign);
    CheckLconvInt("int_frac_digits", Info->int_frac_digits, Expected->int_frac_digits);
    CheckLconvInt("frac_digits", Info->frac_digits, Expected->frac_digits);
    CheckLconvInt("p_cs_precedes", Info->p_cs_precedes, Expected->p_cs_precedes);
    CheckLconvInt("p_sep_by_space", Info->p_sep_by_space, Expected->p_sep_by_space);
    CheckLconvInt("n_cs_precedes", Info->n_cs_precedes, Expected->n_cs_precedes);
    CheckLconvInt("n_sep_by_space", Info->n_sep_by_space, Expected->n_sep_by_space);
    CheckLconvInt("p_sign_posn", Info->p_sign_posn, Expected->p_sign_posn);
    CheckLconvInt("n_sign_posn", Info->n_sign_posn, Expected->n_sign_posn);
}

static void CheckLconvC(const char *Label)
{
    static const char Empty[] = "";
    static const char Dot[] = ".";
    struct lconv *Info = localeconv();

    ok(Info != NULL, "%s localeconv returned NULL\n", Label);
    if (!Info)
        return;

    CheckLconvString("C decimal_point", Info->decimal_point, Dot);
    CheckLconvString("C thousands_sep", Info->thousands_sep, Empty);
    CheckLconvString("C grouping", Info->grouping, Empty);
    CheckLconvString("C int_curr_symbol", Info->int_curr_symbol, Empty);
    CheckLconvString("C currency_symbol", Info->currency_symbol, Empty);
    CheckLconvString("C mon_decimal_point", Info->mon_decimal_point, Empty);
    CheckLconvString("C mon_thousands_sep", Info->mon_thousands_sep, Empty);
    CheckLconvString("C mon_grouping", Info->mon_grouping, Empty);
    CheckLconvString("C positive_sign", Info->positive_sign, Empty);
    CheckLconvString("C negative_sign", Info->negative_sign, Empty);
    CheckLconvInt("C int_frac_digits", Info->int_frac_digits, CHAR_MAX);
    CheckLconvInt("C frac_digits", Info->frac_digits, CHAR_MAX);
    CheckLconvInt("C p_cs_precedes", Info->p_cs_precedes, CHAR_MAX);
    CheckLconvInt("C p_sep_by_space", Info->p_sep_by_space, CHAR_MAX);
    CheckLconvInt("C n_cs_precedes", Info->n_cs_precedes, CHAR_MAX);
    CheckLconvInt("C n_sep_by_space", Info->n_sep_by_space, CHAR_MAX);
    CheckLconvInt("C p_sign_posn", Info->p_sign_posn, CHAR_MAX);
    CheckLconvInt("C n_sign_posn", Info->n_sign_posn, CHAR_MAX);
}

static void NarrowAscii(char *Output, size_t Size, const wchar_t *Input)
{
    size_t Index;

    for (Index = 0; Index + 1 < Size && Input[Index]; Index++)
        Output[Index] = (char)Input[Index];
    Output[Index] = 0;
}

static int LocaleIntEx(PCWSTR LocaleName, LCTYPE Type)
{
    DWORD Value = 0;

    if (!GetLocaleInfoEx(LocaleName, Type | LOCALE_RETURN_NUMBER,
                         (LPWSTR)&Value, sizeof(Value) / sizeof(wchar_t)))
        return -1;
    return (int)(unsigned char)Value;
}

static int LocaleStringEx(PCWSTR LocaleName, LCTYPE Type, UINT CodePage, char *Output, size_t Size)
{
    wchar_t Wide[128];
    int Length;

    if (!GetLocaleInfoEx(LocaleName, Type, Wide, ARRAYSIZE(Wide)))
        return 0;
    Length = WideCharToMultiByte(CodePage, 0, Wide, -1, Output, (int)Size, NULL, NULL);
    return Length != 0;
}

static void FixGrouping(char *Grouping)
{
    while (*Grouping)
    {
        if (*Grouping >= '0' && *Grouping <= '9')
        {
            *Grouping = (char)(*Grouping - '0');
            Grouping++;
        }
        else if (*Grouping == ';')
        {
            char *Cursor = Grouping;

            do
                *Cursor = Cursor[1];
            while (*++Cursor);
        }
        else
            Grouping++;
    }
}

static int FillGuestExpectation(LCONV_EXPECTATION *Expected, char *ExpectedName, size_t ExpectedNameSize)
{
    wchar_t LocaleName[LOCALE_NAME_MAX_LENGTH];
    wchar_t LanguageWide[128];
    wchar_t CountryWide[128];
    wchar_t *CountryInput;
    char Language[128];
    char Country[128];
    int CodePage;

    if (GetUserDefaultLocaleName(LocaleName, ARRAYSIZE(LocaleName)) <= 1)
        return 0;
    if (!GetLocaleInfoEx(LocaleName, LOCALE_SENGLISHLANGUAGENAME, LanguageWide, ARRAYSIZE(LanguageWide)))
        return 0;
    if (!GetLocaleInfoEx(LocaleName, LOCALE_SENGLISHCOUNTRYNAME, CountryWide, ARRAYSIZE(CountryWide)))
        return 0;
    CountryInput = CountryWide;
    if (wcschr(CountryWide, L'_') || wcschr(CountryWide, L'.'))
    {
        if (!GetLocaleInfoEx(LocaleName, LOCALE_SABBREVCTRYNAME, CountryWide, ARRAYSIZE(CountryWide)))
            return 0;
    }
    CodePage = (int)GetACP();

    NarrowAscii(Language, sizeof(Language), LanguageWide);
    NarrowAscii(Country, sizeof(Country), CountryInput);
    if (CodePage == CP_UTF8)
        _snprintf(ExpectedName, ExpectedNameSize, "%s_%s.utf8", Language, Country);
    else
        _snprintf(ExpectedName, ExpectedNameSize, "%s_%s.%d", Language, Country, CodePage);
    ExpectedName[ExpectedNameSize - 1] = 0;

    if (!LocaleStringEx(LocaleName, LOCALE_SDECIMAL, (UINT)CodePage, Expected->decimal_point, sizeof(Expected->decimal_point)) ||
        !LocaleStringEx(LocaleName, LOCALE_STHOUSAND, (UINT)CodePage, Expected->thousands_sep, sizeof(Expected->thousands_sep)) ||
        !LocaleStringEx(LocaleName, LOCALE_SGROUPING, (UINT)CodePage, Expected->grouping, sizeof(Expected->grouping)) ||
        !LocaleStringEx(LocaleName, LOCALE_SINTLSYMBOL, (UINT)CodePage, Expected->int_curr_symbol, sizeof(Expected->int_curr_symbol)) ||
        !LocaleStringEx(LocaleName, LOCALE_SCURRENCY, (UINT)CodePage, Expected->currency_symbol, sizeof(Expected->currency_symbol)) ||
        !LocaleStringEx(LocaleName, LOCALE_SMONDECIMALSEP, (UINT)CodePage, Expected->mon_decimal_point, sizeof(Expected->mon_decimal_point)) ||
        !LocaleStringEx(LocaleName, LOCALE_SMONTHOUSANDSEP, (UINT)CodePage, Expected->mon_thousands_sep, sizeof(Expected->mon_thousands_sep)) ||
        !LocaleStringEx(LocaleName, LOCALE_SMONGROUPING, (UINT)CodePage, Expected->mon_grouping, sizeof(Expected->mon_grouping)) ||
        !LocaleStringEx(LocaleName, LOCALE_SPOSITIVESIGN, (UINT)CodePage, Expected->positive_sign, sizeof(Expected->positive_sign)) ||
        !LocaleStringEx(LocaleName, LOCALE_SNEGATIVESIGN, (UINT)CodePage, Expected->negative_sign, sizeof(Expected->negative_sign)))
        return 0;

    Expected->int_frac_digits = LocaleIntEx(LocaleName, LOCALE_IINTLCURRDIGITS);
    Expected->frac_digits = LocaleIntEx(LocaleName, LOCALE_ICURRDIGITS);
    Expected->p_cs_precedes = LocaleIntEx(LocaleName, LOCALE_IPOSSYMPRECEDES);
    Expected->p_sep_by_space = LocaleIntEx(LocaleName, LOCALE_IPOSSEPBYSPACE);
    Expected->n_cs_precedes = LocaleIntEx(LocaleName, LOCALE_INEGSYMPRECEDES);
    Expected->n_sep_by_space = LocaleIntEx(LocaleName, LOCALE_INEGSEPBYSPACE);
    Expected->p_sign_posn = LocaleIntEx(LocaleName, LOCALE_IPOSSIGNPOSN);
    Expected->n_sign_posn = LocaleIntEx(LocaleName, LOCALE_INEGSIGNPOSN);
    if (Expected->int_frac_digits < 0 || Expected->frac_digits < 0 ||
        Expected->p_cs_precedes < 0 || Expected->p_sep_by_space < 0 ||
        Expected->n_cs_precedes < 0 || Expected->n_sep_by_space < 0 ||
        Expected->p_sign_posn < 0 || Expected->n_sign_posn < 0)
        return 0;

    FixGrouping(Expected->grouping);
    FixGrouping(Expected->mon_grouping);
    return 1;
}

START_TEST(localepin)
{
    static const LCONV_EXPECTATION EnUs =
    {
        ".", ",", { 3, 0 }, "USD", "$", ".", ",", { 3, 0 }, "", "-",
        2, 2, 1, 0, 1, 0, 3, 0
    };
    LCONV_EXPECTATION Guest;
    char ExpectedGuestName[256];
    char *SavedLocale = SaveProcessLocale();
    _invalid_parameter_handler PreviousHandler;
    int PreviousThreadLocale;
    int ThreadLocaleEnabled;
    int GuestDerived;

    PreviousHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    PreviousThreadLocale = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    ThreadLocaleEnabled = PreviousThreadLocale != -1;

    ok(SavedLocale != NULL, "failed to save the incoming locale\n");
    ok(ThreadLocaleEnabled, "enabling the scoped thread locale failed\n");

    if (SavedLocale != NULL && ThreadLocaleEnabled)
    {
        StepSet("init-all-C", LC_ALL, "C", "C", 0, 0);
        CheckLconvC("C");
        StepQuery("query-all", LC_ALL, "C", 0, 0);
        StepQuery("query-collate", LC_COLLATE, "C", 0, 0);
        StepQuery("query-ctype", LC_CTYPE, "C", 0, 0);
        StepQuery("query-monetary", LC_MONETARY, "C", 0, 0);
        StepQuery("query-numeric", LC_NUMERIC, "C", 0, 0);
        StepQuery("query-time", LC_TIME, "C", 0, 0);

        StepSet("percat-collate-C", LC_COLLATE, "C", "C", 0, 0);
        StepSet("percat-monetary-C", LC_MONETARY, "C", "C", 0, 0);
        StepQuery("after-percat-all", LC_ALL, "C", 0, 0);

        StepSet("invalid-name", LC_ALL, "xx-bogus-locale", NULL, 0, 0);
        StepQuery("after-invalid", LC_ALL, "C", 0, 0);

        StepSet("explicit-en-US", LC_ALL, "en-US", "en-US", 0, 0);
        CheckLconv("explicit en-US", &EnUs);

        GuestDerived = FillGuestExpectation(&Guest, ExpectedGuestName, sizeof(ExpectedGuestName));
        ok(GuestDerived, "failed to derive the guest empty-locale expectation\n");
        if (GuestDerived)
        {
            StepSet("empty-name", LC_ALL, "", ExpectedGuestName, 0, 0);
            StepQuery("after-empty-all", LC_ALL, ExpectedGuestName, 0, 0);
            CheckLconv("guest empty locale", &Guest);
        }

        StepSet("restore-C-before-matrix", LC_ALL, "C", "C", 0, 0);
        StepSet("en-US", LC_ALL, "en-US", "en-US", 0, 0);
        StepSet("en_US", LC_ALL, "en_US", "en_US", 0, 0);
        StepSet("English", LC_ALL, "English", "English_United States.1252", 0, 0);
        StepSet("american", LC_ALL, "american", "English_United States.1252", 0, 0);
        StepQuery("after-en-all", LC_ALL, "English_United States.1252", 0, 0);
        StepSet("restore-C", LC_ALL, "C", "C", 0, 0);

        StepWide("wide-C", LC_ALL, L"C", L"C", 0);
        StepWide("wide-enUS", LC_ALL, L"en-US", L"en-US", 0);
        StepWide("wide-invalid", LC_ALL, L"xx-bogus-locale", NULL, 0);
        StepSet("final-C", LC_ALL, "C", "C", 0, 0);

        StepSet("bad-category", 42, "C", NULL, EINVAL, 1);
        StepQuery("query-badcat", 42, NULL, EINVAL, 1);
    }

    if (SavedLocale != NULL && ThreadLocaleEnabled)
        ok(RestoreProcessLocale(SavedLocale), "incoming locale restoration failed\n");
    free(SavedLocale);
    if (ThreadLocaleEnabled)
        ok(_configthreadlocale(PreviousThreadLocale) != -1, "thread-locale mode restoration failed\n");
    _set_thread_local_invalid_parameter_handler(PreviousHandler);
    ok(_get_thread_local_invalid_parameter_handler() == PreviousHandler,
       "thread-local invalid-parameter handler restoration failed\n");
}
