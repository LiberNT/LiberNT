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

typedef int (__cdecl *ATOLDBL)(_LDOUBLE *, char *);
typedef int (__cdecl *ATOLDBLL)(_LDOUBLE *, char *, _locale_t);

typedef struct
{
    const char *Text;
    int ReturnValue;
    unsigned char Bytes[10];
} TEST_CASE;

#define B(a,b,c,d,e,f,g,h,i,j) {0x##a,0x##b,0x##c,0x##d,0x##e,0x##f,0x##g,0x##h,0x##i,0x##j}
static const TEST_CASE Cases[] =
{
    {"0", 0, B(00,00,00,00,00,00,00,00,00,00)},
    {"1", 0, B(00,00,00,00,00,00,00,80,ff,3f)},
    {"-1", 0, B(00,00,00,00,00,00,00,80,ff,bf)},
    {"1.5", 0, B(00,00,00,00,00,00,00,c0,ff,3f)},
    {"6.02214076e23", 0, B(8c,b9,28,be,52,2e,0c,ff,4d,40)},
    {"1e-10", 0, B(bf,d5,ed,bd,ce,fe,e6,db,dd,3f)},
    {"abc", 0, B(00,00,00,00,00,00,00,00,00,00)},
    {"", 0, B(00,00,00,00,00,00,00,00,00,00)},
    {"  -2.5xyz", 0, B(00,00,00,00,00,00,00,a0,00,c0)},
    {"nan", 0, B(00,00,00,00,00,00,00,80,00,80)},
    {"inf", 0, B(00,00,00,00,00,00,00,00,ff,7f)},
    {"-inf", 0, B(00,00,00,00,00,00,00,00,ff,ff)},
    {"0x1.8p2", 0, B(00,00,00,00,00,00,00,c0,01,40)},
    {"1e-9999", 4, B(00,00,00,00,00,00,00,00,00,00)},
    {"1e9999", 3, B(00,00,00,00,00,00,00,00,ff,7f)},
};
#undef B

static void RunCase(ATOLDBL Function, const TEST_CASE *Case)
{
    char Text[128];
    _LDOUBLE Value;
    int Result;
    int Error;

    strcpy(Text, Case->Text);
    memset(&Value, 0xa5, sizeof(Value));
    errno = 7;
    Result = Function(&Value, Text);
    Error = errno;
    ok(Result == Case->ReturnValue, "Return value is %d, expected %d\n", Result, Case->ReturnValue);
    ok(Error == 7, "errno is %d\n", Error);
    ok(memcmp(Value.ld, Case->Bytes, sizeof(Case->Bytes)) == 0, "Bytes for '%s' do not match\n", Case->Text);
}

START_TEST(legacy_atoldbl)
{
    HMODULE Dll = GetModuleHandleA(TEST_DLL_NAME);
    ATOLDBL p_atoldbl = (ATOLDBL)GetProcAddress(Dll, "_atoldbl");
    ATOLDBLL p_atoldbl_l = (ATOLDBLL)GetProcAddress(Dll, "_atoldbl_l");
    size_t Index;
    int Result;
    int Error;
    char LocaleText[] = "1.5";
    char CommaText[] = "1,5";
    _locale_t CommaLocale;
    static const unsigned char LocaleBytes[10] = {0,0,0,0,0,0,0,0xc0,0xff,0x3f};

    ok(p_atoldbl != NULL, "_atoldbl is not exported\n");
    ok(p_atoldbl_l != NULL, "_atoldbl_l is not exported\n");
    if (!p_atoldbl || !p_atoldbl_l)
        return;

    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); ++Index)
        RunCase(p_atoldbl, &Cases[Index]);

    errno = 7;
    {
        _LDOUBLE Value;
        memset(&Value, 0xa5, sizeof(Value));
        Result = p_atoldbl_l(&Value, LocaleText, NULL);
        Error = errno;
        ok(Result == 0, "Null-locale return value is %d\n", Result);
        ok(Error == 7, "Null-locale errno is %d\n", Error);
        ok(memcmp(Value.ld, LocaleBytes, sizeof(LocaleBytes)) == 0, "Null-locale bytes do not match\n");
    }

    CommaLocale = _create_locale(LC_ALL, "de-DE");
    ok(CommaLocale != NULL, "de-DE locale creation failed\n");
    if (CommaLocale != NULL)
    {
        _LDOUBLE Value;

        memset(&Value, 0xa5, sizeof(Value));
        errno = 7;
        Result = p_atoldbl_l(&Value, CommaText, CommaLocale);
        Error = errno;
        ok(Result == 0, "de-DE return value is %d\n", Result);
        ok(Error == 7, "de-DE errno is %d\n", Error);
        ok(memcmp(Value.ld, LocaleBytes, sizeof(LocaleBytes)) == 0, "de-DE bytes do not match\n");
        _free_locale(CommaLocale);
    }
}
