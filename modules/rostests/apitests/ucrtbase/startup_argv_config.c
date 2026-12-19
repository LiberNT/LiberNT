/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate CRT argv configuration
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <corecrt_startup.h>
#include <errno.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function, const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    ++InvalidParameters;
}
#include <wchar.h>

typedef errno_t (__cdecl *CONFIGARGV)(_crt_argv_mode);
typedef int *(__cdecl *PINTFUNC)(void);
typedef char ***(__cdecl *PARGV)(void);
typedef wchar_t ***(__cdecl *PWARGV)(void);
typedef errno_t (__cdecl *GETWPGMPTR)(wchar_t **);

static void CheckInvalid(CONFIGARGV Function, const char *Name, int Mode)
{
    errno_t Result;
    int Error;

    errno = 7;
    Result = Function((_crt_argv_mode)Mode);
    Error = errno;
    ok(Result == EINVAL, "%s result %d expected %d\n", Name, Result, EINVAL);
    ok(Error == EINVAL, "%s errno %d expected %d\n", Name, Error, EINVAL);
}

START_TEST(startup_argv_config)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    CONFIGARGV p_configure_narrow = (CONFIGARGV)GetProcAddress(Ucrt, "_configure_narrow_argv");
    CONFIGARGV p_configure_wide = (CONFIGARGV)GetProcAddress(Ucrt, "_configure_wide_argv");
    PINTFUNC p_argc = (PINTFUNC)GetProcAddress(Ucrt, "__p___argc");
    PARGV p_argv = (PARGV)GetProcAddress(Ucrt, "__p___argv");
    PWARGV p_wargv = (PWARGV)GetProcAddress(Ucrt, "__p___wargv");
    GETWPGMPTR p_get_wpgmptr = (GETWPGMPTR)GetProcAddress(Ucrt, "_get_wpgmptr");
    wchar_t *WideProgram = NULL;
    errno_t Result;
    int Error;

    ok(p_configure_narrow && p_configure_wide && p_argc && p_argv && p_wargv && p_get_wpgmptr,
       "startup argv exports are missing\n");
    if (!p_configure_narrow || !p_configure_wide || !p_argc || !p_argv || !p_wargv || !p_get_wpgmptr)
        return;

    errno = 7;
    Result = p_configure_narrow(_crt_argv_no_arguments);
    Error = errno;
    ok(Result == 0, "narrow no-arguments result %d expected 0\n", Result);
    ok(Error == 7, "narrow no-arguments errno %d expected 7\n", Error);
    ok(*p_argc() == 2, "argc after no-arguments %d expected 2\n", *p_argc());

    CheckInvalid(p_configure_narrow, "narrow invalid-high", 3);
    CheckInvalid(p_configure_narrow, "narrow invalid-negative", -1);
    CheckInvalid(p_configure_wide, "wide invalid-high", 3);
    ok(*p_argc() == 2, "argc after invalid calls %d expected 2\n", *p_argc());
    ok(*p_wargv() == NULL, "wargv after invalid calls is not null\n");

    errno = 7;
    Result = p_configure_narrow(_crt_argv_unexpanded_arguments);
    Error = errno;
    ok(Result == 0, "narrow unexpanded result %d expected 0\n", Result);
    ok(Error == 7, "narrow unexpanded errno %d expected 7\n", Error);
    ok(*p_argc() == 2, "argc after narrow parse %d expected 2\n", *p_argc());
    ok((*p_argv())[1] && !strcmp((*p_argv())[1], "startup_argv_config"),
       "narrow argv one '%s' expected startup_argv_config\n", (*p_argv())[1] ? (*p_argv())[1] : "(null)");
    ok((*p_argv())[2] == NULL, "narrow argv is not terminated\n");

    ok(*p_wargv() == NULL, "wargv before wide parse is not null\n");
    errno = 7;
    Result = p_configure_wide(_crt_argv_unexpanded_arguments);
    Error = errno;
    ok(Result == 0, "wide unexpanded result %d expected 0\n", Result);
    ok(Error == 7, "wide unexpanded errno %d expected 7\n", Error);
    ok(*p_wargv() != NULL, "wargv after wide parse is null\n");
    ok((*p_wargv())[0] != NULL, "wide argv zero is null\n");
    ok((*p_wargv())[1] && !wcscmp((*p_wargv())[1], L"startup_argv_config"),
       "wide argv one does not match startup_argv_config\n");
    ok((*p_wargv())[2] == NULL, "wide argv is not terminated\n");

    errno = 7;
    Result = p_get_wpgmptr(&WideProgram);
    Error = errno;
    ok(Result == 0, "get wide pgmptr result %d expected 0\n", Result);
    ok(WideProgram != NULL && WideProgram[0] != 0, "wide pgmptr is missing\n");
    ok(Error == 7, "get wide pgmptr errno %d expected 7\n", Error);

    CheckInvalid(p_configure_wide, "wide invalid-negative", -1);
    ok((*p_wargv())[1] && !wcscmp((*p_wargv())[1], L"startup_argv_config"),
       "wide argv changed after invalid mode\n");
    ok(InvalidParameters == 4, "invalid configure handlers %u expected 4\n", InvalidParameters);
    _set_thread_local_invalid_parameter_handler(Previous);
}
