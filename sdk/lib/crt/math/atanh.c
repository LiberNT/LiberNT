#include "libm.h"

/* atanh(x) = log((1+x)/(1-x))/2 = log1p(2x/(1-x))/2 ~= x + x^3/3 + o(x^5) */
double __cdecl atanh(double x)
{
	union {double f; uint64_t i;} u = {.f = x};
	unsigned e = u.i >> 52 & 0x7ff;
	unsigned s = u.i >> 63;
	double_t y;

	/* |x| */
	u.i &= (uint64_t)-1/2;
	y = u.f;

	if (u.i > 0x7ff0000000000000ULL)
		return x;
	if (y > 1)
	{
		errno = EDOM;
		return fabs((x-x)/0.0);
	}
	if (y == 1)
	{
		errno = ERANGE;
		return x/0.0;
	}

	if (e < 0x3ff - 1) {
		if (e < 0x3ff - 32) {
			fp_barrier(y + 0x1p120f);
			/* Windows 11 reports only the inexact exception for tiny
			   inputs, subnormal ones included — no underflow. Measured
			   on Windows 11 (frontierprobe x284, both architectures). */
		} else {
			/* |x| < 0.5, up to 1.7ulp error */
			y = 0.5*log1p(2*y + 2*y*y/(1-y));
		}
	} else {
		/* avoid overflow */
		y = 0.5*log1p(2*(y/(1-y)));
		if (isinf(y)) errno = ERANGE;
	}
	return s ? -y : y;
}
