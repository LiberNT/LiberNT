/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Preserve exact OSF PAL interrupt masks with typed saved state
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

typedef struct _KI_ALPHA_INTERRUPT_STATE
{
    ULONG_PTR Ipl;
} KI_ALPHA_INTERRUPT_STATE;

#ifdef __cplusplus
extern "C" {
#endif

ULONG_PTR NTAPI KiAlphaReadIpl(VOID);
ULONG_PTR NTAPI KiAlphaSaveIpl(VOID);
NTSTATUS NTAPI KiAlphaRestoreIpl(ULONG_PTR Ipl);

FORCEINLINE KI_ALPHA_INTERRUPT_STATE KiAlphaSaveAndDisableInterrupts(VOID)
{
    KI_ALPHA_INTERRUPT_STATE State;
    __asm__ __volatile__("" ::: "memory");
    State.Ipl = KiAlphaSaveIpl();
    __asm__ __volatile__("" ::: "memory");
    return State;
}

FORCEINLINE NTSTATUS KiAlphaRestoreInterrupts(KI_ALPHA_INTERRUPT_STATE State)
{
    NTSTATUS Status;
    __asm__ __volatile__("" ::: "memory");
    Status = KiAlphaRestoreIpl(State.Ipl);
    __asm__ __volatile__("" ::: "memory");
    return Status;
}

#ifdef __cplusplus
}
#endif
