/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for locale information and localeconv
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <limits.h>
#include <locale.h>
#include <string.h>
#include <wchar.h>

typedef enum
{
    LCONV_C,
    LCONV_GERMAN,
    LCONV_GERMAN_NUMERIC
} LCONV_KIND;

static const char GroupThree[] = { 3, 0 };
static const char EuroCp1252[] = { (char)0x80, 0 };

static void CheckNarrow(const char *Label, const char *Actual, const char *Expected)
{
    ok(Actual != NULL, "%s was NULL\n", Label);
    if (Actual)
        ok(strcmp(Actual, Expected) == 0, "%s was %s, expected %s\n", Label, Actual, Expected);
}

static void CheckWide(const wchar_t *Label, const wchar_t *Actual, const wchar_t *Expected)
{
    ok(Actual != NULL, "%ls was NULL\n", Label);
    if (Actual)
        ok(wcscmp(Actual, Expected) == 0, "%ls differed\n", Label);
}

static void CheckNarrowField(const char *Name, const char *Actual, const char *Expected)
{
    ok(Actual != NULL, "lconv %s was NULL\n", Name);
    if (Actual)
        ok(strcmp(Actual, Expected) == 0, "lconv %s differed\n", Name);
}

static void CheckWideField(const char *Name, const wchar_t *Actual, const wchar_t *Expected)
{
    ok(Actual != NULL, "lconv %s was NULL\n", Name);
    if (Actual)
        ok(wcscmp(Actual, Expected) == 0, "lconv %s differed\n", Name);
}

static void CheckLconv(const char *Label, LCONV_KIND Kind)
{
    struct lconv *Info = localeconv();
    int German = Kind != LCONV_C;
    int MonetaryGerman = Kind == LCONV_GERMAN;

    ok(Info != NULL, "%s localeconv returned NULL\n", Label);
    if (!Info)
        return;

    CheckNarrowField("decimal_point", Info->decimal_point, German ? "," : ".");
    CheckNarrowField("thousands_sep", Info->thousands_sep, German ? "." : "");
    CheckNarrowField("grouping", Info->grouping, German ? GroupThree : "");
    CheckNarrowField("int_curr_symbol", Info->int_curr_symbol, MonetaryGerman ? "EUR" : "");
    CheckNarrowField("currency_symbol", Info->currency_symbol, MonetaryGerman ? EuroCp1252 : "");
    CheckNarrowField("mon_decimal_point", Info->mon_decimal_point, MonetaryGerman ? "," : "");
    CheckNarrowField("mon_thousands_sep", Info->mon_thousands_sep, MonetaryGerman ? "." : "");
    CheckNarrowField("mon_grouping", Info->mon_grouping, MonetaryGerman ? GroupThree : "");
    CheckNarrowField("positive_sign", Info->positive_sign, "");
    CheckNarrowField("negative_sign", Info->negative_sign, MonetaryGerman ? "-" : "");

    ok((unsigned char)Info->int_frac_digits == (MonetaryGerman ? 2 : (unsigned char)CHAR_MAX),
       "%s int_frac_digits was %u\n", Label, (unsigned char)Info->int_frac_digits);
    ok((unsigned char)Info->frac_digits == (MonetaryGerman ? 2 : (unsigned char)CHAR_MAX),
       "%s frac_digits was %u\n", Label, (unsigned char)Info->frac_digits);
    ok((unsigned char)Info->p_cs_precedes == (MonetaryGerman ? 0 : (unsigned char)CHAR_MAX),
       "%s p_cs_precedes was %u\n", Label, (unsigned char)Info->p_cs_precedes);
    ok((unsigned char)Info->p_sep_by_space == (MonetaryGerman ? 1 : (unsigned char)CHAR_MAX),
       "%s p_sep_by_space was %u\n", Label, (unsigned char)Info->p_sep_by_space);
    ok((unsigned char)Info->n_cs_precedes == (MonetaryGerman ? 0 : (unsigned char)CHAR_MAX),
       "%s n_cs_precedes was %u\n", Label, (unsigned char)Info->n_cs_precedes);
    ok((unsigned char)Info->n_sep_by_space == (MonetaryGerman ? 1 : (unsigned char)CHAR_MAX),
       "%s n_sep_by_space was %u\n", Label, (unsigned char)Info->n_sep_by_space);
    ok((unsigned char)Info->p_sign_posn == (MonetaryGerman ? 1 : (unsigned char)CHAR_MAX),
       "%s p_sign_posn was %u\n", Label, (unsigned char)Info->p_sign_posn);
    ok((unsigned char)Info->n_sign_posn == (MonetaryGerman ? 1 : (unsigned char)CHAR_MAX),
       "%s n_sign_posn was %u\n", Label, (unsigned char)Info->n_sign_posn);

    CheckWideField("wide decimal_point", Info->_W_decimal_point, German ? L"," : L".");
    CheckWideField("wide thousands_sep", Info->_W_thousands_sep, German ? L"." : L"");
    CheckWideField("wide int_curr_symbol", Info->_W_int_curr_symbol, MonetaryGerman ? L"EUR" : L"");
    CheckWideField("wide currency_symbol", Info->_W_currency_symbol, MonetaryGerman ? L"\x20ac" : L"");
    CheckWideField("wide mon_decimal_point", Info->_W_mon_decimal_point, MonetaryGerman ? L"," : L"");
    CheckWideField("wide mon_thousands_sep", Info->_W_mon_thousands_sep, MonetaryGerman ? L"." : L"");
    CheckWideField("wide positive_sign", Info->_W_positive_sign, L"");
    CheckWideField("wide negative_sign", Info->_W_negative_sign, MonetaryGerman ? L"-" : L"");
}

