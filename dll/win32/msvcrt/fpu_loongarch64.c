/*
 * PROJECT:     LiberNT MSVCRT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Translate LoongArch FCSR0 and CRT floating-point control words
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include <stdarg.h>
#include "include/float.h"
#include "windef.h"
#include "winbase.h"
#include "msvcrt.h"

#define FCSR_ENABLES 0x1fu
#define FCSR_FLAGS_SHIFT 16

static unsigned int translate_rounding(unsigned int value)
{
    switch (value & _MCW_RC)
    {
        case _RC_DOWN: return _RC_CHOP;
        case _RC_CHOP: return _RC_DOWN;
        default: return value & _MCW_RC;
    }
}

void msvcrt_arch_setfp(unsigned int *cw, unsigned int cw_mask, unsigned int *sw, unsigned int sw_mask)
{
    unsigned int fcsr, original, flags;

    __asm__ volatile("movfcsr2gr %0, $fcsr0" : "=r" (original));
    fcsr = original;
    if (sw)
    {
        sw_mask &= FCSR_ENABLES;
        flags = (original >> FCSR_FLAGS_SHIFT) & FCSR_ENABLES;
        if (sw_mask)
            fcsr = (fcsr & ~(sw_mask << FCSR_FLAGS_SHIFT)) | ((*sw & sw_mask) << FCSR_FLAGS_SHIFT);
        *sw = flags;
    }
    if (cw)
    {
        cw_mask &= FCSR_ENABLES | _MCW_RC;
        flags = (~original & FCSR_ENABLES) | _EM_DENORMAL | translate_rounding(original);
        if (cw_mask)
            flags = (flags & ~cw_mask) | (*cw & cw_mask);
        *cw = flags;
        fcsr = (fcsr & ~(FCSR_ENABLES | _MCW_RC)) | (~flags & FCSR_ENABLES) | translate_rounding(flags);
    }
    if (fcsr != original)
        __asm__ volatile("movgr2fcsr $fcsr0, %0" : : "r" (fcsr));
}
