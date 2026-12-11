/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate CRT startup command-line state
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <corecrt_startup.h>
#include <errno.h>
#include <string.h>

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

static const char *ExpectedNarrowTail(const char *Line)
{
    BOOL Quoted = FALSE;

    while ((unsigned char)*Line > ' ' || (*Line && Quoted))
    {
        if (*Line == '"')
            Quoted = !Quoted;
        Line++;
    }
    while (*Line && (unsigned char)*Line <= ' ')
        Line++;
    return Line;
}

static const wchar_t *ExpectedWideTail(const wchar_t *Line)
{
    BOOL Quoted = FALSE;

    while (*Line > L' ' || (*Line && Quoted))
    {
        if (*Line == L'"')
            Quoted = !Quoted;
        Line++;
    }
    while (*Line && *Line <= L' ')
        Line++;
    return Line;
}

typedef int *(__cdecl *PINTFUNC)(void);
typedef char ***(__cdecl *PARGV)(void);
typedef wchar_t ***(__cdecl *PWARGV)(void);
typedef char **(__cdecl *PSTRP)(void);
typedef wchar_t **(__cdecl *PWSTRP)(void);
typedef char *(__cdecl *GETNARROWTAIL)(void);
typedef wchar_t *(__cdecl *GETWIDETAIL)(void);
typedef errno_t (__cdecl *GETPGMPTR)(char **);
typedef errno_t (__cdecl *GETWPGMPTR)(wchar_t **);

