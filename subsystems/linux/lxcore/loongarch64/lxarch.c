/*
 * PROJECT:     LiberNT Linux Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     LoongArch64 Linux system calls and register state
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 LiberNT
 */

#include "../lxcore.h"

#define LX_LA_FPU_MAGIC    0x46505501U
#define LX_LA_USED_FP      1U
#define LX_LA_HWCAP_CPUCFG (1ULL << 0)
#define LX_LA_HWCAP_FPU    (1ULL << 3)

typedef struct _LX_LA_FP
{
    ULONG64 Registers[32];
    ULONG64 Fcc;
    ULONG Fcsr;
    ULONG Pad;
} LX_LA_FP, *PLX_LA_FP;

typedef struct _LX_LA_EXT
{
    ULONG Magic;
    ULONG Size;
    ULONG64 Pad;
} LX_LA_EXT;

typedef struct _LX_LA_FRAME
{
    LX_SIGINFO Info;
    ULONG64 Flags;
    ULONG64 Link;
    LX_STACK Stack;
    ULONG64 Mask[16];
    ULONG64 Pad;
    ULONG64 Pc;
    ULONG64 Registers[32];
    ULONG ContextFlags;
    ULONG Reserved;
    LX_LA_EXT Ext;
    LX_LA_FP Fp;
    LX_LA_EXT End;
} LX_LA_FRAME, *PLX_LA_FRAME;

typedef struct _LX_LA_REGS
{
    ULONG64 Registers[32];
    ULONG64 OriginalA0;
    ULONG64 Pc;
    ULONG64 Badv;
    ULONG64 Crmd;
    ULONG64 Prmd;
    ULONG64 Euen;
    ULONG64 Ecfg;
    ULONG64 Estat;
    ULONG64 Reserved[5];
} LX_LA_REGS, *PLX_LA_REGS;

C_ASSERT(FIELD_OFFSET(LX_LA_FRAME, Flags) == 128);
C_ASSERT(FIELD_OFFSET(LX_LA_FRAME, Stack) == 144);
C_ASSERT(FIELD_OFFSET(LX_LA_FRAME, Mask) == 168);
C_ASSERT(FIELD_OFFSET(LX_LA_FRAME, Pc) == 304);
C_ASSERT(FIELD_OFFSET(LX_LA_FRAME, Ext) == 576);
C_ASSERT(FIELD_OFFSET(LX_LA_FRAME, End) == 864);
C_ASSERT(sizeof(LX_LA_FRAME) == 880);
C_ASSERT(sizeof(LX_LA_FP) == 34 * sizeof(ULONG64));
C_ASSERT(FIELD_OFFSET(LX_LA_REGS, OriginalA0) == 32 * sizeof(ULONG64));
C_ASSERT(FIELD_OFFSET(LX_LA_REGS, Pc) == 33 * sizeof(ULONG64));
C_ASSERT(FIELD_OFFSET(LX_LA_REGS, Badv) == 34 * sizeof(ULONG64));
C_ASSERT(FIELD_OFFSET(LX_LA_REGS, Estat) == 39 * sizeof(ULONG64));
C_ASSERT(sizeof(LX_LA_REGS) == 45 * sizeof(ULONG64));
C_ASSERT(sizeof(LX_LA_REGS) <= LX_PTRACE_REGSET_MAX);
C_ASSERT(sizeof(LX_LA_REGS) <= LX_CORE_MAX_REGISTERS * sizeof(ULONG64));
C_ASSERT(FIELD_OFFSET(CONTEXT, A5) == FIELD_OFFSET(CONTEXT, A0) + 5 * sizeof(ULONG64));

static
LX_SYSCALL(LxLaClone)
{
    ULONG64 ChildTid = Call->Args[3];

    Call->Args[3] = Call->Args[4];
    Call->Args[4] = ChildTid;
    return LxSysClone(Call);
}

PLX_SYSCALL_ENTRY
LxArchSyscallEntry(
    _In_ ULONG Number)
{
    static LX_SYSCALL_ENTRY Clone = { LxLaClone, "clone", TRUE };

    if (Number == 220)
        return &Clone;
    /* The LoongArch syscall table omits renameat, getrlimit and setrlimit. */
    if ((Number == 38) || (Number == 163) || (Number == 164))
        return NULL;
    return LxGenericSyscallEntry(Number);
}

ULONG
LxArchElfMachine(VOID)
{
    return 258;
}

ULONG64
LxArchHwcap(VOID)
{
    return LX_LA_HWCAP_CPUCFG | LX_LA_HWCAP_FPU;
}

ULONG64
LxArchHwcap2(VOID)
{
    return 0;
}

