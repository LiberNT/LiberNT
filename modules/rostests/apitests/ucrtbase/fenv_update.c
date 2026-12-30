/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for floating-point environment updates
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fenv.h>

static void ClearExceptions(void)
{
    ok_eq_int(feclearexcept(FE_ALL_EXCEPT), 0);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), 0);
}

START_TEST(fenv_update)
{
    fenv_t Saved;
    int InitialRound;
    int Error;
    int Result;
    int Raised;

    InitialRound = fegetround();

    ClearExceptions();
    ok_eq_int(fesetround(FE_TOWARDZERO), 0);
    ok_eq_int(feraiseexcept(FE_OVERFLOW), 0);
    ok_eq_int(fegetenv(&Saved), 0);
    ok_eq_int(fesetround(InitialRound), 0);

    ClearExceptions();
    ok_eq_int(feraiseexcept(FE_DIVBYZERO), 0);
    errno = 7;
    Result = feupdateenv(&Saved);
    Error = errno;
    Raised = fetestexcept(FE_ALL_EXCEPT);
    ok_eq_int(Result, 0);
    ok_eq_int(Error, 7);
    ok_eq_int(fegetround(), FE_TOWARDZERO);
    ok((Raised & FE_DIVBYZERO) != 0, "update lost active divide-by-zero %x\n", Raised);
    ok((Raised & FE_OVERFLOW) != 0, "update lost environment overflow %x\n", Raised);

    ok_eq_int(fesetround(InitialRound), 0);
    ClearExceptions();
    ok_eq_int(fegetenv(&Saved), 0);
    ok_eq_int(feraiseexcept(FE_DIVBYZERO), 0);
    errno = 7;
    Result = feupdateenv(&Saved);
    Error = errno;
    Raised = fetestexcept(FE_ALL_EXCEPT);
    ok_eq_int(Result, 0);
    ok_eq_int(Error, 7);
    ok_eq_int(fegetround(), InitialRound);
    ok((Raised & FE_DIVBYZERO) != 0, "quiet update lost divide-by-zero %x\n", Raised);
    ok((Raised & FE_OVERFLOW) == 0, "quiet update gained overflow %x\n", Raised);

    ClearExceptions();
    ok_eq_int(fesetround(FE_TOWARDZERO), 0);
    ok_eq_int(fegetenv(&Saved), 0);
    ok_eq_int(fesetround(InitialRound), 0);
    errno = 7;
    Result = feupdateenv(&Saved);
    Error = errno;
    ok_eq_int(Result, 0);
    ok_eq_int(Error, 7);
    ok_eq_int(fegetround(), FE_TOWARDZERO);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), 0);

    ok_eq_int(fesetround(InitialRound), 0);
    ClearExceptions();
}
