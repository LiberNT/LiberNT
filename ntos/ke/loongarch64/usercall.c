/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 user APC frames and user-mode callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

static
BOOLEAN
KiLaUserControlAddress(_In_ ULONG_PTR Address)
{
    return (Address != 0) && (Address < MmUserProbeAddress) && !(Address & 3);
}

static
VOID
KiLaUserTransitionFailure(_Inout_ PKTRAP_FRAME Frame, _In_ NTSTATUS Status)
{
    EXCEPTION_RECORD Record = {0};

    Record.ExceptionCode = Status;
    Record.ExceptionAddress = (PVOID)Frame->Era;
    KiDispatchException(&Record, NULL, Frame, UserMode, TRUE);
}

VOID
NTAPI
KiInitializeUserApc(
    _In_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _Inout_ PKTRAP_FRAME Frame,
    _In_ PKNORMAL_ROUTINE NormalRoutine,
    _In_ PVOID NormalContext,
    _In_ PVOID SystemArgument1,
    _In_ PVOID SystemArgument2)
{
    CONTEXT Context = {0};
    ULONG_PTR Stack;
    NTSTATUS Status;

    ASSERT(KiUserTrap(Frame));
    if (!KiLaUserControlAddress(Frame->Sp & ~15ULL) ||
        (Frame->Sp < MM_ALLOCATION_GRANULARITY + sizeof(Context)) ||
        !KiLaUserControlAddress((ULONG_PTR)NormalRoutine) ||
        !KiLaUserControlAddress((ULONG_PTR)KeUserApcDispatcher))
    {
        KiLaUserTransitionFailure(Frame, STATUS_ACCESS_VIOLATION);
        return;
    }

    Stack = ALIGN_DOWN_BY(Frame->Sp - sizeof(Context), 16);
    Context.ContextFlags = CONTEXT_FULL;
    KeTrapFrameToContext(Frame, ExceptionFrame, &Context);
    Status = KiLaCopyToUser((PVOID)Stack, &Context, sizeof(Context));
    if (!NT_SUCCESS(Status))
    {
        KiLaUserTransitionFailure(Frame, Status);
        return;
    }

    Frame->A0 = (ULONG_PTR)NormalContext;
    Frame->A1 = (ULONG_PTR)SystemArgument1;
    Frame->A2 = (ULONG_PTR)SystemArgument2;
    Frame->A3 = (ULONG_PTR)NormalRoutine;
    Frame->Sp = Stack;
    Frame->Era = (ULONG_PTR)KeUserApcDispatcher;
    Frame->Ra = 0;
    Frame->Prmd = KI_LA_PRMD_PIE | KI_LA_PRMD_PPLV;
}

C_ASSERT(FIELD_OFFSET(KEXCEPTION_FRAME, S0) == LA64_KEXCEPTION_FRAME_S0);
C_ASSERT(FIELD_OFFSET(KEXCEPTION_FRAME, Fp) == LA64_KEXCEPTION_FRAME_FP);
C_ASSERT(FIELD_OFFSET(KEXCEPTION_FRAME, Ra) == LA64_KEXCEPTION_FRAME_RA);
C_ASSERT(FIELD_OFFSET(KEXCEPTION_FRAME, F) == LA64_KEXCEPTION_FRAME_F);
C_ASSERT(FIELD_OFFSET(KCALLOUT_FRAME, OutputBuffer) == LA64_KCALLOUT_FRAME_OUTPUT_BUFFER);
C_ASSERT(FIELD_OFFSET(KCALLOUT_FRAME, OutputLength) == LA64_KCALLOUT_FRAME_OUTPUT_LENGTH);
C_ASSERT(sizeof(KCALLOUT_FRAME) == LA64_KCALLOUT_FRAME_LENGTH);

NTSTATUS
NTAPI
KiLaUserModeCallout(_Inout_ PKCALLOUT_FRAME CalloutFrame)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PKTRAP_FRAME TrapFrame = Thread->TrapFrame;
    KTRAP_FRAME CallbackFrame;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KiUserTrap(TrapFrame));
    if (!KiLaUserControlAddress((ULONG_PTR)KeUserCallbackDispatcher))
        return STATUS_PROCEDURE_NOT_FOUND;

    CalloutFrame->CallbackStack = Thread->CallbackStack;
    CalloutFrame->InitialStack = Thread->InitialStack;
    CalloutFrame->TrapFrame = TrapFrame;

    _disable();
    Thread->CallbackStack = CalloutFrame;
    Thread->InitialStack = CalloutFrame;
    KeGetPcr()->InitialStack = (ULONG64)(ULONG_PTR)CalloutFrame;

    CallbackFrame = *TrapFrame;
    CallbackFrame.TrapFrame = NULL;
    CallbackFrame.Era = (ULONG_PTR)KeUserCallbackDispatcher;
    CallbackFrame.Ra = 0;
    CallbackFrame.Tp = (ULONG_PTR)Thread->Teb;
    KiLaDeliverUserApc(&CallbackFrame);
    KiLaExitToTrapFrame(&CallbackFrame);
}

VOID
KiSetupUserCalloutFrame(
    _Out_ PUCALLOUT_FRAME UserCalloutFrame,
    _Inout_ PKTRAP_FRAME TrapFrame,
    _In_ ULONG ApiNumber,
    _In_ PVOID Buffer,
    _In_ ULONG BufferLength)
{
    UserCalloutFrame->Buffer = Buffer;
    UserCalloutFrame->Length = BufferLength;
    UserCalloutFrame->ApiNumber = ApiNumber;
    UserCalloutFrame->MachineFrame.Sp = TrapFrame->Sp;
    UserCalloutFrame->MachineFrame.Pc = TrapFrame->Era;

    TrapFrame->A0 = ApiNumber;
    TrapFrame->A1 = (ULONG_PTR)Buffer;
    TrapFrame->A2 = BufferLength;
}

VOID
KiLeaveCallout(
    _Inout_ PKTHREAD Thread,
    _In_ PKCALLOUT_FRAME CalloutFrame,
    _Inout_ PKTRAP_FRAME CallerFrame,
    _In_ NTSTATUS CallbackStatus)
{
    PKTRAP_FRAME CallbackFrame = Thread->TrapFrame;
    PKTRAP_FRAME Link;

    if ((CallbackStatus == STATUS_CALLBACK_POP_STACK) && (CallbackFrame != CallerFrame))
    {
        Link = CallerFrame->TrapFrame;
        *CallerFrame = *CallbackFrame;
        CallerFrame->TrapFrame = Link;
    }

    KeGetPcr()->InitialStack = (ULONG64)(ULONG_PTR)CalloutFrame->InitialStack;
    Thread->InitialStack = CalloutFrame->InitialStack;
    Thread->CallbackStack = CalloutFrame->CallbackStack;
}
