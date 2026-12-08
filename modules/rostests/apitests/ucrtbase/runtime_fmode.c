/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate default file translation mode behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>

typedef errno_t (__cdecl *SETFMODE)(int);
typedef errno_t (__cdecl *GETFMODE)(int *);

static SETFMODE p_set_fmode;
static GETFMODE p_get_fmode;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void CheckSetFmode(const char *Name, int Mode, errno_t ExpectedResult,
                          int ExpectedErrno, int ExpectedAfter, unsigned ExpectedHandlers)
{
    errno_t Result;
    int Error;
    int After = -1;

    errno = 7;
    Result = p_set_fmode(Mode);
    Error = errno;
    ok(p_get_fmode(&After) == 0, "%s query after set failed\n", Name);
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(After == ExpectedAfter, "%s after %x expected %x\n", Name, After, ExpectedAfter);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
}

START_TEST(runtime_fmode)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler OldHandler;
    errno_t Result;
    int Mode = -1;
    int Error;

    p_set_fmode = (SETFMODE)GetProcAddress(Ucrt, "_set_fmode");
    p_get_fmode = (GETFMODE)GetProcAddress(Ucrt, "_get_fmode");
    ok(p_set_fmode != NULL, "_set_fmode export is missing\n");
    ok(p_get_fmode != NULL, "_get_fmode export is missing\n");
    if (!p_set_fmode || !p_get_fmode)
        return;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    errno = 7;
    Result = p_get_fmode(&Mode);
    Error = errno;
    ok(Result == 0, "initial query result %d expected 0\n", Result);
    ok(Mode == _O_TEXT, "initial mode %x expected %x\n", Mode, _O_TEXT);
    ok(Error == 7, "initial errno %d expected 7\n", Error);

    errno = 7;
    Result = p_get_fmode(NULL);
    Error = errno;
    ok(Result == EINVAL, "null query result %d expected %d\n", Result, EINVAL);
    ok(Error == EINVAL, "null query errno %d expected %d\n", Error, EINVAL);
    ok(InvalidParameters == 1, "null query handlers %u expected 1\n", InvalidParameters);

    CheckSetFmode("binary", _O_BINARY, 0, 7, _O_BINARY, 1);
    CheckSetFmode("wtext", _O_WTEXT, 0, 7, _O_WTEXT, 1);
    CheckSetFmode("text", _O_TEXT, 0, 7, _O_TEXT, 1);
    CheckSetFmode("zero", 0, EINVAL, EINVAL, _O_TEXT, 2);
    CheckSetFmode("u8text", _O_U8TEXT, EINVAL, EINVAL, _O_TEXT, 3);
    CheckSetFmode("u16text", _O_U16TEXT, EINVAL, EINVAL, _O_TEXT, 4);
    CheckSetFmode("negative", -1, EINVAL, EINVAL, _O_TEXT, 5);
    CheckSetFmode("combined", _O_BINARY | _O_TEXT, EINVAL, EINVAL, _O_TEXT, 6);
    CheckSetFmode("restore-text", _O_TEXT, 0, 7, _O_TEXT, 6);

    _set_invalid_parameter_handler(OldHandler);
}