PCSTR
LxArchPlatform(VOID)
{
    return "loongarch64";
}

PCSTR
LxArchCpuinfo(VOID)
{
    return "isa\t\t: loongarch64\nfeatures\t: cpucfg fpu\n";
}

PCSTR
LxArchConfigName(VOID)
{
    return "loongarch";
}

PCSTR
LxArchKernelConfig(VOID)
{
    return "CONFIG_LOONGARCH=y\n";
}

ULONG64
LxArchImageBase(
    _In_ BOOLEAN Interpreter)
{
    ULONG64 Window = (ULONG64)(ULONG_PTR)MmHighestUserAddress + 1;

    return LX_ALIGN_DOWN(Interpreter ? Window - Window / 8 : (Window / 3) * 2,
                         LX_ALLOC_GRANULARITY);
}

VOID
LxArchGetSyscall(
    _In_ PKTRAP_FRAME TrapFrame,
    _In_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _Out_ PULONG Number,
    _Out_writes_(6) PULONG64 Args)
{
    UNREFERENCED_PARAMETER(ExceptionFrame);
    *Number = (ULONG)TrapFrame->Context.A7;
    RtlCopyMemory(Args, &TrapFrame->Context.A0, 6 * sizeof(*Args));
}

VOID
LxArchSetSyscallResult(
    _Inout_ PKTRAP_FRAME TrapFrame,
    _In_ LONG64 Result)
{
    TrapFrame->Context.A0 = (ULONG64)Result;
}

VOID
LxArchSetExecContext(
    _Inout_ PKTRAP_FRAME TrapFrame,
    _Inout_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _In_ ULONG64 Pc,
    _In_ ULONG64 Sp)
{
    UNREFERENCED_PARAMETER(ExceptionFrame);
    RtlZeroMemory(&TrapFrame->Context, sizeof(TrapFrame->Context));
    TrapFrame->Context.ContextFlags = CONTEXT_FULL;
    TrapFrame->Context.Pc = Pc;
    TrapFrame->Context.Sp = Sp;
}

VOID
LxArchCaptureContext(
    _In_ PKTRAP_FRAME TrapFrame,
    _In_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _Out_ PCONTEXT Context)
{
    UNREFERENCED_PARAMETER(ExceptionFrame);
    *Context = TrapFrame->Context;
    Context->Zero = 0;
    Context->R21 = 0;
    if ((Context->ContextFlags & CONTEXT_FLOATING_POINT) != CONTEXT_FLOATING_POINT)
    {
        RtlZeroMemory(Context->F, sizeof(Context->F));
        Context->Fcc = 0;
        Context->Fcsr = 0;
    }
    Context->ContextFlags = CONTEXT_FULL;
}

static
VOID
LxLaCopyUserRegisters(
    _Out_writes_(32) PULONG64 Destination,
    _In_reads_(32) const ULONG64 *Source)
{
    RtlCopyMemory(Destination, Source, 32 * sizeof(ULONG64));
    Destination[0] = 0;
    /* The NT trap entry uses the reserved r21 for the KPCR. */
    Destination[21] = 0;
}

static
VOID
LxLaGetRegisters(
    _In_ PCONTEXT Context,
    _Out_ PLX_LA_REGS State)
{
    RtlZeroMemory(State, sizeof(*State));
    LxLaCopyUserRegisters(State->Registers, Context->R);
    State->OriginalA0 = Context->A0;
    State->Pc = Context->Pc;
}

static
VOID
LxLaGetFp(
    _In_ PCONTEXT Context,
    _Out_ PLX_LA_FP Fp)
{
    RtlCopyMemory(Fp->Registers, Context->F, sizeof(Fp->Registers));
    Fp->Fcc = Context->Fcc;
    Fp->Fcsr = Context->Fcsr;
    Fp->Pad = 0;
}

static
VOID
LxLaSetFp(
    _Inout_ PCONTEXT Context,
    _In_ PLX_LA_FP Fp)
{
    RtlCopyMemory(Context->F, Fp->Registers, sizeof(Context->F));
    Context->Fcc = Fp->Fcc;
    Context->Fcsr = Fp->Fcsr;
}

ULONG
LxArchCoreRegisters(
    _In_ PKTRAP_FRAME TrapFrame,
    _In_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _Out_writes_(LX_CORE_MAX_REGISTERS) PULONG64 Registers)
{
    PLX_LA_REGS State = (PLX_LA_REGS)Registers;

    UNREFERENCED_PARAMETER(ExceptionFrame);
    LxLaGetRegisters(&TrapFrame->Context, State);
    State->Badv = TrapFrame->Badv;
    State->Crmd = TrapFrame->Crmd;
    State->Prmd = TrapFrame->Prmd;
    State->Euen = TrapFrame->Euen;
    State->Ecfg = TrapFrame->Ecfg;
    State->Estat = TrapFrame->Estat;
    return sizeof(*State) / sizeof(ULONG64);
}

