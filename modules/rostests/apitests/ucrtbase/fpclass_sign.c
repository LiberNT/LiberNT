/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test exact floating-point sign manipulation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>

typedef union
{
    unsigned long long Bits;
    double Value;
} FPCLASS_DOUBLE;

#ifdef _M_IX86
typedef double (__cdecl *CHGSIGN_FN)(double);
static CHGSIGN_FN ChangeSign;

unsigned long long __cdecl CallChgsignBits(CHGSIGN_FN Function, unsigned long long Bits);
#define CHG_SNAN_EXPECTED 0xfff8000000000001ull
#else
#define CHG_SNAN_EXPECTED 0xfff0000000000001ull
#endif

static void CheckChangeSign(const char *Label, unsigned long long Value,
                            unsigned long long Expected)
{
    FPCLASS_DOUBLE Input;
    FPCLASS_DOUBLE Output;
    unsigned long long Result;
    int Error;

    Input.Bits = Value;
    errno = 7;
#ifdef _M_IX86
    Output.Bits = CallChgsignBits(ChangeSign, Input.Bits);
#else
    Output.Value = _chgsign(Input.Value);
#endif
    Result = Output.Bits;
    Error = errno;
    ok(Result == Expected, "%s bits %llx expected %llx\n",
       Label, Result, Expected);
    ok(Error == 7, "%s errno %d\n", Label, Error);
}

static void CheckCopySign(const char *Label, unsigned long long Magnitude,
                          unsigned long long Sign)
{
    FPCLASS_DOUBLE Input;
    FPCLASS_DOUBLE SignInput;
    FPCLASS_DOUBLE Output;
    unsigned long long Expected = (Magnitude & 0x7fffffffffffffffull) | (Sign & 0x8000000000000000ull);
    unsigned long long Result;
    int Error;

    Input.Bits = Magnitude;
    SignInput.Bits = Sign;
    errno = 7;
    Output.Value = _copysign(Input.Value, SignInput.Value);
    Result = Output.Bits;
    Error = errno;
    ok(Result == Expected, "%s bits %llx expected %llx\n", Label, Result, Expected);
    ok(Error == 7, "%s errno %d\n", Label, Error);
}

START_TEST(fpclass_sign)
{
#ifdef _M_IX86
    ChangeSign = (CHGSIGN_FN)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "_chgsign");
    ok(ChangeSign != NULL, "_chgsign export is missing\n");
    if (!ChangeSign)
        return;
#endif

    CheckChangeSign("chg-pzero", 0x0000000000000000ull, 0x8000000000000000ull);
    CheckChangeSign("chg-nzero", 0x8000000000000000ull, 0x0000000000000000ull);
    CheckChangeSign("chg-pdenorm", 0x0000000000000001ull, 0x8000000000000001ull);
    CheckChangeSign("chg-ndenorm", 0x8000000000000001ull, 0x0000000000000001ull);
    CheckChangeSign("chg-pone", 0x3ff0000000000000ull, 0xbff0000000000000ull);
    CheckChangeSign("chg-none", 0xbff0000000000000ull, 0x3ff0000000000000ull);
    CheckChangeSign("chg-pinf", 0x7ff0000000000000ull, 0xfff0000000000000ull);
    CheckChangeSign("chg-ninf", 0xfff0000000000000ull, 0x7ff0000000000000ull);
    CheckChangeSign("chg-snan", 0x7ff0000000000001ull, CHG_SNAN_EXPECTED);
    CheckChangeSign("chg-qnan", 0x7ff8000000000000ull, 0xfff8000000000000ull);
    CheckChangeSign("chg-nqnan", 0xfff8000000000000ull, 0x7ff8000000000000ull);

    CheckCopySign("cpy-pos-pos", 0x3ff0000000000000ull, 0x0000000000000000ull);
    CheckCopySign("cpy-pos-neg", 0x3ff0000000000000ull, 0x8000000000000000ull);
    CheckCopySign("cpy-neg-pos", 0xbff0000000000000ull, 0x3ff0000000000000ull);
    CheckCopySign("cpy-neg-neg", 0xbff0000000000000ull, 0xfff0000000000000ull);
    CheckCopySign("cpy-inf-nzero", 0x7ff0000000000000ull, 0x8000000000000000ull);
    CheckCopySign("cpy-qnan-neg", 0x7ff8000000000000ull, 0xbff0000000000000ull);
    CheckCopySign("cpy-nqnan-pos", 0xfff8000000000000ull, 0x3ff0000000000000ull);
    CheckCopySign("cpy-denorm-ninf", 0x0000000000000001ull, 0xfff0000000000000ull);
}
