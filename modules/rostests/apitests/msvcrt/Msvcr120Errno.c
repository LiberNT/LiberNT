/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests the error number msvcr120 leaves after remainder and nexttoward
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <math.h>
#include <float.h>
#include <errno.h>

#define UNCHANGED (-1)

typedef struct _OPERANDS
{
    double x;
    double y;
    int Error;
} OPERANDS;

static const OPERANDS RemainderCases[] =
{
    { 3.0, 2.0, UNCHANGED },
    { 1.0, 1.0, UNCHANGED },
    { INFINITY, 0.0, EDOM },
    { INFINITY, 42.0, EDOM },
    { -INFINITY, 1.0, EDOM },
    { NAN, 0.0, EDOM },
    { NAN, 42.0, EDOM },
    { 0.0, INFINITY, UNCHANGED },
    { 42.0, INFINITY, UNCHANGED },
    { 0.0, NAN, EDOM },
    { 42.0, NAN, EDOM },
    { 1.0, 0.0, EDOM },
    { 5.0, -0.0, EDOM },
    { INFINITY, INFINITY, EDOM },
};

static const OPERANDS NextTowardCases[] =
{
    { 0.0, 0.0, ERANGE },
    { 0.0, 1.0, ERANGE },
    { 0.0, -1.0, ERANGE },
    { 2.2250738585072009e-308, 0.0, ERANGE },
    { 2.2250738585072009e-308, 2.2250738585072009e-308, ERANGE },
    { 2.2250738585072009e-308, 1.0, UNCHANGED },
    { 2.2250738585072014e-308, 0.0, ERANGE },
    { 4.9406564584124654e-324, 0.0, ERANGE },
    { 4.9406564584124654e-324, 1.0, ERANGE },
    { 1.0, 2.0, UNCHANGED },
    { 1.0, 1.0, UNCHANGED },
    { DBL_MAX, INFINITY, ERANGE },
    { -DBL_MAX, -INFINITY, ERANGE },
    { DBL_MAX, 0.0, UNCHANGED },
    { INFINITY, 0.0, UNCHANGED },
    { INFINITY, INFINITY, UNCHANGED },
    { NAN, 1.0, UNCHANGED },
    { 1.0, NAN, UNCHANGED },
};

static const OPERANDS NextTowardFloatCases[] =
{
    { 0.0, 0.0, ERANGE },
    { 0.0, 1.0, ERANGE },
    { 0.0, -1.0, ERANGE },
    { 0.0, 2.2250738585072009e-308, ERANGE },
    { 1.0, 2.0, UNCHANGED },
    { 1.0, 1.0, UNCHANGED },
    { INFINITY, 0.0, UNCHANGED },
    { INFINITY, INFINITY, UNCHANGED },
    { -INFINITY, -INFINITY, UNCHANGED },
    { NAN, 1.0, UNCHANGED },
    { 1.0, NAN, UNCHANGED },
};

START_TEST(Msvcr120Errno)
{
    double (__cdecl *pRemainder)(double, double);
    float (__cdecl *pRemainderf)(float, float);
    double (__cdecl *pNextToward)(double, double);
    float (__cdecl *pNextTowardf)(float, double);
    int *(__cdecl *pErrno)(void);
    HMODULE Runtime;
    ULONG i;

    if (sizeof(void *) != 8)
    {
        skip("The expectations were taken from the 64-bit runtime\n");
        return;
    }

    Runtime = LoadLibraryA("msvcr120.dll");
    if (Runtime == NULL)
    {
        skip("msvcr120.dll is not installed\n");
        return;
    }

    pRemainder = (PVOID)GetProcAddress(Runtime, "remainder");
    pRemainderf = (PVOID)GetProcAddress(Runtime, "remainderf");
    pNextToward = (PVOID)GetProcAddress(Runtime, "nexttoward");
    pNextTowardf = (PVOID)GetProcAddress(Runtime, "nexttowardf");
    pErrno = (PVOID)GetProcAddress(Runtime, "_errno");
    ok(pRemainder && pRemainderf && pNextToward && pNextTowardf && pErrno, "msvcr120.dll lacks an export\n");
    if (!pRemainder || !pRemainderf || !pNextToward || !pNextTowardf || !pErrno)
    {
        FreeLibrary(Runtime);
        return;
    }

    for (i = 0; i < RTL_NUMBER_OF(RemainderCases); i++)
    {
        *pErrno() = UNCHANGED;
        pRemainder(RemainderCases[i].x, RemainderCases[i].y);
        ok(*pErrno() == RemainderCases[i].Error, "remainder %lu: errno is %d, expected %d\n",
           i, *pErrno(), RemainderCases[i].Error);

        *pErrno() = UNCHANGED;
        pRemainderf((float)RemainderCases[i].x, (float)RemainderCases[i].y);
        ok(*pErrno() == RemainderCases[i].Error, "remainderf %lu: errno is %d, expected %d\n",
           i, *pErrno(), RemainderCases[i].Error);
    }

    for (i = 0; i < RTL_NUMBER_OF(NextTowardCases); i++)
    {
        *pErrno() = UNCHANGED;
        pNextToward(NextTowardCases[i].x, NextTowardCases[i].y);
        ok(*pErrno() == NextTowardCases[i].Error, "nexttoward %lu: errno is %d, expected %d\n",
           i, *pErrno(), NextTowardCases[i].Error);
    }

    for (i = 0; i < RTL_NUMBER_OF(NextTowardFloatCases); i++)
    {
        *pErrno() = UNCHANGED;
        pNextTowardf((float)NextTowardFloatCases[i].x, NextTowardFloatCases[i].y);
        ok(*pErrno() == NextTowardFloatCases[i].Error, "nexttowardf %lu: errno is %d, expected %d\n",
           i, *pErrno(), NextTowardFloatCases[i].Error);
    }

    FreeLibrary(Runtime);
}
