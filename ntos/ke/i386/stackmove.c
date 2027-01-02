/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Moving the running i386 thread to a larger kernel stack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* The offsets ke/i386/usermodecall.S saves registers at */
C_ASSERT(FIELD_OFFSET(KCALLOUT_FRAME, Edi) == 12);
C_ASSERT(FIELD_OFFSET(KCALLOUT_FRAME, Esi) == 16);
C_ASSERT(FIELD_OFFSET(KCALLOUT_FRAME, Ebx) == 20);
C_ASSERT(FIELD_OFFSET(KCALLOUT_FRAME, Ebp) == 24);
C_ASSERT(FIELD_OFFSET(KCALLOUT_FRAME, ReturnAddress) == 28);

/*
 * Copies what is in use of the current stack, from StackPointer up to the base,
 * to the new stack, and makes the new one the stack of the thread. Answers how
 * far everything moved, for KeSwitchKernelStack to move its registers by. It
 * leaves interrupts off until that is done: an interrupt in between would find
 * the thread on a stack that is not its own.
 */
LONG_PTR
FASTCALL
KiMoveActiveStack(
    _In_ PVOID StackBase,
    _In_ PVOID StackLimit,
    _In_ PVOID StackPointer)
{
    PKTHREAD Thread = KeGetCurrentThread();
    const LONG_PTR Distance = (LONG_PTR)StackBase - (LONG_PTR)Thread->StackBase;
    const SIZE_T InUse = (ULONG_PTR)Thread->StackBase - (ULONG_PTR)StackPointer;

    ASSERT(InUse <= (ULONG_PTR)StackBase - (ULONG_PTR)StackLimit);

    RtlCopyMemory((PUCHAR)StackPointer + Distance, StackPointer, InUse);
    Thread->TrapFrame = (PKTRAP_FRAME)((ULONG_PTR)Thread->TrapFrame + Distance);

    _disable();

    Thread->InitialStack = StackBase;
    Thread->StackBase = StackBase;
    Thread->StackLimit = (ULONG_PTR)StackLimit;
    Thread->LargeStack = TRUE;
    Ki386AdjustEsp0(Thread->TrapFrame);

    return Distance;
}
