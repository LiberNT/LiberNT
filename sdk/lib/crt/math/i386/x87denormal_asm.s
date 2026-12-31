/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 denormal-input status for the 32-bit CRT math library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>

PUBLIC _crt_raise_x87_denormal

/* FUNCTIONS ***************************************************************/
.code

_crt_raise_x87_denormal:
    fld     qword ptr [esp+4]
    fstp    st(0)
    ret

END
