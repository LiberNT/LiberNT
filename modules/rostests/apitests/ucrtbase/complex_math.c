/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the C99 complex functions of <complex.h>
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <math.h>
#include <float.h>
#include <complex.h>
#include <string.h>

#define PI 3.14159265358979323846

typedef union
{
    double Value;
    unsigned long long Bits;
} DOUBLE_BITS;

static int
SignBit(double Value)
{
    DOUBLE_BITS Bits;

    Bits.Value = Value;
    return (int)(Bits.Bits >> 63);
}

static BOOL
Close(double Actual, double Expected, double Ulps)
{
    double Tolerance;

    if (isnan(Expected))
        return isnan(Actual);
    if (isinf(Expected))
        return Actual == Expected;
    if (Actual == Expected)
        return TRUE;
    Tolerance = Ulps * DBL_EPSILON * max(fabs(Expected), 1.0);
    return fabs(Actual - Expected) <= Tolerance;
}

static BOOL
Same(double Actual, double Expected)
{
    if (isnan(Expected))
        return isnan(Actual);
    return Actual == Expected && SignBit(Actual) == SignBit(Expected);
}

#define check_close(z, re, im, ulps, what) \
    ok(Close(creal(z), (re), (ulps)) && Close(cimag(z), (im), (ulps)), \
       "%s: (%.17g, %.17g), expected (%.17g, %.17g)\n", what, creal(z), cimag(z), (double)(re), (double)(im))

#define check_same(z, re, im, what) \
    ok(Same(creal(z), (re)) && Same(cimag(z), (im)), \
       "%s: (%.17g, %.17g), expected (%.17g, %.17g)\n", what, creal(z), cimag(z), (double)(re), (double)(im))

static void
TestBasics(void)
{
    _Dcomplex z = _Cbuild(3.0, 4.0), w;

    ok(creal(z) == 3.0 && cimag(z) == 4.0, "_Cbuild: (%g, %g)\n", creal(z), cimag(z));
    ok(cabs(z) == 5.0, "cabs(3+4i) = %.17g\n", cabs(z));
    ok(norm(z) == 25.0, "norm(3+4i) = %.17g\n", norm(z));
    ok(carg(z) == atan2(4.0, 3.0), "carg(3+4i) = %.17g\n", carg(z));
    w = conj(z);
    check_same(w, 3.0, -4.0, "conj(3+4i)");
    w = conj(_Cbuild(1.0, 0.0));
    check_same(w, 1.0, -0.0, "conj(1+0i)");

    w = _Cmulcc(_Cbuild(1.0, 2.0), _Cbuild(3.0, 4.0));
    check_same(w, -5.0, 10.0, "_Cmulcc((1+2i)(3+4i))");
    w = _Cmulcr(_Cbuild(1.0, 2.0), 3.0);
    check_same(w, 3.0, 6.0, "_Cmulcr((1+2i)*3)");

    ok(carg(_Cbuild(-1.0, 0.0)) == PI && carg(_Cbuild(-1.0, -0.0)) == -PI, "carg on the negative real axis\n");
    ok(cabs(_Cbuild(INFINITY, NAN)) == INFINITY, "cabs(inf+iNaN) = %g\n", cabs(_Cbuild(INFINITY, NAN)));
    ok(cabs(_Cbuild(DBL_MAX, DBL_MAX)) == INFINITY, "cabs did not overflow\n");
    ok(cabs(_Cbuild(1e300, 1e300)) > 1e300, "cabs(1e300+1e300i) = %g\n", cabs(_Cbuild(1e300, 1e300)));
}

static void
TestProjection(void)
{
    _Dcomplex w;

    w = cproj(_Cbuild(1.0, 2.0));
    check_same(w, 1.0, 2.0, "cproj(1+2i)");
    w = cproj(_Cbuild(INFINITY, 5.0));
    check_same(w, INFINITY, 0.0, "cproj(inf+5i)");
    w = cproj(_Cbuild(1.0, -INFINITY));
    check_same(w, INFINITY, -0.0, "cproj(1-i inf)");
    w = cproj(_Cbuild(-INFINITY, NAN));
    ok(creal(w) == INFINITY && cimag(w) == 0.0, "cproj(-inf+iNaN): (%g, %g)\n", creal(w), cimag(w));
}

