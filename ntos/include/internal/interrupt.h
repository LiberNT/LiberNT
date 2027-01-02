/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Carry private saved interrupt state without Boolean truncation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

typedef struct _KI_INTERRUPT_STATE
{
    ULONG_PTR Mask;
} KI_INTERRUPT_STATE;

#define KI_INTERRUPT_STATE_NONE ((ULONG_PTR)-1)

#ifdef __cplusplus
extern "C" {
#endif

#include "arch/interrupt.h"

FORCEINLINE KI_INTERRUPT_STATE KiNoInterruptState(VOID)
{
    KI_INTERRUPT_STATE State = {KI_INTERRUPT_STATE_NONE};
    return State;
}

FORCEINLINE KI_INTERRUPT_STATE KiSaveAndDisableInterrupts(VOID)
{
    KI_INTERRUPT_STATE State;
    State.Mask = KxSaveInterruptMask();
    return State;
}

FORCEINLINE VOID KiRestoreInterrupts(KI_INTERRUPT_STATE State)
{
    if (State.Mask != KI_INTERRUPT_STATE_NONE) KxRestoreInterruptMask(State.Mask);
}

#ifdef __cplusplus
}
#endif
