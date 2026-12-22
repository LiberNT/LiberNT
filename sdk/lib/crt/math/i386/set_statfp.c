/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     32-bit _set_statfp raising the x87 status word as well
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <stdint.h>
#include <xmmintrin.h>

void __cdecl x87_or_status(unsigned int Bits);

void _set_statfp(uintptr_t mask)
{
    unsigned int csr = _mm_getcsr();
    _mm_setcsr(((unsigned int)mask & _MM_EXCEPT_MASK) | csr);
    x87_or_status((unsigned int)mask & 0x3f);
}