VOID
LxArchSetForkContext(
    _Inout_ PCONTEXT Context,
    _In_ ULONG64 StackPointer)
{
    Context->A0 = 0;
    if (StackPointer != 0)
        Context->Sp = StackPointer;
}

VOID
LxArchRestoreContext(
    _Inout_ PKTRAP_FRAME TrapFrame,
    _Inout_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _In_ PCONTEXT Context)
{
    UNREFERENCED_PARAMETER(ExceptionFrame);
    TrapFrame->Context = *Context;
}

VOID
LxArchSetThreadPointer(
    _Inout_ PKTRAP_FRAME TrapFrame,
    _In_ ULONG64 Value)
{
    TrapFrame->Context.Tp = Value;
}

ULONG64
LxArchGetThreadPointer(
    _In_ PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Context.Tp;
}

ULONG64
LxArchGetUserPc(
    _In_ PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Context.Pc;
}

ULONG64
LxArchContextPc(
    _In_ PCONTEXT Context)
{
    return Context->Pc;
}

ULONG64
LxArchContextSp(
    _In_ PCONTEXT Context)
{
    return Context->Sp;
}

ULONG64
LxArchGetUserSp(
    _In_ PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Context.Sp;
}

ULONG
LxArchSigTrampoline(
    _Out_writes_bytes_(16) PUCHAR Code)
{
    static const ULONG Instructions[2] = { 0x03822C0B, 0x002B0000 };

    RtlCopyMemory(Code, Instructions, sizeof(Instructions));
    return sizeof(Instructions);
}

LONG64
LxArchReadSigaction(
    _In_ ULONG64 Address,
    _Out_ PLX_SIGACTION Action)
{
    ULONG64 Values[3];
    LONG64 Error = LxCopyFromUser(Values, Address, sizeof(Values));

    if (Error == 0)
    {
        Action->Handler = Values[0];
        Action->Flags = Values[1] & ~(ULONG64)LX_SA_RESTORER;
        Action->Restorer = 0;
        Action->Mask = Values[2];
    }
    return Error;
}

LONG64
LxArchWriteSigaction(
    _In_ ULONG64 Address,
    _In_ PLX_SIGACTION Action)
{
    ULONG64 Values[3] = { Action->Handler, Action->Flags, Action->Mask };

    return LxCopyToUser(Address, Values, sizeof(Values));
}

BOOLEAN
LxArchSetupSignalFrame(
    _Inout_ PKTRAP_FRAME TrapFrame,
    _Inout_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _In_ ULONG64 StackTop,
    _In_ LONG Signal,
    _In_ PLX_SIGINFO Info,
    _In_ PLX_SIGACTION Action,
    _In_ ULONG64 Restorer,
    _In_ ULONG64 SavedMask,
    _In_ PLX_STACK AltStack)
{
    PCONTEXT Context = &TrapFrame->Context;
    PLX_LA_FRAME Frame;
    ULONG64 Address;
    LONG64 Error;

    UNREFERENCED_PARAMETER(ExceptionFrame);
    if (StackTop < sizeof(*Frame))
        return FALSE;
    Address = LX_ALIGN_DOWN(StackTop - sizeof(*Frame), 16);
    Frame = ExAllocatePoolZero(PagedPool, sizeof(*Frame), LX_TAG);
    if (Frame == NULL)
        return FALSE;

    Frame->Info = *Info;
    Frame->Info.Signo = Signal;
    Frame->Stack = *AltStack;
    Frame->Mask[0] = SavedMask;
    Frame->Pc = Context->Pc;
    LxLaCopyUserRegisters(Frame->Registers, Context->R);
    if ((Context->ContextFlags & CONTEXT_FLOATING_POINT) == CONTEXT_FLOATING_POINT)
    {
        Frame->ContextFlags = LX_LA_USED_FP;
        Frame->Ext.Magic = LX_LA_FPU_MAGIC;
        Frame->Ext.Size = sizeof(Frame->Ext) + sizeof(Frame->Fp);
        LxLaGetFp(Context, &Frame->Fp);
    }
    Error = LxCopyToUser(Address, Frame, sizeof(*Frame));
    ExFreePoolWithTag(Frame, LX_TAG);
    if (Error != 0)
        return FALSE;

    Context->A0 = (ULONG64)Signal;
    Context->A1 = Address;
    Context->A2 = Address + FIELD_OFFSET(LX_LA_FRAME, Flags);
    Context->Sp = Address;
    Context->Ra = Restorer;
    Context->Pc = Action->Handler;
    return TRUE;
}

