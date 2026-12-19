/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdlib absolute-value functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdlib.h>

typedef int (__cdecl *PFN_ABS)(int);
typedef long (__cdecl *PFN_LABS)(long);
typedef long long (__cdecl *PFN_LLABS)(long long);
typedef intmax_t (__cdecl *PFN_IMAXABS)(intmax_t);

static void CheckAbs(PFN_ABS Abs, int Input, int Expected)
{
    int Result;

    errno = 7;
    Result = Abs(Input);
    ok(Result == Expected, "abs(%d) returned %d, expected %d\n", Input, Result, Expected);
    ok(errno == 7, "abs(%d) errno=%d, expected 7\n", Input, errno);
}

static void CheckLabs(PFN_LABS Labs, long Input, long Expected)
{
    long Result;

    errno = 7;
    Result = Labs(Input);
    ok(Result == Expected, "labs(%ld) returned %ld, expected %ld\n", Input, Result, Expected);
    ok(errno == 7, "labs(%ld) errno=%d, expected 7\n", Input, errno);
}

static void CheckLlabs(PFN_LLABS Llabs, long long Input, long long Expected)
{
    long long Result;

    errno = 7;
    Result = Llabs(Input);
    ok(Result == Expected, "llabs(%lld) returned %lld, expected %lld\n", Input, Result, Expected);
    ok(errno == 7, "llabs(%lld) errno=%d, expected 7\n", Input, errno);
}

static void CheckImaxabs(PFN_IMAXABS Imaxabs, intmax_t Input, intmax_t Expected)
{
    intmax_t Result;

    errno = 7;
    Result = Imaxabs(Input);
    ok(Result == Expected, "imaxabs(%lld) returned %lld, expected %lld\n",
       (long long)Input, (long long)Result, (long long)Expected);
    ok(errno == 7, "imaxabs(%lld) errno=%d, expected 7\n", (long long)Input, errno);
}

START_TEST(stdlib_abs)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_ABS Abs;
    PFN_LABS Labs;
    PFN_LLABS Llabs;
    PFN_IMAXABS Imaxabs;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Abs = (PFN_ABS)GetProcAddress(Ucrtbase, "abs");
    Labs = (PFN_LABS)GetProcAddress(Ucrtbase, "labs");
    Llabs = (PFN_LLABS)GetProcAddress(Ucrtbase, "llabs");
    Imaxabs = (PFN_IMAXABS)GetProcAddress(Ucrtbase, "imaxabs");
    ok(Abs != NULL, "abs is not exported\n");
    ok(Labs != NULL, "labs is not exported\n");
    ok(Llabs != NULL, "llabs is not exported\n");
    ok(Imaxabs != NULL, "imaxabs is not exported\n");
    if (Abs == NULL || Labs == NULL || Llabs == NULL || Imaxabs == NULL)
        return;

    CheckAbs(Abs, 0, 0);
    CheckAbs(Abs, 42, 42);
    CheckAbs(Abs, -42, 42);
    CheckAbs(Abs, INT_MAX, INT_MAX);
    CheckAbs(Abs, INT_MIN + 1, INT_MAX);
    CheckAbs(Abs, INT_MIN, INT_MIN);

    CheckLabs(Labs, -42L, 42L);
    CheckLabs(Labs, LONG_MAX, LONG_MAX);
    CheckLabs(Labs, LONG_MIN, LONG_MIN);

    CheckLlabs(Llabs, -42LL, 42LL);
    CheckLlabs(Llabs, LLONG_MAX, LLONG_MAX);
    CheckLlabs(Llabs, LLONG_MIN, LLONG_MIN);

    CheckImaxabs(Imaxabs, -42, 42);
    CheckImaxabs(Imaxabs, INTMAX_MAX, INTMAX_MAX);
    CheckImaxabs(Imaxabs, INTMAX_MIN, INTMAX_MIN);
}
