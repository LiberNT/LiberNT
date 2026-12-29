/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 implementation of _set_statfp for scalar libm
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>

void
_set_statfp(uintptr_t Mask)
{
    uintptr_t Flags;
    uintptr_t Raised = 0;

    if (Mask & 0x0001)
        Raised |= 0x10;
    if (Mask & 0x0004)
        Raised |= 0x08;
    if (Mask & 0x0008)
        Raised |= 0x04;
    if (Mask & 0x0010)
        Raised |= 0x02;
    if (Mask & 0x0020)
        Raised |= 0x01;

    __asm__ __volatile__("movfcsr2gr %0, $fcsr0" : "=r"(Flags));
    Flags |= Raised << 16;
    __asm__ __volatile__("movgr2fcsr $fcsr0, %0" :: "r"(Flags));
}
