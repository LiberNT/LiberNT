/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test long-double rounding and logarithm variants
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <fenv.h>
#include <math.h>

static void CheckLongDouble(const char *Name, long double Result, double Expected)
{
    ok(Result == Expected && !signbit(Result) == !signbit(Expected),
       "%s returned %.17g, expected %.17g\n", Name, (double)Result, Expected);
}

static void CheckLong(const char *Name, long Result, long Expected)
{
    ok(Result == Expected, "%s returned %ld, expected %ld\n",
       Name, Result, Expected);
}

START_TEST(math_longdouble)
{
    fenv_t Environment;
    int Status;
    int Quotient;

    Status = fegetenv(&Environment);
    ok_int(Status, 0);
    if (Status)
        return;

    Status = fesetround(FE_TONEAREST);
    ok_int(Status, 0);
    if (Status)
    {
        fesetenv(&Environment);
        return;
    }

    CheckLongDouble("truncl positive fraction", truncl(3.75L), 3.0);
    CheckLongDouble("truncl negative fraction", truncl(-0.75L), -0.0);
    CheckLongDouble("roundl positive half", roundl(2.5L), 3.0);
    CheckLongDouble("roundl negative half", roundl(-2.5L), -3.0);
    CheckLongDouble("roundl negative quarter", roundl(-0.25L), -0.0);
    CheckLongDouble("rintl positive half", rintl(2.5L), 2.0);
    CheckLongDouble("rintl negative quarter", rintl(-0.25L), -0.0);
    CheckLongDouble("nearbyintl positive half", nearbyintl(2.5L), 2.0);
    CheckLongDouble("nearbyintl negative quarter", nearbyintl(-0.25L), -0.0);
    CheckLong("lrintl positive half", lrintl(2.5L), 2);
    CheckLong("lrintl negative half", lrintl(-2.5L), -2);
    CheckLong("lroundl positive half", lroundl(2.5L), 3);
    CheckLong("lroundl negative half", lroundl(-2.5L), -3);
    CheckLongDouble("log2l power", log2l(8.0L), 3.0);
    CheckLongDouble("log2l minimum subnormal power", log2l(0x1p-1074L), -1074.0);
    CheckLongDouble("logbl negative power", logbl(-8.0L), 3.0);
    CheckLongDouble("logbl minimum subnormal power", logbl(0x1p-1074L), -1074.0);
    CheckLongDouble("remainderl exact half", remainderl(7.0L, 2.0L), -1.0);
    CheckLongDouble("remainderl signed zero", remainderl(-6.0L, 2.0L), -0.0);

    Quotient = 0x5a5a;
    CheckLongDouble("remquol exact half", remquol(7.0L, 2.0L, &Quotient), -1.0);
    ok(Quotient == 4, "remquol quotient is %d, expected 4\n", Quotient);

    ok_int(fesetenv(&Environment), 0);
}
