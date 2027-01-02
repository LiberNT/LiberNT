#include <ntifs.h>
#include <ndk/ketypes.h>
#include <ndk/pstypes.h>
#include <ndk/rtlfuncs.h>
#include <internal/alpha/ke.h>
#include <internal/alpha/interrupt-control.h>
#include "seh-catalog.h"
#include "trap-state.h"
#include "service.h"

typedef BOOLEAN (NTAPI *PKDEBUG_ROUTINE)(
    PKTRAP_FRAME TrapFrame,
    PKEXCEPTION_FRAME ExceptionFrame,
    PEXCEPTION_RECORD ExceptionRecord,
    PCONTEXT ContextRecord,
    KPROCESSOR_MODE PreviousMode,
    BOOLEAN SecondChance);

#ifndef EXCEPTION_SOFTWARE_ORIGINATE
#define EXCEPTION_SOFTWARE_ORIGINATE 0x80
#endif

extern PVOID KeUserExceptionDispatcher;
extern BOOLEAN KdIgnoreUmExceptions;
extern PKDEBUG_ROUTINE KiDebugRoutine;
extern BOOLEAN NTAPI KdIsThisAKdTrap(PEXCEPTION_RECORD ExceptionRecord, PCONTEXT Context, KPROCESSOR_MODE PreviousMode);
extern BOOLEAN NTAPI DbgkForwardException(PEXCEPTION_RECORD ExceptionRecord, BOOLEAN DebugPort, BOOLEAN SecondChance);
extern BOOLEAN NTAPI PspPicoDispatchException(PEXCEPTION_RECORD ExceptionRecord, PKEXCEPTION_FRAME ExceptionFrame, PKTRAP_FRAME TrapFrame);
extern BOOLEAN NTAPI RtlCallVectoredExceptionHandlers(PEXCEPTION_RECORD ExceptionRecord, PCONTEXT Context);
extern VOID NTAPI RtlCallVectoredContinueHandlers(PEXCEPTION_RECORD ExceptionRecord, PCONTEXT Context);
extern NTSTATUS NTAPI MmAccessFault(ULONG FaultCode, PVOID Address, KPROCESSOR_MODE Mode, PVOID TrapInformation);
extern NTSTATUS NTAPI ZwTerminateProcess(HANDLE ProcessHandle, NTSTATUS ExitStatus);
extern VOID KiAlphaRaiseStatusTrap(VOID);
extern VOID KiAlphaRaiseExceptionTrap(VOID);
extern DECLSPEC_NORETURN VOID KiAlphaRestoreContext(const CONTEXT *Context);
extern AlphaSehStatus KiAlphaPsehDispatchRecord(AlphaSehEnvironment *E, const AlphaSehLease *Images,
    uint64_t StartPc, const EXCEPTION_RECORD *Record, CONTEXT *InOutContext, int *Unwound);

static int KernelSpanValid(ULONG_PTR Address, SIZE_T Bytes)
{
    return Address >= UINT64_C(0xfffffc0000000000) && !(Address & 7) && Bytes <= UINTPTR_MAX - Address;
}

static int ImageLookup(const AlphaSehEnvironment *BaseEnv, const AlphaSehLease *Images, uint64_t Pc, AlphaSehEnvironment *OutEnv)
{
    if (!BaseEnv || !OutEnv) return 0;
    *OutEnv = *BaseEnv;
    if (Images && Images->Snapshot)
    {
        const AlphaSehImage *Mod = AlphaSehCatalogLookup(Images, Pc);
        if (!Mod) return 0;
        OutEnv->Image = Mod->Image;
        OutEnv->Records = Mod->Records;
        OutEnv->RecordCount = Mod->RecordCount;
        OutEnv->PcStates = Mod->PcStates;
        OutEnv->PcStateCount = Mod->PcStateCount;
        OutEnv->SectionOffset = Mod->SectionOffset;
        OutEnv->SectionCount = Mod->SectionCount;
        OutEnv->Gp = Mod->Gp;
        return 1;
    }
    return Pc >= BaseEnv->Image.ImageBase && Pc - BaseEnv->Image.ImageBase < BaseEnv->Image.ImageSize;
}

