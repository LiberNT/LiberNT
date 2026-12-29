/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 kernel stack limits and trap frames for RTL frame walks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include <loongarch64/except.h>

VOID
NTAPI
RtlpLaGetStackLimits(_Out_ PULONG_PTR Low, _Out_ PULONG_PTR High)
{
    PKTHREAD Thread = KeGetCurrentThread();

    if (KeGetCurrentIrql() >= DISPATCH_LEVEL || !Thread)
    {
        *Low = 0;
        *High = MAXULONG_PTR;
        return;
    }
    *Low = Thread->StackLimit;
    *High = (ULONG_PTR)Thread->StackBase;
}

NTSTATUS
NTAPI
RtlpLaUnwindSpecialFrame(
    _In_ ULONG_PTR ControlPc,
    _In_ ULONG_PTR Low,
    _In_ ULONG_PTR High,
    _Inout_ PCONTEXT Context)
{
    PKTRAP_FRAME TrapFrame = (PKTRAP_FRAME)Context->Sp;

    if (ControlPc < (ULONG_PTR)KiLaTrapEntry || ControlPc >= (ULONG_PTR)KiLaExitToTrapFrame)
        return STATUS_NOT_FOUND;
    if ((Context->Sp & 15) || (Context->Sp < Low) || (Context->Sp > High) ||
        (High - Context->Sp < sizeof(KTRAP_FRAME)))
    {
        return STATUS_BAD_STACK;
    }

    Context->ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    KeTrapFrameToContext(TrapFrame, NULL, Context);
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
KiUnwindFrame(_Inout_ PCONTEXT Context, _In_ BOOLEAN CallerFrame)
{
    ULONG_PTR Low = Context->Sp, High;
    ULONG_PTR OldSp = Context->Sp;

    High = (Low > MAXULONG_PTR - KERNEL_LARGE_STACK_SIZE) ? MAXULONG_PTR : Low + KERNEL_LARGE_STACK_SIZE;
    if (!CallerFrame)
        Context->ContextFlags &= ~CONTEXT_UNWOUND_TO_CALL;
    if (!RtlpLaStepFrame(Context, NULL, &Low, &High) || (Context->Sp < OldSp))
        return FALSE;
    return (Context->Pc != 0) && (Context->Pc >= (ULONG64)(ULONG_PTR)MmSystemRangeStart);
}
