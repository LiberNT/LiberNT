/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate current locale object lifetime
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <string.h>

typedef _locale_t (__cdecl *GETCURRENTLOCALE)(void);
typedef void (__cdecl *FREELOCALE)(_locale_t);
typedef char *(__cdecl *SETLOCALE)(int, const char *);

START_TEST(thread_locale_current)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    GETCURRENTLOCALE p_get_current_locale;
    FREELOCALE p_free_locale;
    SETLOCALE p_setlocale;
    _locale_t First;
    _locale_t Second;
    char *LocaleName;
    int Error;

    p_get_current_locale = (GETCURRENTLOCALE)GetProcAddress(Ucrt, "_get_current_locale");
    p_free_locale = (FREELOCALE)GetProcAddress(Ucrt, "_free_locale");
    p_setlocale = (SETLOCALE)GetProcAddress(Ucrt, "setlocale");
    ok(p_get_current_locale != NULL, "_get_current_locale export is missing\n");
    ok(p_free_locale != NULL, "_free_locale export is missing\n");
    ok(p_setlocale != NULL, "setlocale export is missing\n");
    if (!p_get_current_locale || !p_free_locale || !p_setlocale)
        return;

    errno = 7;
    First = p_get_current_locale();
    Error = errno;
    ok(First != NULL, "first current locale is null\n");
    ok(Error == 7, "first errno %d expected 7\n", Error);

    errno = 7;
    Second = p_get_current_locale();
    Error = errno;
    ok(Second != NULL, "second current locale is null\n");
    ok(Second != First, "current locale objects are not independently allocated\n");
    ok(Error == 7, "second errno %d expected 7\n", Error);

    if (Second && Second != First)
        p_free_locale(Second);
    errno = 7;
    if (First)
        p_free_locale(First);
    Error = errno;
    ok(Error == 7, "free valid errno %d expected 7\n", Error);

    errno = 7;
    p_free_locale(NULL);
    Error = errno;
    ok(Error == 7, "free null errno %d expected 7\n", Error);

    errno = 7;
    LocaleName = p_setlocale(LC_ALL, "C");
    Error = errno;
    ok(LocaleName != NULL, "setlocale C returned null\n");
    ok(LocaleName && !strcmp(LocaleName, "C"), "setlocale C returned %s\n", LocaleName ? LocaleName : "(null)");
    ok(Error == 7, "setlocale errno %d expected 7\n", Error);

    First = p_get_current_locale();
    ok(First != NULL, "current locale after setlocale is null\n");
    if (First)
        p_free_locale(First);
}
