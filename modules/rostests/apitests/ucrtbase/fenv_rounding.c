/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for floating-point rounding mode reporting
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fenv.h>
#include <float.h>

static void CheckRounding(int Mode, int Expected, const char *Name)
{
    int Rounds;
    int Error;

    ok_eq_int(fesetround(Mode), 0);
    errno = 7;
    Rounds = __fpe_flt_rounds();
    Error = errno;
    ok_eq_int(Rounds, Expected);
    ok_eq_int(Error, 7);
    ok(Rounds == FLT_ROUNDS, "%s FLT_ROUNDS is %d, expected %d\n", Name, FLT_ROUNDS, Rounds);
}

START_TEST(fenv_rounding)
{
    int InitialRound = fegetround();
    int InitialValue;
    int Error;

    errno = 7;
    InitialValue = __fpe_flt_rounds();
    Error = errno;
    ok_eq_int(InitialRound, FE_TONEAREST);
    ok_eq_int(InitialValue, 1);
    ok_eq_int(Error, 7);
    ok(InitialValue == FLT_ROUNDS, "initial FLT_ROUNDS is %d, expected %d\n", FLT_ROUNDS, InitialValue);

    CheckRounding(FE_TOWARDZERO, 0, "toward-zero");
    CheckRounding(FE_TONEAREST, 1, "nearest");
    CheckRounding(FE_UPWARD, 2, "upward");
    CheckRounding(FE_DOWNWARD, 3, "downward");

    ok_eq_int(fesetround(InitialRound), 0);
    ok_eq_int(__fpe_flt_rounds(), InitialValue);
}
