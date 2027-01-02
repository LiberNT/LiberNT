/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Accumulate scalar libm status flags in the Alpha FPCR
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <stdint.h>

void _set_statfp(uintptr_t Mask)
{
    union { uint64_t Bits; double Register; } State;
    uint64_t Raised = 0;
    if (Mask & 0x01) Raised |= UINT64_C(1) << 52;
    if (Mask & 0x04) Raised |= UINT64_C(1) << 53;
    if (Mask & 0x08) Raised |= UINT64_C(1) << 54;
    if (Mask & 0x10) Raised |= UINT64_C(1) << 55;
    if (Mask & 0x20) Raised |= UINT64_C(1) << 56;
    __asm__ __volatile__("excb\n\tmf_fpcr %0\n\texcb" : "=f"(State.Register) : : "memory");
    State.Bits |= Raised;
    __asm__ __volatile__("excb\n\tmt_fpcr %0\n\texcb" : : "f"(State.Register) : "memory");
}
