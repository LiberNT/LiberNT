/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 trap dispatch, page faults and exception delivery
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

NTSTATUS KiLaUserCopy(_Out_ PVOID Destination, _In_ const VOID *Source, _In_ SIZE_T Length);
extern UCHAR KiLaUserCopyStart[];
extern UCHAR KiLaUserCopyEnd[];
extern UCHAR KiLaUserCopyFault[];

BOOLEAN
NTAPI
KiUserTrap(_In_ PKTRAP_FRAME TrapFrame)
{
    return (TrapFrame->Prmd & KI_LA_PRMD_PPLV) != 0;
}

BOOLEAN
NTAPI
KeGetTrapFrameInterruptState(_In_ PKTRAP_FRAME TrapFrame)
{
    return (TrapFrame->Prmd & KI_LA_PRMD_PIE) != 0;
}

ULONG_PTR
NTAPI
KeGetTrapFramePc(_In_ PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Era;
}

PKTRAP_FRAME
NTAPI
KeGetTrapFrame(_In_ PKTHREAD Thread)
{
    return Thread->TrapFrame;
}

PKEXCEPTION_FRAME
NTAPI
KeGetExceptionFrame(_In_ PKTHREAD Thread)
{
    UNREFERENCED_PARAMETER(Thread);
    return NULL;
}

NTSTATUS
NTAPI
KiLaCopyToUser(_Out_ PVOID Destination, _In_ const VOID *Source, _In_ SIZE_T Length)
{
    ULONG_PTR End = (ULONG_PTR)Destination + Length;

    if ((End < (ULONG_PTR)Destination) || (End > MmUserProbeAddress))
        return STATUS_ACCESS_VIOLATION;
    return KiLaUserCopy(Destination, Source, Length);
}

NTSTATUS
NTAPI
KiLaCopyFromUser(_Out_ PVOID Destination, _In_ const VOID *Source, _In_ SIZE_T Length)
{
    ULONG_PTR End = (ULONG_PTR)Source + Length;

    if ((End < (ULONG_PTR)Source) || (End > MmUserProbeAddress))
        return STATUS_ACCESS_VIOLATION;
    return KiLaUserCopy(Destination, Source, Length);
}

static
BOOLEAN
KiLaFixupUserCopy(_Inout_ PKTRAP_FRAME TrapFrame)
{
    if ((TrapFrame->Era >= (ULONG_PTR)KiLaUserCopyStart) &&
        (TrapFrame->Era < (ULONG_PTR)KiLaUserCopyEnd) &&
        !KiUserTrap(TrapFrame))
    {
        TrapFrame->Era = (ULONG_PTR)KiLaUserCopyFault;
        return TRUE;
    }
    return FALSE;
}

DECLSPEC_NORETURN
static
VOID
KiLaTrapStop(_In_ PKTRAP_FRAME TrapFrame)
{
    DbgPrint("LA64 unexpected trap estat=%I64x era=%I64x badv=%I64x badi=%I64x prmd=%I64x\n",
             TrapFrame->Estat, TrapFrame->Era, TrapFrame->Badv, TrapFrame->Badi, TrapFrame->Prmd);
    KeBugCheckEx(UNEXPECTED_KERNEL_MODE_TRAP, KI_LA_ESTAT_ECODE(TrapFrame->Estat),
                 TrapFrame->Era, TrapFrame->Badv, (ULONG_PTR)TrapFrame);
}

VOID
NTAPI
KiLaDeliverUserApc(_Inout_ PKTRAP_FRAME TrapFrame)
{
    PKTHREAD Thread = KeGetCurrentThread();
    KIRQL OldIrql;

    ASSERT(KiUserTrap(TrapFrame));
    while (Thread->ApcState.UserApcPending)
    {
        OldIrql = KfRaiseIrql(APC_LEVEL);
        _enable();
        KiDeliverApc(UserMode, NULL, TrapFrame);
        _disable();
        KfLowerIrql(OldIrql);
    }
}

