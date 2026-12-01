/*
 * PROJECT:     LiberNT Universal C Runtime
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     C99 complex arithmetic of <complex.h>
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <math.h>
#include <float.h>
#include <complex.h>

#define PI_2 1.57079632679489661923
#define PI_4 0.78539816339744830962
#define LOG10E 0.43429448190325182765

static const union { unsigned long long u; double d; } quiet_nan = { 0x7ff8000000000000ULL };
#define LN2  0.69314718055994530942

static _Dcomplex mk(double re, double im)
{
    _Dcomplex z;

    z._Val[0] = re;
    z._Val[1] = im;
    return z;
}

static _Fcomplex mkf(float re, float im)
{
    _Fcomplex z;

    z._Val[0] = re;
    z._Val[1] = im;
    return z;
}

static _Lcomplex mkl(long double re, long double im)
{
    _Lcomplex z;

    z._Val[0] = re;
    z._Val[1] = im;
    return z;
}

static _Dcomplex from_f(_Fcomplex z) { return mk(z._Val[0], z._Val[1]); }
static _Dcomplex from_l(_Lcomplex z) { return mk((double)z._Val[0], (double)z._Val[1]); }
static _Fcomplex to_f(_Dcomplex z) { return mkf((float)z._Val[0], (float)z._Val[1]); }
static _Lcomplex to_l(_Dcomplex z) { return mkl(z._Val[0], z._Val[1]); }

static _Dcomplex mul_i(_Dcomplex z) { return mk(-z._Val[1], z._Val[0]); }
static _Dcomplex mul_minus_i(_Dcomplex z) { return mk(z._Val[1], -z._Val[0]); }

_Dcomplex __cdecl _Cbuild(double re, double im) { return mk(re, im); }
_Fcomplex __cdecl _FCbuild(float re, float im) { return mkf(re, im); }
_Lcomplex __cdecl _LCbuild(long double re, long double im) { return mkl(re, im); }

_Dcomplex __cdecl _Cmulcc(_Dcomplex a, _Dcomplex b)
{
    return mk(a._Val[0] * b._Val[0] - a._Val[1] * b._Val[1], a._Val[0] * b._Val[1] + a._Val[1] * b._Val[0]);
}

_Dcomplex __cdecl _Cmulcr(_Dcomplex a, double b) { return mk(a._Val[0] * b, a._Val[1] * b); }

_Fcomplex __cdecl _FCmulcc(_Fcomplex a, _Fcomplex b)
{
    return mkf(a._Val[0] * b._Val[0] - a._Val[1] * b._Val[1], a._Val[0] * b._Val[1] + a._Val[1] * b._Val[0]);
}

_Fcomplex __cdecl _FCmulcr(_Fcomplex a, float b) { return mkf(a._Val[0] * b, a._Val[1] * b); }

_Lcomplex __cdecl _LCmulcc(_Lcomplex a, _Lcomplex b)
{
    return mkl(a._Val[0] * b._Val[0] - a._Val[1] * b._Val[1], a._Val[0] * b._Val[1] + a._Val[1] * b._Val[0]);
}

_Lcomplex __cdecl _LCmulcr(_Lcomplex a, long double b) { return mkl(a._Val[0] * b, a._Val[1] * b); }

double __cdecl creal(_Dcomplex z) { return z._Val[0]; }
double __cdecl cimag(_Dcomplex z) { return z._Val[1]; }
float __cdecl crealf(_Fcomplex z) { return z._Val[0]; }
float __cdecl cimagf(_Fcomplex z) { return z._Val[1]; }
long double __cdecl creall(_Lcomplex z) { return z._Val[0]; }
long double __cdecl cimagl(_Lcomplex z) { return z._Val[1]; }

_Dcomplex __cdecl conj(_Dcomplex z) { return mk(z._Val[0], -z._Val[1]); }
_Fcomplex __cdecl conjf(_Fcomplex z) { return mkf(z._Val[0], -z._Val[1]); }
_Lcomplex __cdecl conjl(_Lcomplex z) { return mkl(z._Val[0], -z._Val[1]); }

double __cdecl cabs(_Dcomplex z) { return _hypot(z._Val[0], z._Val[1]); }
double __cdecl carg(_Dcomplex z) { return atan2(z._Val[1], z._Val[0]); }
double __cdecl norm(_Dcomplex z)
{
    return z._Val[1] * z._Val[1] + z._Val[0] * z._Val[0];
}

_Dcomplex __cdecl cproj(_Dcomplex z)
{
    if (isinf(z._Val[0]) || isinf(z._Val[1]))
        return mk(INFINITY, copysign(0.0, z._Val[1]));
    return z;
}

_Dcomplex __cdecl cexp(_Dcomplex z)
{
    double x = z._Val[0], y = z._Val[1], e;

    if (y == 0.0)
        return mk(exp(x), y);
    if (isinf(x) && !isfinite(y))
    {
        if (x < 0.0)
            return mk(0.0, isnan(y) ? 0.0 : copysign(0.0, y));
        return mk(x, y - y);
    }
    if (!isfinite(y))
        return mk(y - y, y - y);
    e = exp(x);
    return mk(e * cos(y), e * sin(y));
}

_Dcomplex __cdecl clog(_Dcomplex z)
{
    double x = z._Val[0], y = z._Val[1];
    double ax = fabs(x), ay = fabs(y), t, re;

    if (ax < ay)
    {
        t = ax;
        ax = ay;
        ay = t;
    }
    if (isinf(x) || isinf(y))
        re = INFINITY;
    else if (isnan(ax) || isnan(ay))
        re = ax + ay;
    else if (ax == 1.0)
        re = 0.5 * log1p(ay * ay);
    else if (ax > 0.5 && ax < 2.0 && ay < 1.0)
        re = 0.5 * log1p((ax - 1.0) * (ax + 1.0) + ay * ay);
    else
        re = log(_hypot(ax, ay));
    return mk(re, atan2(y, x));
}

_Dcomplex __cdecl clog10(_Dcomplex z)
{
    _Dcomplex w = clog(z);

    return mk(w._Val[0] * LOG10E, w._Val[1] * LOG10E);
}

_Dcomplex __cdecl cpow(_Dcomplex z, _Dcomplex w)
{
    _Dcomplex l;

    if (z._Val[1] == 0.0 && z._Val[0] >= 0.0 && w._Val[1] == 0.0)
        return mk(pow(z._Val[0], w._Val[0]), 0.0);
    l = clog(z);
    return cexp(mk(l._Val[0] * w._Val[0] - l._Val[1] * w._Val[1], l._Val[1] * w._Val[0] + l._Val[0] * w._Val[1]));
}

_Dcomplex __cdecl csqrt(_Dcomplex z)
{
    double x = z._Val[0], y = z._Val[1], t, scale = 1.0;

    if (x == 0.0 && y == 0.0)
        return mk(0.0, y);
    if (isinf(y))
        return mk(INFINITY, y);
    if (isnan(x))
        return mk(x, y - y + x);
    if (isinf(x))
    {
        if (signbit(x) && isnan(y))
            return mk(y, x);
        if (signbit(x))
            return mk(fabs(y - y), copysign(INFINITY, y));
        return mk(x, copysign(y - y, y));
    }
    if (isnan(y))
        return mk(y, y);
    if (fabs(x) > DBL_MAX / 4.0 || fabs(y) > DBL_MAX / 4.0)
    {
        x *= 0.25;
        y *= 0.25;
        scale = 2.0;
    }
    t = sqrt((fabs(x) + _hypot(x, y)) * 0.5);
    if (x >= 0.0)
        return mk(t * scale, y / (2.0 * t) * scale);
    return mk(fabs(y) / (2.0 * t) * scale, copysign(t, y) * scale);
}

_Dcomplex __cdecl csinh(_Dcomplex z)
{
    double x = z._Val[0], y = z._Val[1];

    if (y == 0.0)
        return mk(sinh(x), y);
    if (!isfinite(y))
    {
        if (x == 0.0)
            return mk(x, y - y);
        if (isinf(x))
            return mk(x, y - y);
        return mk(y - y, y - y);
    }
    return mk(sinh(x) * cos(y), cosh(x) * sin(y));
}

_Dcomplex __cdecl ccosh(_Dcomplex z)
{
    double x = z._Val[0], y = z._Val[1];

    if (y == 0.0)
        return mk(cosh(x), isnan(x) ? y : isinf(x) ? copysign(0.0, x) * y : sinh(x) * y);
    if (!isfinite(y))
    {
        if (x == 0.0)
            return mk(y - y, isnan(y) ? x : copysign(0.0, y));
        if (isinf(x))
            return mk(INFINITY, y - y);
        return mk(y - y, y - y);
    }
    if (x == 0.0)
        return mk(cos(y), x * sin(y));
    if (isinf(x))
        return mk(INFINITY * cos(y), INFINITY * sin(y));
    return mk(cosh(x) * cos(y), sinh(x) * sin(y));
}

_Dcomplex __cdecl ctanh(_Dcomplex z)
{
    double x = z._Val[0], y = z._Val[1], t, bs, s, denom;

    if (isinf(x))
        return mk(copysign(1.0, x), copysign(0.0, y));
    if (isnan(y))
        return mk(y, y);
    if (isnan(x))
        return mk(x, y == 0.0 ? y : x);
    if (isinf(y))
        return mk(quiet_nan.d, quiet_nan.d);
    t = tan(y);
    s = sinh(x);
    bs = (t * t + 1.0) * s;
    denom = s * bs + 1.0;
    if (denom == INFINITY)
        return mk(copysign(1.0, s), t * 0.0);
    return mk((sqrt(s * s + 1.0) * bs) / denom, t / denom);
}

_Dcomplex __cdecl csin(_Dcomplex z) { return mul_minus_i(csinh(mul_i(z))); }
_Dcomplex __cdecl ccos(_Dcomplex z) { return ccosh(mul_i(z)); }
_Dcomplex __cdecl ctan(_Dcomplex z) { return mul_minus_i(ctanh(mul_i(z))); }

static _Dcomplex casinh_positive(double x, double y)
{
    _Dcomplex w, s;

    if (x > 1e150 || y > 1e150)
    {
        w = clog(mk(x, y));
        return mk(w._Val[0] + LN2, w._Val[1]);
    }
    if (x < 1e-9 && y < 1e-9)
        return mk(x, y);
    s = csqrt(mk((x - y) * (x + y) + 1.0, 2.0 * x * y));
    return clog(mk(x + s._Val[0], y + s._Val[1]));
}

_Dcomplex __cdecl casinh(_Dcomplex z)
{
    double x = z._Val[0], y = z._Val[1];
    _Dcomplex w;

    if (isnan(x))
    {
        if (y == 0.0)
            return mk(x, y);
        if (isinf(y))
            return mk(y, x);
        return mk(x, x);
    }
    if (isinf(x))
    {
        if (isnan(y))
            return mk(x, y);
        if (isinf(y))
            return mk(x, copysign(PI_4, y));
        return mk(x, copysign(0.0, y));
    }
    if (isinf(y))
        return mk(y, copysign(PI_2, y));
    if (isnan(y))
        return mk(y, y);
    w = casinh_positive(fabs(x), fabs(y));
    return mk(copysign(w._Val[0], x), copysign(w._Val[1], y));
}

_Dcomplex __cdecl casin(_Dcomplex z) { return mul_minus_i(casinh(mul_i(z))); }

_Dcomplex __cdecl cacos(_Dcomplex z)
{
    double x = z._Val[0], y = z._Val[1];
    _Dcomplex w;

    if (isnan(x))
        return isnan(y) ? mk(x, y) : isinf(y) ? mk(x, -y) : mk(x, x);
    if (isnan(y))
        return isinf(x) ? mk(y, INFINITY) : x == 0.0 ? mk(PI_2, y) : mk(y, y);
    if (isinf(x))
        return mk(isinf(y) ? (x < 0.0 ? 3.0 * PI_4 : PI_4) : (x < 0.0 ? 2.0 * PI_2 : 0.0),
                  signbit(y) ? INFINITY : -INFINITY);
    if (isinf(y))
        return mk(PI_2, -y);
    if (y == 0.0 && fabs(x) <= 1.0)
        return mk(acos(x), -y);
    w = casin(z);
    return mk(PI_2 - w._Val[0], -w._Val[1]);
}

_Dcomplex __cdecl cacosh(_Dcomplex z)
{
    double x = z._Val[0], y = z._Val[1];
    _Dcomplex w, r;

    if (isnan(x))
        return isinf(y) ? mk(INFINITY, x) : isnan(y) ? mk(x, y) : mk(x, x);
    if (isnan(y))
        return isinf(x) ? mk(INFINITY, y) : mk(y, y);
    if (isinf(x))
        return mk(INFINITY, copysign(isinf(y) ? (x < 0.0 ? 3.0 * PI_4 : PI_4) : (x < 0.0 ? 2.0 * PI_2 : 0.0), y));
    if (isinf(y))
        return mk(INFINITY, copysign(PI_2, y));
    w = cacos(z);
    r = mk(-w._Val[1], w._Val[0]);
    if (signbit(r._Val[0]) && !isnan(r._Val[0]))
        r = mk(w._Val[1], -w._Val[0]);
    return r;
}

_Dcomplex __cdecl catanh(_Dcomplex z)
{
    double x = z._Val[0], y = z._Val[1], ax, ay, re, im;

    if (isnan(x))
    {
        if (isinf(y))
            return mk(0.0, copysign(PI_2, y));
        return mk(x, x);
    }
    if (isinf(x) || isinf(y))
        return mk(copysign(0.0, x), isnan(y) ? y : copysign(PI_2, y));
    if (isnan(y))
        return mk(x == 0.0 ? x : y, y);
    ax = fabs(x);
    ay = fabs(y);
    if (ax > 1e150 || ay > 1e150)
    {
        re = (ax > ay) ? 1.0 / ax : (ax / ay) / ay;
        return mk(copysign(re, x), copysign(PI_2, y));
    }
    re = 0.25 * log1p(4.0 * ax / ((1.0 - ax) * (1.0 - ax) + ay * ay));
    im = 0.5 * atan2(2.0 * ay, (1.0 - ax) * (1.0 + ax) - ay * ay);
    return mk(copysign(re, x), copysign(im, y));
}

_Dcomplex __cdecl catan(_Dcomplex z) { return mul_minus_i(catanh(mul_i(z))); }

#define FLOAT_UNARY(name) \
    _Fcomplex __cdecl name##f(_Fcomplex z) { return to_f(name(from_f(z))); } \
    _Lcomplex __cdecl name##l(_Lcomplex z) { return to_l(name(from_l(z))); }

#define FLOAT_REAL(name) \
    float __cdecl name##f(_Fcomplex z) { return (float)name(from_f(z)); } \
    long double __cdecl name##l(_Lcomplex z) { return name(from_l(z)); }

FLOAT_REAL(cabs)
FLOAT_REAL(carg)
FLOAT_REAL(norm)
FLOAT_UNARY(cproj)
FLOAT_UNARY(cexp)
FLOAT_UNARY(clog)
FLOAT_UNARY(clog10)
FLOAT_UNARY(csqrt)
FLOAT_UNARY(csinh)
FLOAT_UNARY(ccosh)
FLOAT_UNARY(ctanh)
FLOAT_UNARY(csin)
FLOAT_UNARY(ccos)
FLOAT_UNARY(ctan)
FLOAT_UNARY(casinh)
FLOAT_UNARY(casin)
FLOAT_UNARY(cacos)
FLOAT_UNARY(cacosh)
FLOAT_UNARY(catanh)
FLOAT_UNARY(catan)

_Fcomplex __cdecl cpowf(_Fcomplex z, _Fcomplex w) { return to_f(cpow(from_f(z), from_f(w))); }
_Lcomplex __cdecl cpowl(_Lcomplex z, _Lcomplex w) { return to_l(cpow(from_l(z), from_l(w))); }
