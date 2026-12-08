/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide locale selection
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <wchar.h>

typedef wchar_t *(__cdecl *WSETLOCALE)(int, const wchar_t *);

static WSETLOCALE p_wsetlocale;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void CheckQueryCategory(const char *Name, int Category)
{
    wchar_t *Result;
    int Error;

    errno = 7;
    Result = p_wsetlocale(Category, NULL);
    Error = errno;
    ok(Result != NULL, "%s query returned null\n", Name);
    ok(Result && !wcscmp(Result, L"C"), "%s query '%ls' expected C\n", Name, Result ? Result : L"(null)");
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
}

static void CheckInvalidCategory(const char *Name, int Category, unsigned ExpectedHandlers)
{
    wchar_t *Result;
    int Error;

    errno = 7;
    Result = p_wsetlocale(Category, NULL);
    Error = errno;
    ok(Result == NULL, "%s result %p expected null\n", Name, (void *)Result);
    ok(Error == EINVAL, "%s errno %d expected %d\n", Name, Error, EINVAL);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
}

START_TEST(thread_locale_wide)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler OldHandler;
    wchar_t *Result;
    wchar_t *All;
    wchar_t SavedAll[256];
    int Error;
    unsigned HandlersAfterQueries;

    p_wsetlocale = (WSETLOCALE)GetProcAddress(Ucrt, "_wsetlocale");
    ok(p_wsetlocale != NULL, "_wsetlocale export is missing\n");
    if (!p_wsetlocale)
        return;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);

    CheckQueryCategory("collate", LC_COLLATE);
    CheckQueryCategory("ctype", LC_CTYPE);
    CheckQueryCategory("monetary", LC_MONETARY);
    CheckQueryCategory("numeric", LC_NUMERIC);
    CheckQueryCategory("time", LC_TIME);

    errno = 7;
    All = p_wsetlocale(LC_ALL, NULL);
    Error = errno;
    ok(All != NULL, "initial all query returned null\n");
    if (All)
    {
        ok(!wcscmp(All, L"C"), "initial all query '%ls' expected C\n", All);
        if (wcslen(All) < _countof(SavedAll))
            wcscpy(SavedAll, All);
        else
            SavedAll[0] = 0;
    }
    else
    {
        SavedAll[0] = 0;
    }
    ok(Error == 7, "initial all errno %d expected 7\n", Error);

    errno = 7;
    Result = p_wsetlocale(LC_CTYPE, L"C");
    Error = errno;
    ok(Result != NULL, "set ctype C returned null\n");
    ok(Result && !wcscmp(Result, L"C"), "set ctype C '%ls' expected C\n", Result ? Result : L"(null)");
    ok(Error == 7, "set ctype C errno %d expected 7\n", Error);
    CheckQueryCategory("ctype-after-set", LC_CTYPE);

    errno = 7;
    Result = p_wsetlocale(LC_ALL, L"C");
    Error = errno;
    ok(Result != NULL, "set all C returned null\n");
    ok(Result && !wcscmp(Result, L"C"), "set all C '%ls' expected C\n", Result ? Result : L"(null)");
    ok(Error == 7, "set all C errno %d expected 7\n", Error);

    if (SavedAll[0])
    {
        errno = 7;
        Result = p_wsetlocale(LC_ALL, SavedAll);
        Error = errno;
        ok(Result != NULL, "restore all returned null\n");
        ok(Result && !wcscmp(Result, SavedAll), "restore all '%ls' expected '%ls'\n",
           Result ? Result : L"(null)", SavedAll);
        ok(Error == 7, "restore all errno %d expected 7\n", Error);
    }

    errno = 7;
    Result = p_wsetlocale(LC_CTYPE, L"LiberNT-invalid-locale-name");
    Error = errno;
    ok(Result == NULL, "invalid locale result %p expected null\n", (void *)Result);
    ok(Error == 7, "invalid locale errno %d expected 7\n", Error);
    CheckQueryCategory("ctype-after-invalid", LC_CTYPE);

    HandlersAfterQueries = InvalidParameters;
    CheckInvalidCategory("negative-category", -1, HandlersAfterQueries + 1);
    CheckInvalidCategory("high-category", LC_MAX + 1, HandlersAfterQueries + 2);
    CheckQueryCategory("ctype-after-invalid-category", LC_CTYPE);

    _set_invalid_parameter_handler(OldHandler);
}
