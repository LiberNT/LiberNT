/*
 * PROJECT:     ReactOS CRT
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Implementation of _dpcomp and _fdpcomp.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <string.h>

_Check_return_
int
__cdecl
_dpcomp(_In_ double _X, _In_ double _Y)
{
    union { double Value; unsigned long long Bits; } X, Y;

    /* The operands are read as bits: loading a signaling NaN raises the invalid exception */
    memcpy(&X.Bits, &_X, sizeof(X.Bits));
    memcpy(&Y.Bits, &_Y, sizeof(Y.Bits));
    if ((X.Bits & 0x7fffffffffffffffULL) > 0x7ff0000000000000ULL ||
        (Y.Bits & 0x7fffffffffffffffULL) > 0x7ff0000000000000ULL)
        return 0;

    if (_X == _Y)
        return 2;

    return (_X < _Y) ? 1 : 4;
}

_Check_return_
int
__cdecl
_fdpcomp(_In_ float _X, _In_ float _Y)
{
    union { float Value; unsigned int Bits; } X, Y;

    memcpy(&X.Bits, &_X, sizeof(X.Bits));
    memcpy(&Y.Bits, &_Y, sizeof(Y.Bits));
    if ((X.Bits & 0x7fffffff) > 0x7f800000 || (Y.Bits & 0x7fffffff) > 0x7f800000)
        return 0;

    if (_X == _Y)
        return 2;

    return (_X < _Y) ? 1 : 4;
}
