/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate CRT startup environment state
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <corecrt_startup.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>

typedef char **(__cdecl *GETNARROWENV)(void);
typedef wchar_t **(__cdecl *GETWIDEENV)(void);
typedef int (__cdecl *INITENV)(void);
typedef char ***(__cdecl *PENV)(void);
typedef wchar_t ***(__cdecl *PWENV)(void);

static int ContainsNameA(char **Environment, const char *Name)
{
    size_t Length = strlen(Name);
    int Index;

    if (!Environment)
        return 0;
    for (Index = 0; Environment[Index]; ++Index)
        if (!strncmp(Environment[Index], Name, Length) && Environment[Index][Length] == '=')
            return 1;
    return 0;
}

static int ContainsNameW(wchar_t **Environment, const wchar_t *Name)
{
    size_t Length = wcslen(Name);
    int Index;

    if (!Environment)
        return 0;
    for (Index = 0; Environment[Index]; ++Index)
        if (!wcsncmp(Environment[Index], Name, Length) && Environment[Index][Length] == L'=')
            return 1;
    return 0;
}

static void CheckEnvironmentShapeA(char **Environment, const char *Name)
{
    int Index;
    int Malformed = 0;

    ok(Environment != NULL, "%s is null\n", Name);
    if (!Environment)
        return;
    for (Index = 0; Index < 512 && Environment[Index]; ++Index)
        if (Environment[Index][0] == 0 || strchr(Environment[Index], '=') == NULL)
            ++Malformed;
    ok(Malformed == 0, "%s malformed entries %d expected 0\n", Name, Malformed);
    ok(Index > 0 && Index < 512, "%s entry count %d outside expected range\n", Name, Index);
    ok(Environment[Index] == NULL, "%s is not null-terminated\n", Name);
}

static void CheckEnvironmentShapeW(wchar_t **Environment, const char *Name)
{
    int Index;
    int Malformed = 0;

    ok(Environment != NULL, "%s is null\n", Name);
    if (!Environment)
        return;
    for (Index = 0; Index < 512 && Environment[Index]; ++Index)
        if (Environment[Index][0] == 0 || wcschr(Environment[Index], L'=') == NULL)
            ++Malformed;
    ok(Malformed == 0, "%s malformed entries %d expected 0\n", Name, Malformed);
    ok(Index > 0 && Index < 512, "%s entry count %d outside expected range\n", Name, Index);
    ok(Environment[Index] == NULL, "%s is not null-terminated\n", Name);
}

