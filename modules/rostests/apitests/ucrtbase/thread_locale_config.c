/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate per-thread locale configuration
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>

typedef int (__cdecl *CONFIGTHREADLOCALE)(int);

static CONFIGTHREADLOCALE p_configthreadlocale;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void CheckConfigThreadLocale(const char *Name, int Mode, int ExpectedResult,
                                    int ExpectedErrno, int ExpectedAfter, unsigned ExpectedHandlers)
{
    int Result;
    int Error;
    int After;

    errno = 7;
    Result = p_configthreadlocale(Mode);
    Error = errno;
    After = p_configthreadlocale(0);
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(After == ExpectedAfter, "%s after %d expected %d\n", Name, After, ExpectedAfter);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
}

START_TEST(thread_locale_config)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler OldHandler;

    p_configthreadlocale = (CONFIGTHREADLOCALE)GetProcAddress(Ucrt, "_configthreadlocale");
    ok(p_configthreadlocale != NULL, "_configthreadlocale export is missing\n");
    if (!p_configthreadlocale)
        return;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    errno = 7;
    ok(p_configthreadlocale(0) == _DISABLE_PER_THREAD_LOCALE,
       "initial state %d expected %d\n", p_configthreadlocale(0), _DISABLE_PER_THREAD_LOCALE);
    ok(errno == 7, "initial errno %d expected 7\n", errno);

    CheckConfigThreadLocale("query", 0, _DISABLE_PER_THREAD_LOCALE, 7, _DISABLE_PER_THREAD_LOCALE, 0);
    CheckConfigThreadLocale("enable", _ENABLE_PER_THREAD_LOCALE, _DISABLE_PER_THREAD_LOCALE, 7, _ENABLE_PER_THREAD_LOCALE, 0);
    CheckConfigThreadLocale("query-enabled", 0, _ENABLE_PER_THREAD_LOCALE, 7, _ENABLE_PER_THREAD_LOCALE, 0);
    CheckConfigThreadLocale("disable", _DISABLE_PER_THREAD_LOCALE, _ENABLE_PER_THREAD_LOCALE, 7, _DISABLE_PER_THREAD_LOCALE, 0);
    CheckConfigThreadLocale("query-disabled", 0, _DISABLE_PER_THREAD_LOCALE, 7, _DISABLE_PER_THREAD_LOCALE, 0);
    CheckConfigThreadLocale("three", 3, -1, EINVAL, _DISABLE_PER_THREAD_LOCALE, 1);
    CheckConfigThreadLocale("negative", -1, _DISABLE_PER_THREAD_LOCALE, 7, _DISABLE_PER_THREAD_LOCALE, 1);
    CheckConfigThreadLocale("global-enable", _ENABLE_PER_THREAD_LOCALE_GLOBAL, -1, EINVAL, _DISABLE_PER_THREAD_LOCALE, 2);
    CheckConfigThreadLocale("global-disable", _DISABLE_PER_THREAD_LOCALE_GLOBAL, -1, EINVAL, _DISABLE_PER_THREAD_LOCALE, 3);
    CheckConfigThreadLocale("new-enable", _ENABLE_PER_THREAD_LOCALE_NEW, -1, EINVAL, _DISABLE_PER_THREAD_LOCALE, 4);
    CheckConfigThreadLocale("new-disable", _DISABLE_PER_THREAD_LOCALE_NEW, -1, EINVAL, _DISABLE_PER_THREAD_LOCALE, 5);
    CheckConfigThreadLocale("restore-disable", _DISABLE_PER_THREAD_LOCALE, _DISABLE_PER_THREAD_LOCALE, 7, _DISABLE_PER_THREAD_LOCALE, 5);

    _set_invalid_parameter_handler(OldHandler);
}