static void
TestExpLog(void)
{
    _Dcomplex w;

    w = cexp(_Cbuild(0.0, 0.0));
    check_same(w, 1.0, 0.0, "cexp(0)");
    w = cexp(_Cbuild(1.0, 0.0));
    check_same(w, exp(1.0), 0.0, "cexp(1)");
    w = cexp(_Cbuild(0.0, PI));
    check_close(w, -1.0, 0.0, 2, "cexp(i pi)");
    ok(fabs(cimag(w)) < 1e-15, "cexp(i pi) imaginary %g\n", cimag(w));
    w = cexp(_Cbuild(0.5, -1.25));
    check_close(w, exp(0.5) * cos(-1.25), exp(0.5) * sin(-1.25), 4, "cexp(0.5-1.25i)");
    w = cexp(_Cbuild(710.0, 0.5));
    ok(isinf(creal(w)) && creal(w) > 0, "cexp(710+0.5i): %g\n", creal(w));
    w = cexp(_Cbuild(-INFINITY, 0.0));
    check_same(w, 0.0, 0.0, "cexp(-inf+i0)");
    w = cexp(_Cbuild(INFINITY, 0.0));
    check_same(w, INFINITY, 0.0, "cexp(inf+i0)");
    w = cexp(_Cbuild(NAN, 0.0));
    ok(isnan(creal(w)) && cimag(w) == 0.0, "cexp(NaN+i0): (%g, %g)\n", creal(w), cimag(w));
    w = cexp(_Cbuild(INFINITY, NAN));
    ok(isinf(creal(w)) && isnan(cimag(w)), "cexp(inf+iNaN): (%g, %g)\n", creal(w), cimag(w));
    w = cexp(_Cbuild(1.0, INFINITY));
    ok(isnan(creal(w)) && isnan(cimag(w)), "cexp(1+i inf): (%g, %g)\n", creal(w), cimag(w));

    w = clog(_Cbuild(1.0, 0.0));
    check_same(w, 0.0, 0.0, "clog(1)");
    w = clog(_Cbuild(-1.0, 0.0));
    check_same(w, 0.0, PI, "clog(-1)");
    w = clog(_Cbuild(0.0, 1.0));
    check_close(w, 0.0, PI / 2, 1, "clog(i)");
    w = clog(_Cbuild(-0.0, 0.0));
    check_same(w, -INFINITY, PI, "clog(-0+i0)");
    w = clog(_Cbuild(0.0, -0.0));
    check_same(w, -INFINITY, -0.0, "clog(+0-i0)");
    w = clog(_Cbuild(INFINITY, NAN));
    ok(creal(w) == INFINITY && isnan(cimag(w)), "clog(inf+iNaN): (%g, %g)\n", creal(w), cimag(w));
    w = clog(_Cbuild(NAN, INFINITY));
    ok(creal(w) == INFINITY && isnan(cimag(w)), "clog(NaN+i inf): (%g, %g)\n", creal(w), cimag(w));
    w = clog(_Cbuild(3.0, 4.0));
    check_close(w, log(5.0), atan2(4.0, 3.0), 2, "clog(3+4i)");
    w = clog(_Cbuild(1.0, 1e-10));
    check_close(w, 5e-21, 1e-10, 4, "clog(1+1e-10i)");

    w = clog10(_Cbuild(10.0, 0.0));
    check_same(w, 1.0, 0.0, "clog10(10)");
    w = clog10(_Cbuild(-100.0, 0.0));
    check_close(w, 2.0, PI / log(10.0), 2, "clog10(-100)");

    w = cpow(_Cbuild(2.0, 0.0), _Cbuild(3.0, 0.0));
    check_close(w, 8.0, 0.0, 8, "cpow(2, 3)");
    w = cpow(_Cbuild(0.0, 1.0), _Cbuild(2.0, 0.0));
    check_close(w, -1.0, 0.0, 8, "cpow(i, 2)");
    ok(fabs(cimag(w)) < 1e-15, "cpow(i, 2) imaginary %g\n", cimag(w));
    w = cpow(_Cbuild(0.0, 0.0), _Cbuild(2.0, 0.0));
    ok(creal(w) == 0.0 && cimag(w) == 0.0, "cpow(0, 2): (%g, %g)\n", creal(w), cimag(w));
}

