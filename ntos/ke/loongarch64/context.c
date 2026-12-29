/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 conversion between CONTEXT and KTRAP_FRAME
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#define KI_LA_FLAGS(Flags) ((Flags) & ~CONTEXT_LOONGARCH64)

VOID
NTAPI
KeContextToTrapFrame(
    _In_ PCONTEXT Context,
    _Inout_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _Inout_ PKTRAP_FRAME TrapFrame,
    _In_ ULONG ContextFlags,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    BOOLEAN Interrupts;
    ULONG Index;

    UNREFERENCED_PARAMETER(ExceptionFrame);

    if (!(ContextFlags & CONTEXT_LOONGARCH64))
        return;
    ContextFlags = KI_LA_FLAGS(ContextFlags);

    Interrupts = KeDisableInterrupts();
    if (ContextFlags & KI_LA_FLAGS(CONTEXT_CONTROL))
    {
        TrapFrame->Era = Context->Pc;
        TrapFrame->Ra = Context->Ra;
        TrapFrame->Sp = Context->Sp;
        TrapFrame->Fp = Context->Fp;
    }
    if (ContextFlags & KI_LA_FLAGS(CONTEXT_INTEGER))
    {
        TrapFrame->Tp = Context->Tp;
        RtlCopyMemory(&TrapFrame->A0, &Context->A0, FIELD_OFFSET(CONTEXT, Fp) - FIELD_OFFSET(CONTEXT, A0));
        RtlCopyMemory(&TrapFrame->S0, &Context->S0, FIELD_OFFSET(CONTEXT, Pc) - FIELD_OFFSET(CONTEXT, S0));
    }
    if (ContextFlags & KI_LA_FLAGS(CONTEXT_FLOATING_POINT))
    {
        for (Index = 0; Index < RTL_NUMBER_OF(TrapFrame->F); ++Index)
            TrapFrame->F[Index] = Context->F[Index];
        TrapFrame->Fcc = Context->Fcc;
        TrapFrame->Fcsr = Context->Fcsr;
    }

    if ((PreviousMode == UserMode) || KiUserTrap(TrapFrame))
        TrapFrame->Prmd = KI_LA_PRMD_PIE | KI_LA_PRMD_PPLV;
    KeRestoreInterrupts(Interrupts);
}

VOID
NTAPI
KeTrapFrameToContext(
    _In_ PKTRAP_FRAME TrapFrame,
    _In_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _Inout_ PCONTEXT Context)
{
    ULONG ContextFlags = KI_LA_FLAGS(Context->ContextFlags);
    BOOLEAN Interrupts;
    ULONG Index;

    UNREFERENCED_PARAMETER(ExceptionFrame);

    Interrupts = KeDisableInterrupts();
    if (ContextFlags & KI_LA_FLAGS(CONTEXT_CONTROL))
    {
        Context->Pc = TrapFrame->Era;
        Context->Ra = TrapFrame->Ra;
        Context->Sp = TrapFrame->Sp;
        Context->Fp = TrapFrame->Fp;
    }
    if (ContextFlags & KI_LA_FLAGS(CONTEXT_INTEGER))
    {
        Context->R0 = 0;
        Context->Tp = TrapFrame->Tp;
        RtlCopyMemory(&Context->A0, &TrapFrame->A0, FIELD_OFFSET(CONTEXT, Fp) - FIELD_OFFSET(CONTEXT, A0));
        RtlCopyMemory(&Context->S0, &TrapFrame->S0, FIELD_OFFSET(CONTEXT, Pc) - FIELD_OFFSET(CONTEXT, S0));
    }
    if (ContextFlags & KI_LA_FLAGS(CONTEXT_FLOATING_POINT))
    {
        for (Index = 0; Index < RTL_NUMBER_OF(TrapFrame->F); ++Index)
            Context->F[Index] = TrapFrame->F[Index];
        Context->Fcc = TrapFrame->Fcc;
        Context->Fcsr = TrapFrame->Fcsr;
    }
    KeRestoreInterrupts(Interrupts);
}

VOID
NTAPI
KiInitializeWow64ThreadContext(
    _Inout_ PCONTEXT Context,
    _In_ ULONG Eip,
    _In_ ULONG Eax,
    _In_ ULONG_PTR CpuArea)
{
    UNREFERENCED_PARAMETER(Eax);

    Context->Pc = Eip;
    Context->Sp = CpuArea & ~15ULL;
}
