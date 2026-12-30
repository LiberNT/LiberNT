/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which errors of pow, _scalb and _scalbf reach the handler of __setusermatherr
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define HANDLED_RESULT 42.0
#define DENORMAL_MIN 4.9406564584124654e-324

typedef struct _MATH_CASE
{
    double X;
    double Y;
    uint64_t Result;
    int Type;
    int Error64;
} MATH_CASE;

/* Type is what 32-bit Windows 11 reports; 64-bit pow reports nothing */
static const MATH_CASE PowCases[] =
{
    { -1.0, 1.5, 0xfff8000000000000ULL, _DOMAIN, EDOM },
    { -2.0, 0.5, 0xfff8000000000000ULL, _DOMAIN, EDOM },
    { 0.0, -1.0, 0x7ff0000000000000ULL, _SING, ERANGE },
    { 0.0, -2.0, 0x7ff0000000000000ULL, _SING, ERANGE },
    { -0.0, -1.0, 0xfff0000000000000ULL, _SING, ERANGE },
    { 0.0, -1.5, 0x7ff0000000000000ULL, _SING, ERANGE },
    { 1e100, 10.0, 0x7ff0000000000000ULL, _OVERFLOW, ERANGE },
    { -1e100, 10.0, 0x7ff0000000000000ULL, _OVERFLOW, ERANGE },
    { -1e100, 11.0, 0xfff0000000000000ULL, _OVERFLOW, ERANGE },
    { 2.0, 1024.0, 0x7ff0000000000000ULL, _OVERFLOW, ERANGE },
    { 2.0, 1e100, 0x7ff0000000000000ULL, _OVERFLOW, ERANGE },
    { 0.5, -1e100, 0x7ff0000000000000ULL, _OVERFLOW, ERANGE },
    { 2.0, -1e100, 0x0000000000000000ULL, _UNDERFLOW, -1 },
    { 0.5, 1e100, 0x0000000000000000ULL, _UNDERFLOW, -1 },
    { -1e100, -10.0, 0x0000000000000000ULL, _UNDERFLOW, -1 },
    { 1e100, -10.0, 0x0000000000000000ULL, _UNDERFLOW, -1 },
    { -1e100, -11.0, 0x8000000000000000ULL, _UNDERFLOW, -1 },
    { 0.5, 1076.0, 0x0000000000000000ULL, _UNDERFLOW, ERANGE },
    { 0.5, 1477.0, 0x0000000000000000ULL, _UNDERFLOW, ERANGE },
    { 0.5, 1478.0, 0x0000000000000000ULL, _UNDERFLOW, -1 },
    { 0.1, 324.0, 0x0000000000000000ULL, _UNDERFLOW, ERANGE },
    { 0.75, 4200.0, 0x0000000000000000ULL, _UNDERFLOW, -1 },
    { 0.5, 1074.0, 0x0000000000000001ULL, _UNDERFLOW, -1 },
    { 0.5, 1070.0, 0x0000000000000010ULL, _UNDERFLOW, -1 },
    { 0.1, 310.0, 0x000012688b70e62bULL, _UNDERFLOW, -1 },
    { DENORMAL_MIN, 1.01, 0x0000000000000000ULL, _UNDERFLOW, ERANGE },
    { DENORMAL_MIN, 1.0, 0x0000000000000001ULL, _UNDERFLOW, -1 },
    { -DENORMAL_MIN, 1.0, 0x8000000000000001ULL, _UNDERFLOW, -1 },
    { 1e-310, 1.0, 0x000012688b70e62bULL, _UNDERFLOW, -1 },
    { 2.0, -1023.0, 0x0008000000000000ULL, _UNDERFLOW, -1 },
    { -2.0, -1023.0, 0x8008000000000000ULL, _UNDERFLOW, -1 },
    { 2.0, -1022.0, 0x0010000000000000ULL, 0, -1 },
    { -2.0, -1022.0, 0x0010000000000000ULL, 0, -1 },
    { DBL_MIN, 1.0, 0x0010000000000000ULL, 0, -1 },
    { 0.0, 5.0, 0x0000000000000000ULL, 0, -1 },
    { 1.0, 1e300, 0x3ff0000000000000ULL, 0, -1 },
    { INFINITY, 2.0, 0x7ff0000000000000ULL, 0, -1 },
    { 2.0, -INFINITY, 0x0000000000000000ULL, 0, -1 },
    { 2.0, 10.0, 0x4090000000000000ULL, 0, -1 },
};

/* 64-bit Windows 11 reports the overflows only, and under another name */
static const MATH_CASE ScalbCases[] =
{
    { 1.0, 1000000000, 0x7ff0000000000000ULL, _OVERFLOW, ERANGE },
    { 1.0, 1024, 0x7ff0000000000000ULL, _OVERFLOW, ERANGE },
    { -1.0, 1000000000, 0xfff0000000000000ULL, _OVERFLOW, ERANGE },
    { 1e300, 100, 0x7ff0000000000000ULL, _OVERFLOW, ERANGE },
    { 1.0, 1023, 0x7fe0000000000000ULL, 0, -1 },
    { 0.0, 1000000000, 0x0000000000000000ULL, 0, -1 },
    { INFINITY, 1, 0x7ff0000000000000ULL, 0, -1 },
    { 1.0, -1000000000, 0x0000000000000000ULL, _UNDERFLOW, -1 },
    { -1.0, -1000000000, 0x8000000000000000ULL, _UNDERFLOW, -1 },
    { 1.0, -1074, 0x0000000000000001ULL, _UNDERFLOW, -1 },
    { 1.0, -1060, 0x0000000000004000ULL, _UNDERFLOW, -1 },
};

