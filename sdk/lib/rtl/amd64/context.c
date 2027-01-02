/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register contexts of x64 threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define INTERRUPTS_ENABLED 0x200

#define NONVOLATILE_REGISTER_MASK 0xF0C8 /* rbx, rsi, rdi, r12 to r15; rbp is in the trap frame */
#define FIRST_NONVOLATILE_VECTOR 6
#define REGISTER_COUNT 16

/* THREAD START ***************************************************************/

/* The registers that say nothing get fixed values. The segments and rdx stay as they were. */
VOID
NTAPI
RtlInitializeContext(
    _In_ HANDLE ProcessHandle,
    _Out_ PCONTEXT ThreadContext,
    _In_opt_ PVOID ThreadStartParam,
    _In_ PTHREAD_START_ROUTINE ThreadStartAddress,
    _In_ PINITIAL_TEB StackBase)
{
    UNREFERENCED_PARAMETER(ProcessHandle);

    ASSERT(((ULONG64)StackBase & 15) == 0);

    ThreadContext->ContextFlags = CONTEXT_FULL;
    ThreadContext->EFlags = INTERRUPTS_ENABLED;
    ThreadContext->Rip = (ULONG64)ThreadStartAddress;
    ThreadContext->Rsp = (ULONG64)StackBase;
    ThreadContext->Rax = 0;
    ThreadContext->Rcx = (ULONG64)ThreadStartParam;
    ThreadContext->Rbx = 1;
    ThreadContext->Rbp = 0;
    ThreadContext->Rsi = 4;
    ThreadContext->Rdi = 5;
    ThreadContext->R8 = 8;
    ThreadContext->R9 = 0xF0E0D0C0A0908070ULL;
    ThreadContext->R10 = 10;
    ThreadContext->R11 = 11;
    ThreadContext->R12 = 12;
    ThreadContext->R13 = 13;
    ThreadContext->R14 = 14;
    ThreadContext->R15 = 15;

    RtlZeroMemory(&ThreadContext->FltSave, sizeof(ThreadContext->FltSave));
    ThreadContext->FltSave.ControlWord = INITIAL_FPCSR;
    ThreadContext->FltSave.MxCsr = INITIAL_MXCSR;
    ThreadContext->MxCsr = INITIAL_MXCSR;
}

/* REGISTERS THAT A CALLER LEFT ON THE STACK **********************************/

/*
 * Unwinds up to and including the first frame at or above TargetFrame: the first
 * frame of a thread is higher than the one of a system call. Pointers receives
 * where each register was saved last.
 */
static
VOID
RtlpUnwindToFrame(
    _Inout_ PCONTEXT Context,
    _In_ ULONG64 TargetFrame,
    _Out_ PKNONVOLATILE_CONTEXT_POINTERS Pointers)
{
    PRUNTIME_FUNCTION Entry;
    ULONG64 ImageBase, EstablisherFrame, Previous;
    PVOID HandlerData;

    RtlZeroMemory(Pointers, sizeof(*Pointers));
    do
    {
        ImageBase = 0;
        Previous = Context->Rsp;
        Entry = RtlLookupFunctionEntry(Context->Rip, &ImageBase, NULL);
        if (Entry == NULL)
        {
            EstablisherFrame = Context->Rsp;
            Context->Rip = *(PULONG64)Context->Rsp;
            Context->Rsp += sizeof(ULONG64);
        }
        else
        {
            RtlVirtualUnwind(UNW_FLAG_NHANDLER,
                             ImageBase,
                             Context->Rip,
                             Entry,
                             Context,
                             &HandlerData,
                             &EstablisherFrame,
                             Pointers);
        }
        ASSERT(EstablisherFrame >= TargetFrame || Context->Rsp > Previous);
    } while (EstablisherFrame < TargetFrame);
}

VOID
RtlGetUnwindContext(
    _Inout_ PCONTEXT Context,
    _In_ DWORD64 TargetFrame)
{
    KNONVOLATILE_CONTEXT_POINTERS Pointers;
    CONTEXT Unwound;
    ULONG Index;

    RtlCaptureContext(&Unwound);
    RtlpUnwindToFrame(&Unwound, TargetFrame, &Pointers);

    if (Context->ContextFlags & (CONTEXT_INTEGER & ~CONTEXT_AMD64))
    {
        for (Index = 0; Index < REGISTER_COUNT; Index++)
        {
            if (NONVOLATILE_REGISTER_MASK & (1 << Index))
                (&Context->Rax)[Index] = (&Unwound.Rax)[Index];
        }
    }

    if (Context->ContextFlags & (CONTEXT_FLOATING_POINT & ~CONTEXT_AMD64))
    {
        for (Index = FIRST_NONVOLATILE_VECTOR; Index < REGISTER_COUNT; Index++)
            (&Context->Xmm0)[Index] = (&Unwound.Xmm0)[Index];
    }
}

/* RtlSetUnwindContext saves every nonvolatile register in its own frame first, so each has a place on the stack */
VOID
NTAPI
RtlpSetUnwindContext(
    _In_ PCONTEXT Context,
    _In_ DWORD64 TargetFrame)
{
    KNONVOLATILE_CONTEXT_POINTERS Pointers;
    CONTEXT Unwound;
    ULONG Index;

    RtlCaptureContext(&Unwound);
    RtlpUnwindToFrame(&Unwound, TargetFrame, &Pointers);

    if (Context->ContextFlags & (CONTEXT_INTEGER & ~CONTEXT_AMD64))
    {
        for (Index = 0; Index < REGISTER_COUNT; Index++)
        {
            if (!(NONVOLATILE_REGISTER_MASK & (1 << Index)))
                continue;
            ASSERT(Pointers.IntegerContext[Index] != NULL);
            *Pointers.IntegerContext[Index] = (&Context->Rax)[Index];
        }
    }

    if (Context->ContextFlags & (CONTEXT_FLOATING_POINT & ~CONTEXT_AMD64))
    {
        for (Index = FIRST_NONVOLATILE_VECTOR; Index < REGISTER_COUNT; Index++)
        {
            ASSERT(Pointers.FloatingContext[Index] != NULL);
            *Pointers.FloatingContext[Index] = (&Context->Xmm0)[Index];
        }
    }
}

/* HOOKS **********************************************************************/

NTSTATUS
NTAPI
RtlQueueApcWow64Thread(
    _In_ HANDLE ThreadHandle,
    _In_ PKNORMAL_ROUTINE ApcRoutine,
    _In_opt_ PVOID NormalContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    /* TODO: queue the call of a 32-bit routine */
    UNREFERENCED_PARAMETER(ThreadHandle);
    UNREFERENCED_PARAMETER(ApcRoutine);
    UNREFERENCED_PARAMETER(NormalContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    return STATUS_NOT_IMPLEMENTED;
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
