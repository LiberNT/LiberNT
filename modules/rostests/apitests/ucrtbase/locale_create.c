/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale object creation and lifetime behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <locale.h>
#include <wchar.h>

static unsigned int InvalidCalls;
static _locale_t ReturnedLocales[16];
static unsigned int ReturnedLocaleCount;

static void TrackReturnedLocale(_locale_t Locale)
{
    unsigned int i;

    if (!Locale)
        return;
    for (i = 0; i < ReturnedLocaleCount; ++i)
    {
        if (ReturnedLocales[i] == Locale)
            return;
    }
    ok(ReturnedLocaleCount < ARRAY_SIZE(ReturnedLocales), "too many locale objects returned\n");
    if (ReturnedLocaleCount < ARRAY_SIZE(ReturnedLocales))
        ReturnedLocales[ReturnedLocaleCount++] = Locale;
}

static void FreeReturnedLocales(void)
{
    unsigned int i;

    for (i = 0; i < ReturnedLocaleCount; ++i)
        _free_locale(ReturnedLocales[i]);
    ReturnedLocaleCount = 0;
}

static void __cdecl CountInvalid(const wchar_t *Expression,
                                 const wchar_t *Function,
                                 const wchar_t *File,
                                 unsigned int Line,
                                 uintptr_t Reserved)
{
    ++InvalidCalls;
}

static void CheckInvalidCreate(const char *Label, int Narrow, int Category, const void *Name)
{
    unsigned int Before = InvalidCalls;
    _locale_t Locale;

    errno = 0;
    Locale = Narrow ? _create_locale(Category, (const char *)Name)
                    : _wcreate_locale(Category, (const wchar_t *)Name);
    TrackReturnedLocale(Locale);
    ok(Locale == NULL, "%s returned a locale object\n", Label);
    ok(errno == 0, "%s left errno %d\n", Label, errno);
    ok(InvalidCalls == Before, "%s invoked the invalid parameter handler\n", Label);
}

START_TEST(locale_create)
{
    _locale_t Current1, Current2, CLocale, German, WideGerman;
    _invalid_parameter_handler Previous;

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalid);

    Current1 = _get_current_locale();
    TrackReturnedLocale(Current1);
    Current2 = _get_current_locale();
    TrackReturnedLocale(Current2);
    ok(Current1 != NULL, "first current locale was NULL\n");
    ok(Current2 != NULL, "second current locale was NULL\n");
    ok(Current1 != Current2, "current locale queries returned the same object\n");

    errno = 0;
    CLocale = _create_locale(LC_ALL, "C");
    TrackReturnedLocale(CLocale);
    ok(CLocale != NULL, "failed to create the C locale\n");
    ok(errno == 0, "creating the C locale left errno %d\n", errno);

    errno = 0;
    German = _create_locale(LC_ALL, "de-DE");
    TrackReturnedLocale(German);
    ok(German != NULL, "failed to create the German locale\n");
    ok(errno == 0, "creating the German locale left errno %d\n", errno);

    errno = 0;
    WideGerman = _wcreate_locale(LC_ALL, L"de-DE");
    TrackReturnedLocale(WideGerman);
    ok(WideGerman != NULL, "failed to create the wide German locale\n");
    ok(errno == 0, "creating the wide German locale left errno %d\n", errno);

    if (CLocale && German)
        ok(CLocale != German, "C and German shared a locale object\n");
    if (German && WideGerman)
        ok(German != WideGerman, "narrow and wide creation shared a locale object\n");
    if (Current1 && CLocale)
        ok(Current1 != CLocale, "current and created C locales shared an object\n");
    if (Current1 && German)
        ok(Current1 != German, "current and German locales shared an object\n");

    CheckInvalidCreate("invalid narrow locale", 1, LC_ALL, "no-such-locale");
    CheckInvalidCreate("null narrow locale", 1, LC_ALL, NULL);
    CheckInvalidCreate("low invalid category", 1, -1, "C");
    CheckInvalidCreate("high invalid category", 1, LC_MAX + 1, "C");
    CheckInvalidCreate("invalid wide locale", 0, LC_ALL, L"no-such-locale");
    CheckInvalidCreate("null wide locale", 0, LC_ALL, NULL);
    ok(InvalidCalls == 0, "locale creation invoked the invalid parameter handler\n");

    _set_thread_local_invalid_parameter_handler(Previous);
    FreeReturnedLocales();
}
