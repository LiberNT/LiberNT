/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     LoongArch64 exception dispatch and frame-chain walk
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <rtl.h>

/*
 * The whole tree is compiled with -fno-omit-frame-pointer, and this port's
 * stack machinery depends on the psABI frame record: [fp-8] holds the
 * caller's $ra and [fp-16] the caller's $fp (see KiLa64PrepareKernelStack in
 * ntos/ke/loongarch64/stack.c). Walking that record gives the return
 * addresses of the callers that still have a frame on this stack.
 */
ULONG
NTAPI
RtlWalkFrameChain(
    _Out_writes_to_(Count, return) PVOID *Callers,
    _In_ ULONG Count,
    _In_ ULONG Flags)
{
    ULONG_PTR FramePointer, Low, High, ReturnAddress, CallerFrame;
    ULONG Captured = 0, Skip = Flags >> 8;

    /* Bit zero requests a kernel-to-user stack transition, which needs the
     * trap frame rather than this stack's records. */
    if (!Callers || !Count || (Flags & 0xff))
        return 0;

    RtlpGetStackLimits(&Low, &High);

    __asm__ __volatile__("move %0, $fp" : "=r"(FramePointer));

    while (Captured < Count)
    {
        if (!FramePointer ||
            (FramePointer < Low + 2 * sizeof(ULONG_PTR)) ||
            (FramePointer > High - sizeof(ULONG_PTR)))
        {
            break;
        }

        ReturnAddress = ((PULONG_PTR)FramePointer)[-1];
        CallerFrame = ((PULONG_PTR)FramePointer)[-2];
        if (ReturnAddress == 0)
            break;

        if (Skip)
        {
            --Skip;
        }
        else
        {
            Callers[Captured++] = (PVOID)ReturnAddress;
        }

        /* The chain only ever moves towards the stack base. */
        if (CallerFrame <= FramePointer)
            break;
        FramePointer = CallerFrame;
    }

    return Captured;
}

DECLSPEC_NORETURN
VOID
NTAPI
RtlpRaiseFromContext(PEXCEPTION_RECORD Record, PCONTEXT Context)
{
    BOOLEAN FirstChance = RtlpCheckForActiveDebugger();
    NTSTATUS Status;

    Record->ExceptionAddress = (PVOID)Context->Pc;
    Record->ExceptionFlags |= EXCEPTION_SOFTWARE_ORIGINATE;
    Context->ContextFlags |= CONTEXT_UNWOUND_TO_CALL;
    if (!FirstChance && RtlDispatchException(Record, Context))
        Status = ZwContinue(Context, FALSE);
    else
        Status = ZwRaiseException(Record, Context, FirstChance);
    RtlRaiseStatus(Status);
}

/* NTDLL supplies the user dispatcher; the kernel never follows a TEB chain. */
__attribute__((weak))
BOOLEAN
NTAPI
RtlDispatchException(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT ContextRecord)
{
    UNREFERENCED_PARAMETER(ExceptionRecord);
    UNREFERENCED_PARAMETER(ContextRecord);

    return FALSE;
}

BOOLEAN
NTAPI
RtlpGetCurrentProcessorNumberFast(
    _Out_ PPROCESSOR_NUMBER ProcessorNumber)
{
    UNREFERENCED_PARAMETER(ProcessorNumber);
    return FALSE;
}

BOOLEAN
NTAPI
RtlpIsProcessorFeaturePresentArch(
    _In_ ULONG ProcessorFeature,
    _Out_ PBOOLEAN Present)
{
    UNREFERENCED_PARAMETER(ProcessorFeature);
    UNREFERENCED_PARAMETER(Present);
    return FALSE;
}

VOID
NTAPI
RtlGetCallersAddress(
    _Out_ PVOID *CallersAddress,
    _Out_ PVOID *CallersCaller)
{
    PVOID Frames[2] = {NULL, NULL};

    RtlWalkFrameChain(Frames, RTL_NUMBER_OF(Frames), 2 << 8);
    *CallersAddress = Frames[0];
    *CallersCaller = Frames[1];
}