static void
TestSqrt(void)
{
    _Dcomplex w;

    w = csqrt(_Cbuild(-4.0, 0.0));
    check_same(w, 0.0, 2.0, "csqrt(-4+i0)");
    w = csqrt(_Cbuild(-4.0, -0.0));
    check_same(w, 0.0, -2.0, "csqrt(-4-i0)");
    w = csqrt(_Cbuild(3.0, 4.0));
    check_same(w, 2.0, 1.0, "csqrt(3+4i)");
    w = csqrt(_Cbuild(3.0, -4.0));
    check_same(w, 2.0, -1.0, "csqrt(3-4i)");
    w = csqrt(_Cbuild(0.0, 0.0));
    check_same(w, 0.0, 0.0, "csqrt(0+i0)");
    w = csqrt(_Cbuild(-0.0, -0.0));
    check_same(w, 0.0, -0.0, "csqrt(-0-i0)");
    w = csqrt(_Cbuild(1.0, INFINITY));
    check_same(w, INFINITY, INFINITY, "csqrt(1+i inf)");
    w = csqrt(_Cbuild(NAN, INFINITY));
    check_same(w, INFINITY, INFINITY, "csqrt(NaN+i inf)");
    w = csqrt(_Cbuild(-INFINITY, 1.0));
    check_same(w, 0.0, INFINITY, "csqrt(-inf+i)");
    w = csqrt(_Cbuild(INFINITY, -1.0));
    check_same(w, INFINITY, -0.0, "csqrt(inf-i)");
    w = csqrt(_Cbuild(DBL_MAX, DBL_MAX));
    ok(isfinite(creal(w)) && isfinite(cimag(w)), "csqrt(DBL_MAX+i DBL_MAX) overflowed: (%g, %g)\n", creal(w), cimag(w));
    w = csqrt(_Cbuild(NAN, 1.0));
    ok(isnan(creal(w)) && isnan(cimag(w)), "csqrt(NaN+i): (%g, %g)\n", creal(w), cimag(w));
}

static void
TestTrig(void)
{
    static const double Values[] = { 0.25, -1.5, 3.0, 10.0 };
    _Dcomplex w;
    unsigned Index;

    for (Index = 0; Index < ARRAYSIZE(Values); Index++)
    {
        double x = Values[Index];

        w = csin(_Cbuild(x, 0.0));
        check_close(w, sin(x), 0.0, 2, "csin(real)");
        w = ccos(_Cbuild(x, 0.0));
        check_close(w, cos(x), 0.0, 2, "ccos(real)");
        w = ctan(_Cbuild(x, 0.0));
        check_close(w, tan(x), 0.0, 4, "ctan(real)");
        w = csinh(_Cbuild(x, 0.0));
        check_close(w, sinh(x), 0.0, 2, "csinh(real)");
        w = ccosh(_Cbuild(x, 0.0));
        check_close(w, cosh(x), 0.0, 2, "ccosh(real)");
        w = ctanh(_Cbuild(x, 0.0));
        check_close(w, tanh(x), 0.0, 4, "ctanh(real)");
        w = csinh(_Cbuild(0.0, x));
        check_close(w, 0.0, sin(x), 2, "csinh(imaginary)");
        w = ccosh(_Cbuild(0.0, x));
        check_close(w, cos(x), 0.0, 2, "ccosh(imaginary)");
    }

    w = csin(_Cbuild(1.0, 2.0));
    check_close(w, sin(1.0) * cosh(2.0), cos(1.0) * sinh(2.0), 4, "csin(1+2i)");
    w = ccos(_Cbuild(1.0, 2.0));
    check_close(w, cos(1.0) * cosh(2.0), -sin(1.0) * sinh(2.0), 4, "ccos(1+2i)");
    w = ctanh(_Cbuild(30.0, 1.0));
    check_close(w, 1.0, 0.0, 2, "ctanh(30+i)");
    w = ctanh(_Cbuild(-INFINITY, 2.0));
    ok(creal(w) == -1.0 && cimag(w) == 0.0, "ctanh(-inf+2i): (%g, %g)\n", creal(w), cimag(w));
    w = csinh(_Cbuild(0.0, 0.0));
    check_same(w, 0.0, 0.0, "csinh(0)");
    w = csinh(_Cbuild(-0.0, 0.0));
    check_same(w, -0.0, 0.0, "csinh(-0+i0)");
    w = ccosh(_Cbuild(0.0, 0.0));
    check_same(w, 1.0, 0.0, "ccosh(0)");
    w = ctanh(_Cbuild(0.0, -0.0));
    check_same(w, 0.0, -0.0, "ctanh(0-i0)");
    w = csinh(_Cbuild(INFINITY, 0.0));
    check_same(w, INFINITY, 0.0, "csinh(inf+i0)");
    w = ccosh(_Cbuild(INFINITY, 0.0));
    check_same(w, INFINITY, 0.0, "ccosh(inf+i0)");
    w = ccosh(_Cbuild(-INFINITY, 0.0));
    check_same(w, INFINITY, -0.0, "ccosh(-inf+i0)");
    ok(SignBit(sinh(-0.0)) && sinh(1e-300) == 1e-300, "sinh(-0) = %g, sinh(1e-300) = %g\n", sinh(-0.0), sinh(1e-300));
    w = csinh(_Cbuild(1.0, INFINITY));
    ok(isnan(creal(w)) && isnan(cimag(w)), "csinh(1+i inf): (%g, %g)\n", creal(w), cimag(w));
}

