/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate multibyte maximum length locale accessors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <string.h>
#include <stdlib.h>

typedef int (__cdecl *CONFIGTHREADLOCALE)(int);

static void CheckCurrent(int Expected, const char *Name)
{
    int Error;

    errno = 7;
    ok(___mb_cur_max_func() == Expected, "%s current %d expected %d\n", Name, ___mb_cur_max_func(), Expected);
    ok(___mb_cur_max_l_func(NULL) == Expected, "%s null locale %d expected %d\n", Name, ___mb_cur_max_l_func(NULL), Expected);
    Error = errno;
    ok(Error == 7, "%s errno %d\n", Name, Error);
}

static void CheckLocale(const char *LocaleName, int Expected, const char *Name)
{
    _locale_t Locale = _create_locale(LC_CTYPE, LocaleName);
    int Error;

    ok(Locale != NULL, "%s creation failed\n", LocaleName);
    if (Locale == NULL)
        return;
    errno = 7;
    ok(___mb_cur_max_l_func(Locale) == Expected, "%s value %d expected %d\n", Name, ___mb_cur_max_l_func(Locale), Expected);
    Error = errno;
    ok(Error == 7, "%s errno %d\n", Name, Error);
    _free_locale(Locale);
}

static void RunLocaleDataCurmax(void)
{
    CheckCurrent(1, "initial");
    CheckLocale("C", 1, "c-locale");
    CheckLocale(".1252", 1, "cp1252");
    CheckLocale(".932", 2, "cp932");

    if (setlocale(LC_CTYPE, ".932") != NULL)
    {
        ok(1, "set cp932 locale\n");
        CheckCurrent(2, "current-cp932");
    }
    else
    {
        ok(0, "set cp932 locale\n");
    }
    if (setlocale(LC_CTYPE, "C") != NULL)
    {
        ok(1, "restore C locale\n");
        CheckCurrent(1, "restored-c");
    }
    else
    {
        ok(0, "restore C locale\n");
    }
}
START_TEST(locale_data_curmax)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    CONFIGTHREADLOCALE ConfigThreadLocale = (CONFIGTHREADLOCALE)GetProcAddress(Ucrt, "_configthreadlocale");
    char IncomingLocale[256];
    const char *CurrentLocale;
    const char *Restore;
    int PreviousConfig;
    int EnableResult;

    ok(ConfigThreadLocale != NULL, "_configthreadlocale export is missing\n");
    if (!ConfigThreadLocale)
        return;
    CurrentLocale = setlocale(LC_CTYPE, NULL);
    ok(CurrentLocale != NULL, "incoming LC_CTYPE query failed\n");
    if (!CurrentLocale)
        return;
    ok(strlen(CurrentLocale) < sizeof(IncomingLocale), "incoming LC_CTYPE is too long\n");
    if (strlen(CurrentLocale) >= sizeof(IncomingLocale))
        return;
    strcpy(IncomingLocale, CurrentLocale);

    PreviousConfig = ConfigThreadLocale(0);
    ok(PreviousConfig == _ENABLE_PER_THREAD_LOCALE || PreviousConfig == _DISABLE_PER_THREAD_LOCALE,
       "initial thread locale state %d\n", PreviousConfig);
    if (PreviousConfig != _ENABLE_PER_THREAD_LOCALE && PreviousConfig != _DISABLE_PER_THREAD_LOCALE)
        return;
    EnableResult = ConfigThreadLocale(_ENABLE_PER_THREAD_LOCALE);
    ok(EnableResult == PreviousConfig,
       "enable per-thread locale failed\n");
    if (EnableResult != PreviousConfig)
        return;
    Restore = setlocale(LC_CTYPE, "C");
    ok(Restore != NULL, "C locale setup failed\n");
    if (Restore == NULL)
    {
        ConfigThreadLocale(PreviousConfig);
        return;
    }

    RunLocaleDataCurmax();

    Restore = setlocale(LC_CTYPE, IncomingLocale);
    ok(Restore != NULL, "incoming LC_CTYPE restore failed\n");
    ok(ConfigThreadLocale(PreviousConfig) == _ENABLE_PER_THREAD_LOCALE,
       "thread locale state restore failed\n");
}