static uint64_t SelectDispatchStartPc(const AlphaSehEnvironment *BaseEnv, const AlphaSehLease *Images,
    PKTRAP_FRAME TrapFrame, const CONTEXT *Context)
{
    AlphaSehEnvironment StepEnv;
    if (TrapFrame)
    {
        if (TrapFrame->EntryKind == AlphaMemory ||
            (TrapFrame->EntryKind == AlphaInstruction && TrapFrame->Arguments[0] == 3))
            return TrapFrame->Context.Fir;
        return TrapFrame->Context.Fir >= 4 ? TrapFrame->Context.Fir - 4 : TrapFrame->Context.Fir;
    }
    if (Context->Fir >= 4 && !(Context->Fir & 3) && ImageLookup(BaseEnv, Images, Context->Fir - 4, &StepEnv))
    {
        uint32_t Insn = *(const uint32_t *)(uintptr_t)(Context->Fir - 4);
        if (Insn == 0x000000aau ||
            ((Insn >> 26) == 0x34u && ((Insn >> 21) & 31u) == 26u) ||
            ((Insn >> 26) == 0x1au && ((Insn >> 21) & 31u) == 26u && ((Insn >> 14) & 3u) == 1u))
            return Context->Fir - 4;
    }
    return Context->Fir;
}

static BOOLEAN KiAlphaDispatchKernelException(PEXCEPTION_RECORD ExceptionRecord, PCONTEXT Context,
    PKTRAP_FRAME TrapFrame, int *Unwound)
{
    AlphaSehEnvironment *Env = KiAlphaGetSehEnvironment();
    const AlphaSehLease *Images = KiAlphaGetSehImages();
    uint64_t StartPc;
    AlphaSehStatus Status;
    if (!ExceptionRecord || !Context || !Unwound || !Env) return FALSE;
    *Unwound = 0;
    if (ExceptionRecord->NumberParameters > EXCEPTION_MAXIMUM_PARAMETERS)
        ExceptionRecord->NumberParameters = EXCEPTION_MAXIMUM_PARAMETERS;
    StartPc = SelectDispatchStartPc(Env, Images, TrapFrame, Context);
    Status = KiAlphaPsehDispatchRecord(Env, Images, StartPc, ExceptionRecord, Context, Unwound);
    if (Status == AlphaSehContinue)
    {
        if (ExceptionRecord->ExceptionFlags & EXCEPTION_NONCONTINUABLE) return FALSE;
        *Unwound = 0;
        return TRUE;
    }
    if (Status == AlphaSehSuccess)
    {
        *Unwound = 1;
        return TRUE;
    }
    return FALSE;
}

BOOLEAN NTAPI KiUserTrap(PKTRAP_FRAME TrapFrame)
{
    return TrapFrame && (TrapFrame->Pal.Ps & 8) != 0;
}

BOOLEAN NTAPI RtlDispatchException(PEXCEPTION_RECORD ExceptionRecord, PCONTEXT Context)
{
    int Unwound = 0;
    if (!ExceptionRecord || !Context) return FALSE;
    if (RtlCallVectoredExceptionHandlers(ExceptionRecord, Context))
    {
        if (ExceptionRecord->ExceptionFlags & EXCEPTION_NONCONTINUABLE) return FALSE;
        RtlCallVectoredContinueHandlers(ExceptionRecord, Context);
        return TRUE;
    }
    if (!KiAlphaDispatchKernelException(ExceptionRecord, Context, NULL, &Unwound))
        return FALSE;
    if (!Unwound)
    {
        RtlCallVectoredContinueHandlers(ExceptionRecord, Context);
        return TRUE;
    }
    if (!KiAlphaTrapDepth())
        KiAlphaRestoreContext(Context);
    return TRUE;
}

ULONG NTAPI RtlWalkFrameChain(PVOID *Callers, ULONG Count, ULONG Flags)
{
    AlphaSehEnvironment *BaseEnv = KiAlphaGetSehEnvironment();
    const AlphaSehLease *Images = KiAlphaGetSehImages();
    AlphaSehFrame Seen[ALPHA_SEH_MAX_FRAMES];
    CONTEXT Cursor, Next;
    ULONG Skip = Flags >> RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT;
    ULONG Depth = 0, Captured = 0, Index;
    if (!Callers || !Count || (Flags & 0xffu) || !BaseEnv) return 0;
    RtlCaptureContext(&Cursor);
    if (Cursor.Fir < 4 || (Cursor.Fir & 3)) return 0;
    Cursor.Fir -= 4;
    while (Depth < ALPHA_SEH_MAX_FRAMES && Captured < Count)
    {
        AlphaSehEnvironment StepEnv;
        AlphaSehFrame FrameInfo;
        if (!ImageLookup(BaseEnv, Images, Cursor.Fir, &StepEnv)) break;
        Cursor.IntGp = StepEnv.Gp;
        if (AlphaSehVirtualUnwind(&StepEnv, &Cursor, &FrameInfo, &Next) != AlphaSehSuccess)
            break;
        for (Index = 0; Index < Depth; ++Index)
            if (Seen[Index].Base == FrameInfo.Base && Seen[Index].Function == FrameInfo.Function)
                return Captured;
        Seen[Depth++] = FrameInfo;
        if (Depth > Skip)
            Callers[Captured++] = (PVOID)(uintptr_t)Next.IntRa;
        Cursor = Next;
    }
    return Captured;
}

