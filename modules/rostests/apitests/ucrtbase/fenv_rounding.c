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

static void CheckErrorState(const char *Name)
{
    ok_eq_int(errno, 7);
    ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n",
       Name, (unsigned long)_doserrno);
}

static void CheckRounding(int Mode, int Expected, const char *Name)
{
    int Rounds;
    int Round;
    int Error;

    ok_eq_int(fesetround(Mode), 0);
    errno = 7;
    _doserrno = 7;
    Rounds = __fpe_flt_rounds();
    Round = fegetround();
    Error = errno;
    ok_eq_int(Rounds, Expected);
    ok_eq_int(Error, 7);
    ok(Round == Mode, "%s fegetround is 0x%x, expected 0x%x\n", Name, Round, Mode);
    ok(Rounds == FLT_ROUNDS, "%s FLT_ROUNDS is %d, expected %d\n", Name, FLT_ROUNDS, Rounds);
    CheckErrorState(Name);
}

static void CheckControlRound(unsigned int ControlMode, int Expected, const char *Name)
{
    unsigned int Previous;
    int Rounds;
    int Round;
    int Error;

    errno = 7;
    _doserrno = 7;
    Previous = _controlfp(ControlMode, _MCW_RC);
    Error = errno;
    ok((Previous & _MCW_RC) == ControlMode,
       "%s control state 0x%lx missing rounding bits 0x%lx\n",
       Name, (unsigned long)Previous, (unsigned long)ControlMode);
    ok_eq_int(Error, 7);
    CheckErrorState(Name);
    Rounds = __fpe_flt_rounds();
    Round = fegetround();
    ok(Rounds == Expected, "%s returned %d, expected %d\n", Name, Rounds, Expected);
    ok(Round == (int)ControlMode, "%s fegetround is 0x%x, expected 0x%x\n",
       Name, Round, (unsigned int)ControlMode);
    ok(Rounds == FLT_ROUNDS, "%s FLT_ROUNDS is %d, expected %d\n", Name, FLT_ROUNDS, Rounds);
}

START_TEST(fenv_rounding)
{
    unsigned int OriginalControl = _controlfp(0, 0);
    int InitialRound = fegetround();
    int InitialValue;
    int Error;

    errno = 7;
    _doserrno = 7;
    InitialValue = __fpe_flt_rounds();
    Error = errno;
    ok_eq_int(InitialRound, FE_TONEAREST);
    ok_eq_int(InitialValue, 1);
    ok_eq_int(Error, 7);
    ok(InitialValue == FLT_ROUNDS, "initial FLT_ROUNDS is %d, expected %d\n", FLT_ROUNDS, InitialValue);
    CheckErrorState("initial rounding mode");

    CheckRounding(FE_TOWARDZERO, 0, "toward-zero");
    CheckRounding(FE_TONEAREST, 1, "nearest");
    CheckRounding(FE_UPWARD, 2, "upward");
    CheckRounding(FE_DOWNWARD, 3, "downward");

    CheckControlRound(_RC_NEAR, 1, "controlfp nearest");
    CheckControlRound(_RC_CHOP, 0, "controlfp toward-zero");
    CheckControlRound(_RC_UP, 2, "controlfp upward");
    CheckControlRound(_RC_DOWN, 3, "controlfp downward");

    _controlfp(OriginalControl, _MCW_RC);
    ok_eq_int(fesetround(InitialRound), 0);
    ok_eq_int(__fpe_flt_rounds(), InitialValue);
}