LONG64
LxArchSignalReturn(
    _Inout_ PKTRAP_FRAME TrapFrame,
    _Inout_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _Out_ PULONG64 Mask)
{
    PCONTEXT Context = &TrapFrame->Context;
    PLX_LA_FRAME Frame;
    LONG64 Error;

    UNREFERENCED_PARAMETER(ExceptionFrame);
    *Mask = 0;
    if (Context->Sp & 15U)
        return -LX_EFAULT;
    Frame = ExAllocatePoolZero(PagedPool, sizeof(*Frame), LX_TAG);
    if (Frame == NULL)
        return -LX_ENOMEM;
    Error = LxCopyFromUser(Frame, Context->Sp, FIELD_OFFSET(LX_LA_FRAME, Fp));
    if ((Error == 0) && (Frame->Ext.Magic != 0))
    {
        if ((Frame->Ext.Magic != LX_LA_FPU_MAGIC) ||
            (Frame->Ext.Size != sizeof(Frame->Ext) + sizeof(Frame->Fp)))
            Error = -LX_EINVAL;
        else
            Error = LxCopyFromUser(&Frame->Fp, Context->Sp + FIELD_OFFSET(LX_LA_FRAME, Fp),
                                   sizeof(Frame->Fp) + sizeof(Frame->End));
        if ((Error == 0) && (Frame->End.Magic != 0))
            Error = -LX_EINVAL;
    }
    if (Error == 0)
    {
        Context->Pc = Frame->Pc;
        LxLaCopyUserRegisters(Context->R, Frame->Registers);
        if ((Frame->ContextFlags & LX_LA_USED_FP) && (Frame->Ext.Magic == LX_LA_FPU_MAGIC))
        {
            LxLaSetFp(Context, &Frame->Fp);
            Context->ContextFlags |= CONTEXT_FLOATING_POINT;
        }
        *Mask = Frame->Mask[0];
    }
    ExFreePoolWithTag(Frame, LX_TAG);
    return Error;
}

VOID
LxArchRestartSyscall(
    _Inout_ PKTRAP_FRAME TrapFrame,
    _In_ ULONG64 Argument)
{
    TrapFrame->Context.A0 = Argument;
    TrapFrame->Context.Pc -= 4;
}

LONG
LxArchSpecStoreBypassMode(VOID)
{
    return LX_SPEC_MODE_UNSUPPORTED;
}

PCSTR
LxArchCpuVulnerability(
    _In_ PCSTR Name)
{
    UNREFERENCED_PARAMETER(Name);
    return "Unknown";
}

VOID
LxArchApplySpeculation(
    _In_ PLX_THREAD Thread,
    _Inout_ PKTRAP_FRAME TrapFrame)
{
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(TrapFrame);
}

LONG
LxArchPtraceGetRegset(
    _In_ PCONTEXT Context,
    _In_ ULONG64 Tls,
    _In_ LONG SyscallNr,
    _In_opt_ const ULONG64 *SyscallArgs,
    _In_ ULONG Type,
    _Out_writes_bytes_(LX_PTRACE_REGSET_MAX) PUCHAR Buffer,
    _Out_ PULONG Size,
    _Out_ PULONG Unit)
{
    UNREFERENCED_PARAMETER(Tls);
    UNREFERENCED_PARAMETER(SyscallNr);
    *Unit = sizeof(ULONG64);
    switch (Type)
    {
        case LX_NT_PRSTATUS:
            LxLaGetRegisters(Context, (PLX_LA_REGS)Buffer);
            if (SyscallArgs != NULL)
                ((PLX_LA_REGS)Buffer)->OriginalA0 = SyscallArgs[0];
            *Size = sizeof(LX_LA_REGS);
            return 0;

        case LX_NT_PRFPREG:
            LxLaGetFp(Context, (PLX_LA_FP)Buffer);
            *Size = sizeof(LX_LA_FP);
            return 0;

        default:
            return -LX_EINVAL;
    }
}

