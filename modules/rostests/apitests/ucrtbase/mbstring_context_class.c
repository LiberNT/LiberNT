/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate context-sensitive multibyte lead/trail classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#include "mbstring_legacy_testlib.h"

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

typedef struct
{
    int String;
    int Offset;
    int Lead;
    int Trail;
} CONTEXT_ROW;

static const unsigned char Mixed[] = "\x82\xa0" "A" "\x82\xa0" "B";
static const unsigned char LeadAThenA[] = "\x82" "A" "a";
static const unsigned char Dangling[] = "A" "\x82";
static const unsigned char Empty[] = "";

static const unsigned char *const Strings[] = { Mixed, LeadAThenA, Dangling, Empty };

static const CONTEXT_ROW Rows[] =
{
    { 0, 0, -1, 0 },
    { 0, 1, 0, -1 },
    { 0, 2, 0, 0 },
    { 0, 3, -1, 0 },
    { 0, 4, 0, -1 },
    { 0, 5, 0, 0 },
    { 0, 6, 0, 0 },
    { 1, 0, -1, 0 },
    { 1, 1, 0, -1 },
    { 1, 2, 0, 0 },
    { 1, 3, 0, 0 },
    { 2, 0, 0, 0 },
    { 2, 1, -1, 0 },
    { 2, 2, 0, -1 },
    { 3, 0, 0, 0 },
};

static void CheckPair(const CONTEXT_ROW *Row, _locale_t Locale, const char *Name)
{
    const unsigned char *String = Strings[Row->String];
    const unsigned char *Current = String + Row->Offset;
    int Lead;
    int Trail;
    int LeadError;
    int TrailError;

    errno = 7;
    Lead = _ismbslead_l(String, Current, Locale);
    LeadError = errno;
    errno = 7;
    Trail = _ismbstrail_l(String, Current, Locale);
    TrailError = errno;
    ok(Lead == Row->Lead, "%s row %d/%d lead %d expected %d\n", Name, Row->String, Row->Offset, Lead, Row->Lead);
    ok(Trail == Row->Trail, "%s row %d/%d trail %d expected %d\n", Name, Row->String, Row->Offset, Trail, Row->Trail);
    ok(LeadError == 7, "%s row %d/%d lead errno %d\n", Name, Row->String, Row->Offset, LeadError);
    ok(TrailError == 7, "%s row %d/%d trail errno %d\n", Name, Row->String, Row->Offset, TrailError);
}

static void TestMbstringContextClass(void)
{
    MBSTRING_LEGACY_STATE State;
    _locale_t CLocale = NULL;
    _locale_t Japanese = NULL;
    unsigned int Index;
    int Result;
    int Error;

    if (!EnterMbstringLegacyState(&State, CountInvalidParameter, "mbstring_context_class"))
    {
        LeaveMbstringLegacyState(&State, "mbstring_context_class");
        return;
    }

    CLocale = _create_locale(LC_CTYPE, "C");
    Japanese = _create_locale(LC_CTYPE, ".932");
    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
    {
        if (Japanese)
            _free_locale(Japanese);
        if (CLocale)
            _free_locale(CLocale);
        LeaveMbstringLegacyState(&State, "mbstring_context_class");
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
        CheckPair(&Rows[Index], Japanese, "cp932");

    for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
    {
        CONTEXT_ROW Zero = Rows[Index];
        Zero.Lead = 0;
        Zero.Trail = 0;
        CheckPair(&Zero, CLocale, "c-locale");
    }

    errno = 7;
    ok(_ismbslead(Mixed, Mixed) == 0, "plain mixed lead in C locale\n");
    ok(_ismbstrail(Mixed, Mixed + 1) == 0, "plain mixed trail in C locale\n");
    ok(errno == 7, "plain errno %d\n", errno);

    errno = 7;
    Result = _ismbslead_l(NULL, Mixed, Japanese);
    Error = errno;
    ok(Result == 0, "null string lead result %d\n", Result);
    ok(Error == EINVAL, "null string lead errno %d\n", Error);
    errno = 7;
    Result = _ismbstrail_l(Mixed, NULL, Japanese);
    Error = errno;
    ok(Result == 0, "null current trail result %d\n", Result);
    ok(Error == EINVAL, "null current trail errno %d\n", Error);
    ok(InvalidParameters == 2, "invalid handlers %u expected 2\n", InvalidParameters);

    _free_locale(Japanese);
    _free_locale(CLocale);
    LeaveMbstringLegacyState(&State, "mbstring_context_class");
}

START_TEST(mbstring_context_class_child)
{
    if (getenv("UCRTBASE_MBSTRING_LEGACY_ISOLATED") == NULL)
        return;
    TestMbstringContextClass();
}

START_TEST(mbstring_context_class)
{
    RunMbstringLegacyIsolated("mbstring_context_class", "mbstring_context_class_child");
}