START_TEST(startup_command_line)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    PINTFUNC p_argc = (PINTFUNC)GetProcAddress(Ucrt, "__p___argc");
    PARGV p_argv = (PARGV)GetProcAddress(Ucrt, "__p___argv");
    PWARGV p_wargv = (PWARGV)GetProcAddress(Ucrt, "__p___wargv");
    PSTRP p_acmdln = (PSTRP)GetProcAddress(Ucrt, "__p__acmdln");
    PWSTRP p_wcmdln = (PWSTRP)GetProcAddress(Ucrt, "__p__wcmdln");
    PSTRP p_pgmptr = (PSTRP)GetProcAddress(Ucrt, "__p__pgmptr");
    PWSTRP p_wpgmptr = (PWSTRP)GetProcAddress(Ucrt, "__p__wpgmptr");
    GETNARROWTAIL p_ntail = (GETNARROWTAIL)GetProcAddress(Ucrt, "_get_narrow_winmain_command_line");
    GETWIDETAIL p_wtail = (GETWIDETAIL)GetProcAddress(Ucrt, "_get_wide_winmain_command_line");
    GETPGMPTR p_get_pgmptr = (GETPGMPTR)GetProcAddress(Ucrt, "_get_pgmptr");
    GETWPGMPTR p_get_wpgmptr = (GETWPGMPTR)GetProcAddress(Ucrt, "_get_wpgmptr");
    char **Argv;
    char **ProgramSlot;
    wchar_t **WideProgramSlot;
    char *Program = NULL;
    wchar_t *WideProgram = NULL;
    char *Raw;
    wchar_t *WideRaw;
    char *Tail;
    wchar_t *WideTail;
    errno_t Result;
    int Error;

    ok(p_argc && p_argv && p_wargv && p_acmdln && p_wcmdln && p_pgmptr && p_wpgmptr && p_ntail && p_wtail && p_get_pgmptr && p_get_wpgmptr,
       "startup command-line exports are missing\n");
    if (!p_argc || !p_argv || !p_wargv || !p_acmdln || !p_wcmdln || !p_pgmptr || !p_wpgmptr || !p_ntail || !p_wtail || !p_get_pgmptr || !p_get_wpgmptr)
        return;

    errno = 7;
    ok(p_argc() != NULL, "argc pointer is null\n");
    ok(*p_argc() == 2, "argc %d expected 2\n", p_argc() ? *p_argc() : -1);
    ok(errno == 7, "argc errno %d expected 7\n", errno);

    errno = 7;
    ok(p_argv() != NULL, "argv pointer is null\n");
    Argv = p_argv() ? *p_argv() : NULL;
    ok(Argv != NULL, "argv value is null\n");
    ok(Argv && Argv[0] != NULL, "argv zero is null\n");
    ok(Argv && Argv[1] && !strcmp(Argv[1], "startup_command_line"),
       "argv one '%s' expected startup_command_line\n", Argv && Argv[1] ? Argv[1] : "(null)");
    ok(Argv && Argv[2] == NULL, "argv is not terminated after the test name\n");
    ok(errno == 7, "argv errno %d expected 7\n", errno);

    errno = 7;
    ok(p_wargv() != NULL, "wargv pointer is null\n");
    ok(p_wargv() && *p_wargv() == NULL, "wargv value is not null in the narrow-startup process\n");
    ok(errno == 7, "wargv errno %d expected 7\n", errno);

    errno = 7;
    Raw = p_acmdln() ? *p_acmdln() : NULL;
    Error = errno;
    ok(Raw != NULL && Raw[0] != 0, "narrow command line is missing\n");
    ok(Error == 7, "narrow command line errno %d expected 7\n", Error);
    errno = 7;
    WideRaw = p_wcmdln() ? *p_wcmdln() : NULL;
    Error = errno;
    ok(WideRaw != NULL && WideRaw[0] != 0, "wide command line is missing\n");
    ok(Error == 7, "wide command line errno %d expected 7\n", Error);

    errno = 7;
    ProgramSlot = p_pgmptr();
    Error = errno;
    ok(ProgramSlot != NULL, "pgmptr slot is null\n");
    ok(ProgramSlot && *ProgramSlot != NULL && (*ProgramSlot)[0] != 0, "pgmptr value is missing\n");
    ok(p_pgmptr() == ProgramSlot, "pgmptr slot is unstable\n");
    ok(Error == 7, "pgmptr errno %d expected 7\n", Error);

    errno = 7;
    WideProgramSlot = p_wpgmptr();
    Error = errno;
    ok(WideProgramSlot != NULL, "wpgmptr slot is null\n");
    ok(WideProgramSlot && *WideProgramSlot == NULL, "wpgmptr value is not null in the narrow-startup process\n");
    ok(p_wpgmptr() == WideProgramSlot, "wpgmptr slot is unstable\n");
    ok(Error == 7, "wpgmptr errno %d expected 7\n", Error);

    errno = 7;
    Tail = p_ntail();
    Error = errno;
    ok(Tail != NULL, "narrow WinMain tail is null\n");
    ok(Raw && Tail == ExpectedNarrowTail(Raw), "narrow tail '%s' does not follow the program name in '%s'\n",
       Tail ? Tail : "(null)", Raw ? Raw : "(null)");
    ok(Tail && !strncmp(Tail, "startup_command_line", 20), "narrow tail '%s' does not start with the test name\n",
       Tail ? Tail : "(null)");
    ok(Raw && Tail >= Raw && Tail <= Raw + strlen(Raw), "narrow tail is outside the raw command line\n");
    ok(Error == 7, "narrow tail errno %d expected 7\n", Error);

    errno = 7;
    WideTail = p_wtail();
    Error = errno;
    ok(WideTail != NULL, "wide WinMain tail is null\n");
    ok(WideRaw && WideTail == ExpectedWideTail(WideRaw), "wide tail does not follow the program name\n");
    ok(WideTail && !wcsncmp(WideTail, L"startup_command_line", 20), "wide tail does not start with the test name\n");
    ok(WideRaw && WideTail >= WideRaw && WideTail <= WideRaw + wcslen(WideRaw), "wide tail is outside the raw command line\n");
    ok(Error == 7, "wide tail errno %d expected 7\n", Error);

    errno = 7;
    Result = p_get_pgmptr(&Program);
    Error = errno;
    ok(Result == 0, "get pgmptr result %d expected 0\n", Result);
    ok(Program != NULL && Program[0] != 0, "pgmptr is missing\n");
    ok(ProgramSlot && Program == *ProgramSlot, "get pgmptr does not match the direct pgmptr slot\n");
    ok(Error == 7, "get pgmptr errno %d expected 7\n", Error);

    errno = 7;
    Result = p_get_wpgmptr(&WideProgram);
    Error = errno;
    ok(Result == EINVAL, "get wpgmptr result %d expected %d\n", Result, EINVAL);
    ok(WideProgram == NULL, "get wpgmptr output was changed\n");
    ok(Error == EINVAL, "get wpgmptr errno %d expected %d\n", Error, EINVAL);
    ok(InvalidParameters == 1, "wpgmptr invalid handlers %u expected 1\n", InvalidParameters);
    _set_thread_local_invalid_parameter_handler(Previous);
}