/* Exported by 64-bit Windows only */
static const MATH_CASE ScalbfCases[] =
{
    { 1.0, 1000000000, 0x7ff0000000000000ULL, _OVERFLOW, ERANGE },
    { 1.0, 128, 0x7ff0000000000000ULL, _OVERFLOW, ERANGE },
    { -1.0, 1000, 0xfff0000000000000ULL, _OVERFLOW, ERANGE },
    { 0.0, 5, 0x0000000000000000ULL, 0, -1 },
    { 1.0, -1000, 0x0000000000000000ULL, _UNDERFLOW, -1 },
    { 1.0, -149, 0x36a0000000000000ULL, _UNDERFLOW, -1 },
};

typedef enum _FUNCTION
{
    Pow,
    Scalb,
    Scalbf,
} FUNCTION;

static const char *const Names[] = { "pow", "_scalb", "_scalbf" };

static int HandlerReturn;
static unsigned int HandlerCalls;
static struct _exception LastError;
static char LastName[16];

static int __cdecl HandleMathError(struct _exception *Exception)
{
    ++HandlerCalls;
    LastError = *Exception;
    strncpy(LastName, Exception->name ? Exception->name : "(null)", sizeof(LastName) - 1);
    if (HandlerReturn)
        Exception->retval = HANDLED_RESULT;
    return HandlerReturn;
}

static uint64_t Bits(double Value)
{
    uint64_t Result;

    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static void CheckCase(FUNCTION Function, PVOID Routine, const MATH_CASE *Case)
{
    BOOL Is64Bit = sizeof(PVOID) == 8;
    int Type = Is64Bit && (Function == Pow || Case->Type == _UNDERFLOW) ? 0 : Case->Type;
    int Expected = Is64Bit ? Case->Error64 : Type == _DOMAIN ? EDOM : Type == _SING || Type == _OVERFLOW ? ERANGE : -1;
    const char *Name = Function == Scalb && !Is64Bit ? "ldexp" : Names[Function];
    double Result;
    int Error;

    for (HandlerReturn = 0; HandlerReturn < 2; ++HandlerReturn)
    {
        BOOL Handled = Type && HandlerReturn;

        winetest_push_context("%s(%.17g, %.17g), handler returns %d", Names[Function], Case->X, Case->Y, HandlerReturn);
        HandlerCalls = 0;
        errno = -1;
        if (Function == Pow)
            Result = ((double (__cdecl *)(double, double))Routine)(Case->X, Case->Y);
        else if (Function == Scalb)
            Result = ((double (__cdecl *)(double, long))Routine)(Case->X, (long)Case->Y);
        else
            Result = ((float (__cdecl *)(float, long))Routine)((float)Case->X, (long)Case->Y);
        Error = errno;

        ok(Bits(Result) == (Handled ? Bits(HANDLED_RESULT) : Case->Result), "result %016I64x\n", Bits(Result));
        ok(Error == (Handled ? -1 : Expected), "errno %d\n", Error);
        ok(HandlerCalls == (Type ? 1 : 0), "%u calls\n", HandlerCalls);
        if (Type && HandlerCalls)
        {
            ok(LastError.type == Type, "type %d, expected %d\n", LastError.type, Type);
            ok(!strcmp(LastName, Name), "name %s, expected %s\n", LastName, Name);
            ok(LastError.arg1 == Case->X && LastError.arg2 == Case->Y, "arguments %g, %g\n", LastError.arg1, LastError.arg2);
            ok(Bits(LastError.retval) == Case->Result, "reported result %016I64x\n", Bits(LastError.retval));
        }
        winetest_pop_context();
    }
}

static void CheckFunction(HMODULE Ucrt, FUNCTION Function, const MATH_CASE *Cases, unsigned int Count)
{
    PVOID Routine = GetProcAddress(Ucrt, Names[Function]);
    unsigned int Index;

    if (Function == Scalbf && sizeof(PVOID) == 4)
    {
        ok(!Routine, "_scalbf is exported\n");
        return;
    }
    ok(Routine != NULL, "%s is not exported\n", Names[Function]);
    for (Index = 0; Routine && Index < Count; ++Index)
        CheckCase(Function, Routine, &Cases[Index]);
}

START_TEST(matherr_calls)
{
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    void (__cdecl *SetHandler)(int (__cdecl *)(struct _exception *)) = (void *)GetProcAddress(Ucrt, "__setusermatherr");
    SYSTEM_INFO SystemInfo;

    GetNativeSystemInfo(&SystemInfo);
    if (SystemInfo.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64)
    {
        skip("The results of Windows 11 on ARM64 are not known\n");
        return;
    }
    ok(SetHandler != NULL, "__setusermatherr is not exported\n");
    if (!SetHandler)
        return;

    SetHandler(HandleMathError);
    CheckFunction(Ucrt, Pow, PowCases, ARRAYSIZE(PowCases));
    CheckFunction(Ucrt, Scalb, ScalbCases, ARRAYSIZE(ScalbCases));
    CheckFunction(Ucrt, Scalbf, ScalbfCases, ARRAYSIZE(ScalbfCases));
    SetHandler(NULL);
}
