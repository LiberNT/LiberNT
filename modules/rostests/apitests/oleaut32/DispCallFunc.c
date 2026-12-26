/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Automation register and stack arguments across native calling conventions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ole2.h>

static double WINAPI Mixed(double A, float B, int C, double D, double E, double F,
                           double G, double H, double I, double J, double K)
{
    return A + 2*B + 3*C + 4*D + 5*E + 6*F + 7*G + 8*H + 9*I + 10*J + 11*K;
}

static LONGLONG WINAPI Stack(int A, int B, int C, int D, int E, int F, int G, int H,
                            int I, int J, int K)
{
    return (LONGLONG)(A + B + C + D + E + F + G + H) << 32 | (100*I + 10*J + K);
}

static VARIANT WINAPI Aggregate(DECIMAL Decimal, VARIANT Value)
{
    VARIANT Result = {0};
    V_VT(&Result) = VT_I8;
    V_I8(&Result) = Decimal.Hi32 + Decimal.Lo64 + V_I4(&Value);
    return Result;
}

static float WINAPI Single(float Value)
{
    return Value * 2.0f;
}

static DECIMAL WINAPI DecimalResult(int High, LONGLONG Low)
{
    DECIMAL Value = {0};
    Value.Hi32 = High;
    Value.Lo64 = Low;
    return Value;
}

START_TEST(DispCallFunc)
{
    VARIANT Args[11] = {0}, *Ptrs[11], Result = {0};
    VARTYPE Types[11];
    HRESULT Hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Args); ++i)
    {
        Ptrs[i] = &Args[i];
        Types[i] = VT_I4;
        V_I4(Ptrs[i]) = i + 1;
    }
    Hr = DispCallFunc(NULL, (ULONG_PTR)Stack, CC_STDCALL, VT_I8, 11, Types, Ptrs, &Result);
    ok(Hr == S_OK && V_VT(&Result) == VT_I8 && V_I8(&Result) == (((LONGLONG)36 << 32) | 1011),
       "Stack call: hr=%lx, type=%u, result=%I64d\n", Hr, V_VT(&Result), V_I8(&Result));

    for (i = 0; i < ARRAYSIZE(Args); ++i)
    {
        Types[i] = VT_R8;
        V_R8(Ptrs[i]) = i + 1;
    }
    Types[1] = VT_R4;
    V_R4(Ptrs[1]) = 2.25f;
    Types[2] = VT_I4;
    V_I4(Ptrs[2]) = -3;
    Hr = DispCallFunc(NULL, (ULONG_PTR)Mixed, CC_STDCALL, VT_R8, 11, Types, Ptrs, &Result);
    ok(Hr == S_OK && V_VT(&Result) == VT_R8 && V_R8(&Result) == 488.5,
       "Mixed call: hr=%lx, type=%u, result=%f\n", Hr, V_VT(&Result), V_R8(&Result));

    Types[0] = VT_DECIMAL;
    V_DECIMAL(Ptrs[0]).Hi32 = 111;
    V_DECIMAL(Ptrs[0]).Lo64 = 222;
    Types[1] = VT_VARIANT;
    V_VT(Ptrs[1]) = VT_I4;
    V_I4(Ptrs[1]) = 333;
    Hr = DispCallFunc(NULL, (ULONG_PTR)Aggregate, CC_STDCALL, VT_VARIANT, 2, Types, Ptrs, &Result);
    ok(Hr == S_OK && V_VT(&Result) == VT_I8 && V_I8(&Result) == 666,
       "Aggregate call: hr=%lx, type=%u, result=%I64d\n", Hr, V_VT(&Result), V_I8(&Result));

    Types[0] = VT_R4;
    V_R4(Ptrs[0]) = -1.25f;
    Hr = DispCallFunc(NULL, (ULONG_PTR)Single, CC_STDCALL, VT_R4, 1, Types, Ptrs, &Result);
    ok(Hr == S_OK && V_VT(&Result) == VT_R4 && V_R4(&Result) == -2.5f,
       "Single call: hr=%lx, type=%u, result=%f\n", Hr, V_VT(&Result), V_R4(&Result));

    Types[0] = VT_I4;
    V_I4(Ptrs[0]) = 123;
    Types[1] = VT_I8;
    V_I8(Ptrs[1]) = 0x123456789abcdefLL;
    Hr = DispCallFunc(NULL, (ULONG_PTR)DecimalResult, CC_STDCALL, VT_DECIMAL, 2, Types, Ptrs, &Result);
    ok(Hr == S_OK && V_VT(&Result) == VT_DECIMAL && V_DECIMAL(&Result).Hi32 == 123 &&
       V_DECIMAL(&Result).Lo64 == 0x123456789abcdefLL,
       "Decimal call: hr=%lx, type=%u, high=%lu, low=%I64x\n", Hr, V_VT(&Result),
       V_DECIMAL(&Result).Hi32, V_DECIMAL(&Result).Lo64);
}