START_TEST(startup_environment)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    GETNARROWENV p_get_initial_narrow = (GETNARROWENV)GetProcAddress(Ucrt, "_get_initial_narrow_environment");
    GETWIDEENV p_get_initial_wide = (GETWIDEENV)GetProcAddress(Ucrt, "_get_initial_wide_environment");
    INITENV p_init_narrow = (INITENV)GetProcAddress(Ucrt, "_initialize_narrow_environment");
    INITENV p_init_wide = (INITENV)GetProcAddress(Ucrt, "_initialize_wide_environment");
    PENV p_environ = (PENV)GetProcAddress(Ucrt, "__p__environ");
    PWENV p_wenviron = (PWENV)GetProcAddress(Ucrt, "__p__wenviron");
    char **InitialNarrow;
    char **InitialNarrowSecond;
    wchar_t **InitialWide;
    wchar_t **InitialWideSecond;
    int Result;
    int Error;

    ok(p_get_initial_narrow && p_get_initial_wide && p_init_narrow && p_init_wide && p_environ && p_wenviron,
       "startup environment exports are missing\n");
    if (!p_get_initial_narrow || !p_get_initial_wide || !p_init_narrow || !p_init_wide || !p_environ || !p_wenviron)
        return;

    ok(*p_environ() != NULL, "narrow environment is not initialized at startup\n");
    ok(*p_wenviron() == NULL, "wide environment is initialized before first use\n");

    errno = 7;
    Result = p_init_narrow();
    Error = errno;
    ok(Result == 0, "initialize narrow result %d expected 0\n", Result);
    ok(Error == 7, "initialize narrow errno %d expected 7\n", Error);
    ok(*p_environ() != NULL, "narrow environment missing after initialization\n");

    errno = 7;
    Result = p_init_wide();
    Error = errno;
    ok(Result == 0, "initialize wide result %d expected 0\n", Result);
    ok(Error == 7, "initialize wide errno %d expected 7\n", Error);
    ok(*p_wenviron() != NULL, "wide environment missing after initialization\n");

    errno = 7;
    InitialNarrow = p_get_initial_narrow();
    Error = errno;
    ok(InitialNarrow != NULL, "initial narrow environment is null\n");
    ok(Error == 7, "initial narrow errno %d expected 7\n", Error);
    errno = 7;
    InitialNarrowSecond = p_get_initial_narrow();
    Error = errno;
    ok(InitialNarrowSecond == InitialNarrow, "initial narrow environment is unstable\n");
    ok(Error == 7, "second initial narrow errno %d expected 7\n", Error);
    CheckEnvironmentShapeA(InitialNarrow, "initial narrow environment");

    errno = 7;
    InitialWide = p_get_initial_wide();
    Error = errno;
    ok(InitialWide != NULL, "initial wide environment is null\n");
    ok(Error == 7, "initial wide errno %d expected 7\n", Error);
    errno = 7;
    InitialWideSecond = p_get_initial_wide();
    Error = errno;
    ok(InitialWideSecond == InitialWide, "initial wide environment is unstable\n");
    ok(Error == 7, "second initial wide errno %d expected 7\n", Error);
    CheckEnvironmentShapeW(InitialWide, "initial wide environment");

    ok(!ContainsNameA(InitialNarrow, "LANED_UCRT_STARTUP_PROBE"), "narrow probe unexpectedly present initially\n");
    errno = 7;
    Result = _putenv("LANED_UCRT_STARTUP_PROBE=present");
    Error = errno;
    ok(Result == 0, "narrow putenv result %d expected 0\n", Result);
    ok(Error == 7, "narrow putenv errno %d expected 7\n", Error);
    ok(getenv("LANED_UCRT_STARTUP_PROBE") && !strcmp(getenv("LANED_UCRT_STARTUP_PROBE"), "present"),
       "narrow probe missing from current environment\n");
    ok(!ContainsNameA(InitialNarrow, "LANED_UCRT_STARTUP_PROBE"), "narrow probe changed the initial environment\n");
    _putenv("LANED_UCRT_STARTUP_PROBE=");

    ok(!ContainsNameW(InitialWide, L"LANED_UCRT_STARTUP_PROBEW"), "wide probe unexpectedly present initially\n");
    errno = 7;
    Result = _wputenv(L"LANED_UCRT_STARTUP_PROBEW=present");
    Error = errno;
    ok(Result == 0, "wide putenv result %d expected 0\n", Result);
    ok(Error == 7, "wide putenv errno %d expected 7\n", Error);
    ok(_wgetenv(L"LANED_UCRT_STARTUP_PROBEW") && !wcscmp(_wgetenv(L"LANED_UCRT_STARTUP_PROBEW"), L"present"),
       "wide probe missing from current environment\n");
    ok(!ContainsNameW(InitialWide, L"LANED_UCRT_STARTUP_PROBEW"), "wide probe changed the initial environment\n");
    _wputenv(L"LANED_UCRT_STARTUP_PROBEW=");

    errno = 7;
    Result = p_init_narrow();
    Error = errno;
    ok(Result == 0, "reinitialize narrow result %d expected 0\n", Result);
    ok(Error == 7, "reinitialize narrow errno %d expected 7\n", Error);
    errno = 7;
    Result = p_init_wide();
    Error = errno;
    ok(Result == 0, "reinitialize wide result %d expected 0\n", Result);
    ok(Error == 7, "reinitialize wide errno %d expected 7\n", Error);
    ok(p_get_initial_narrow() == InitialNarrow, "initial narrow changed after reinitialization\n");
    ok(p_get_initial_wide() == InitialWide, "initial wide changed after reinitialization\n");
}