static
VOID
KiLaPageFault(
    _Inout_ PKTRAP_FRAME TrapFrame,
    _In_ ULONG Ecode,
    _In_ KPROCESSOR_MODE Mode)
{
    PVOID Address = (PVOID)(ULONG_PTR)TrapFrame->Badv;
    KIRQL Irql = KeGetCurrentIrql();
    EXCEPTION_RECORD Record;
    ULONG FaultCode;
    ULONG Access;
    NTSTATUS Status;

    switch (Ecode)
    {
        case KI_LA_ECODE_PIS:
            FaultCode = MI_LA_FAULT_WRITE;
            Access = 1;
            break;
        case KI_LA_ECODE_PIF:
            FaultCode = MI_LA_FAULT_EXECUTE;
            Access = 8;
            break;
        case KI_LA_ECODE_PME:
            FaultCode = MI_LA_FAULT_PRESENT | MI_LA_FAULT_WRITE;
            Access = 1;
            break;
        case KI_LA_ECODE_PNR:
        case KI_LA_ECODE_PPI:
            FaultCode = MI_LA_FAULT_PRESENT;
            Access = 0;
            break;
        case KI_LA_ECODE_PNX:
            FaultCode = MI_LA_FAULT_PRESENT | MI_LA_FAULT_EXECUTE;
            Access = 8;
            break;
        default:
            FaultCode = 0;
            Access = 0;
            break;
    }

    if (KeGetTrapFrameInterruptState(TrapFrame))
        _enable();

    Status = MmAccessFault(FaultCode, Address, Mode, TrapFrame);
    KeInvalidateTlbEntry(Address);
    if (NT_SUCCESS(Status))
        return;

    if (KiLaFixupUserCopy(TrapFrame))
        return;

    if (Irql > APC_LEVEL)
        KeBugCheckWithTf(IRQL_NOT_LESS_OR_EQUAL, (ULONG_PTR)Address, Irql, Access == 1, TrapFrame->Era, TrapFrame);

    RtlZeroMemory(&Record, sizeof(Record));
    Record.ExceptionAddress = (PVOID)(ULONG_PTR)TrapFrame->Era;
    if ((Status == STATUS_ACCESS_VIOLATION) || (Status == STATUS_GUARD_PAGE_VIOLATION) ||
        (Status == STATUS_STACK_OVERFLOW))
    {
        Record.ExceptionCode = Status;
        Record.NumberParameters = 2;
        Record.ExceptionInformation[0] = Access;
        Record.ExceptionInformation[1] = (ULONG_PTR)Address;
    }
    else
    {
        Record.ExceptionCode = STATUS_IN_PAGE_ERROR;
        Record.NumberParameters = 3;
        Record.ExceptionInformation[0] = Access;
        Record.ExceptionInformation[1] = (ULONG_PTR)Address;
        Record.ExceptionInformation[2] = Status;
    }
    KiDispatchException(&Record, NULL, TrapFrame, Mode, TRUE);
}

static
VOID
KiLaException(
    _Inout_ PKTRAP_FRAME TrapFrame,
    _In_ ULONG Ecode,
    _In_ KPROCESSOR_MODE Mode)
{
    EXCEPTION_RECORD Record;

    RtlZeroMemory(&Record, sizeof(Record));
    Record.ExceptionAddress = (PVOID)(ULONG_PTR)TrapFrame->Era;
    switch (Ecode)
    {
        case KI_LA_ECODE_BRK:
            if (TrapFrame->Badi == KI_LA_BREAK_FASTFAIL)
            {
                Record.ExceptionCode = STATUS_STACK_BUFFER_OVERRUN;
                Record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
                Record.NumberParameters = 1;
                Record.ExceptionInformation[0] = TrapFrame->A0;
                if (Mode == KernelMode)
                {
                    KeBugCheckEx(KERNEL_SECURITY_CHECK_FAILURE, TrapFrame->A0, (ULONG_PTR)TrapFrame,
                                 (ULONG_PTR)&Record, 0);
                }
                break;
            }
            Record.ExceptionCode = STATUS_BREAKPOINT;
            if (TrapFrame->Badi == KI_LA_BREAK_DEBUG_SERVICE)
            {
                Record.NumberParameters = 3;
                Record.ExceptionInformation[0] = TrapFrame->A0;
                Record.ExceptionInformation[1] = TrapFrame->A1;
                Record.ExceptionInformation[2] = TrapFrame->A2;
                break;
            }
            Record.NumberParameters = 1;
            Record.ExceptionInformation[0] = BREAKPOINT_BREAK;
            break;
        case KI_LA_ECODE_INE:
        case KI_LA_ECODE_IPE:
            Record.ExceptionCode = (Ecode == KI_LA_ECODE_IPE) ? STATUS_PRIVILEGED_INSTRUCTION :
                                                                STATUS_ILLEGAL_INSTRUCTION;
            break;
        case KI_LA_ECODE_ALE:
            Record.ExceptionCode = STATUS_DATATYPE_MISALIGNMENT;
            break;
        case KI_LA_ECODE_ADE:
        case KI_LA_ECODE_BCE:
            Record.ExceptionCode = STATUS_ACCESS_VIOLATION;
            Record.NumberParameters = 2;
            Record.ExceptionInformation[0] = 0;
            Record.ExceptionInformation[1] = TrapFrame->Badv;
            break;
        case KI_LA_ECODE_FPE:
            Record.ExceptionCode = STATUS_FLOAT_INVALID_OPERATION;
            break;
        default:
            KiLaTrapStop(TrapFrame);
    }

    if (KeGetTrapFrameInterruptState(TrapFrame))
        _enable();
    KiDispatchException(&Record, NULL, TrapFrame, Mode, TRUE);
}

