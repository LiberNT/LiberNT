/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for floating-point exception flag snapshots
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <fenv.h>

static void ClearExceptions(void)
{
    ok_eq_int(feclearexcept(FE_ALL_EXCEPT), 0);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), 0);
}

START_TEST(fenv_flags)
{
    fexcept_t OverflowFlag = 0;
    fexcept_t BothFlag = 0;
    fexcept_t ClearOverflowFlag = 0;
    fenv_t Held;
    int Raised;
    int Before;
    int Round;

    ClearExceptions();

    ok_eq_int(feraiseexcept(FE_OVERFLOW), 0);
    Raised = fetestexcept(FE_ALL_EXCEPT);
    ok((Raised & FE_OVERFLOW) != 0, "raised overflow state %x\n", Raised);
    ok_eq_int(fegetexceptflag(&OverflowFlag, FE_OVERFLOW), 0);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), Raised);

    ClearExceptions();
    ok_eq_int(fesetexceptflag(&OverflowFlag, FE_OVERFLOW), 0);
    ok_eq_int(fetestexcept(FE_OVERFLOW), FE_OVERFLOW);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), FE_OVERFLOW);

    ok_eq_int(fegetexceptflag(&ClearOverflowFlag, FE_OVERFLOW), 0);
    ok_eq_int(feclearexcept(FE_ALL_EXCEPT), 0);
    ok_eq_int(fegetexceptflag(&ClearOverflowFlag, FE_OVERFLOW), 0);
    ok_eq_int(fesetexceptflag(&OverflowFlag, FE_OVERFLOW), 0);
    ok_eq_int(fetestexcept(FE_OVERFLOW), FE_OVERFLOW);
    ok_eq_int(fesetexceptflag(&ClearOverflowFlag, FE_OVERFLOW), 0);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), 0);

    ok_eq_int(feraiseexcept(FE_OVERFLOW | FE_UNDERFLOW), 0);
    Raised = fetestexcept(FE_ALL_EXCEPT);
    ok((Raised & FE_OVERFLOW) != 0, "combined raise missing overflow %x\n", Raised);
    ok((Raised & FE_UNDERFLOW) != 0, "combined raise missing underflow %x\n", Raised);
    ok_eq_int(fegetexceptflag(&BothFlag, FE_OVERFLOW | FE_UNDERFLOW), 0);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), Raised);

    ClearExceptions();
    ok_eq_int(fesetexceptflag(&BothFlag, FE_OVERFLOW), 0);
    ok_eq_int(fetestexcept(FE_OVERFLOW), FE_OVERFLOW);
    ok_eq_int(fetestexcept(FE_UNDERFLOW), 0);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), FE_OVERFLOW);

    ok_eq_int(feclearexcept(FE_ALL_EXCEPT), 0);
    ok_eq_int(feraiseexcept(FE_DIVBYZERO), 0);
    Before = fetestexcept(FE_ALL_EXCEPT);
    ok((Before & FE_DIVBYZERO) != 0, "divide-by-zero state %x\n", Before);
    ok_eq_int(fesetexceptflag(&BothFlag, FE_OVERFLOW), 0);
    ok((fetestexcept(FE_ALL_EXCEPT) & FE_DIVBYZERO) != 0,
       "selected flag update dropped divide-by-zero %x\n", fetestexcept(FE_ALL_EXCEPT));
    ok_eq_int(fetestexcept(FE_OVERFLOW), FE_OVERFLOW);

    ok_eq_int(feclearexcept(FE_ALL_EXCEPT), 0);
    ok_eq_int(fesetexceptflag(&OverflowFlag, FE_OVERFLOW), 0);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), FE_OVERFLOW);
    ok_eq_int(feholdexcept(&Held), 0);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), 0);
    ok_eq_int(fesetexceptflag(&BothFlag, FE_UNDERFLOW), 0);
    ok_eq_int(fetestexcept(FE_UNDERFLOW), FE_UNDERFLOW);
    ok_eq_int(fesetenv(&Held), 0);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), FE_OVERFLOW);

    Round = fegetround();
    ok_eq_int(fesetround(FE_TOWARDZERO), 0);
    ok_eq_int(fesetexceptflag(&ClearOverflowFlag, FE_OVERFLOW), 0);
    ok_eq_int(fegetround(), FE_TOWARDZERO);
    ok_eq_int(fesetround(Round), 0);
    ok_eq_int(fegetround(), Round);

    ok_eq_int(feclearexcept(FE_ALL_EXCEPT), 0);
    ok_eq_int(fetestexcept(FE_ALL_EXCEPT), 0);
}
