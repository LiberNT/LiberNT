/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for legacy UCRT floating-point conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int (__cdecl *ATODBL)(_CRT_DOUBLE *, char *);
typedef int (__cdecl *ATODBLL)(_CRT_DOUBLE *, char *, _locale_t);

typedef struct
{
    const char *Text;
    int ReturnValue;
    unsigned long long Bits;
} TEST_CASE;

static const TEST_CASE Cases[] =
{
    {"0", 0, 0x0000000000000000ULL},
    {"1", 0, 0x3ff0000000000000ULL},
    {"-1", 0, 0xbff0000000000000ULL},
    {"1.5", 0, 0x3ff8000000000000ULL},
    {"6.02214076e23", 0, 0x44dfe185ca57c517ULL},
    {"1e-10", 0, 0x3ddb7cdfd9d7bdbbULL},
    {"abc", 0, 0x0000000000000000ULL},
    {"", 0, 0x0000000000000000ULL},
    {"  -2.5xyz", 0, 0xc004000000000000ULL},
    {"nan", 0, 0x7fffffffffffffffULL},
    {"inf", 0, 0x7ff0000000000000ULL},
    {"-inf", 0, 0xfff0000000000000ULL},
    {"0x1.8p2", 0, 0x4018000000000000ULL},
    {"1e-9999", 4, 0x0000000000000000ULL},
    {"1e9999", 3, 0x7ff0000000000000ULL},
};

static unsigned InvalidCount;

static void __cdecl InvalidHandler(const wchar_t *Expression,const wchar_t *Function,const wchar_t *File,unsigned Line,uintptr_t Reserved)
{
    ++InvalidCount;
}

static void RunCase(ATODBL Function, const TEST_CASE *Case)
{
    char Text[128];
    _CRT_DOUBLE Value;
    unsigned long long Bits;
    int Result;
    int Error;

    strcpy(Text, Case->Text);
    memset(&Value, 0xa5, sizeof(Value));
    errno = 7;
    Result = Function(&Value, Text);
    Error = errno;
    memcpy(&Bits, &Value.x, sizeof(Bits));
    ok(Result == Case->ReturnValue, "Return value is %d, expected %d\n", Result, Case->ReturnValue);
    ok(Error == 7, "errno is %d\n", Error);
    ok(Bits == Case->Bits, "Bits for '%s' are 0x%llx, expected 0x%llx\n", Case->Text, Bits, Case->Bits);
}

START_TEST(legacy_atodbl)
{
    HMODULE Dll = GetModuleHandleA(TEST_DLL_NAME);
    ATODBL p_atodbl = (ATODBL)GetProcAddress(Dll, "_atodbl");
    ATODBLL p_atodbl_l = (ATODBLL)GetProcAddress(Dll, "_atodbl_l");
    size_t Index;
    unsigned Before;
    int Result;
    int Error;
    char One[] = "1";
    char LocaleText[] = "1.5";
    char CommaText[] = "1,5";
    _locale_t CommaLocale;
    _invalid_parameter_handler OldHandler;

    ok(p_atodbl != NULL, "_atodbl is not exported\n");
    ok(p_atodbl_l != NULL, "_atodbl_l is not exported\n");
    if (!p_atodbl || !p_atodbl_l)
        return;

    OldHandler = _set_thread_local_invalid_parameter_handler(InvalidHandler);
    errno = 7;
    Before = InvalidCount;
    Result = p_atodbl(NULL, One);
    Error = errno;
    ok(Result == 1, "Null-result return value is %d\n", Result);
    ok(Error == EINVAL, "Null-result errno is %d\n", Error);
    ok(InvalidCount == Before + 1, "Null result did not invoke the invalid-parameter handler\n");

    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); ++Index)
        RunCase(p_atodbl, &Cases[Index]);

    errno = 7;
    {
        _CRT_DOUBLE Value;
        unsigned long long Bits;
        memset(&Value, 0xa5, sizeof(Value));
        Result = p_atodbl_l(&Value, LocaleText, NULL);
        Error = errno;
        memcpy(&Bits, &Value.x, sizeof(Bits));
        ok(Result == 0, "Null-locale return value is %d\n", Result);
        ok(Error == 7, "Null-locale errno is %d\n", Error);
        ok(Bits == 0x3ff8000000000000ULL, "Null-locale bits are 0x%llx\n", Bits);
    }

    CommaLocale = _create_locale(LC_ALL, "de-DE");
    ok(CommaLocale != NULL, "de-DE locale creation failed\n");
    if (CommaLocale != NULL)
    {
        _CRT_DOUBLE Value;
        unsigned long long Bits;

        memset(&Value, 0xa5, sizeof(Value));
        errno = 7;
        Result = p_atodbl_l(&Value, CommaText, CommaLocale);
        Error = errno;
        memcpy(&Bits, &Value.x, sizeof(Bits));
        ok(Result == 0, "de-DE return value is %d\n", Result);
        ok(Error == 7, "de-DE errno is %d\n", Error);
        ok(Bits == 0x3ff8000000000000ULL, "de-DE bits are 0x%llx\n", Bits);
        _free_locale(CommaLocale);
    }
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