ULONG
NTAPI
KiLaTrapDispatch(_Inout_ PKTRAP_FRAME TrapFrame)
{
    PKTHREAD Thread = KeGetCurrentThread();
    ULONG Ecode = KI_LA_ESTAT_ECODE(TrapFrame->Estat);
    KPROCESSOR_MODE Mode = KiUserTrap(TrapFrame) ? UserMode : KernelMode;
    ULONG ConvertToGui = FALSE;

    TrapFrame->PreviousMode = Thread->PreviousMode;
    TrapFrame->TrapFrame = Thread->TrapFrame;
    Thread->TrapFrame = TrapFrame;

    switch (Ecode)
    {
        case KI_LA_ECODE_INT:
            KiLaInterruptDispatch(TrapFrame);
            break;
        case KI_LA_ECODE_SYS:
            ConvertToGui = KiLaSystemService(TrapFrame);
            break;
        case KI_LA_ECODE_PIL:
        case KI_LA_ECODE_PIS:
        case KI_LA_ECODE_PIF:
        case KI_LA_ECODE_PME:
        case KI_LA_ECODE_PNR:
        case KI_LA_ECODE_PNX:
        case KI_LA_ECODE_PPI:
            KiLaPageFault(TrapFrame, Ecode, Mode);
            break;
        default:
            KiLaException(TrapFrame, Ecode, Mode);
            break;
    }

    _disable();
    if ((Mode == UserMode) && !ConvertToGui)
        KiLaDeliverUserApc(TrapFrame);
    Thread->PreviousMode = TrapFrame->PreviousMode;
    Thread->TrapFrame = TrapFrame->TrapFrame;
    return ConvertToGui;
}

NTSTATUS NTAPI PsConvertToGuiThread(VOID);

ULONG
NTAPI
KiLaConvertToGuiThread(_In_opt_ PVOID OldStack, _Inout_ PKTRAP_FRAME TrapFrame)
{
    PKTHREAD Thread = KeGetCurrentThread();
    ULONG64 Arguments[8];
    NTSTATUS Status;

    RtlCopyMemory(Arguments, &TrapFrame->A0, sizeof(Arguments));
    TrapFrame->PreviousMode = Thread->PreviousMode;
    TrapFrame->TrapFrame = Thread->TrapFrame;
    Thread->TrapFrame = TrapFrame;
    Thread->PreviousMode = UserMode;
    _enable();
    if (OldStack != NULL)
        MmDeleteKernelStack(OldStack, FALSE);
    Status = Thread->LargeStack ? PsConvertToGuiThread() : STATUS_INSUFFICIENT_RESOURCES;
    _disable();
    Thread->PreviousMode = TrapFrame->PreviousMode;
    Thread->TrapFrame = TrapFrame->TrapFrame;
    RtlCopyMemory(&TrapFrame->A0, Arguments, sizeof(Arguments));

    if (NT_SUCCESS(Status) || (Status == STATUS_ALREADY_WIN32))
        return KiLaTrapDispatch(TrapFrame);

    TrapFrame->A0 = (ULONG_PTR)(LONG_PTR)KiGetGuiServiceFailureStatus((ULONG)TrapFrame->Badi & SERVICE_NUMBER_MASK);
    TrapFrame->Era += sizeof(ULONG);
    KiLaDeliverUserApc(TrapFrame);
    return FALSE;
}

DECLSPEC_NORETURN
VOID
KiExceptionExit(_In_ PKTRAP_FRAME TrapFrame, _In_opt_ PKEXCEPTION_FRAME ExceptionFrame)
{
    PKTHREAD Thread = KeGetCurrentThread();

    UNREFERENCED_PARAMETER(ExceptionFrame);
    _disable();
    if (KiUserTrap(TrapFrame))
        KiLaDeliverUserApc(TrapFrame);
    Thread->PreviousMode = TrapFrame->PreviousMode;
    KiLaExitToTrapFrame(TrapFrame);
}

