/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate runtime error mode behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>

typedef int (__cdecl *SET_ERROR_MODE)(int);
typedef void (__cdecl *SETERRORMODE)(int);

static SET_ERROR_MODE p_set_error_mode;
static SETERRORMODE p_seterrormode;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void CheckErrorMode(const char *Name, int Mode, int ExpectedResult,
                           int ExpectedErrno, int ExpectedAfter, unsigned ExpectedHandlers)
{
    int Result;
    int Error;
    int After;

    errno = 7;
    Result = p_set_error_mode(Mode);
    Error = errno;
    After = p_set_error_mode(_REPORT_ERRMODE);
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(After == ExpectedAfter, "%s after %d expected %d\n", Name, After, ExpectedAfter);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
}

static void CheckLegacyErrorMode(const char *Name, int Mode, unsigned int ExpectedMode)
{
    unsigned int After;
    int Error;

    errno = 7;
    p_seterrormode(Mode);
    Error = errno;
    After = GetErrorMode();
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(After == ExpectedMode, "%s mode %x expected %x\n", Name, After, ExpectedMode);
}

START_TEST(runtime_error_mode)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler OldHandler;
    unsigned int OriginalErrorMode;
    int Initial;

    p_set_error_mode = (SET_ERROR_MODE)GetProcAddress(Ucrt, "_set_error_mode");
    p_seterrormode = (SETERRORMODE)GetProcAddress(Ucrt, "_seterrormode");
    ok(p_set_error_mode != NULL, "_set_error_mode export is missing\n");
    ok(p_seterrormode != NULL, "_seterrormode export is missing\n");
    if (!p_set_error_mode || !p_seterrormode)
        return;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    errno = 7;
    Initial = p_set_error_mode(_REPORT_ERRMODE);
    ok(Initial == _OUT_TO_DEFAULT, "initial error mode %d expected %d\n", Initial, _OUT_TO_DEFAULT);
    ok(errno == 7, "initial errno %d expected 7\n", errno);

    CheckErrorMode("report", _REPORT_ERRMODE, _OUT_TO_DEFAULT, 7, _OUT_TO_DEFAULT, 0);
    CheckErrorMode("default", _OUT_TO_DEFAULT, _OUT_TO_DEFAULT, 7, _OUT_TO_DEFAULT, 0);
    CheckErrorMode("stderr", _OUT_TO_STDERR, _OUT_TO_DEFAULT, 7, _OUT_TO_STDERR, 0);
    CheckErrorMode("msgbox", _OUT_TO_MSGBOX, _OUT_TO_STDERR, 7, _OUT_TO_MSGBOX, 0);
    CheckErrorMode("negative", -1, -1, EINVAL, _OUT_TO_MSGBOX, 1);
    CheckErrorMode("four", 4, -1, EINVAL, _OUT_TO_MSGBOX, 2);
    CheckErrorMode("highbit", (int)0x80000000, -1, EINVAL, _OUT_TO_MSGBOX, 3);
    CheckErrorMode("restore-default", _OUT_TO_DEFAULT, _OUT_TO_MSGBOX, 7, _OUT_TO_DEFAULT, 3);
    CheckErrorMode("final-report", _REPORT_ERRMODE, _OUT_TO_DEFAULT, 7, _OUT_TO_DEFAULT, 3);

    OriginalErrorMode = GetErrorMode();
    CheckLegacyErrorMode("legacy-zero", 0, 0);
    CheckLegacyErrorMode("legacy-one", 1, 1);
    CheckLegacyErrorMode("legacy-three", 3, 3);
    SetErrorMode(OriginalErrorMode);
    _set_invalid_parameter_handler(OldHandler);
}
