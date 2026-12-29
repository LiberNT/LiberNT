/*
 * PROJECT:     LiberNT MSVCRT
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 floating-point control and status words
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include "include/float.h"
#include "windef.h"
#include "winbase.h"
#include "msvcrt.h"

#define LA_FCSR_ENABLES_MASK 0x0000001f
#define LA_FCSR_RM_SHIFT     8
#define LA_FCSR_RM_MASK      (3 << LA_FCSR_RM_SHIFT)
#define LA_FCSR_RM_RNE       0
#define LA_FCSR_RM_RZ        1
#define LA_FCSR_RM_RP        2
#define LA_FCSR_RM_RM        3
#define LA_FCSR_FLAG_I       0x00010000
#define LA_FCSR_FLAG_U       0x00020000
#define LA_FCSR_FLAG_O       0x00040000
#define LA_FCSR_FLAG_Z       0x00080000
#define LA_FCSR_FLAG_V       0x00100000
#define LA_FCSR_FLAGS_MASK   0x001f0000

void msvcrt_arch_setfp(unsigned int *cw, unsigned int cw_mask, unsigned int *sw, unsigned int sw_mask)
{
    unsigned int old_fcsr, fcsr, flags;

    fcsr = __builtin_loongarch_movfcsr2gr(0);
    old_fcsr = fcsr;

    cw_mask &= _MCW_EM | _MCW_RC;
    sw_mask &= _MCW_EM;

    if (sw)
    {
        flags = 0;
        if (fcsr & LA_FCSR_FLAG_V) flags |= _SW_INVALID;
        if (fcsr & LA_FCSR_FLAG_Z) flags |= _SW_ZERODIVIDE;
        if (fcsr & LA_FCSR_FLAG_O) flags |= _SW_OVERFLOW;
        if (fcsr & LA_FCSR_FLAG_U) flags |= _SW_UNDERFLOW;
        if (fcsr & LA_FCSR_FLAG_I) flags |= _SW_INEXACT;

        *sw = (flags & ~sw_mask) | (*sw & sw_mask);
        fcsr &= ~LA_FCSR_FLAGS_MASK;
        if (*sw & _SW_INVALID) fcsr |= LA_FCSR_FLAG_V;
        if (*sw & _SW_ZERODIVIDE) fcsr |= LA_FCSR_FLAG_Z;
        if (*sw & _SW_OVERFLOW) fcsr |= LA_FCSR_FLAG_O;
        if (*sw & _SW_UNDERFLOW) fcsr |= LA_FCSR_FLAG_U;
        if (*sw & _SW_INEXACT) fcsr |= LA_FCSR_FLAG_I;
        *sw = flags;
    }

    if (cw)
    {
        flags = _EM_INVALID | _EM_ZERODIVIDE | _EM_OVERFLOW | _EM_UNDERFLOW | _EM_INEXACT | _EM_DENORMAL;
        switch ((fcsr & LA_FCSR_RM_MASK) >> LA_FCSR_RM_SHIFT)
        {
        case LA_FCSR_RM_RZ: flags |= _RC_CHOP; break;
        case LA_FCSR_RM_RP: flags |= _RC_UP; break;
        case LA_FCSR_RM_RM: flags |= _RC_DOWN; break;
        }

        *cw = (flags & ~cw_mask) | (*cw & cw_mask);
        fcsr &= ~(LA_FCSR_RM_MASK | LA_FCSR_ENABLES_MASK);
        switch (*cw & _MCW_RC)
        {
        case _RC_CHOP: fcsr |= LA_FCSR_RM_RZ << LA_FCSR_RM_SHIFT; break;
        case _RC_UP: fcsr |= LA_FCSR_RM_RP << LA_FCSR_RM_SHIFT; break;
        case _RC_DOWN: fcsr |= LA_FCSR_RM_RM << LA_FCSR_RM_SHIFT; break;
        }
    }

    if (old_fcsr != fcsr)
        __builtin_loongarch_movgr2fcsr(0, fcsr);
}
