/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exact basic coverage for float and long-double complex functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <complex.h>
#include <math.h>

#define PI 3.14159265358979323846

static void CheckFloat(const char *Name, _Fcomplex Value, float ExpectedReal,
                       float ExpectedImaginary, float Tolerance)
{
    ok(fabsf(crealf(Value) - ExpectedReal) <= Tolerance &&
       fabsf(cimagf(Value) - ExpectedImaginary) <= Tolerance,
       "%s: got (%g, %g), expected (%g, %g) within %g\n",
       Name, crealf(Value), cimagf(Value), ExpectedReal, ExpectedImaginary, Tolerance);
}

static void CheckLong(const char *Name, _Lcomplex Value, double ExpectedReal,
                      double ExpectedImaginary, double Tolerance)
{
    ok(fabs((double)creall(Value) - ExpectedReal) <= Tolerance &&
       fabs((double)cimagl(Value) - ExpectedImaginary) <= Tolerance,
       "%s: got (%g, %g), expected (%g, %g) within %g\n",
       Name, (double)creall(Value), (double)cimagl(Value),
       ExpectedReal, ExpectedImaginary, Tolerance);
}

START_TEST(complex_variants)
{
    _Fcomplex ZeroF = _FCbuild(0.0f, 0.0f);
    _Fcomplex OneF = _FCbuild(1.0f, 0.0f);
    _Lcomplex ZeroL = _LCbuild(0.0, 0.0);
    _Lcomplex OneL = _LCbuild(1.0, 0.0);
    _Fcomplex ValueF;
    _Lcomplex Value;

    CheckFloat("cacosf(1)", cacosf(OneF), 0.0f, 0.0f, 0.0f);
    CheckFloat("casinf(0)", casinf(ZeroF), 0.0f, 0.0f, 0.0f);
    CheckFloat("catanf(0)", catanf(ZeroF), 0.0f, 0.0f, 0.0f);
    CheckFloat("ccosf(0)", ccosf(ZeroF), 1.0f, 0.0f, 0.0f);
    CheckFloat("csinf(0)", csinf(ZeroF), 0.0f, 0.0f, 0.0f);
    CheckFloat("ctanf(0)", ctanf(ZeroF), 0.0f, 0.0f, 0.0f);
    CheckFloat("cacoshf(1)", cacoshf(OneF), 0.0f, 0.0f, 0.0f);
    CheckFloat("casinhf(0)", casinhf(ZeroF), 0.0f, 0.0f, 0.0f);
    CheckFloat("catanhf(0)", catanhf(ZeroF), 0.0f, 0.0f, 0.0f);
    CheckFloat("ccoshf(0)", ccoshf(ZeroF), 1.0f, 0.0f, 0.0f);
    CheckFloat("csinhf(0)", csinhf(ZeroF), 0.0f, 0.0f, 0.0f);
    CheckFloat("ctanhf(0)", ctanhf(ZeroF), 0.0f, 0.0f, 0.0f);
    CheckFloat("clog10f(10)", clog10f(_FCbuild(10.0f, 0.0f)), 1.0f, 0.0f, 0.0f);

    CheckLong("cacosl(1)", cacosl(OneL), 0.0, 0.0, 0.0);
    CheckLong("casinl(0)", casinl(ZeroL), 0.0, 0.0, 0.0);
    CheckLong("catanl(0)", catanl(ZeroL), 0.0, 0.0, 0.0);
    CheckLong("ccosl(0)", ccosl(ZeroL), 1.0, 0.0, 0.0);
    CheckLong("csinl(0)", csinl(ZeroL), 0.0, 0.0, 0.0);
    CheckLong("ctanl(0)", ctanl(ZeroL), 0.0, 0.0, 0.0);
    CheckLong("cacoshl(1)", cacoshl(OneL), 0.0, 0.0, 0.0);
    CheckLong("casinhl(0)", casinhl(ZeroL), 0.0, 0.0, 0.0);
    CheckLong("catanhl(0)", catanhl(ZeroL), 0.0, 0.0, 0.0);
    CheckLong("ccoshl(0)", ccoshl(ZeroL), 1.0, 0.0, 0.0);
    CheckLong("csinhl(0)", csinhl(ZeroL), 0.0, 0.0, 0.0);
    CheckLong("ctanhl(0)", ctanhl(ZeroL), 0.0, 0.0, 0.0);
    CheckLong("cexpl(0)", cexpl(ZeroL), 1.0, 0.0, 0.0);
    CheckLong("clogl(1)", clogl(OneL), 0.0, 0.0, 0.0);
    CheckLong("clog10l(10)", clog10l(_LCbuild(10.0, 0.0)), 1.0, 0.0, 0.0);
    CheckLong("cpowl(2,2)", cpowl(_LCbuild(2.0, 0.0), _LCbuild(2.0, 0.0)), 4.0, 0.0, 1e-12);

    CheckFloat("cacosf(0)", cacosf(ZeroF), 1.5707963267948966f, 0.0f, 2.0e-6f);
    CheckFloat("casinf(1)", casinf(OneF), 1.5707963267948966f, 0.0f, 2.0e-6f);
    CheckFloat("catanf(1)", catanf(OneF), 0.7853981633974483f, 0.0f, 2.0e-6f);
    CheckFloat("ccosf(1)", ccosf(OneF), 0.5403023058681397f, 0.0f, 2.0e-6f);
    CheckFloat("csinf(1)", csinf(OneF), 0.8414709848078965f, 0.0f, 2.0e-6f);
    CheckFloat("ctanf(1)", ctanf(OneF), 1.5574077246549023f, 0.0f, 2.0e-6f);
    CheckFloat("casinhf(1)", casinhf(OneF), 0.881373587019543f, 0.0f, 2.0e-6f);
    CheckFloat("catanhf(0.5)", catanhf(_FCbuild(0.5f, 0.0f)), 0.5493061443340548f, 0.0f, 2.0e-6f);
    CheckFloat("ccoshf(1)", ccoshf(OneF), 1.5430806348152437f, 0.0f, 2.0e-6f);
    CheckFloat("csinhf(1)", csinhf(OneF), 1.1752011936438014f, 0.0f, 2.0e-6f);
    CheckFloat("ctanhf(1)", ctanhf(OneF), 0.7615941559557649f, 0.0f, 2.0e-6f);

    CheckLong("cacosl(0)", cacosl(ZeroL), 1.5707963267948966, 0.0, 1.0e-13);
    CheckLong("casinl(1)", casinl(OneL), 1.5707963267948966, 0.0, 1.0e-13);
    CheckLong("catanl(1)", catanl(OneL), 0.7853981633974483, 0.0, 1.0e-13);
    CheckLong("ccosl(1)", ccosl(OneL), 0.5403023058681397, 0.0, 1.0e-13);
    CheckLong("csinl(1)", csinl(OneL), 0.8414709848078965, 0.0, 1.0e-13);
    CheckLong("ctanl(1)", ctanl(OneL), 1.5574077246549023, 0.0, 1.0e-13);
    CheckLong("casinhl(1)", casinhl(OneL), 0.881373587019543, 0.0, 1.0e-13);
    CheckLong("catanhl(0.5)", catanhl(_LCbuild(0.5, 0.0)), 0.5493061443340548, 0.0, 1.0e-13);
    CheckLong("ccoshl(1)", ccoshl(OneL), 1.5430806348152437, 0.0, 1.0e-13);
    CheckLong("csinhl(1)", csinhl(OneL), 1.1752011936438014, 0.0, 1.0e-13);
    CheckLong("ctanhl(1)", ctanhl(OneL), 0.7615941559557649, 0.0, 1.0e-13);
    CheckLong("cexpl(1)", cexpl(_LCbuild(1.0, 0.0)), 2.718281828459045, 0.0, 1.0e-13);
    CheckLong("clogl(-1)", clogl(_LCbuild(-1.0, 0.0)), 0.0, 3.141592653589793, 1.0e-13);

    ValueF = cprojf(_FCbuild(1.0f, 2.0f));
    ok(crealf(ValueF) == 1.0f && cimagf(ValueF) == 2.0f,
       "cprojf(1+2i): got (%g, %g)\n", crealf(ValueF), cimagf(ValueF));
    ValueF = cprojf(_FCbuild(INFINITY, -5.0f));
    ok(crealf(ValueF) == INFINITY && cimagf(ValueF) == 0.0f && signbit(cimagf(ValueF)),
       "cprojf(inf-5i): got (%g, %g) sign %d\n", crealf(ValueF), cimagf(ValueF), !!signbit(cimagf(ValueF)));
    ValueF = cprojf(_FCbuild(1.0f, -INFINITY));
    ok(crealf(ValueF) == INFINITY && cimagf(ValueF) == 0.0f && signbit(cimagf(ValueF)),
       "cprojf(1-i inf): got (%g, %g) sign %d\n", crealf(ValueF), cimagf(ValueF), !!signbit(cimagf(ValueF)));
    ValueF = cprojf(_FCbuild(3.0f, INFINITY));
    ok(crealf(ValueF) == INFINITY && cimagf(ValueF) == 0.0f && !signbit(cimagf(ValueF)),
       "cprojf(3+i inf): got (%g, %g) sign %d\n", crealf(ValueF), cimagf(ValueF), !!signbit(cimagf(ValueF)));
    ValueF = cprojf(_FCbuild(NAN, -1.0f));
    ok(isnan(crealf(ValueF)) && cimagf(ValueF) == -1.0f,
       "cprojf(NaN-i): got (%g, %g)\n", crealf(ValueF), cimagf(ValueF));

    Value = conjl(_LCbuild(3.0, 4.0));
    ok(creall(Value) == 3.0 && cimagl(Value) == -4.0,
       "conjl(3+4i): got (%g, %g)\n", (double)creall(Value), (double)cimagl(Value));
    ok(fabs(cargl(_LCbuild(0.0, 1.0)) - PI / 2.0) <= 1e-15,
       "cargl(i): got %g\n", (double)cargl(_LCbuild(0.0, 1.0)));
}