static void
TestInverse(void)
{
    static const double Points[][2] = { { 0.5, 0.25 }, { -2.0, 1.5 }, { 3.0, -4.0 }, { -0.75, -0.5 } };
    _Dcomplex w, z;
    unsigned Index;

    w = casin(_Cbuild(0.0, 0.0));
    check_same(w, 0.0, 0.0, "casin(0)");
    w = cacos(_Cbuild(1.0, 0.0));
    check_same(w, 0.0, -0.0, "cacos(1+i0)");
    w = cacos(_Cbuild(0.0, 0.0));
    check_close(w, PI / 2, 0.0, 1, "cacos(0)");
    ok(SignBit(cimag(w)), "cacos(+0+i0) imaginary is not -0\n");
    w = catan(_Cbuild(0.0, 0.0));
    check_same(w, 0.0, 0.0, "catan(0)");
    w = casinh(_Cbuild(0.0, 0.0));
    check_same(w, 0.0, 0.0, "casinh(0)");
    w = cacosh(_Cbuild(1.0, 0.0));
    check_same(w, 0.0, 0.0, "cacosh(1+i0)");
    w = cacosh(_Cbuild(0.0, 0.0));
    check_close(w, 0.0, PI / 2, 1, "cacosh(0)");
    w = catanh(_Cbuild(0.0, 0.0));
    check_same(w, 0.0, 0.0, "catanh(0)");
    w = catanh(_Cbuild(1.0, 0.0));
    check_same(w, INFINITY, 0.0, "catanh(1+i0)");
    w = catanh(_Cbuild(0.5, 0.0));
    check_close(w, atanh(0.5), 0.0, 2, "catanh(0.5)");
    w = casinh(_Cbuild(2.0, 0.0));
    check_close(w, asinh(2.0), 0.0, 2, "casinh(2)");
    w = casin(_Cbuild(0.5, 0.0));
    check_close(w, asin(0.5), 0.0, 2, "casin(0.5)");
    w = catan(_Cbuild(1.0, 0.0));
    check_close(w, PI / 4, 0.0, 2, "catan(1)");

    w = casinh(_Cbuild(1.0, INFINITY));
    check_close(w, INFINITY, PI / 2, 1, "casinh(1+i inf)");
    w = casinh(_Cbuild(INFINITY, INFINITY));
    check_close(w, INFINITY, PI / 4, 1, "casinh(inf+i inf)");
    w = casinh(_Cbuild(-INFINITY, 1.0));
    check_same(w, -INFINITY, 0.0, "casinh(-inf+i)");
    w = catanh(_Cbuild(INFINITY, 1.0));
    check_close(w, 0.0, PI / 2, 1, "catanh(inf+i)");
    w = catanh(_Cbuild(1.0, -INFINITY));
    check_close(w, 0.0, -PI / 2, 1, "catanh(1-i inf)");
    w = catanh(_Cbuild(NAN, INFINITY));
    ok(creal(w) == 0.0 && Close(cimag(w), PI / 2, 1), "catanh(NaN+i inf): (%g, %g)\n", creal(w), cimag(w));

    for (Index = 0; Index < ARRAYSIZE(Points); Index++)
    {
        z = _Cbuild(Points[Index][0], Points[Index][1]);
        w = csin(casin(z));
        check_close(w, creal(z), cimag(z), 64, "csin(casin(z))");
        w = ccos(cacos(z));
        check_close(w, creal(z), cimag(z), 64, "ccos(cacos(z))");
        w = ctan(catan(z));
        check_close(w, creal(z), cimag(z), 64, "ctan(catan(z))");
        w = csinh(casinh(z));
        check_close(w, creal(z), cimag(z), 64, "csinh(casinh(z))");
        w = ccosh(cacosh(z));
        check_close(w, creal(z), cimag(z), 64, "ccosh(cacosh(z))");
        w = ctanh(catanh(z));
        check_close(w, creal(z), cimag(z), 64, "ctanh(catanh(z))");
        w = cexp(clog(z));
        check_close(w, creal(z), cimag(z), 16, "cexp(clog(z))");
        w = csqrt(z);
        w = _Cmulcc(w, w);
        check_close(w, creal(z), cimag(z), 16, "csqrt(z)^2");
        ok(creal(cacosh(z)) >= 0.0, "cacosh has a negative real part\n");
        ok(creal(csqrt(z)) >= 0.0, "csqrt has a negative real part\n");
    }
}

