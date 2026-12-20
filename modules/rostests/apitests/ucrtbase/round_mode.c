#include <apitest.h>
#include <fenv.h>
#include <math.h>

START_TEST(round_mode)
{
    static const int Modes[] = { FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO };
    static const struct
    {
        double Input, Expected;
    } Cases[] =
    {
        { 2.5, 3.0 },
        { -2.5, -3.0 },
        { 0.25, 0.0 },
        { -0.25, -0.0 },
        { 4.0, 4.0 },
    };
    fenv_t Environment;
    unsigned int Mode, Index;
    int Status;

    Status = fegetenv(&Environment);
    ok_int(Status, 0);
    if (Status)
        return;

    for (Mode = 0; Mode < ARRAYSIZE(Modes); Mode++)
    {
        Status = fesetround(Modes[Mode]);
        ok_int(Status, 0);
        if (Status)
            continue;

        for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
        {
            double Expected = Cases[Index].Expected;
            double Result = round(Cases[Index].Input);
            float ResultF = roundf((float)Cases[Index].Input);

            ok(Result == Expected && !!signbit(Result) == !!signbit(Expected),
               "round case %u in mode %#x returned %.17g with sign %d\n",
               Index, Modes[Mode], Result, !!signbit(Result));
            ok(ResultF == (float)Expected && !!signbit(ResultF) == !!signbit(Expected),
               "roundf case %u in mode %#x returned %.9g with sign %d\n",
               Index, Modes[Mode], ResultF, !!signbit(ResultF));
        }

        ok_int(fegetround(), Modes[Mode]);
    }

    ok_int(fesetenv(&Environment), 0);
}
