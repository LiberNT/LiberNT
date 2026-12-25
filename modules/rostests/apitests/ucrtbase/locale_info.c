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
#include "locale_testlib.h"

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

static int SetNarrowLocale(const char *Label, int Category, const char *Name)
{
    char *Result = setlocale(Category, Name);

    CheckNarrow(Label, Result, Name);
    return Result && strcmp(Result, Name) == 0;
}

static int SetWideLocale(const wchar_t *Label, int Category, const wchar_t *Name)
{
    wchar_t *Result = _wsetlocale(Category, Name);

    CheckWide(Label, Result, Name);
    return Result && wcscmp(Result, Name) == 0;
}

static int SetGerman(const char *Label)
{
    if (!SetNarrowLocale(Label, LC_ALL, "de-DE"))
        return 0;
    CheckLconv(Label, LCONV_GERMAN);
    return 1;
}

START_TEST(locale_info)
{
    char *SavedLocale = SaveProcessLocale();
    char *Result;
    int InitialConfig;
    int EnableResult;
    int ThreadLocaleEnabled;
    int ThreadModeRestored = 1;

    ok(SavedLocale != NULL, "failed to save the incoming locale\n");
    CheckNarrow("initial locale query", setlocale(LC_ALL, NULL), "C");
    CheckLconv("initial", LCONV_C);
    if (!SavedLocale)
        return;

    if (SetGerman("set German locale"))
    {
        CheckNarrow("German LC_ALL query", setlocale(LC_ALL, NULL), "de-DE");
        CheckNarrow("German LC_NUMERIC query", setlocale(LC_NUMERIC, NULL), "de-DE");
    }

    if (SetNarrowLocale("reset to C", LC_ALL, "C"))
    {
        CheckLconv("C", LCONV_C);
        if (SetNarrowLocale("set German numeric locale", LC_NUMERIC, "de-DE"))
        {
            CheckNarrow("German numeric query", setlocale(LC_NUMERIC, NULL), "de-DE");
            CheckNarrow("ctype after numeric change", setlocale(LC_CTYPE, NULL), "C");
            CheckNarrow("composite locale query", setlocale(LC_ALL, NULL),
                        "LC_COLLATE=C;LC_CTYPE=C;LC_MONETARY=C;LC_NUMERIC=de-DE;LC_TIME=C");
            CheckLconv("German numeric", LCONV_GERMAN_NUMERIC);
        }
    }

    if (SetNarrowLocale("reset before wide locale", LC_ALL, "C") &&
        SetWideLocale(L"wide German locale result", LC_ALL, L"de-DE"))
    {
        CheckLconv("wide German", LCONV_GERMAN);
    }

    if (SetNarrowLocale("reset after wide locale", LC_ALL, "C"))
    {
        Result = setlocale(LC_ALL, "no-such-locale");
        ok(Result == NULL, "invalid locale returned %s\n", Result ? Result : "(null)");
        CheckNarrow("locale after invalid set", setlocale(LC_ALL, NULL), "C");
        CheckLconv("after invalid set", LCONV_C);
    }

    InitialConfig = _configthreadlocale(0);
    ok(InitialConfig == _DISABLE_PER_THREAD_LOCALE,
       "initial thread locale configuration was %d\n", InitialConfig);
    EnableResult = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    ok(EnableResult == InitialConfig,
       "enabling thread locale returned %d, expected previous mode %d\n", EnableResult, InitialConfig);
    ThreadLocaleEnabled = EnableResult != -1;
    if (ThreadLocaleEnabled)
    {
        if (SetNarrowLocale("thread-locale C result", LC_ALL, "C") &&
            SetNarrowLocale("thread-locale German result", LC_ALL, "de-DE"))
        {
            CheckLconv("thread German", LCONV_GERMAN);
        }
        ThreadModeRestored = _configthreadlocale(InitialConfig) != -1;
        ok(ThreadModeRestored, "thread-locale mode restoration failed\n");
        if (ThreadModeRestored && InitialConfig == _DISABLE_PER_THREAD_LOCALE &&
            SavedLocale && strcmp(SavedLocale, "C") == 0)
        {
            CheckLconv("after disabling thread locale", LCONV_C);
        }
    }

    if (SavedLocale)
    {
        ok(RestoreProcessLocale(SavedLocale), "incoming locale restoration failed\n");
        free(SavedLocale);
    }
}
