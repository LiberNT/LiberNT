/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate runtime handler accessors and dispatch
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>

typedef int (__cdecl *SET_ERROR_MODE)(int);
typedef _invalid_parameter_handler (__cdecl *IPHSET)(_invalid_parameter_handler);
typedef _invalid_parameter_handler (__cdecl *IPHGET)(void);
typedef void (__cdecl *PUREHANDLER)(void);
typedef PUREHANDLER (__cdecl *PURESET)(PUREHANDLER);
typedef PUREHANDLER (__cdecl *PUREGET)(void);

static IPHSET p_set_iph;
static IPHSET p_set_tliph;
static IPHGET p_get_iph;
static IPHGET p_get_tliph;
static PURESET p_set_pure;
static PUREGET p_get_pure;
static SET_ERROR_MODE p_set_error_mode;
static unsigned GlobalCount;
static unsigned ThreadCount;

static void __cdecl GlobalHandler(const wchar_t *Expression,
                                  const wchar_t *Function,
                                  const wchar_t *File,
                                  unsigned Line,
                                  uintptr_t Reserved)
{
    ++GlobalCount;
}

static void __cdecl ThreadHandler(const wchar_t *Expression,
                                  const wchar_t *Function,
                                  const wchar_t *File,
                                  unsigned Line,
                                  uintptr_t Reserved)
{
    ++ThreadCount;
}

static void __cdecl PureHandler(void)
{
}

static void CheckInvalidDispatch(const char *Name, unsigned ExpectedGlobal, unsigned ExpectedThread)
{
    int Result;
    int Error;

    GlobalCount = 0;
    ThreadCount = 0;
    errno = 7;
    Result = p_set_error_mode(99);
    Error = errno;
    ok(Result == -1, "%s result %d expected -1\n", Name, Result);
    ok(Error == EINVAL, "%s errno %d expected %d\n", Name, Error, EINVAL);
    ok(GlobalCount == ExpectedGlobal, "%s global %u expected %u\n", Name, GlobalCount, ExpectedGlobal);
    ok(ThreadCount == ExpectedThread, "%s thread %u expected %u\n", Name, ThreadCount, ExpectedThread);
}

START_TEST(runtime_handlers)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler InitialGlobal;
    _invalid_parameter_handler InitialThread;
    PUREHANDLER InitialPure;

    p_set_iph = (IPHSET)GetProcAddress(Ucrt, "_set_invalid_parameter_handler");
    p_get_iph = (IPHGET)GetProcAddress(Ucrt, "_get_invalid_parameter_handler");
    p_set_tliph = (IPHSET)GetProcAddress(Ucrt, "_set_thread_local_invalid_parameter_handler");
    p_get_tliph = (IPHGET)GetProcAddress(Ucrt, "_get_thread_local_invalid_parameter_handler");
    p_set_pure = (PURESET)GetProcAddress(Ucrt, "_set_purecall_handler");
    p_get_pure = (PUREGET)GetProcAddress(Ucrt, "_get_purecall_handler");
    p_set_error_mode = (SET_ERROR_MODE)GetProcAddress(Ucrt, "_set_error_mode");
    ok(p_set_iph && p_get_iph && p_set_tliph && p_get_tliph, "invalid parameter handler exports are missing\n");
    ok(p_set_pure && p_get_pure, "purecall handler exports are missing\n");
    ok(p_set_error_mode != NULL, "_set_error_mode export is missing\n");
    if (!p_set_iph || !p_get_iph || !p_set_tliph || !p_get_tliph || !p_set_pure || !p_get_pure || !p_set_error_mode)
        return;

    InitialGlobal = p_get_iph();
    InitialThread = p_get_tliph();
    InitialPure = p_get_pure();
    ok(InitialGlobal == NULL, "initial global handler is not null\n");
    ok(InitialThread == NULL, "initial thread handler is not null\n");
    ok(InitialPure == NULL, "initial purecall handler is not null\n");

    ok(p_set_iph(GlobalHandler) == InitialGlobal, "first global set did not return the initial handler\n");
    ok(p_get_iph() == GlobalHandler, "global handler was not installed\n");
    ok(p_set_iph(NULL) == GlobalHandler, "global null set did not return the previous handler\n");
    ok(p_get_iph() == NULL, "global handler was not cleared\n");
    ok(p_set_iph(GlobalHandler) == NULL, "second global set did not return null\n");
    ok(p_get_iph() == GlobalHandler, "second global handler was not installed\n");

    ok(p_set_tliph(ThreadHandler) == InitialThread, "thread set did not return the initial handler\n");
    ok(p_get_tliph() == ThreadHandler, "thread handler was not installed\n");
    ok(p_get_iph() == GlobalHandler, "thread handler changed the global handler\n");
    CheckInvalidDispatch("thread-overrides-global", 0, 1);

    ok(p_set_tliph(NULL) == ThreadHandler, "thread null set did not return the previous handler\n");
    ok(p_get_tliph() == NULL, "thread handler was not cleared\n");
    CheckInvalidDispatch("global-fallback", 1, 0);

    ok(p_set_pure(PureHandler) == InitialPure, "purecall set did not return the initial handler\n");
    ok(p_get_pure() == PureHandler, "purecall handler was not installed\n");
    ok(p_set_pure(NULL) == PureHandler, "purecall null set did not return the previous handler\n");
    ok(p_get_pure() == NULL, "purecall handler was not cleared\n");

    p_set_iph(InitialGlobal);
    p_set_tliph(InitialThread);
    p_set_pure(InitialPure);
}