USHORT NTAPI RtlCaptureStackBackTrace(ULONG FramesToSkip, ULONG FramesToCapture, PVOID *BackTrace, PULONG BackTraceHash)
{
    PVOID Frames[2 * 64];
    ULONG TraceCount, Index, Hash = 0;
    if (!FramesToCapture || FramesToSkip > 63) return 0;
    if (FramesToCapture > 64) FramesToCapture = 64;
    TraceCount = RtlWalkFrameChain(Frames, FramesToCapture + FramesToSkip,
        1u << RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT);
    if (TraceCount <= FramesToSkip) return 0;
    for (Index = 0; Index < FramesToCapture; ++Index)
    {
        if (FramesToSkip + Index >= TraceCount) break;
        if (BackTrace) BackTrace[Index] = Frames[FramesToSkip + Index];
        Hash += PtrToUlong(Frames[FramesToSkip + Index]);
    }
    if (BackTraceHash) *BackTraceHash = Hash;
    return (USHORT)Index;
}

#undef RtlGetCallersAddress
VOID NTAPI RtlGetCallersAddress(PVOID *CallersAddress, PVOID *CallersCaller)
{
    PVOID Frames[2] = {NULL, NULL};
    ULONG Captured = RtlWalkFrameChain(Frames, 2, 2u << RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT);
    if (CallersAddress) *CallersAddress = Captured >= 1 ? Frames[0] : NULL;
    if (CallersCaller) *CallersCaller = Captured >= 2 ? Frames[1] : NULL;
}

static BOOLEAN KiAlphaDeliverUserException(PKTRAP_FRAME TrapFrame, PCONTEXT Context, PEXCEPTION_RECORD Record)
{
    KUSER_EXCEPTION_STACK UserFrame;
    ULONG_PTR Entry = (ULONG_PTR)KeUserExceptionDispatcher;
    ULONG_PTR Stack;
    if (Entry < 0x10000 || Entry >= (UINT64_C(1) << 42) || (Entry & 3) ||
        Context->IntSp < 0x10000 + sizeof(UserFrame) || Context->IntSp >= (UINT64_C(1) << 42) ||
        (Context->IntSp & 15) || Record->NumberParameters > EXCEPTION_MAXIMUM_PARAMETERS)
        return FALSE;
    Stack = Context->IntSp - sizeof(UserFrame);
    RtlZeroMemory(&UserFrame, sizeof(UserFrame));
    UserFrame.Context = *Context;
    UserFrame.ExceptionRecord = *Record;
    if (!NT_SUCCESS(KiAlphaCopyToUser((PVOID)Stack, &UserFrame, sizeof(UserFrame))))
        return FALSE;
    TrapFrame->Context.Fir = Entry;
    TrapFrame->Context.IntT12 = Entry;
    TrapFrame->Context.IntGp = 0;
    TrapFrame->Context.IntSp = Stack;
    TrapFrame->Context.IntA0 = Stack + FIELD_OFFSET(KUSER_EXCEPTION_STACK, ExceptionRecord);
    TrapFrame->Context.IntA1 = Stack + FIELD_OFFSET(KUSER_EXCEPTION_STACK, Context);
    TrapFrame->Context.IntRa = 0;
    TrapFrame->UserSp = Stack;
    TrapFrame->Pal.Pc = Entry;
    return TRUE;
}