static void
TestFloatAndLong(void)
{
    _Fcomplex f = _FCbuild(3.0f, 4.0f), fw;
    _Lcomplex l = _LCbuild(3.0, 4.0), lw;

    ok(crealf(f) == 3.0f && cimagf(f) == 4.0f, "_FCbuild\n");
    ok(cabsf(f) == 5.0f && normf(f) == 25.0f, "cabsf %g normf %g\n", cabsf(f), normf(f));
    fw = csqrtf(_FCbuild(-4.0f, 0.0f));
    ok(crealf(fw) == 0.0f && cimagf(fw) == 2.0f, "csqrtf(-4): (%g, %g)\n", crealf(fw), cimagf(fw));
    fw = cexpf(_FCbuild(0.0f, 0.0f));
    ok(crealf(fw) == 1.0f && cimagf(fw) == 0.0f, "cexpf(0): (%g, %g)\n", crealf(fw), cimagf(fw));
    fw = _FCmulcc(_FCbuild(1.0f, 2.0f), _FCbuild(3.0f, 4.0f));
    ok(crealf(fw) == -5.0f && cimagf(fw) == 10.0f, "_FCmulcc: (%g, %g)\n", crealf(fw), cimagf(fw));
    fw = _FCmulcr(_FCbuild(1.0f, 2.0f), 0.5f);
    ok(crealf(fw) == 0.5f && cimagf(fw) == 1.0f, "_FCmulcr: (%g, %g)\n", crealf(fw), cimagf(fw));
    fw = conjf(f);
    ok(crealf(fw) == 3.0f && cimagf(fw) == -4.0f, "conjf\n");
    fw = clogf(_FCbuild(-1.0f, 0.0f));
    ok(crealf(fw) == 0.0f && fabsf(cimagf(fw) - (float)PI) <= 1e-6f, "clogf(-1): (%g, %g)\n", crealf(fw), cimagf(fw));
    fw = cpowf(_FCbuild(2.0f, 0.0f), _FCbuild(2.0f, 0.0f));
    ok(fabsf(crealf(fw) - 4.0f) <= 1e-5f && fabsf(cimagf(fw)) <= 1e-5f, "cpowf(2, 2): (%g, %g)\n", crealf(fw), cimagf(fw));
    ok(cargf(_FCbuild(0.0f, 1.0f)) == (float)(PI / 2), "cargf(i) = %g\n", cargf(_FCbuild(0.0f, 1.0f)));

    ok(creall(l) == 3.0 && cimagl(l) == 4.0, "_LCbuild\n");
    ok(cabsl(l) == 5.0 && norml(l) == 25.0, "cabsl %Lg norml %Lg\n", cabsl(l), norml(l));
    lw = csqrtl(_LCbuild(3.0, 4.0));
    ok(creall(lw) == 2.0 && cimagl(lw) == 1.0, "csqrtl(3+4i)\n");
    lw = _LCmulcc(_LCbuild(1.0, 2.0), _LCbuild(3.0, 4.0));
    ok(creall(lw) == -5.0 && cimagl(lw) == 10.0, "_LCmulcc\n");
    lw = _LCmulcr(_LCbuild(1.0, 2.0), 2.0);
    ok(creall(lw) == 2.0 && cimagl(lw) == 4.0, "_LCmulcr\n");
    lw = cprojl(_LCbuild(INFINITY, -1.0));
    ok(creall(lw) == INFINITY && cimagl(lw) == 0.0 && SignBit((double)cimagl(lw)), "cprojl(inf-i)\n");
}

START_TEST(complex_math)
{
    TestBasics();
    TestProjection();
    TestExpLog();
    TestSqrt();
    TestTrig();
    TestInverse();
    TestFloatAndLong();
}
