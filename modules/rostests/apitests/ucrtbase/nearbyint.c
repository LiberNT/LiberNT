#include <apitest.h>
#include <fenv.h>
#include <math.h>

START_TEST(nearbyint)
{
    static const struct
    {
        int Mode;
        double Input;
        double Expected;
        float InputF;
        float ExpectedF;
    } Cases[] =
    {
        { FE_TONEAREST, 2.5, 2.0, -0.5f, -0.0f },
        { FE_DOWNWARD, 1.75, 1.0, -0.25f, -1.0f },
        { FE_UPWARD, 1.25, 2.0, -0.75f, -0.0f },
        { FE_TOWARDZERO, -0.75, -0.0, 1.75f, 1.0f },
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
        Result = nearbyint(Cases[Index].Input);
        Inexact = fetestexcept(FE_INEXACT);
        ok(Status == 0 && Result == Cases[Index].Expected && (!signbit(Result) == !signbit(Cases[Index].Expected)) && !Inexact,
           "nearbyint case %u returned %.17g with FE_INEXACT %#x, expected %.17g with no FE_INEXACT (clear status %d)\n",
           Index, Result, Inexact, Cases[Index].Expected, Status);

        Status = feclearexcept(FE_INEXACT);
        ResultF = nearbyintf(Cases[Index].InputF);
        Inexact = fetestexcept(FE_INEXACT);
        ok(Status == 0 && ResultF == Cases[Index].ExpectedF && (!signbit(ResultF) == !signbit(Cases[Index].ExpectedF)) && !Inexact,
           "nearbyintf case %u returned %.9g with FE_INEXACT %#x, expected %.9g with no FE_INEXACT (clear status %d)\n",
           Index, ResultF, Inexact, Cases[Index].ExpectedF, Status);
    }

    ok_int(fesetenv(&Environment), 0);
}
