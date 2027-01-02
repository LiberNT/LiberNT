/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Portable implementation of tgamma() and tgammaf()
 * COPYRIGHT:   Copyright 2026 LiberNT
 *              Imported from musl libc
 *              https://git.musl-libc.org/cgit/musl/tree/src/math/tgamma.c
 *              See https://git.musl-libc.org/cgit/musl/tree/COPYRIGHT
 */
/*
 * tgamma/tgammaf for LiberNT, ported from musl libc (MIT) with Windows 11
 * behavior adaptations:
 *
 * - Negative integer arguments and -inf input produce the positive quiet NaN
 *   and set errno = EDOM (musl returns the negative NaN and never sets errno).
 * - +0/-0 input produces +/-inf preserving the sign and sets errno = ERANGE.
 * - Overflow of the Lanczos evaluation and the 1/x blowup for tiny inputs
 *   produce +inf with errno = ERANGE.
 * - nan input propagates a positive quiet NaN with errno untouched;
 *   +inf input produces +inf with errno untouched.
 *
 * Origin of the approximation: musl src/math/tgamma.c, itself derived from
 * the Lanczos approximation documented in the comment below. Kernel sin/cos
 * are fdlibm (Sun/FreeBSD) via musl, embedded statically so the result is
 * architecture independent.
 */
/*
"A Precision Approximation of the Gamma Function" - Cornelius Lanczos (1964)
"Lanczos Implementation of the Gamma Function" - Paul Godfrey (2001)
"An Analysis of the Lanczos Gamma Approximation" - Glendon Ralph Pugh (2004)

approximation method:

                        (x - 0.5)         S(x)
Gamma(x) = (x + g - 0.5)         *  ----------------
                                    exp(x + g - 0.5)

with
                 a1      a2      a3            aN
S(x) ~= [ a0 + ----- + ----- + ----- + ... + ----- ]
               x + 1   x + 2   x + 3         x + N

with a0, a1, a2, a3,.. aN constants which depend on g.

for x < 0 the following reflection formula is used:

Gamma(x)*Gamma(-x) = -pi/(x sin(pi x))

most ideas and constants are from boost and python
*/

/* The Lanczos approximation, the structure of the evaluation and the kernel
   sin/cos coefficients below are ported from musl libc
   (https://git.musl-libc.org/cgit/musl/tree/src/math/tgamma.c):

   Copyright © 2005-2020 Rich Felker, et al.

   Permission is hereby granted, free of charge, to any person obtaining
   a copy of this software and associated documentation files (the
   "Software"), to deal in the Software without restriction, including
   without limitation the rights to use, copy, modify, merge, publish,
   distribute, sublicense, and/or sell copies of the Software, and to
   permit persons to whom the Software is furnished to do so, subject to
   the following conditions:

   The above copyright notice and this permission notice shall be
   included in all copies or substantial portions of the Software.

   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
   EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
   IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
   CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
   TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
   SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

   The kernel sin/cos coefficients and evaluation are fdlibm via musl:

   ====================================================
   Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.

   Developed at SunSoft, a Sun Microsystems, Inc. business.
   Permission to use, copy, modify, and distribute this
   software is freely granted, provided that this notice
   is preserved.
   ====================================================
*/
#include <stdint.h>
#include <math.h>
#include <errno.h>
#include "libm.h"
#include <fenv.h>

/* kernel sin/cos from fdlibm via musl, statically embedded: they are used
 * only for arguments already reduced exactly into [-pi/4, pi/4], so no
 * large-argument reduction is needed. */
static const double
ks1 = -1.66666666666666324348e-01, /* 0xBFC55555, 0x55555549 */
ks2 =  8.33333333332248946124e-03, /* 0x3F811111, 0x1110F8A6 */
ks3 = -1.98412698298579493134e-04, /* 0xBF2A01A0, 0x19C159D5 */
ks4 =  2.75573137070700676789e-06, /* 0x3EC71DE3, 0x57B1FE7D */
ks5 = -2.50507602534068634195e-08, /* 0xBE5AE5E6, 0x8A2B9CEB */
ks6 =  1.58969099521155010221e-10; /* 0x3DE5D93A, 0x5ACFD57C */

