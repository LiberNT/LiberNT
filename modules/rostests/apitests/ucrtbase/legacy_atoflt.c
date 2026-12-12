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

typedef int (__cdecl *ATOFLT)(_CRT_FLOAT *, const char *);
typedef int (__cdecl *ATOFLTL)(_CRT_FLOAT *, const char *, _locale_t);

typedef struct
{
    const char *Text;
    int ReturnValue;
    unsigned int Bits;
} TEST_CASE;

static const TEST_CASE Cases[] =
{
    {"0", 0, 0x00000000},
    {"1", 0, 0x3f800000},
    {"-1", 0, 0xbf800000},
    {"1.5", 0, 0x3fc00000},
    {"6.02214076e23", 0, 0x66ff0c2e},
    {"1e-10", 0, 0x2edbe6ff},
    {"abc", 0, 0x00000000},
    {"", 0, 0x00000000},
    {"  -2.5xyz", 0, 0xc0200000},
    {"nan", 0, 0x7fffffff},
    {"inf", 0, 0x7f800000},
    {"-inf", 0, 0xff800000},
    {"0x1.8p2", 0, 0x40c00000},
    {"1e-9999", 4, 0x00000000},
    {"1e9999", 3, 0x7f800000},
};

static unsigned InvalidCount;

static void __cdecl InvalidHandler(const wchar_t *Expression,const wchar_t *Function,const wchar_t *File,unsigned Line,uintptr_t Reserved)
{
    ++InvalidCount;
}

static void RunCase(ATOFLT Function, const TEST_CASE *Case)
{
    _CRT_FLOAT Value;
    unsigned int Bits;
    int Result;
    int Error;

    memset(&Value, 0xa5, sizeof(Value));
    errno = 7;
    Result = Function(&Value, Case->Text);
    Error = errno;
    memcpy(&Bits, &Value.f, sizeof(Bits));
    ok(Result == Case->ReturnValue, "Return value is %d, expected %d\n", Result, Case->ReturnValue);
    ok(Error == 7, "errno is %d\n", Error);
    ok(Bits == Case->Bits, "Bits for '%s' are 0x%lx, expected 0x%lx\n", Case->Text, (unsigned long)Bits, (unsigned long)Case->Bits);
}

START_TEST(legacy_atoflt)
{
    HMODULE Dll = GetModuleHandleA(TEST_DLL_NAME);
    ATOFLT p_atoflt = (ATOFLT)GetProcAddress(Dll, "_atoflt");
    ATOFLTL p_atoflt_l = (ATOFLTL)GetProcAddress(Dll, "_atoflt_l");
    size_t Index;
    unsigned Before;
    int Result;
    int Error;
    _locale_t CommaLocale;
    _invalid_parameter_handler OldHandler;

    ok(p_atoflt != NULL, "_atoflt is not exported\n");
    ok(p_atoflt_l != NULL, "_atoflt_l is not exported\n");
    if (!p_atoflt || !p_atoflt_l)
        return;

    OldHandler = _set_thread_local_invalid_parameter_handler(InvalidHandler);
    errno = 7;
    Before = InvalidCount;
    Result = p_atoflt(NULL, "1");
    Error = errno;
    ok(Result == 1, "Null-result return value is %d\n", Result);
    ok(Error == EINVAL, "Null-result errno is %d\n", Error);
    ok(InvalidCount == Before + 1, "Null result did not invoke the invalid-parameter handler\n");

    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); ++Index)
        RunCase(p_atoflt, &Cases[Index]);

    errno = 7;
    {
        _CRT_FLOAT Value;
        unsigned int Bits;
        memset(&Value, 0xa5, sizeof(Value));
        Result = p_atoflt_l(&Value, "1.5", NULL);
        Error = errno;
        memcpy(&Bits, &Value.f, sizeof(Bits));
        ok(Result == 0, "Null-locale return value is %d\n", Result);
        ok(Error == 7, "Null-locale errno is %d\n", Error);
        ok(Bits == 0x3fc00000, "Null-locale bits are 0x%lx\n", (unsigned long)Bits);
    }

    CommaLocale = _create_locale(LC_ALL, "de-DE");
    ok(CommaLocale != NULL, "de-DE locale creation failed\n");
    if (CommaLocale != NULL)
    {
        _CRT_FLOAT Value;
        unsigned int Bits;

        memset(&Value, 0xa5, sizeof(Value));
        errno = 7;
        Result = p_atoflt_l(&Value, "1,5", CommaLocale);
        Error = errno;
        memcpy(&Bits, &Value.f, sizeof(Bits));
        ok(Result == 0, "de-DE return value is %d\n", Result);
        ok(Error == 7, "de-DE errno is %d\n", Error);
        ok(Bits == 0x3fc00000, "de-DE bits are 0x%lx\n", (unsigned long)Bits);
        _free_locale(CommaLocale);
    }
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
