/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate stdio stream limit behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

typedef int (__cdecl *SETMAXSTDIO)(int);
typedef int (__cdecl *GETMAXSTDIO)(void);

static SETMAXSTDIO p_setmaxstdio;
static GETMAXSTDIO p_getmaxstdio;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void CheckSetMaxStdio(const char *Name, int Value, int ExpectedResult,
                             int ExpectedErrno, int ExpectedAfter, unsigned ExpectedHandlers)
{
    int Result;
    int Error;
    int After;

    errno = 7;
    Result = p_setmaxstdio(Value);
    Error = errno;
    After = p_getmaxstdio();
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(After == ExpectedAfter, "%s after %d expected %d\n", Name, After, ExpectedAfter);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
}

START_TEST(runtime_maxstdio)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler OldHandler;

    p_setmaxstdio = (SETMAXSTDIO)GetProcAddress(Ucrt, "_setmaxstdio");
    p_getmaxstdio = (GETMAXSTDIO)GetProcAddress(Ucrt, "_getmaxstdio");
    ok(p_setmaxstdio != NULL, "_setmaxstdio export is missing\n");
    ok(p_getmaxstdio != NULL, "_getmaxstdio export is missing\n");
    if (!p_setmaxstdio || !p_getmaxstdio)
        return;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    ok(p_getmaxstdio() == 512, "initial maximum %d expected 512\n", p_getmaxstdio());

    CheckSetMaxStdio("minimum", 3, 3, 7, 3, 0);
    CheckSetMaxStdio("expand", 512, 512, 7, 512, 0);
    CheckSetMaxStdio("two", 2, -1, EINVAL, 512, 1);
    CheckSetMaxStdio("zero", 0, -1, EINVAL, 512, 2);
    CheckSetMaxStdio("negative", -1, -1, EINVAL, 512, 3);
    CheckSetMaxStdio("max-minus-one", 8191, 8191, 7, 8191, 3);
    CheckSetMaxStdio("maximum", 8192, 8192, 7, 8192, 3);
    CheckSetMaxStdio("above-maximum", 8193, -1, EINVAL, 8192, 4);
    CheckSetMaxStdio("restore", 512, 512, 7, 512, 4);

    _set_invalid_parameter_handler(OldHandler);
}