VOID NTAPI KiDispatchException(PEXCEPTION_RECORD ExceptionRecord, PKEXCEPTION_FRAME ExceptionFrame,
    PKTRAP_FRAME TrapFrame, KPROCESSOR_MODE PreviousMode, BOOLEAN FirstChance)
{
    CONTEXT Context;
    int Unwound = 0;
    if (!ExceptionRecord || !TrapFrame)
        KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED, 0, 0, (ULONG_PTR)TrapFrame, PreviousMode);
    if (ExceptionRecord->NumberParameters > EXCEPTION_MAXIMUM_PARAMETERS)
        ExceptionRecord->NumberParameters = EXCEPTION_MAXIMUM_PARAMETERS;
    KeGetCurrentPrcb()->KeExceptionDispatchCount++;
    RtlZeroMemory(&Context, sizeof(Context));
    Context.ContextFlags = CONTEXT_FULL;
    KeTrapFrameToContext(TrapFrame, ExceptionFrame, &Context);
    if (PreviousMode != KernelMode)
    {
        PKTHREAD Thread = KeGetCurrentThread();
        PEPROCESS Process = Thread ? (PEPROCESS)Thread->ApcState.Process : NULL;
        if (PspPicoDispatchException(ExceptionRecord, ExceptionFrame, TrapFrame))
            return;
        if (FirstChance)
        {
            if (((!Process || !Process->DebugPort) && !KdIgnoreUmExceptions) ||
                KdIsThisAKdTrap(ExceptionRecord, &Context, PreviousMode))
            {
                if (KiDebugRoutine &&
                    KiDebugRoutine(TrapFrame, ExceptionFrame, ExceptionRecord, &Context, PreviousMode, FALSE))
                {
                    KeContextToTrapFrame(&Context, ExceptionFrame, TrapFrame, Context.ContextFlags, PreviousMode);
                    return;
                }
            }
            if (DbgkForwardException(ExceptionRecord, TRUE, FALSE))
                return;
            if (KiAlphaDeliverUserException(TrapFrame, &Context, ExceptionRecord))
                return;
        }
        if (DbgkForwardException(ExceptionRecord, TRUE, TRUE) ||
            DbgkForwardException(ExceptionRecord, FALSE, TRUE))
            return;
        DbgPrint("KiDispatchException(USER TERM): proc=%s code=0x%x addr=%p ra=0x%llx sp=0x%llx info0=0x%Ix info1=0x%Ix a0=0x%llx a1=0x%llx s0=0x%llx s1=0x%llx s2=0x%llx s3=0x%llx\n",
                 PsGetCurrentProcess() ? (const char *)PsGetCurrentProcess()->ImageFileName : "?",
                 ExceptionRecord->ExceptionCode,
                 ExceptionRecord->ExceptionAddress,
                 (unsigned long long)TrapFrame->Context.IntRa,
                 (unsigned long long)TrapFrame->Context.IntSp,
                 ExceptionRecord->NumberParameters > 0 ? ExceptionRecord->ExceptionInformation[0] : 0,
                 ExceptionRecord->NumberParameters > 1 ? ExceptionRecord->ExceptionInformation[1] : 0,
                 (unsigned long long)TrapFrame->Context.IntA0,
                 (unsigned long long)TrapFrame->Context.IntA1,
                 (unsigned long long)TrapFrame->Context.IntS0,
                 (unsigned long long)TrapFrame->Context.IntS1,
                 (unsigned long long)TrapFrame->Context.IntS2,
                 (unsigned long long)TrapFrame->Context.IntS3);
        ZwTerminateProcess(NtCurrentProcess(), ExceptionRecord->ExceptionCode);
        KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED,
                     ExceptionRecord->ExceptionCode,
                     (ULONG_PTR)ExceptionRecord->ExceptionAddress,
                     (ULONG_PTR)TrapFrame,
                     PreviousMode);
    }
    if (FirstChance)
    {
        if (KiDebugRoutine &&
            KiDebugRoutine(TrapFrame, ExceptionFrame, ExceptionRecord, &Context, KernelMode, FALSE))
        {
            KeContextToTrapFrame(&Context, ExceptionFrame, TrapFrame, Context.ContextFlags, KernelMode);
            return;
        }
        if (KiAlphaDispatchKernelException(ExceptionRecord, &Context, TrapFrame, &Unwound))
        {
            if (Unwound)
            {
                KI_ALPHA_INTERRUPT_STATE ReturnState;
                if (Context.Psr != TrapFrame->Pal.Ps)
                    KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED,
                                 ExceptionRecord->ExceptionCode,
                                 (ULONG_PTR)ExceptionRecord->ExceptionAddress,
                                 (ULONG_PTR)TrapFrame,
                                 0);
                ReturnState = KiAlphaSaveAndDisableInterrupts();
                Context.ContextFlags = CONTEXT_FULL;
                Context.IntZero = 0;
                Context.FltF31 = 0;
                Context.Fpcr &= ALPHA_FPCR_MASK;
                RtlZeroMemory(Context.Fill, sizeof(Context.Fill));
                Context.Psr = ((ULONG)TrapFrame->Pal.Ps & ~7u) | (ULONG)ReturnState.Ipl;
                TrapFrame->Pal.Ps = Context.Psr;
                TrapFrame->Context = Context;
                TrapFrame->Flags = ALPHA_UNWIND_TRAP;
                (void)KiAlphaRestoreInterrupts(ReturnState);
                return;
            }
            KeContextToTrapFrame(&Context, ExceptionFrame, TrapFrame, Context.ContextFlags, KernelMode);
            return;
        }
    }
    if (KiDebugRoutine &&
        KiDebugRoutine(TrapFrame, ExceptionFrame, ExceptionRecord, &Context, KernelMode, TRUE))
    {
        KeContextToTrapFrame(&Context, ExceptionFrame, TrapFrame, Context.ContextFlags, KernelMode);
        return;
    }
    DbgPrint("KMODE_EX cpu=%lu code=0x%lx pc=%p ra=%p sp=%p a0=0x%llx thr=%p\n",
             KeGetCurrentProcessorNumber(),
             ExceptionRecord->ExceptionCode,
             ExceptionRecord->ExceptionAddress,
             (PVOID)(ULONG_PTR)TrapFrame->Context.IntRa,
             (PVOID)(ULONG_PTR)TrapFrame->Context.IntSp,
             (unsigned long long)TrapFrame->Context.IntA0,
             KeGetCurrentThread());
    KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED,
                 ExceptionRecord->ExceptionCode,
                 (ULONG_PTR)ExceptionRecord->ExceptionAddress,
                 ExceptionRecord->ExceptionInformation[0],
                 ExceptionRecord->ExceptionInformation[1]);
}

