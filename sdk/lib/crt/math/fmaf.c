/* origin: FreeBSD /usr/src/lib/msun/src/s_fmaf.c */
/*-
 * Copyright (c) 2005-2011 David Schultz <das@FreeBSD.ORG>
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

#include <errno.h>
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include "libm.h"

/*
 * Fused multiply-add: Compute x * y + z with a single rounding error.
 *
 * A double has more than twice as much precision than a float, so
 * direct double-precision arithmetic suffices, except where double
 * rounding occurs.
 */
#ifdef _MSC_VER
#pragma function(fmaf)
#endif
#ifndef FMA_USE_RUNTIME_FMA3_PRECEDENCE
#define FMA_USE_RUNTIME_FMA3_PRECEDENCE 0
#endif
#ifndef FMA_USE_FMA3_HARDWARE_STATE
#define FMA_USE_FMA3_HARDWARE_STATE 0
#endif
#ifndef FMA_HARDWARE_ABSENT_NAN_UNQUIETED
#define FMA_HARDWARE_ABSENT_NAN_UNQUIETED 0
#endif
#if FMA_USE_RUNTIME_FMA3_PRECEDENCE
extern int __use_fma3_lib;
static inline int fmaf_second_quiet_nan_precedence(void)
{
	return __use_fma3_lib != 0;
}
#else
static inline int fmaf_second_quiet_nan_precedence(void)
{
	return 0;
}
#endif
#if !FMA_USE_RUNTIME_FMA3_PRECEDENCE && FMA_USE_FMA3_HARDWARE_STATE
extern int __fma3_is_available;
static inline int fma_hardware_fma3_absent(void)
{
	return __fma3_is_available == 0;
}
#elif !FMA_USE_RUNTIME_FMA3_PRECEDENCE
static inline int fma_hardware_fma3_absent(void)
{
	return 0;
}
#endif
#if FMA_USE_RUNTIME_FMA3_PRECEDENCE
static inline int fma_fma3_fallback(void)
{
	return __use_fma3_lib == 0;
}
#else
static inline int fma_fma3_fallback(void)
{
	return fma_hardware_fma3_absent();
}
#endif

static inline int fmaf_nan(float x)
{
	uint32_t u = __FLOAT_BITS(x);
	return (u & 0x7f800000U) == 0x7f800000U &&
		(u & 0x007fffffU) != 0;
}

static inline int fmaf_quiet_nan(float x)
{
	uint32_t u = __FLOAT_BITS(x);
	return fmaf_nan(x) && (u & 0x00400000U) != 0;
}

static inline int fmaf_signaling_nan(float x)
{
	uint32_t u = __FLOAT_BITS(x);
	return (u & 0x7f800000U) == 0x7f800000U &&
		(u & 0x007fffffU) != 0 &&
		(u & 0x00400000U) == 0;
}

float __cdecl fmaf(float x, float y, float z)
{
	double xy, result;
	union {double f; uint64_t i;} u;
	int e;

#if FMA_HARDWARE_ABSENT_NAN_UNQUIETED
	if (fma_fma3_fallback()) {
		if (fmaf_nan(x))
			return x;
		if (fmaf_nan(y))
			return y;
		if (fmaf_nan(z))
			return z;
	}
#endif
	if (fmaf_quiet_nan(x) && fmaf_quiet_nan(y)) {
		if (fmaf_signaling_nan(z))
			fp_force_evalf(z + 0.0f);
		return fmaf_second_quiet_nan_precedence() ? y : x;
	}
	if (fmaf_quiet_nan(z) && !fmaf_signaling_nan(x) && !fmaf_signaling_nan(y) &&
		((isinf(x) && y == 0.0f) || (x == 0.0f && isinf(y))))
		return z;
	xy = (double)x * y;
	if (isnan(xy)) {
		/* A NaN multiplicand already chose xy; do not let z replace it. */
		if (isnan(x) || isnan(y)) {
			if (fmaf_signaling_nan(z))
				fp_force_evalf(z + 0.0f);
			return xy;
		}
		/* Windows propagates z's NaN over the invalid product's NaN on every
		 * architecture; select it explicitly rather than depending on the
		 * compiled operand order of xy+z. */
		if (isnan(z))
			return z + 0.0f;
		if (fma_fma3_fallback()) {
			fp_force_eval(xy);
			errno = EDOM;
			return __FLOAT_FROM_BITS(0x7fc00000U);
		}
	}
	result = xy + z;
	if (fma_fma3_fallback() && isinf(xy) && isinf(z) &&
		signbit(xy) != signbit(z)) {
		fp_force_eval(result);
		errno = EDOM;
		return __FLOAT_FROM_BITS(0x7fc00000U);
	}
	u.f = result;
	e = u.i>>52 & 0x7ff;
	/* Common case: The double precision result is fine. */
	if ((u.i & 0x1fffffff) != 0x10000000 || /* not a halfway case */
		e == 0x7ff ||                   /* NaN */
		(result - xy == z && result - z == xy) || /* exact */
		fegetround() != FE_TONEAREST)       /* not round-to-nearest */
	{
		/*
		underflow may not be raised correctly, example:
		fmaf(0x1p-120f, 0x1p-120f, 0x1p-149f)
		*/
		if (e < 0x3ff-126 && e >= 0x3ff-149 && fetestexcept(FE_INEXACT)) {
			fp_barrierf((float)u.f * (float)u.f);
		}
		z = result;
		return z;
	}

	/*
	 * If result is inexact, and exactly halfway between two float values,
	 * we need to adjust the low-order bit in the direction of the error.
	 */
	double err;
	int neg = u.i >> 63;
	if (neg == (z > xy))
		err = xy - result + z;
	else
		err = z - result + xy;
	if (neg == (err < 0))
		u.i++;
	else
		u.i--;
	z = u.f;
	return z;
}