static
BOOLEAN
KiLaDeliverUserException(
    _Inout_ PKTRAP_FRAME TrapFrame,
    _In_ PCONTEXT Context,
    _In_ PEXCEPTION_RECORD Record)
{
    const ULONG RecordBytes = (sizeof(EXCEPTION_RECORD) + 15) & ~15u;
    const ULONG Bytes = RecordBytes + sizeof(CONTEXT);
    ULONG_PTR Entry = (ULONG_PTR)KeUserExceptionDispatcher;
    ULONG_PTR Stack;

    C_ASSERT((sizeof(CONTEXT) & 15) == 0);
    if (!Entry || (Entry & 3) || (Entry >= MmUserProbeAddress) ||
        (Context->Sp < MM_ALLOCATION_GRANULARITY + Bytes) || (Context->Sp >= MmUserProbeAddress) ||
        (Context->Sp & 15) || (Record->NumberParameters > EXCEPTION_MAXIMUM_PARAMETERS))
    {
        return FALSE;
    }

    Stack = Context->Sp - Bytes;
    if (!NT_SUCCESS(KiLaCopyToUser((PVOID)Stack, Record, sizeof(*Record))) ||
        !NT_SUCCESS(KiLaCopyToUser((PVOID)(Stack + RecordBytes), Context, sizeof(*Context))))
    {
        return FALSE;
    }

    TrapFrame->Era = Entry;
    TrapFrame->Sp = Stack;
    TrapFrame->Ra = 0;
    TrapFrame->A0 = Stack;
    TrapFrame->A1 = Stack + RecordBytes;
    return TRUE;
}

VOID
KiDispatchException(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _In_ PKTRAP_FRAME TrapFrame,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ BOOLEAN FirstChance)
{
    CONTEXT Context;

    KeGetCurrentPrcb()->KeExceptionDispatchCount++;
    RtlZeroMemory(&Context, sizeof(Context));
    Context.ContextFlags = CONTEXT_FULL;
    KeTrapFrameToContext(TrapFrame, ExceptionFrame, &Context);

    if (PreviousMode != KernelMode)
    {
        if (PspPicoDispatchException(ExceptionRecord, ExceptionFrame, TrapFrame))
            return;

        if (FirstChance)
        {
            if ((!PsGetCurrentProcess()->DebugPort && !KdIgnoreUmExceptions) ||
                KdIsThisAKdTrap(ExceptionRecord, &Context, PreviousMode))
            {
                if (KiDebugRoutine(TrapFrame, ExceptionFrame, ExceptionRecord, &Context, PreviousMode, FALSE))
                    goto Handled;
            }
            if (DbgkForwardException(ExceptionRecord, TRUE, FALSE))
                return;
            if (KiLaDeliverUserException(TrapFrame, &Context, ExceptionRecord))
                return;
        }
        if (DbgkForwardException(ExceptionRecord, TRUE, TRUE) ||
            DbgkForwardException(ExceptionRecord, FALSE, TRUE))
        {
            return;
        }
        DPRINT1("LA64 terminating %.16s: exception %lx at %p\n",
                PsGetCurrentProcess()->ImageFileName, ExceptionRecord->ExceptionCode,
                ExceptionRecord->ExceptionAddress);
        ZwTerminateProcess(NtCurrentProcess(), ExceptionRecord->ExceptionCode);
        KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED,
                     ExceptionRecord->ExceptionCode,
                     (ULONG_PTR)ExceptionRecord->ExceptionAddress,
                     (ULONG_PTR)TrapFrame,
                     PreviousMode);
    }

    if (FirstChance)
    {
        if (KiDebugRoutine(TrapFrame, ExceptionFrame, ExceptionRecord, &Context, PreviousMode, FALSE))
            goto Handled;
        if (RtlDispatchException(ExceptionRecord, &Context))
            goto Handled;
    }
    if (KiDebugRoutine(TrapFrame, ExceptionFrame, ExceptionRecord, &Context, PreviousMode, TRUE))
        goto Handled;

    DbgPrint("LA64 unhandled kernel exception %lx at %p estat=%I64x badv=%I64x\n",
             ExceptionRecord->ExceptionCode, ExceptionRecord->ExceptionAddress,
             TrapFrame->Estat, TrapFrame->Badv);
    KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED,
                 ExceptionRecord->ExceptionCode,
                 (ULONG_PTR)ExceptionRecord->ExceptionAddress,
                 (ULONG_PTR)TrapFrame,
                 0);

Handled:
    KeContextToTrapFrame(&Context, ExceptionFrame, TrapFrame, Context.ContextFlags, PreviousMode);
}

NTSTATUS
NTAPI
KeRaiseUserException(_In_ NTSTATUS ExceptionCode)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PKTRAP_FRAME TrapFrame = Thread->TrapFrame;
    ULONG_PTR Dispatcher = (ULONG_PTR)KeRaiseUserExceptionDispatcher;

    ASSERT(KeGetPreviousMode() == UserMode);
    if ((TrapFrame == NULL) || !KiUserTrap(TrapFrame) || !Dispatcher || (Dispatcher >= MmUserProbeAddress))
        return ExceptionCode;

    if (Thread->Teb)
    {
        PTEB Teb = (PTEB)Thread->Teb;

        if (!NT_SUCCESS(KiLaCopyToUser(&Teb->ExceptionCode, &ExceptionCode, sizeof(ExceptionCode))))
            return ExceptionCode;
    }
    TrapFrame->Ra = TrapFrame->Era;
    TrapFrame->Era = Dispatcher;
    return ExceptionCode;
}
