/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Single-precision IEEE remainder
 */
#include <math.h>
#include <stdint.h>
#include "libm_sse2/libm.h"
#include "libm_sse2/libm_util.h"
#define USE_HANDLE_ERROR
#include "libm_sse2/libm_inlines.h"
#undef USE_HANDLE_ERROR

float __cdecl remainderf(float x, float y)
{
    union { float f; uint32_t i; } ux = {x}, uy = {y};
    uint32_t ax = ux.i & UINT32_C(0x7fffffff);
    uint32_t ay = uy.i & UINT32_C(0x7fffffff);

    if (!ay || ax >= UINT32_C(0x7f800000) || ay > UINT32_C(0x7f800000))
    {
        if (ax <= UINT32_C(0x7f800000) && ay <= UINT32_C(0x7f800000))
            return _handle_errorf("remainderf", OP_REM, REMAINDERF_DOMAIN_NAN,
                                _DOMAIN, AMD_F_INVALID, EDOM, x, y, 2);
        return (x * y) / (x * y);
    }

    /* Every binary32 operand and its exact remainder fit in binary64.
     * The shared implementation preserves quotient parity at half-way ties
     * and the sign of zero, without overflowing x/y. */
    return (float)remainder((double)x, (double)y);
}
