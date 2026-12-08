/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate printf count-output control behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int (__cdecl *SETPRINTFCount)(int);
typedef int (__cdecl *GETPRINTFCount)(void);
static SETPRINTFCount p_set_printf_count_output;
static GETPRINTFCount p_get_printf_count_output;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void CheckSetPrintfCount(const char *Name, int Value, int ExpectedResult, int ExpectedAfter)
{
    int Result;
    int Error;
    int After;

    errno = 7;
    Result = p_set_printf_count_output(Value);
    Error = errno;
    After = p_get_printf_count_output();
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(After == ExpectedAfter, "%s after %d expected %d\n", Name, After, ExpectedAfter);
}

static void CheckPercentN(const char *Name, int Enabled, int ExpectedResult,
                          int ExpectedErrno, int ExpectedCount,
                          unsigned char Expected0, unsigned char Expected1, unsigned char Expected2,
                          unsigned ExpectedHandlers)
{
    char Format[] = "ab%n";
    char Buffer[8];
    int Count;
    int Result;
    int Error;

    p_set_printf_count_output(Enabled);
    memset(Buffer, 0x58, sizeof(Buffer));
    Count = -1;
    errno = 7;
    Result = snprintf(Buffer, sizeof(Buffer), Format, &Count);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(Count == ExpectedCount, "%s count %d expected %d\n", Name, Count, ExpectedCount);
    ok((unsigned char)Buffer[0] == Expected0 &&
       (unsigned char)Buffer[1] == Expected1 &&
       (unsigned char)Buffer[2] == Expected2,
       "%s buffer bytes %02x %02x %02x expected %02x %02x %02x\n",
       Name, (unsigned char)Buffer[0], (unsigned char)Buffer[1], (unsigned char)Buffer[2],
       Expected0, Expected1, Expected2);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
}

START_TEST(runtime_printf_count)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler OldHandler;

    p_set_printf_count_output = (SETPRINTFCount)GetProcAddress(Ucrt, "_set_printf_count_output");
    p_get_printf_count_output = (GETPRINTFCount)GetProcAddress(Ucrt, "_get_printf_count_output");
    ok(p_set_printf_count_output != NULL, "_set_printf_count_output export is missing\n");
    ok(p_get_printf_count_output != NULL, "_get_printf_count_output export is missing\n");
    if (!p_set_printf_count_output || !p_get_printf_count_output)
        return;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    ok(p_get_printf_count_output() == 0, "initial count-output state %d expected 0\n", p_get_printf_count_output());

    CheckSetPrintfCount("one", 1, 0, 1);
    CheckSetPrintfCount("two", 2, 1, 1);
    CheckSetPrintfCount("negative", -1, 1, 1);
    CheckSetPrintfCount("zero", 0, 1, 0);

    CheckPercentN("disabled", 0, -1, EINVAL, -1, 0x00, 0x62, 0x58, 1);
    CheckPercentN("enabled", 1, 2, 7, 2, 0x61, 0x62, 0x00, 1);
    CheckPercentN("redisabled", 0, -1, EINVAL, -1, 0x00, 0x62, 0x58, 2);

    p_set_printf_count_output(0);
    _set_invalid_parameter_handler(OldHandler);
}