static int KiAlphaDispatchTrapException(struct _KTRAP_FRAME *Frame, AlphaSehEnvironment *E, const struct AlphaSehLease *Images)
{
    KPROCESSOR_MODE Mode = (Frame->Pal.Ps & 8) ? UserMode : KernelMode;
    EXCEPTION_RECORD Record;
    RtlZeroMemory(&Record, sizeof(Record));
    if (Frame->EntryKind == AlphaMemory)
    {
        uint64_t Va = Frame->Arguments[0], Csr = Frame->Arguments[1], RawAccess = Frame->Arguments[2];
        void *ResolverCtx = NULL;
        AlphaMemoryFaultResolver Resolver = KiAlphaGetMemoryFaultResolver(&ResolverCtx);
        ULONG_PTR AccessInfo;
        ULONG FaultCode;
        NTSTATUS Status;
        if (Csr > 4 || (RawAccess > 1 && RawAccess != UINT64_MAX) ||
            (Csr == 2 && RawAccess != 0) || (Csr == 3 && RawAccess != UINT64_MAX) ||
            (Csr == 4 && RawAccess != 1))
            return 0;
        AccessInfo = RawAccess == 1 ? 1u : (RawAccess == UINT64_MAX ? 8u : 0u);
        FaultCode = (Csr != 0 ? 1u : 0u) | (RawAccess == 1 ? 2u : 0u) | (RawAccess == UINT64_MAX ? 0x10u : 0u);
        if (Mode == KernelMode)
        {
            if (Resolver)
            {
                if (RawAccess > 1 ||
                    !(Images ? AlphaSehCatalogMemoryAccess(Images, &Frame->Context, Va, (unsigned)RawAccess) :
                        AlphaSehMemoryAccess(E, &Frame->Context, Va, (unsigned)RawAccess)))
                    return 0;
                Status = (NTSTATUS)Resolver(ResolverCtx, Va, (unsigned)RawAccess);
                if (Status == STATUS_SUCCESS) return 1;
                if (Status != STATUS_ACCESS_VIOLATION && Status != STATUS_IN_PAGE_ERROR)
                    return 0;
            }
            else
            {
                KIRQL Irql = KeGetCurrentIrql();
                Status = MmAccessFault(FaultCode, (PVOID)(uintptr_t)Va, KernelMode, Frame);
                if (NT_SUCCESS(Status)) return 1;
                if (Irql > APC_LEVEL)
                    KeBugCheckEx(IRQL_NOT_LESS_OR_EQUAL, (ULONG_PTR)Va, Irql,
                                 RawAccess == 1 ? 1 : 0, Frame->Context.Fir);
            }
        }
        else
        {
            if (Resolver)
                Status = (NTSTATUS)Resolver(ResolverCtx, Va, (unsigned)AccessInfo);
            else
                Status = MmAccessFault(FaultCode, (PVOID)(uintptr_t)Va, UserMode, Frame);
            if (NT_SUCCESS(Status)) return 1;
        }
        Record.ExceptionAddress = (PVOID)(uintptr_t)Frame->Context.Fir;
        if (Status == STATUS_IN_PAGE_ERROR)
        {
            Record.ExceptionCode = STATUS_IN_PAGE_ERROR;
            Record.NumberParameters = 3;
            Record.ExceptionInformation[0] = AccessInfo;
            Record.ExceptionInformation[1] = (ULONG_PTR)Va;
            Record.ExceptionInformation[2] = (ULONG_PTR)(ULONG)Status;
        }
        else if (Status == STATUS_GUARD_PAGE_VIOLATION || Status == STATUS_STACK_OVERFLOW)
        {
            Record.ExceptionCode = Status;
            Record.NumberParameters = 2;
            Record.ExceptionInformation[0] = AccessInfo;
            Record.ExceptionInformation[1] = (ULONG_PTR)Va;
        }
        else
        {
            Record.ExceptionCode = STATUS_ACCESS_VIOLATION;
            Record.NumberParameters = 2;
            Record.ExceptionInformation[0] = AccessInfo;
            Record.ExceptionInformation[1] = (ULONG_PTR)Va;
        }
        KiDispatchException(&Record, NULL, Frame, Mode, TRUE);
        return 1;
    }
    if (Frame->EntryKind == AlphaUnaligned)
    {
        if (Frame->Context.Fir < 4) return 0;
        if (Mode == UserMode || Mode == KernelMode)
        {
            uint64_t Va = Frame->Arguments[0];
            uint64_t Op = Frame->Arguments[1];
            uint64_t Reg = Frame->Arguments[2] & 31u;
            ULONGLONG *IRegs = &Frame->Context.IntV0;
            ULONGLONG *FRegs = &Frame->Context.FltF0;
            int RangeOk = (Mode == UserMode)
                ? (Va >= 0x10000ULL && Va <= (1ULL << 42) - 0x10010ULL)
                : ((Va >= UINT64_C(0xfffffc0000000000)) ||
                   (Va >= 0x10000ULL && Va <= (1ULL << 42) - 0x10010ULL));
            if (RangeOk)
            {
                if (Op == 0x0cu || Op == 0x28u || Op == 0x29u || Op == 0x22u || Op == 0x23u)
                {
                    uint64_t Sz = (Op == 0x0cu) ? 2u : ((Op == 0x28u || Op == 0x22u) ? 4u : 8u);
                    if (!MmIsAddressValid((PVOID)(uintptr_t)Va))
                        (void)MmAccessFault(0, (PVOID)(uintptr_t)Va, Mode, Frame);
                    if (!MmIsAddressValid((PVOID)(uintptr_t)(Va + Sz - 1)))
                        (void)MmAccessFault(0, (PVOID)(uintptr_t)(Va + Sz - 1), Mode, Frame);
                    if (MmIsAddressValid((PVOID)(uintptr_t)Va) && MmIsAddressValid((PVOID)(uintptr_t)(Va + Sz - 1)))
                    {
                        uint64_t Val = 0;
                        uint64_t i;
                        for (i = 0; i < Sz; ++i)
                            Val |= ((uint64_t)*(const volatile unsigned char *)(uintptr_t)(Va + i)) << (i * 8u);
                        if (Op == 0x28u && (Val & 0x80000000ULL))
                            Val |= 0xffffffff00000000ULL;
                        if (Op == 0x22u)
                        {
                            uint32_t Tmp32 = (uint32_t)Val;
                            uint64_t RegVal = 0;
                            __asm__ __volatile__("lds $f0, 0(%1)\n\tstt $f0, 0(%0)"
                                                 : : "r"(&RegVal), "r"(&Tmp32) : "$f0", "memory");
                            if (Reg != 31u) FRegs[Reg] = RegVal;
                        }
                        else if (Op == 0x23u)
                        {
                            if (Reg != 31u) FRegs[Reg] = Val;
                        }
                        else
                        {
                            if (Reg != 31u) IRegs[Reg] = Val;
                        }
                        return 1;
                    }
                }
                if (Op == 0x0du || Op == 0x2cu || Op == 0x2du || Op == 0x26u || Op == 0x27u)
                {
                    uint64_t Sz = (Op == 0x0du) ? 2u : ((Op == 0x2cu || Op == 0x26u) ? 4u : 8u);
                    if (!MmIsAddressValid((PVOID)(uintptr_t)Va))
                        (void)MmAccessFault(1, (PVOID)(uintptr_t)Va, Mode, Frame);
                    if (!MmIsAddressValid((PVOID)(uintptr_t)(Va + Sz - 1)))
                        (void)MmAccessFault(1, (PVOID)(uintptr_t)(Va + Sz - 1), Mode, Frame);
                    if (MmIsAddressValid((PVOID)(uintptr_t)Va) && MmIsAddressValid((PVOID)(uintptr_t)(Va + Sz - 1)))
                    {
                        uint64_t Val = (Reg == 31u) ? 0ULL : ((Op == 0x26u || Op == 0x27u) ? FRegs[Reg] : IRegs[Reg]);
                        uint64_t i;
                        if (Op == 0x26u)
                        {
                            uint32_t Tmp32 = 0;
                            __asm__ __volatile__("ldt $f0, 0(%1)\n\tsts $f0, 0(%0)"
                                                 : : "r"(&Tmp32), "r"(&Val) : "$f0", "memory");
                            Val = (uint64_t)Tmp32;
                        }
                        for (i = 0; i < Sz; ++i)
                            *(volatile unsigned char *)(uintptr_t)(Va + i) = (unsigned char)(Val >> (i * 8u));
                        return 1;
                    }
                }
            }
        }
        Record.ExceptionCode = STATUS_DATATYPE_MISALIGNMENT;
        Record.ExceptionAddress = (PVOID)(uintptr_t)(Frame->Context.Fir - 4);
        Record.NumberParameters = 2;
        Record.ExceptionInformation[0] = (ULONG_PTR)Frame->Arguments[1];
        Record.ExceptionInformation[1] = (ULONG_PTR)Frame->Arguments[0];
        KiDispatchException(&Record, NULL, Frame, Mode, TRUE);
        return 1;
    }
    if (Frame->EntryKind == AlphaArithmetic)
    {
        uint64_t Summary = Frame->Arguments[0];
        if (Mode == UserMode && (Summary & 0x01u)) return 1;
        if (Frame->Context.Fir < 4 || !Summary) return 0;
        Record.ExceptionAddress = (PVOID)(uintptr_t)(Frame->Context.Fir - 4);
        if (Summary & 0x40u) Record.ExceptionCode = STATUS_INTEGER_OVERFLOW;
        else if (Summary & 0x02u) Record.ExceptionCode = STATUS_FLOAT_INVALID_OPERATION;
        else if (Summary & 0x04u) Record.ExceptionCode = STATUS_FLOAT_DIVIDE_BY_ZERO;
        else if (Summary & 0x08u) Record.ExceptionCode = STATUS_FLOAT_OVERFLOW;
        else if (Summary & 0x10u) Record.ExceptionCode = STATUS_FLOAT_UNDERFLOW;
        else if (Summary & 0x20u) Record.ExceptionCode = STATUS_FLOAT_INEXACT_RESULT;
        else return 0;
        KiDispatchException(&Record, NULL, Frame, Mode, TRUE);
        return 1;
    }
    if (Frame->EntryKind == AlphaInstruction)
    {
        uint64_t Kind = Frame->Arguments[0];
        if (Kind == 0)
        {
            if (Frame->Context.Fir < 4) return 0;
            Record.ExceptionCode = STATUS_BREAKPOINT;
            Record.ExceptionAddress = (PVOID)(uintptr_t)(Frame->Context.Fir - 4);
            Record.NumberParameters = 1;
            Record.ExceptionInformation[0] = 0;
            KiDispatchException(&Record, NULL, Frame, Mode, TRUE);
            return 1;
        }
        if (Kind == 1)
        {
            if (Mode == KernelMode || Frame->Context.Fir < 4) return 0;
            Record.ExceptionCode = STATUS_BREAKPOINT;
            Record.ExceptionAddress = (PVOID)(uintptr_t)(Frame->Context.Fir - 4);
            Record.NumberParameters = 1;
            Record.ExceptionInformation[0] = 1;
            KiDispatchException(&Record, NULL, Frame, UserMode, TRUE);
            return 1;
        }
        if (Kind == 2)
        {
            int64_t Code = (int64_t)Frame->Context.IntA0;
            if (Frame->Context.Fir < 4) return 0;
            if (Mode == KernelMode)
            {
                if (Frame->Context.Fir - 4 == (uintptr_t)KiAlphaRaiseExceptionTrap)
                {
                    const EXCEPTION_RECORD *Source = (const EXCEPTION_RECORD *)(uintptr_t)Frame->Context.IntA0;
                    if (!KernelSpanValid((ULONG_PTR)Source, sizeof(*Source)) ||
                        Source->NumberParameters > EXCEPTION_MAXIMUM_PARAMETERS)
                        return 0;
                    Record = *Source;
                    Record.ExceptionFlags |= EXCEPTION_SOFTWARE_ORIGINATE;
                    if (!Record.ExceptionAddress)
                        Record.ExceptionAddress = (PVOID)(uintptr_t)Frame->Context.IntRa;
                    KiDispatchException(&Record, NULL, Frame, KernelMode, TRUE);
                    return 1;
                }
                if (Frame->Context.Fir - 4 == (uintptr_t)KiAlphaRaiseStatusTrap)
                {
                    if (Code != (int64_t)(int32_t)Code) return 0;
                    Record.ExceptionCode = (NTSTATUS)(int32_t)Code;
                    Record.ExceptionFlags = EXCEPTION_NONCONTINUABLE | EXCEPTION_SOFTWARE_ORIGINATE;
                    Record.ExceptionAddress = (PVOID)(uintptr_t)Frame->Context.IntRa;
                    KiDispatchException(&Record, NULL, Frame, KernelMode, TRUE);
                    return 1;
                }
                if (Code == -1) Record.ExceptionCode = STATUS_INTEGER_OVERFLOW;
                else if (Code == -2) Record.ExceptionCode = STATUS_INTEGER_DIVIDE_BY_ZERO;
                else if (Code == (int64_t)(int32_t)STATUS_ASSERTION_FAILURE)
                    Record.ExceptionCode = STATUS_ASSERTION_FAILURE;
                else return 0;
                Record.ExceptionAddress = (PVOID)(uintptr_t)(Frame->Context.Fir - 4);
                KiDispatchException(&Record, NULL, Frame, KernelMode, TRUE);
                return 1;
            }
            if (Code == -1) Record.ExceptionCode = STATUS_INTEGER_OVERFLOW;
            else if (Code == -2) Record.ExceptionCode = STATUS_INTEGER_DIVIDE_BY_ZERO;
            else if (Code == -3) Record.ExceptionCode = STATUS_FLOAT_OVERFLOW;
            else if (Code == -4) Record.ExceptionCode = STATUS_FLOAT_DIVIDE_BY_ZERO;
            else if (Code == -5) Record.ExceptionCode = STATUS_FLOAT_UNDERFLOW;
            else if (Code == -6) Record.ExceptionCode = STATUS_FLOAT_INVALID_OPERATION;
            else if (Code == -7) Record.ExceptionCode = STATUS_FLOAT_INEXACT_RESULT;
            else if (Code == -8) Record.ExceptionCode = STATUS_ARRAY_BOUNDS_EXCEEDED;
            else if (Code == (int64_t)(int32_t)STATUS_ASSERTION_FAILURE)
                Record.ExceptionCode = STATUS_ASSERTION_FAILURE;
            else Record.ExceptionCode = STATUS_ILLEGAL_INSTRUCTION;
            Record.ExceptionAddress = (PVOID)(uintptr_t)(Frame->Context.Fir - 4);
            KiDispatchException(&Record, NULL, Frame, UserMode, TRUE);
            return 1;
        }
        if (Kind == 3)
        {
            if (Mode == KernelMode) return 0;
            Record.ExceptionCode = STATUS_ILLEGAL_INSTRUCTION;
            Record.ExceptionAddress = (PVOID)(uintptr_t)Frame->Context.Fir;
            KiDispatchException(&Record, NULL, Frame, UserMode, TRUE);
            return 1;
        }
        if (Kind == 4)
        {
            if (Mode == KernelMode || Frame->Context.Fir < 4) return 0;
            Record.ExceptionCode = STATUS_ILLEGAL_INSTRUCTION;
            Record.ExceptionAddress = (PVOID)(uintptr_t)(Frame->Context.Fir - 4);
            KiDispatchException(&Record, NULL, Frame, UserMode, TRUE);
            return 1;
        }
    }
    return 0;
}

int NTAPI KiAlphaEnableExceptionDispatch(void)
{
    return KiAlphaSetExceptionDispatchHook(KiAlphaDispatchTrapException);
}
