/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The rounding functions that math.h defines itself, against those of ucrtbase
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <math.h>
#include <float.h>

typedef double (__cdecl *DOUBLE_ROUTINE)(double);
typedef float (__cdecl *FLOAT_ROUTINE)(float);
typedef long (__cdecl *LONG_ROUTINE)(double);
typedef long (__cdecl *LONGF_ROUTINE)(float);
typedef long long (__cdecl *LONG64_ROUTINE)(double);
typedef long long (__cdecl *LONG64F_ROUTINE)(float);
typedef int (__cdecl *MODE_ROUTINE)(int);

static double __cdecl InlineRound(double x) { return round(x); }
static double __cdecl InlineRint(double x) { return rint(x); }
static float __cdecl InlineRoundF(float x) { return roundf(x); }
static float __cdecl InlineRintF(float x) { return rintf(x); }
static long __cdecl InlineLround(double x) { return lround(x); }
static long __cdecl InlineLrint(double x) { return lrint(x); }
static long __cdecl InlineLroundF(float x) { return lroundf(x); }
static long __cdecl InlineLrintF(float x) { return lrintf(x); }
static long long __cdecl InlineLlround(double x) { return llround(x); }
static long long __cdecl InlineLlrint(double x) { return llrint(x); }
static long long __cdecl InlineLlroundF(float x) { return llroundf(x); }
static long long __cdecl InlineLlrintF(float x) { return llrintf(x); }

static const double Values[] =
{
    0.0, 0.25, 0.5, 0.75, 1.0, 1.5, 2.5, 3.5, 4.5, 5.5, 254.5, 255.5, 1e-300, 0.49999999999999994, 0.5000000000000001,
    0.49999997, 0.50000006, 1.4999999999999998, 2.5000000000000004, 1000000.5, 8388607.5, 8388609.0, 16777215.0,
    1073741823.5, 2147483646.5, 4503599627370495.5, 4503599627370497.0, 9007199254740991.0, 1e15,
};

static const double Huge[] = { 1e19, 1e38, 1e300 };

static ULONG64 Bits(double x)
{
    ULONG64 Value;

    memcpy(&Value, &x, sizeof(Value));
    return Value;
}

static void CheckDouble(const char *Name, FARPROC Export, DOUBLE_ROUTINE Inline, int Mode, double x)
{
    const double Expected = ((DOUBLE_ROUTINE)Export)(x), Result = Inline(x);

    ok(Bits(Result) == Bits(Expected), "%s(%.17g) in mode %#x gave %.17g, not %.17g\n", Name, x, Mode, Result, Expected);
}

static void CheckFloat(const char *Name, FARPROC Export, FLOAT_ROUTINE Inline, int Mode, float x)
{
    const float Expected = ((FLOAT_ROUTINE)Export)(x), Result = Inline(x);

    ok(Bits(Result) == Bits(Expected), "%s(%.9g) in mode %#x gave %.9g, not %.9g\n", Name, x, Mode, Result, Expected);
}

static void CheckInfinity(double x)
{
    volatile DOUBLE_ROUTINE Round = InlineRound;
    double Result;
    unsigned int Status;

    _clearfp();
    Result = Round(x);
    Status = _statusfp();
    ok(Bits(Result) == Bits(x), "round(%g) returned %g\n", x, Result);
    ok(!(Status & _SW_INVALID), "round(%g) raised invalid, status %#x\n", x, Status);
}

START_TEST(RoundingInlines)
{
    static const int Modes[] = { 0, 0x100, 0x200, 0x300 };
    static const struct { const char *Name; DOUBLE_ROUTINE Inline; } Doubles[] = { { "round", InlineRound }, { "rint", InlineRint } };
    static const struct { const char *Name; FLOAT_ROUTINE Inline; } Floats[] = { { "roundf", InlineRoundF }, { "rintf", InlineRintF } };
    static const struct { const char *Name; LONG_ROUTINE Inline; } Longs[] = { { "lround", InlineLround }, { "lrint", InlineLrint } };
    static const struct { const char *Name; LONGF_ROUTINE Inline; } LongFs[] = { { "lroundf", InlineLroundF }, { "lrintf", InlineLrintF } };
    static const struct { const char *Name; LONG64_ROUTINE Inline; } Long64s[] = { { "llround", InlineLlround }, { "llrint", InlineLlrint } };
    static const struct { const char *Name; LONG64F_ROUTINE Inline; } Long64Fs[] = { { "llroundf", InlineLlroundF }, { "llrintf", InlineLlrintF } };
    HMODULE Module = LoadLibraryW(L"ucrtbase.dll");
    MODE_ROUTINE SetMode = (MODE_ROUTINE)GetProcAddress(Module, "fesetround");
    UINT i, j, m, Negative;

    ok(SetMode != NULL, "no fesetround\n");
    if (!SetMode)
        return;
    for (m = 0; m < ARRAYSIZE(Modes); ++m)
    {
        ok_int(SetMode(Modes[m]), 0);
        for (i = 0; i < ARRAYSIZE(Doubles); ++i)
        {
            FARPROC Double = GetProcAddress(Module, Doubles[i].Name), Float = GetProcAddress(Module, Floats[i].Name);
            FARPROC Long = GetProcAddress(Module, Longs[i].Name), LongF = GetProcAddress(Module, LongFs[i].Name);
            FARPROC Long64 = GetProcAddress(Module, Long64s[i].Name), Long64F = GetProcAddress(Module, Long64Fs[i].Name);

            for (j = 0; j < (ARRAYSIZE(Values) + ARRAYSIZE(Huge)) * 2; ++j)
            {
                const UINT Index = j / 2;
                const BOOL IsHuge = Index >= ARRAYSIZE(Values);
                double x = IsHuge ? Huge[Index - ARRAYSIZE(Values)] : Values[Index];

                Negative = j & 1;
                if (Negative)
                    x = -x;
                CheckDouble(Doubles[i].Name, Double, Doubles[i].Inline, Modes[m], x);
                if (fabs(x) < FLT_MAX)
                    CheckFloat(Floats[i].Name, Float, Floats[i].Inline, Modes[m], (float)x);
                if (IsHuge)
                    continue;
                ok(Long64s[i].Inline(x) == ((LONG64_ROUTINE)Long64)(x), "%s(%.17g) in mode %#x gave %lld\n",
                   Long64s[i].Name, x, Modes[m], Long64s[i].Inline(x));
                ok(Long64Fs[i].Inline((float)x) == ((LONG64F_ROUTINE)Long64F)((float)x), "%s(%.9g) in mode %#x gave %lld\n",
                   Long64Fs[i].Name, (float)x, Modes[m], Long64Fs[i].Inline((float)x));
                if (fabs(x) > 1073741824.0)
                    continue;
                ok(Longs[i].Inline(x) == ((LONG_ROUTINE)Long)(x), "%s(%.17g) in mode %#x gave %ld\n",
                   Longs[i].Name, x, Modes[m], Longs[i].Inline(x));
                ok(LongFs[i].Inline((float)x) == ((LONGF_ROUTINE)LongF)((float)x), "%s(%.9g) in mode %#x gave %ld\n",
                   LongFs[i].Name, (float)x, Modes[m], LongFs[i].Inline((float)x));
            }
        }
    }
    SetMode(0);
    CheckInfinity(HUGE_VAL);
    CheckInfinity(-HUGE_VAL);
    FreeLibrary(Module);
}