static double gamma_ksin(double x, double y, int iy)
{
	double_t z, r, v, w;

	z = x * x;
	w = z * z;
	r = ks2 + z * (ks3 + z * ks4) + z * w * (ks5 + z * ks6);
	v = z * x;
	if (iy == 0)
		return x + v * (ks1 + z * r);
	return x - ((z * (0.5 * y - v * r) - y) - v * ks1);
}

static const double
kc1 =  4.16666666666666019037e-02, /* 0x3FA55555, 0x5555554C */
kc2 = -1.38888888888741095749e-03, /* 0xBF56C16C, 0x16C15177 */
kc3 =  2.48015872894767294178e-05, /* 0x3EFA01A0, 0x19CB1590 */
kc4 = -2.75573143513906633035e-07, /* 0xBE927E4F, 0x809C52AD */
kc5 =  2.08757232129817482790e-09, /* 0x3E21EE9E, 0xBDB4B1C4 */
kc6 = -1.13596475577881948265e-11; /* 0xBDA8FAE9, 0xBE8838D4 */

static double gamma_kcos(double x, double y)
{
	double_t hz, z, r, w;

	z = x * x;
	w = z * z;
	r = z * (kc1 + z * (kc2 + z * kc3)) + w * w * (kc4 + z * (kc5 + z * kc6));
	hz = 0.5 * z;
	w = 1.0 - hz;
	return w + (((1.0 - w) - hz) + (z * r - x * y));
}

static const double pi = 3.141592653589793238462643383279502884;

/* sin(pi x) with x > 0x1p-100, if sin(pi*x)==0 the sign is arbitrary */
static double sinpi(double x)
{
	int n;

	/* argument reduction: x = |x| mod 2 */
	/* spurious inexact when x is odd int */
	x = x * 0.5;
	x = 2 * (x - floor(x));

	/* reduce x into [-.25,.25] */
	n = 4 * x;
	n = (n+1)/2;
	x -= n * 0.5;

	x *= pi;
	switch (n) {
	default: /* case 4 */
	case 0:
		return gamma_ksin(x, 0, 0);
	case 1:
		return gamma_kcos(x, 0);
	case 2:
		return gamma_ksin(-x, 0, 0);
	case 3:
		return -gamma_kcos(x, 0);
	}
}

#define N 12
/* gamma(x+2)-0.5 as a value to offset gamma args */
static const double gmhalf = 5.524680040776729583740234375;
static const double Snum[N+1] = {
	23531376880.410759688572007674451636754734846804940,
	42919803642.649098768957899047001988850926355848959,
	35711959237.355668049440185451547166705960488635843,
	17921034426.037209699919755754458931112671403265390,
	6039542586.3520280050642916443072979210699388420708,
	1439720407.3117216736632230727949123939715485786772,
	248874557.86205415651146038641322942321632125127801,
	31426415.585400194380614231628318205362874684987640,
	2876370.6289353724412254090516208496135991145378768,
	186056.26539522349504029498971604569928220784236328,
	8071.6720023658162106380029022722506138218516325024,
	210.82427775157934587250973392071336271166969580291,
	2.5066282746310002701649081771338373386264310793408,
};
static const double Sden[N+1] = {
	0, 39916800, 120543840, 150917976, 105258076, 45995730, 13339535,
	2637558, 357423, 32670, 1925, 66, 1,
};
/* n! for small integer n */
static const double fact[] = {
	1, 1, 2, 6, 24, 120, 720, 5040.0, 40320.0, 362880.0, 3628800.0, 39916800.0,
	479001600.0, 6227020800.0, 87178291200.0, 1307674368000.0, 20922789888000.0,
	355687428096000.0, 6402373705728000.0, 121645100408832000.0,
	2432902008176640000.0, 51090942171709440000.0, 1124000727777607680000.0,
};

