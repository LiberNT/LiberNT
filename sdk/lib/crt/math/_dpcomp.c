/*
 * PROJECT:     ReactOS CRT
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Implementation of _dpcomp and _fdpcomp.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>

_Check_return_
int
__cdecl
_dpcomp(_In_ double _X, _In_ double _Y)
{
    if (isnan(_X) || isnan(_Y))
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
    return _dpcomp(_X, _Y);
}
