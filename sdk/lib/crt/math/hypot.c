/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Portable implementation of _hypot()
 * COPYRIGHT:   Imported from musl libc
 *              https://git.musl-libc.org/cgit/musl/tree/src/math/hypot.c
 *              See https://git.musl-libc.org/cgit/musl/tree/COPYRIGHT
 */

#include <precomp.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdint.h>

double __cdecl __acrt_report_math_error(int type, char const* name, double arg1, double arg2, double retval, int error);

#if (_MSC_VER >= 1920)
#pragma function(_hypot)
#endif

double
_hypot(double x, double y)
{
    union { double f; uint64_t i; } ux = { x }, uy = { y }, ut;
    int ex, ey;
    double_t z;
    double result, argx = x, argy = y;

    ux.i &= -1ULL >> 1;
    uy.i &= -1ULL >> 1;
    if (ux.i < uy.i) {
        ut = ux;
        ux = uy;
        uy = ut;
    }

    ex = ux.i >> 52;
    ey = uy.i >> 52;
    x = ux.f;
    y = uy.f;
    if (ey == 0x7ff)
        return y;
    if (ex == 0x7ff || uy.i == 0)
        return x;
    if (ex - ey > 64)
        return x + y;

    z = y / x;
    result = x * sqrt(z * z + 1.0);
    if (isinf(result))
        return __acrt_report_math_error(_OVERFLOW, "_hypot", argx, argy, result, ERANGE);
    return result;
}