/* S(x) rational function for positive x */
static double S(double x)
{
	double num = 0, den = 0;
	int i;

	/* to avoid overflow handle large x differently */
	if (x < 8)
		for (i = N; i >= 0; i--) {
			num = num * x + Snum[i];
			den = den * x + Sden[i];
		}
	else
		for (i = 0; i <= N; i++) {
			num = num / x + Snum[i];
			den = den / x + Sden[i];
		}
	return num/den;
}


/* Raise floating-point exception flags by arithmetic: the CRT math library
   does not link the header-inline exception raiser. The volatile operands
   force the computation at runtime. */
static void raise_fp_flags(int flags)
{
    static volatile double zero = 0.0, one = 1.0, three = 3.0;
    static volatile double tiny = 2.2250738585072014e-308;
    static volatile double denormal = 4.9406564584124654e-324;
    static volatile double big = 1.7976931348623157e308;
    volatile double sink;
    if (flags & FE_DIVBYZERO) { sink = one / zero; (void)sink; }
    if (flags & FE_INVALID) { sink = zero / zero; (void)sink; }
    if (flags & FE_DENORMAL) { sink = denormal * one; (void)sink; }
    if (flags & FE_OVERFLOW) { sink = big * big; (void)sink; }
    if (flags & FE_UNDERFLOW) { sink = tiny * tiny; (void)sink; }
    if (flags & FE_INEXACT) { sink = one / three; (void)sink; }
}

/* The positive quiet NaN Windows produces at the poles. */
static double positive_qnan(void)
{
	return __DOUBLE_FROM_BITS(0x7ff8000000000000ULL);
}

