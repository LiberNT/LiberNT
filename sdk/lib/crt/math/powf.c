/**
 * This file has no copyright assigned and is placed in the Public Domain.
 * This file is part of the w64 mingw-runtime package.
 * No warranty is given; refer to the file DISCLAIMER.PD within this package.
 */

#if defined(_MSC_VER) && (defined(_M_ARM) || defined(_M_AMD64))
#pragma warning(suppress:4164) /* intrinsic not declared */
#pragma function(powf)
#endif /* _MSC_VER */

#include <string.h>

double __cdecl pow(double x, double y);

float powf(float x, float y)
{
    union { float f; unsigned int ui; } ux, uy;

    /* The operands are read as bits: loading a signaling NaN would quiet it and raise the invalid exception */
    memcpy(&ux.ui, &x, sizeof(ux.ui));
    memcpy(&uy.ui, &y, sizeof(uy.ui));

    if ((ux.ui & 0x7fc00000u) == 0x7f800000u && (ux.ui & 0x003fffffu) != 0)
    {
        ux.ui |= 0x00400000u;
        return ux.f;
    }

    /* powf(x, +-0) and powf(1, y) are exactly one even for quiet NaN inputs. */
    if ((uy.ui & 0x7fffffffu) == 0 || ux.ui == 0x3f800000u)
        return 1.0f;

    if ((ux.ui & 0x7fffffffu) > 0x7f800000u)
    {
        ux.ui |= 0x00400000u;
        return ux.f;
    }
    if ((uy.ui & 0x7fffffffu) > 0x7f800000u)
    {
        uy.ui |= 0x00400000u;
        return uy.f;
    }

    return (float)pow((double)x, (double)y);
}
