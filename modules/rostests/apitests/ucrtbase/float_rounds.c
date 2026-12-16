/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for floating-point rounding-mode classification
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>

#include <errno.h>
#include <fenv.h>
#include <float.h>

static void ResetState(void)
{
    errno = 7;
    _doserrno = 7;
}

static void CheckErrorState(const char *Label)
{
    ok(errno == 7, "%s errno is %d, expected 7\n", Label, errno);
    ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n",
       Label, (unsigned long)_doserrno);
}

static void CheckRoundValue(const char *Label, int ExpectedValue, int ExpectedRound)
{
    int Value;
    int MacroValue;
    int Round;

    ResetState();
    Value = __fpe_flt_rounds();
    MacroValue = FLT_ROUNDS;
    Round = fegetround();
    ok(Value == ExpectedValue, "%s returned %d, expected %d\n",
       Label, Value, ExpectedValue);
    ok(MacroValue == Value, "%s FLT_ROUNDS is %d, expected %d\n",
       Label, MacroValue, Value);
    ok(Round == ExpectedRound, "%s fegetround is 0x%x, expected 0x%x\n",
       Label, Round, ExpectedRound);
    CheckErrorState(Label);
}

static void CheckControlRound(unsigned int ControlMode, int ExpectedValue)
{
    char Label[80];
    unsigned int Previous;
    int Error;
    unsigned long DosError;

    sprintf(Label, "controlfp rounding mode 0x%x", ControlMode);
    ResetState();
    Previous = _controlfp(ControlMode, _MCW_RC);
    Error = errno;
    DosError = (unsigned long)_doserrno;
    ok((Previous & _MCW_RC) == ControlMode,
       "%s control state 0x%lx missing rounding bits 0x%lx\n",
       Label, (unsigned long)Previous, (unsigned long)ControlMode);
    ok(Error == 7, "%s controlfp errno is %d, expected 7\n", Label, Error);
    ok(DosError == 7, "%s controlfp doserrno is %lu, expected 7\n", Label, DosError);
    CheckRoundValue(Label, ExpectedValue, (int)ControlMode);
}

static void CheckFenvRound(int RoundMode, int ExpectedValue)
{
    char Label[80];
    int Result;

    sprintf(Label, "fesetround rounding mode 0x%x", RoundMode);
    ResetState();
    Result = fesetround(RoundMode);
    ok(Result == 0, "%s fesetround returned %d\n", Label, Result);
    CheckErrorState(Label);
    CheckRoundValue(Label, ExpectedValue, RoundMode);
}

START_TEST(float_rounds)
{
    unsigned int OriginalControl = _controlfp(0, 0);

    CheckRoundValue("initial rounding mode", 1, FE_TONEAREST);
    CheckControlRound(_RC_NEAR, 1);
    CheckControlRound(_RC_CHOP, 0);
    CheckControlRound(_RC_UP, 2);
    CheckControlRound(_RC_DOWN, 3);
    CheckFenvRound(FE_TONEAREST, 1);
    CheckFenvRound(FE_TOWARDZERO, 0);
    CheckFenvRound(FE_UPWARD, 2);
    CheckFenvRound(FE_DOWNWARD, 3);

    _controlfp(OriginalControl, _MCW_RC);
    CheckRoundValue("restored rounding mode", 1, FE_TONEAREST);
}