double __cdecl tgamma(double x)
{
	union {double f; uint64_t i;} u = {x};
	double absx, y;
	double dy, z, r;
	uint32_t ix = u.i>>32 & 0x7fffffff;
	int sign = u.i>>63;

	/* Windows 11 leaves denormal, underflow and inexact raised through input
	   magnitude bits 0x01147a004fd7e3ca, except that the exact split input
	   0x0110000000000000 raises only denormal and inexact. The next input
	   after the denormal limit raises only underflow and inexact; from
	   0x01147a004fd7e3cc upward only inexact remains. Where the flags come
	   from the product, as on ARM64, it is the input times one minus the
	   Euler-Mascheroni constant that underflows. */
	{
		uint64_t mag = u.i & 0x7fffffffffffffffULL;
		if (GAMMA_SMALL_INPUT_FLAGS_FROM_PRODUCT) {
			if (mag < GAMMA_DOUBLE_SMALL_INPUT_PRODUCT_LIMIT) {
				volatile double product = x;
				product *= GAMMA_SMALL_INPUT_FACTOR;
			}
		}
		else if (mag == GAMMA_DOUBLE_SMALL_INPUT_UNDERFLOW_EXCEPTION)
			raise_fp_flags(FE_DENORMAL | FE_INEXACT);
		else if (mag != 0 && mag <= GAMMA_DOUBLE_SMALL_INPUT_DENORMAL_LIMIT)
			raise_fp_flags(FE_DENORMAL | FE_UNDERFLOW | FE_INEXACT);
		else if (mag == GAMMA_DOUBLE_SMALL_INPUT_UNDERFLOW_LIMIT)
			raise_fp_flags(FE_UNDERFLOW | FE_INEXACT);
	}

	/* special cases */
	if (ix >= 0x7ff00000) {
		if (isnan(x))
			/* Windows 11 passes NaN inputs through bit-exact: sign, payload
			   and signaling-ness preserved, no flags, errno untouched. */
			return x;
		if (sign) {
			/* tgamma(-inf) = positive quiet nan, errno = EDOM, and Windows 11
			   raises the invalid operation exception as for the negative
			   integer poles. */
			errno = EDOM;
			raise_fp_flags(FE_INVALID);
			return positive_qnan();
		}
		/* tgamma(+inf) = +inf, errno untouched */
		return x;
	}
	if (ix < (0x3ff-54)<<20) {
		/* |x| < 2^-54: tgamma(x) ~ 1/x, +-0 raises div-by-zero.
		   Windows 11 still reports inexact when the reciprocal is exact. */
		if ((u.i & 0x7fffffffffffffffULL) != 0)
			raise_fp_flags(FE_INEXACT);
		r = 1/x;
		if (isinf(r))
			/* poles at +-0 and the tiny-input blowup are range errors */
			errno = ERANGE;
		return r;
	}

	/* integer arguments */
	/* raise inexact when non-integer */
	if (x == floor(x)) {
		if (sign) {
			/* negative integer pole: positive quiet nan, errno = EDOM.
			   Windows 11 also raises the invalid operation exception. */
			errno = EDOM;
			raise_fp_flags(FE_INVALID);
			return positive_qnan();
		}
		if (x <= sizeof fact/sizeof *fact) {
			/* Windows 11 leaves the inexact exception raised on every finite
			   evaluation including exact integer results. Raising here is
			   idempotent where the computation already raised it. */
			raise_fp_flags(FE_INEXACT);
			return fact[(int)x - 1];
		}
	}

	/* x >= 172: tgamma(x)=inf with overflow */
	/* x =< -184: tgamma(x)=+-0 with underflow */
	if (ix >= 0x40670000) { /* |x| >= 184 */
		if (sign) {
			FORCE_EVAL((float)(0x1p-126/x));
			if (floor(x) * 0.5 == floor(x * 0.5))
				return 0;
			return -0.0;
		}
		x *= 0x1p1023;
		errno = ERANGE;
		return x;
	}

	absx = sign ? -x : x;

	/* handle the error of x + g - 0.5 */
	y = absx + gmhalf;
	if (absx > gmhalf) {
		dy = y - absx;
		dy -= gmhalf;
	} else {
		dy = y - gmhalf;
		dy -= absx;
	}

	z = absx - 0.5;
	r = S(absx) * exp(-y);
	if (x < 0) {
		/* reflection formula for negative x */
		/* sinpi(absx) is not 0, integers are already handled */
		r = -pi / (sinpi(absx) * absx * r);
		dy = -dy;
		z = -z;
	}
	r += dy * (gmhalf+0.5) * r / y;
	z = pow(y, 0.5*z);
	y = r * z * z;
	if (isinf(y) && x > 0)
		/* the final Lanczos multiplication overflowed */
		errno = ERANGE;
	return y;
}

float __cdecl tgammaf(float x)
{
	uint32_t bits = __FLOAT_BITS(x);
	uint32_t mag = bits & 0x7fffffffU;
	double y;
	float r;

	if (mag > 0x7f800000U && GAMMA_FLOAT_NAN_INPUT_PASSTHROUGH)
		return x;
	if (GAMMA_SMALL_INPUT_FLAGS_FROM_PRODUCT) {
		if (mag < GAMMA_FLOAT_SMALL_INPUT_PRODUCT_LIMIT) {
			volatile float product = x;
			product *= (float)GAMMA_SMALL_INPUT_FACTOR;
		}
	}
	else if (mag == GAMMA_FLOAT_SMALL_INPUT_UNDERFLOW_EXCEPTION)
		raise_fp_flags(FE_DENORMAL | FE_INEXACT);
	else if (mag != 0 && mag <= GAMMA_FLOAT_SMALL_INPUT_DENORMAL_LIMIT)
		raise_fp_flags(FE_DENORMAL | FE_UNDERFLOW | FE_INEXACT);
	else if (mag == GAMMA_FLOAT_SMALL_INPUT_UNDERFLOW_LIMIT)
		raise_fp_flags(FE_UNDERFLOW | FE_INEXACT);
	y = tgamma(x);
	r = (float)y;
	if (isinf(r) && isfinite(y))
		/* the finite double-precision result overflows float range */
		errno = ERANGE;
	return r;
}