LONG
LxArchPtraceSetRegset(
    _Inout_ PCONTEXT Context,
    _Inout_ PULONG64 Tls,
    _Inout_ PLONG SyscallNr,
    _In_ ULONG Type,
    _In_reads_bytes_(LX_PTRACE_REGSET_MAX) PUCHAR Buffer,
    _In_ ULONG Length)
{
    PLX_LA_REGS State = (PLX_LA_REGS)Buffer;

    UNREFERENCED_PARAMETER(SyscallNr);
    ASSERT((Length % sizeof(ULONG64)) == 0);
    switch (Type)
    {
        case LX_NT_PRSTATUS:
            ASSERT(Length <= sizeof(*State));
            LxLaCopyUserRegisters(Context->R, State->Registers);
            Context->Pc = State->Pc;
            *Tls = Context->Tp;
            return 0;

        case LX_NT_PRFPREG:
            ASSERT(Length <= sizeof(LX_LA_FP));
            LxLaSetFp(Context, (PLX_LA_FP)Buffer);
            return 0;

        default:
            return -LX_EINVAL;
    }
}

BOOLEAN
LxArchPtraceSingleStep(
    _Inout_ PCONTEXT Context,
    _In_ BOOLEAN Enable)
{
    UNREFERENCED_PARAMETER(Context);
    return !Enable;
}

BOOLEAN
LxArchPersonalityAllowed(
    _In_ ULONG Personality)
{
    UNREFERENCED_PARAMETER(Personality);
    return TRUE;
}

ULONG
LxArchExecPersonality(
    _In_ ULONG Personality)
{
    ULONG Base = Personality & 0xFFU;

    return ((Base == 0) || (Base == LX_PER_LINUX32)) ? Personality : 0;
}

VOID
LxArchMmapRndBits(
    _Out_ PULONG Minimum,
    _Out_ PULONG Maximum)
{
    *Minimum = 12;
    *Maximum = 18;
}

ULONG64
LxArchStackRndMask(VOID)
{
    return 0x7FF;
}

LONG
LxArchPtraceSyscallNumber(
    _In_ PKTRAP_FRAME TrapFrame,
    _In_ LONG Recorded)
{
    UNREFERENCED_PARAMETER(Recorded);
    return (LONG)TrapFrame->Context.A7;
}

LONG64
LxArchPtraceSyscallReturn(
    _In_ PCONTEXT Context)
{
    return (LONG64)Context->A0;
}

VOID
LxArchClassifyFault(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PKTRAP_FRAME TrapFrame,
    _Inout_ PLONG Signal,
    _Inout_ PLONG Code)
{
    UNREFERENCED_PARAMETER(ExceptionRecord);
    UNREFERENCED_PARAMETER(TrapFrame);
    UNREFERENCED_PARAMETER(Signal);
    UNREFERENCED_PARAMETER(Code);
}

BOOLEAN
LxArchHardwareBreakpointHit(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PKTRAP_FRAME TrapFrame,
    _Out_ PULONG64 Address)
{
    UNREFERENCED_PARAMETER(ExceptionRecord);
    UNREFERENCED_PARAMETER(TrapFrame);
    UNREFERENCED_PARAMETER(Address);
    return FALSE;
}

BOOLEAN
LxArchEmulateInstruction(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _Inout_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _Inout_ PKTRAP_FRAME TrapFrame)
{
    UNREFERENCED_PARAMETER(ExceptionRecord);
    UNREFERENCED_PARAMETER(ExceptionFrame);
    UNREFERENCED_PARAMETER(TrapFrame);
    return FALSE;
}

BOOLEAN
LxArchDeliverAsync(
    _In_ PLX_THREAD Thread)
{
    PKTRAP_FRAME Frame;
    PCONTEXT Context;
    PVOID Allocation;
    BOOLEAN Delivered = FALSE;

    Allocation = LxAlloc(sizeof(*Frame) + __alignof(KTRAP_FRAME) - 1);
    if (Allocation == NULL)
        return FALSE;
    Frame = ALIGN_UP_POINTER_BY(Allocation, __alignof(KTRAP_FRAME));
    Context = &Frame->Context;
    Context->ContextFlags = CONTEXT_FULL | CONTEXT_EXCEPTION_REQUEST;
    if (NT_SUCCESS(PsGetContextThread(PsGetCurrentThread(), Context, KernelMode)) &&
        (Context->ContextFlags & CONTEXT_EXCEPTION_REPORTING) &&
        !(Context->ContextFlags & (CONTEXT_SERVICE_ACTIVE | CONTEXT_EXCEPTION_ACTIVE)) &&
        (Context->Pc <= (ULONG64)(ULONG_PTR)MmHighestUserAddress))
    {
        Context->ContextFlags = CONTEXT_FULL;
        LxSignalCheckPending(Thread, Frame, NULL);
        Delivered = NT_SUCCESS(PsSetContextThread(PsGetCurrentThread(), Context, KernelMode));
    }
    LxFree(Allocation);
    return Delivered;
}
