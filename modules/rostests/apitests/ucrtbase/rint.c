#include <apitest.h>
#include <fenv.h>
#include <math.h>

START_TEST(rint)
{
    static const struct
    {
        int Mode;
        double Input;
        double Expected;
        float InputF;
        float ExpectedF;
        int ExpectedInexact;
    } Cases[] =
    {
        { FE_TONEAREST, 2.5, 2.0, -0.5f, -0.0f, FE_INEXACT },
        { FE_DOWNWARD, 1.75, 1.0, -0.25f, -1.0f, FE_INEXACT },
        { FE_UPWARD, 1.25, 2.0, -0.75f, -0.0f, FE_INEXACT },
        { FE_TOWARDZERO, -0.75, -0.0, 1.75f, 1.0f, FE_INEXACT },
        { FE_UPWARD, -3.0, -3.0, 4.0f, 4.0f, 0 },
        { FE_UPWARD, 4.9406564584124654e-324, 1.0, -1.40129846e-45f, -0.0f, FE_INEXACT },
        { FE_DOWNWARD, -4.9406564584124654e-324, -1.0, 1.40129846e-45f, 0.0f, FE_INEXACT },
    };
    fenv_t Environment;
    int Status;
    unsigned int Index;

    Status = fegetenv(&Environment);
    ok_int(Status, 0);
    if (Status)
        return;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Result;
        float ResultF;
        int Inexact;

        Status = fesetround(Cases[Index].Mode);
        ok_int(Status, 0);
        if (Status)
            continue;

        Status = feclearexcept(FE_INEXACT);
        Result = rint(Cases[Index].Input);
        Inexact = fetestexcept(FE_INEXACT);
        ok(Status == 0 && Result == Cases[Index].Expected &&
           (!signbit(Result) == !signbit(Cases[Index].Expected)) && Inexact == Cases[Index].ExpectedInexact,
           "rint case %u returned %.17g with flags %#x, expected %.17g with flags %#x (clear status %d)\n",
           Index, Result, Inexact, Cases[Index].Expected, Cases[Index].ExpectedInexact, Status);

        Status = feclearexcept(FE_INEXACT);
        ResultF = rintf(Cases[Index].InputF);
        Inexact = fetestexcept(FE_INEXACT);
        ok(Status == 0 && ResultF == Cases[Index].ExpectedF &&
           (!signbit(ResultF) == !signbit(Cases[Index].ExpectedF)) && Inexact == Cases[Index].ExpectedInexact,
           "rintf case %u returned %.9g with flags %#x, expected %.9g with flags %#x (clear status %d)\n",
           Index, ResultF, Inexact, Cases[Index].ExpectedF, Cases[Index].ExpectedInexact, Status);
    }

    ok_int(fesetenv(&Environment), 0);
}