static void SetGerman(const char *Label)
{
    char *Result = setlocale(LC_ALL, "de-DE");
    CheckNarrow(Label, Result, "de-DE");
    CheckLconv(Label, LCONV_GERMAN);
}

START_TEST(locale_info)
{
    char *Result;
    wchar_t *WideResult;
    int Config;

    CheckNarrow("initial locale query", setlocale(LC_ALL, NULL), "C");
    CheckLconv("initial", LCONV_C);

    SetGerman("set German locale");
    CheckNarrow("German LC_ALL query", setlocale(LC_ALL, NULL), "de-DE");
    CheckNarrow("German LC_NUMERIC query", setlocale(LC_NUMERIC, NULL), "de-DE");

    Result = setlocale(LC_ALL, "C");
    CheckNarrow("reset to C", Result, "C");
    CheckLconv("C", LCONV_C);

    Result = setlocale(LC_NUMERIC, "de-DE");
    CheckNarrow("set German numeric locale", Result, "de-DE");
    CheckNarrow("German numeric query", setlocale(LC_NUMERIC, NULL), "de-DE");
    CheckNarrow("ctype after numeric change", setlocale(LC_CTYPE, NULL), "C");
    CheckNarrow("composite locale query", setlocale(LC_ALL, NULL),
                "LC_COLLATE=C;LC_CTYPE=C;LC_MONETARY=C;LC_NUMERIC=de-DE;LC_TIME=C");
    CheckLconv("German numeric", LCONV_GERMAN_NUMERIC);

    Result = setlocale(LC_ALL, "C");
    CheckNarrow("reset before wide locale", Result, "C");
    WideResult = _wsetlocale(LC_ALL, L"de-DE");
    CheckWide(L"wide German locale result", WideResult, L"de-DE");
    CheckLconv("wide German", LCONV_GERMAN);

    Result = setlocale(LC_ALL, "C");
    CheckNarrow("reset after wide locale", Result, "C");
    Result = setlocale(LC_ALL, "no-such-locale");
    ok(Result == NULL, "invalid locale returned %s\n", Result ? Result : "(null)");
    CheckNarrow("locale after invalid set", setlocale(LC_ALL, NULL), "C");
    CheckLconv("after invalid set", LCONV_C);

    Config = _configthreadlocale(0);
    ok(Config == _DISABLE_PER_THREAD_LOCALE,
       "initial thread locale configuration was %d\n", Config);
    Config = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    ok(Config == _DISABLE_PER_THREAD_LOCALE,
       "enabling thread locale returned %d\n", Config);
    Result = setlocale(LC_ALL, "C");
    CheckNarrow("thread-locale C result", Result, "C");
    Result = setlocale(LC_ALL, "de-DE");
    CheckNarrow("thread-locale German result", Result, "de-DE");
    CheckLconv("thread German", LCONV_GERMAN);
    Config = _configthreadlocale(_DISABLE_PER_THREAD_LOCALE);
    ok(Config == _ENABLE_PER_THREAD_LOCALE,
       "disabling thread locale returned %d\n", Config);
    CheckLconv("after disabling thread locale", LCONV_C);
}
