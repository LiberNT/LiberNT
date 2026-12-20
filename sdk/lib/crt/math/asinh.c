#include "libm.h"

/* asinh(x) = sign(x)*log(|x|+sqrt(x*x+1)) ~= x - x^3/6 + o(x^5) */
double __cdecl asinh(double x)
{
	union {double f; uint64_t i;} u = {.f = x};
	unsigned e = u.i >> 52 & 0x7ff;
	unsigned s = u.i >> 63;

	/* |x| */
	u.i &= (uint64_t)-1/2;
	x = u.f;

	if (e >= 0x3ff + 26) {
		/* |x| >= 0x1p26 or inf or nan */
		x = log(x) + 0.693147180559945309417232121458176568;
	} else if (e >= 0x3ff + 1) {
		/* |x| >= 2 */
		x = log(2*x + 1/(sqrt(x*x+1)+x));
	} else if (e >= 0x3ff - 26) {
		/* |x| >= 0x1p-26, up to 1.6ulp error in [0.125,0.5] */
		x = log1p(x + x*x/(sqrt(x*x+1)+1));
	} else {
		/* |x| < 0x1p-26, raise inexact if x != 0 */
		FORCE_EVAL(x + 0x1p120f);
		if (x != 0 && x < 1.4916681462400413e-154) {
			/* Windows 11 reports underflow as well across the whole
			   tiny-input range: the evaluation produces a subnormal
			   inexact intermediate (the x*x term region) whenever |x|
			   is below the sqrt(DBL_MIN) magnitude. Measured on
			   Windows 11 (x290): contiguous fp=3 for both signs from
			   the least subnormal through 1.492e-154, fp=1 from
			   1.5e-154 upward, both architectures. */
			static volatile double tiny = 2.2250738585072014e-308;
			volatile double sink = tiny * tiny;
			(void)sink;
		}
	}
	return s ? -x : x;
}
