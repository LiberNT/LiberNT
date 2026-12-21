/* origin: FreeBSD /usr/src/lib/msun/src/s_expm1f.c */
/*
 * Conversion to float by Ian Lance Taylor, Cygnus Support, ian@cygnus.com.
 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */

#include "libm.h"

/* Raise the inexact exception by arithmetic: the CRT math library does not
   link the header-inline exception raiser. The volatile operands force the
   computation at runtime. */
static void raise_fp_inexactf(void)
{
    static volatile float one = 1.0f, three = 3.0f;
    volatile float sink = one / three;
    (void)sink;
}

/* Raise the underflow exception by arithmetic: the float multiplication
   underflows to a subnormal inexact result. */
static void raise_fp_underflowf(void)
{
    static volatile float tiny = 1.17549435e-38f;
    volatile float sink = tiny * tiny;
    (void)sink;
}

static const float
ln2_hi      = 6.9313812256e-01, /* 0x3f317180 */
ln2_lo      = 9.0580006145e-06, /* 0x3717f7d1 */
invln2      = 1.4426950216e+00, /* 0x3fb8aa3b */
/*
 * Domain [-0.34568, 0.34568], range ~[-6.694e-10, 6.696e-10]:
 * |6 / x * (1 + 2 * (1 / (exp(x) - 1) - 1 / x)) - q(x)| < 2**-30.04
 * Scaled coefficients: Qn_here = 2**n * Qn_for_q (see s_expm1.c):
 */
Q1 = -3.3333212137e-2, /* -0x888868.0p-28 */
Q2 =  1.5807170421e-3; /*  0xcf3010.0p-33 */

float __cdecl expm1f(float x)
{
	float_t y,hi,lo,c,t,e,hxs,hfx,r1,twopk;
	union {float f; uint32_t i;} u = {x};
	uint32_t hx = u.i & 0x7fffffff;
	int k, sign = u.i >> 31;

	/* filter out huge and non-finite argument */
	if (hx >= 0x4195b844) {  /* if |x|>=27*ln2 */
		if (hx > 0x7f800000)  /* NaN */
			return u.i == 0xff800000 ? -1 : x;
		if (hx == 0x7f800000) {
			/* +-infinity has an exact result and raises nothing: the
			   strict-greater NaN check above used to pass infinity
			   through to the finite-input exception forcing, which
			   raised underflow and inexact and reported ERANGE for
			   -inf. Windows 11 oracle: frontierprobe x308. */
			return sign ? -1 : x;
		}
		if (sign) {
			/* Windows 11 raises the inexact exception for the saturated
			   result: expm1f(x) is never exactly -1 for finite x.
			   Measured row by row on Windows 11 (x289, x in [-56,-20.5]).
			   For x below ln(FLT_MIN) = -87.3365 the internal exp
			   evaluation itself underflows to a subnormal inexact
			   intermediate, and Windows reports underflow as well:
			   measured contiguous fp=3 for all x <= -87.34 through
			   -746 on both architectures (x290). */
			if (x < -87.3365447505531f)
				raise_fp_underflowf();
			raise_fp_inexactf();
			return math_error(_UNDERFLOW, "exp", x, 0, -1);
		}
		if (hx > 0x42b17217) { /* x > log(FLT_MAX) */
			/* The 32-bit Windows ucrtbase evaluates expm1f through the
			   double expm1 path and narrows the result: the conversion
			   to float overflows and raises overflow+inexact, but ERANGE
			   is reported only when the double evaluation itself
			   overflows, at x above ln(DBL_MAX) = 709.782712893384.
			   Measured on Windows 11 WoW64 (x298): errno untouched for
			   x in [100, 709], ERANGE from 710 upward; amd64 reports
			   ERANGE across the whole float overflow zone.
			   EXPM1F_NARROW_ONLY_LIMIT is the largest x that narrows
			   without ERANGE, injected per architecture by the build:
			   709.782712893384 on i386, 0 where ERANGE covers the whole
			   zone (x is always above 88 here). */
			if (x <= (float)EXPM1F_NARROW_ONLY_LIMIT)
				return fp_barrierf(x * FLT_MAX);
			return math_error(_OVERFLOW, "exp", x, 0, fp_barrierf(x * FLT_MAX));
		}
	}

	/* argument reduction */
	if (hx > 0x3eb17218) {           /* if  |x| > 0.5 ln2 */
		if (hx < 0x3F851592) {       /* and |x| < 1.5 ln2 */
			if (!sign) {
				hi = x - ln2_hi;
				lo = ln2_lo;
				k =  1;
			} else {
				hi = x + ln2_hi;
				lo = -ln2_lo;
				k = -1;
			}
		} else {
			k  = invln2*x + (sign ? -0.5f : 0.5f);
			t  = k;
			hi = x - t*ln2_hi;      /* t*ln2_hi is exact here */
			lo = t*ln2_lo;
		}
		x = hi-lo;
		c = (hi-x)-lo;
	} else if (hx < 0x33000000) {  /* when |x|<2**-25, return x */
		if (hx < 0x00800000)
			FORCE_EVAL(x*x);
		return x;
	} else
		k = 0;

	/* x is now in primary range */
	hfx = 0.5f*x;
	hxs = x*hfx;
	r1 = 1.0f+hxs*(Q1+hxs*Q2);
	t  = 3.0f - r1*hfx;
	e  = hxs*((r1-t)/(6.0f - x*t));
	if (k == 0)  /* c is 0 */
		return x - (x*e-hxs);
	e  = x*(e-c) - c;
	e -= hxs;
	/* exp(x) ~ 2^k (x_reduced - e + 1) */
	if (k == -1)
		return 0.5f*(x-e) - 0.5f;
	if (k == 1) {
		if (x < -0.25f)
			return -2.0f*(e-(x+0.5f));
		return 1.0f + 2.0f*(x-e);
	}
	u.i = (0x7f+k)<<23;  /* 2^k */
	twopk = u.f;
	if (k < 0 || k > 56) {   /* suffice to return exp(x)-1 */
		y = x - e + 1.0f;
		if (k == 128)
			y = y*2.0f*0x1p127f;
		else
			y = y*twopk;
		return y - 1.0f;
	}
	u.i = (0x7f-k)<<23;  /* 2^-k */
	if (k < 23)
		y = (x-e+(1-u.f))*twopk;
	else
		y = (x-(e+u.f)+1)*twopk;
	return y;
}
