/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     32-bit _set_statfp raising the x87 status word as well
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * The amd64 implementation writes only the SSE MXCSR. On i386 the CRT
 * reports floating-point status through the x87 status word
 * (sdk/lib/crt/float/i386/statfp.c), matching the x87-based 32-bit
 * Windows ucrtbase, so a raise that lands only in MXCSR is invisible to
 * _statusfp. Raise the exception bits in both status words: MXCSR for
 * the SSE2-evaluated composition and the x87 status word for the
 * reported state. The exception bit positions 0-5 are identical in the
 * x87 status word and MXCSR.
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
