/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Select raw interrupt-mask operations for the private typed boundary
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

#if defined(_M_ALPHA64)
#include <internal/alpha/interrupt.h>
#include <internal/alpha/interrupt-control.h>

FORCEINLINE ULONG_PTR KxSaveInterruptMask(VOID)
{
    ULONG_PTR Token;
    NTSTATUS Status = KiAlphaBeginInterruptScope(&Token);
    if (!NT_SUCCESS(Status)) KiAlphaInterruptControlFailure(Status);
    return Token;
}

FORCEINLINE VOID KxRestoreInterruptMask(ULONG_PTR Mask)
{
    NTSTATUS Status = KiAlphaEndInterruptScope(Mask);
    if (!NT_SUCCESS(Status)) KiAlphaInterruptControlFailure(Status);
}
#else
FORCEINLINE ULONG_PTR KxSaveInterruptMask(VOID)
{
    return KeDisableInterrupts();
}

FORCEINLINE VOID KxRestoreInterruptMask(ULONG_PTR Mask)
{
    KeRestoreInterrupts((BOOLEAN)Mask);
}
#endif
