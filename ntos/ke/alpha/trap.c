/* SPDX-License-Identifier: GPL-3.0-only */
#include <ntifs.h>
#include <ndk/ketypes.h>
#include <internal/alpha/ke.h>
#include <internal/alpha/interrupt-control.h>
#include <internal/alpha/interrupt.h>
#include "trap-state.h"
#include "service.h"
extern DECLSPEC_NORETURN VOID KiAlphaReturnFromTrap(PKTRAP_FRAME);
extern DECLSPEC_NORETURN VOID KiAlphaTrapFailure(VOID);
typedef int (*ALPHA_TRAP_HANDLER)(KTRAP_FRAME *,void *);
typedef int (*ALPHA_INTERRUPT_HANDLER)(KTRAP_FRAME *,ULONG_PTR,void *);
typedef struct { ALPHA_TRAP_HANDLER Handler; void *Context; unsigned MaximumDepth;
    ALPHA_INTERRUPT_HANDLER InterruptHandler; void *InterruptContext;
    AlphaTrapStack Bootstrap, *Stack; AlphaServiceHandler ServiceHandler; void *ServiceContext;
    AlphaUserApcHook UserApcHook; } ALPHA_TRAP_STATE;
static ALPHA_TRAP_STATE State[64];
static AlphaTrapStack *TrapStack(ALPHA_TRAP_STATE *S)
{
    return S->Stack ? S->Stack : &S->Bootstrap;
}
static int Resident(const AlphaTrapStack *S)
{
    return S->Owner && S->Low >= UINT64_C(0xfffffc0000000000) &&
        S->High <= UINT64_C(0xfffffffffffff000) && S->High > S->Low &&
        S->High - S->Low >= KERNEL_STACK_SIZE && S->High - S->Low <= KERNEL_LARGE_STACK_SIZE && !((S->Low | S->High) & 15) &&
        S->Owner->StackLimit == S->Low && (uintptr_t)S->Owner->StackBase == S->High;
}
static int Owned(const AlphaTrapStack *S, const KTRAP_FRAME *Frame)
{
    uintptr_t Address = (uintptr_t)Frame;
    return Frame && !(Address & 15) && (!S->Owner ||
        (Address >= S->Low && Address <= S->High && sizeof(*Frame) + 48 <= S->High - Address));
}
static int ModeValid(KPROCESSOR_MODE Mode)
{
    return Mode == KernelMode || Mode == UserMode;
}
static int PublicationValid(const AlphaTrapStack *S)
{
    PKTRAP_FRAME Expected = NULL;
    unsigned Index;
    if (!S->Owner)
    {
        if (S->Depth > RTL_NUMBER_OF(S->Entries) || S->ZwDepth > 16) return 0;
        for (Index = 0; Index < S->Depth; ++Index)
            if (S->Entries[Index].Published || S->Entries[Index].ServiceState ||
                S->Entries[Index].ContinuePending) return 0;
        return 1;
    }
    if (!Resident(S) || !ModeValid(S->Owner->PreviousMode) || S->Depth > RTL_NUMBER_OF(S->Entries) ||
        S->ZwDepth > 16 || (S->ZwDepth && S->Owner->PreviousMode != KernelMode)) return 0;
    for (Index = 0; Index < S->Depth; ++Index)
    {
        const AlphaTrapEntry *E = S->Entries + Index;
        if (!Owned(S, E->Frame) || E->Kind != E->Frame->EntryKind ||
            E->Mode != ((E->Frame->Pal.Ps & 8) ? UserMode : KernelMode)) return 0;
        if (E->Published)
        {
            if (E->Kind == AlphaInterrupt || E->Mode != UserMode ||
                !ModeValid(E->PreviousMode) || E->PreviousThreadFrame != Expected ||
                (E->Kind != AlphaSyscall && (E->ServiceState || E->ContinuePending)) ||
                E->ServiceState > AlphaServiceLeaving ||
                (E->ContinuePending && E->ServiceState == AlphaServiceLeaving) ||
                S->Owner->PreviousMode != (S->ZwDepth ? KernelMode : UserMode)) return 0;
            Expected = E->ServiceState == AlphaServiceLeaving ? E->PreviousThreadFrame : E->Frame;
        }
        else if (E->Kind == AlphaSyscall || (E->Mode == UserMode && E->Kind != AlphaInterrupt) ||
                 E->ServiceState || E->ContinuePending) return 0;
    }
    return S->Owner->TrapFrame == Expected;
}
static int Transferable(const AlphaTrapStack *S)
{
    unsigned Index;
    if (!Resident(S) || !PublicationValid(S) ||
        (!S->Owner->TrapFrame && S->Owner->PreviousMode != KernelMode) ||
        S->Depth > RTL_NUMBER_OF(S->Entries)) return 0;
    for (Index = 0; Index < S->Depth; ++Index)
    {
        const AlphaTrapEntry *E = S->Entries + Index;
        PKTRAP_FRAME Frame = E->Frame;
        if (E->ServiceState == AlphaServiceLeaving || E->ContinuePending ||
            !Owned(S, Frame) || Frame->EntryKind != E->Kind ||
            Frame->EntryKind == AlphaInterrupt || Frame->Flags ||
            Frame->Previous != (Index ? S->Entries[Index - 1].Frame : NULL) ||
            !KiAlphaValidateTrapReturn(Frame, (uintptr_t)Frame + sizeof(*Frame) + 48)) return 0;
    }
    return 1;
}
int KiAlphaTrapStackValid(const AlphaTrapStack *S)
{
    return S && Transferable(S);
}
int NTAPI KiAlphaServiceFrameActive(PKTHREAD Thread, PKTRAP_FRAME Frame)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaTrapStack *S;
    int Active = 0;
    if (Cpu < RTL_NUMBER_OF(State) && Thread && Frame)
    {
        S = TrapStack(&State[Cpu]);
        Active = KiAlphaTrapStackBound(S) && S->Owner == Thread && PublicationValid(S) &&
            S->Depth > 0 && !S->ZwDepth && S->Entries[S->Depth - 1].Frame == Frame && S->Entries[S->Depth - 1].Published &&
            S->Entries[S->Depth - 1].Kind == AlphaSyscall &&
            S->Entries[S->Depth - 1].ServiceState != AlphaServiceLeaving && Thread->PreviousMode == UserMode;
    }
    (void)KiAlphaRestoreInterrupts(Prior);
    return Active;
}
int NTAPI KiAlphaMarkContinuePending(void)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaTrapStack *S;
    int Marked = 0;
    if (Cpu < RTL_NUMBER_OF(State))
    {
        S = TrapStack(&State[Cpu]);
        if (KiAlphaTrapStackBound(S) && PublicationValid(S) && S->Depth > 0 &&
            S->Entries[S->Depth - 1].Published && S->Entries[S->Depth - 1].ServiceState != AlphaServiceLeaving &&
            !S->Entries[S->Depth - 1].ContinuePending)
        {
            S->Entries[S->Depth - 1].ContinuePending = TRUE;
            Marked = 1;
        }
    }
    (void)KiAlphaRestoreInterrupts(Prior);
    return Marked;
}
int NTAPI KiAlphaConsumeContinuePending(PKTRAP_FRAME Frame)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaTrapStack *S;
    if (Cpu >= RTL_NUMBER_OF(State) || !Frame || KiAlphaReadIpl() != 7) return 0;
    S = TrapStack(&State[Cpu]);
    if (!KiAlphaTrapStackBound(S) || !PublicationValid(S) || !S->Depth ||
        S->Entries[S->Depth - 1].Frame != Frame || !S->Entries[S->Depth - 1].Published || !S->Entries[S->Depth - 1].ContinuePending)
        return 0;
    S->Entries[S->Depth - 1].ContinuePending = FALSE;
    return 1;
}
NTSTATUS NTAPI KiContinueExtendedState(PCONTEXT Context, ULONG ContextFlags)
{
    UNREFERENCED_PARAMETER(Context);
    if (!(ContextFlags & CONTEXT_ALPHA) || (ContextFlags & ~CONTEXT_FULL) ||
        !KiAlphaMarkContinuePending()) return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}
PKEXCEPTION_FRAME NTAPI KiEnterServiceException(PKTHREAD Thread, PKTRAP_FRAME TrapFrame,
    PCONTEXT Context, KPROCESSOR_MODE PreviousMode, PKEXCEPTION_FRAME ExceptionFrame,
    PKI_SERVICE_EXCEPTION_STATE ServiceState)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaTrapStack *S;
    UNREFERENCED_PARAMETER(Context);
    if (Cpu >= RTL_NUMBER_OF(State) || !Thread || !TrapFrame || !ServiceState || ExceptionFrame ||
        PreviousMode != UserMode) KiAlphaTrapFailure();
    S = TrapStack(&State[Cpu]);
    if (!KiAlphaTrapStackBound(S) || S->Owner != Thread || !PublicationValid(S) ||
        !S->Depth || S->Entries[S->Depth - 1].Frame != TrapFrame || !S->Entries[S->Depth - 1].Published ||
        S->Entries[S->Depth - 1].Kind != AlphaSyscall ||
        S->Entries[S->Depth - 1].ServiceState != AlphaServiceNormal || S->Entries[S->Depth - 1].ContinuePending)
        KiAlphaTrapFailure();
    S->Entries[S->Depth - 1].ServiceState = AlphaServiceEntered;
    ServiceState->Thread = Thread;
    ServiceState->TrapFrame = TrapFrame;
    ServiceState->Active = TRUE;
    (void)KiAlphaRestoreInterrupts(Prior);
    return NULL;
}
VOID NTAPI KiAbortServiceException(PKTRAP_FRAME TrapFrame, PKEXCEPTION_FRAME ExceptionFrame,
    PKI_SERVICE_EXCEPTION_STATE ServiceState)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaTrapStack *S;
    if (Cpu >= RTL_NUMBER_OF(State) || !TrapFrame || ExceptionFrame || !ServiceState ||
        !ServiceState->Active || ServiceState->TrapFrame != TrapFrame) KiAlphaTrapFailure();
    S = TrapStack(&State[Cpu]);
    if (!KiAlphaTrapStackBound(S) || S->Owner != ServiceState->Thread || !PublicationValid(S) ||
        !S->Depth || S->Entries[S->Depth - 1].Frame != TrapFrame || !S->Entries[S->Depth - 1].Published ||
        S->Entries[S->Depth - 1].ServiceState != AlphaServiceEntered) KiAlphaTrapFailure();
    ServiceState->Active = FALSE;
    S->Entries[S->Depth - 1].ContinuePending = FALSE;
    S->Entries[S->Depth - 1].ServiceState = AlphaServiceNormal;
    (void)KiAlphaRestoreInterrupts(Prior);
}
VOID NTAPI KiLeaveServiceException(PKTHREAD Thread, PKTRAP_FRAME TrapFrame)
{
    KI_ALPHA_INTERRUPT_STATE Prior;
    unsigned Cpu;
    AlphaTrapStack *S;
    if (Thread && TrapFrame && (TrapFrame->Pal.Ps & 8) && KeGetPcr()->CurrentIrql == PASSIVE_LEVEL)
        KiAlphaDeliverPendingUserApcs(TrapFrame);
    Prior = KiAlphaSaveAndDisableInterrupts();
    Cpu = KeGetCurrentProcessorNumber();
    if (Cpu >= RTL_NUMBER_OF(State) || !Thread || !TrapFrame) KiAlphaTrapFailure();
    S = TrapStack(&State[Cpu]);
    if (!KiAlphaTrapStackBound(S) || S->Owner != Thread || !PublicationValid(S) ||
        !S->Depth || S->Entries[S->Depth - 1].Frame != TrapFrame || !S->Entries[S->Depth - 1].Published ||
        S->Entries[S->Depth - 1].ServiceState != AlphaServiceEntered || S->Entries[S->Depth - 1].ContinuePending)
        KiAlphaTrapFailure();
    S->Entries[S->Depth - 1].ServiceState = AlphaServiceLeaving;
    Thread->TrapFrame = S->Entries[S->Depth - 1].PreviousThreadFrame;
    (void)KiAlphaRestoreInterrupts(Prior);
}
int KiAlphaTrapStackBound(const AlphaTrapStack *Stack)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    return Cpu < RTL_NUMBER_OF(State) && Stack && TrapStack(&State[Cpu]) == Stack &&
        Stack->Owner == KeGetCurrentThread() && Resident(Stack);
}
int KiAlphaSelectTrapStack(AlphaTrapStack *From, AlphaTrapStack *To)
{
    register uint64_t Ps __asm__("$0");
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaTrapStack *Current;
    PKTHREAD Thread;
    if (Cpu >= RTL_NUMBER_OF(State)) return 0;
    __asm__ __volatile__("call_pal 0x36" : "=r"(Ps) : : "$1", "$22", "$23", "$24", "$25", "memory");
    if (Ps != 7) return 0;
    Current = TrapStack(&State[Cpu]);
    if (!To) return !From && !Current->Depth;
    Thread = KeGetCurrentThread();
    if (!Transferable(To)) return 0;
    if (From)
    {
        if (From != Current || From == To || !Transferable(From) ||
            (Thread != From->Owner && Thread != To->Owner)) return 0;
    }
    else if (Current->Depth || To->Depth || Thread != To->Owner) return 0;
    State[Cpu].Stack = To;
    return 1;
}
void KiAlphaSetTrapHandler(ALPHA_TRAP_HANDLER Handler,void *Context)
{
    unsigned Cpu=KeGetCurrentProcessorNumber();
    if (Cpu>=64) return;
    State[Cpu].Handler=Handler; State[Cpu].Context=Context;
}
int NTAPI KiAlphaSetServiceHandler(AlphaServiceHandler Handler, void *Context)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu = KeGetCurrentProcessorNumber();
    int Installed = 0;
    if (Handler && Cpu < RTL_NUMBER_OF(State) && !TrapStack(&State[Cpu])->Depth &&
        !State[Cpu].ServiceHandler && Prior.Ipl == 7 && KeGetPcr()->CurrentIrql == HIGH_LEVEL)
    {
        State[Cpu].ServiceContext = Context;
        State[Cpu].ServiceHandler = Handler;
        Installed = 1;
    }
    (void)KiAlphaRestoreInterrupts(Prior);
    return Installed;
}
int NTAPI KiAlphaSetUserApcHook(AlphaUserApcHook Hook)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu = KeGetCurrentProcessorNumber();
    int Installed = 0;
    if (Hook && Cpu < RTL_NUMBER_OF(State) && !TrapStack(&State[Cpu])->Depth &&
        !State[Cpu].UserApcHook && Prior.Ipl == 7 && KeGetPcr()->CurrentIrql == HIGH_LEVEL)
    {
        State[Cpu].UserApcHook = Hook;
        Installed = 1;
    }
    (void)KiAlphaRestoreInterrupts(Prior);
    return Installed;
}
void NTAPI KiAlphaDeliverPendingUserApcs(PKTRAP_FRAME Frame)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaUserApcHook Hook = Cpu < RTL_NUMBER_OF(State) ? State[Cpu].UserApcHook : NULL;
    if (Hook && Frame) Hook(Frame);
}
int NTAPI KiAlphaEnterZwMode(PKTHREAD Thread, KPROCESSOR_MODE *SavedMode)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu = KeGetCurrentProcessorNumber();
    int Entered = 0;
    if (Cpu < RTL_NUMBER_OF(State) && Thread && SavedMode &&
        Thread == KeGetCurrentThread() && ModeValid(Thread->PreviousMode))
    {
        AlphaTrapStack *S = TrapStack(&State[Cpu]);
        if ((!S->Owner || KiAlphaTrapStackBound(S)) && PublicationValid(S) && S->ZwDepth < 16)
        {
            *SavedMode = Thread->PreviousMode;
            ++S->ZwDepth;
            Thread->PreviousMode = KernelMode;
            Entered = 1;
        }
    }
    (void)KiAlphaRestoreInterrupts(Prior);
    return Entered;
}
int NTAPI KiAlphaLeaveZwMode(PKTHREAD Thread, KPROCESSOR_MODE SavedMode)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu = KeGetCurrentProcessorNumber();
    int Left = 0;
    if (Cpu < RTL_NUMBER_OF(State) && Thread &&
        Thread == KeGetCurrentThread() && ModeValid(SavedMode))
    {
        AlphaTrapStack *S = TrapStack(&State[Cpu]);
        if ((!S->Owner || KiAlphaTrapStackBound(S)) && PublicationValid(S) && S->ZwDepth &&
            (!S->Owner || !S->Depth || !S->Entries[0].Published ||
             SavedMode == (S->ZwDepth > 1 ? KernelMode : UserMode)))
        {
            --S->ZwDepth;
            Thread->PreviousMode = SavedMode;
            Left = 1;
        }
    }
    (void)KiAlphaRestoreInterrupts(Prior);
    return Left;
}
int KiAlphaSetInterruptHandler(ALPHA_INTERRUPT_HANDLER Handler,void *Context)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu = KeGetCurrentProcessorNumber();
    int Installed = 0;
    if (Handler && Cpu < RTL_NUMBER_OF(State) && !TrapStack(&State[Cpu])->Depth && !State[Cpu].InterruptHandler &&
        Prior.Ipl == 7 && KeGetPcr()->CurrentIrql == HIGH_LEVEL)
    {
        State[Cpu].InterruptContext = Context;
        State[Cpu].InterruptHandler = Handler;
        Installed = 1;
    }
    (void)KiAlphaRestoreInterrupts(Prior);
    return Installed;
}
unsigned KiAlphaMaximumTrapDepth(void)
{ unsigned Cpu=KeGetCurrentProcessorNumber(); return Cpu<64 ? State[Cpu].MaximumDepth : 0; }
unsigned KiAlphaTrapDepth(void)
{ unsigned Cpu=KeGetCurrentProcessorNumber(); return Cpu<64 ? TrapStack(&State[Cpu])->Depth : 5; }
static int KiAlphaValidateUnwindTrap(const AlphaTrapStack *S, const KTRAP_FRAME *F, uint64_t OriginalKernelSp)
{
    const CONTEXT *C = &F->Context;
    uint64_t Low = (uint64_t)S->Low, High = (uint64_t)S->High;
    if (C->ContextFlags != CONTEXT_FULL || C->IntZero || C->FltF31 || (C->Fpcr & ~ALPHA_FPCR_MASK) ||
        (C->Fir & 3) || (C->IntSp & 15) || (C->Psr & 8) || (F->Pal.Ps & 8) || F->Fen != 1 ||
        F->Flags != 1U || C->Psr != F->Pal.Ps)
        return 0;
    return Low < High && OriginalKernelSp >= Low && C->IntSp >= OriginalKernelSp && C->IntSp <= High &&
           C->Fir >= UINT64_C(0xfffffc0000000000) && C->IntGp >= UINT64_C(0xfffffc0000000000);
}
static int KiAlphaPopTrapMasked(PKTRAP_FRAME Frame, UCHAR ExpectedState)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaTrapStack *S;
    if (Cpu < RTL_NUMBER_OF(State))
    {
        S = TrapStack(&State[Cpu]);
        Frame->Context.Fpcr &= ALPHA_FPCR_MASK;
        if ((!S->Owner || Frame->EntryKind == AlphaInterrupt || KiAlphaTrapStackBound(S)) && PublicationValid(S) && Owned(S, Frame) && S->Depth &&
            S->Depth <= RTL_NUMBER_OF(S->Entries) && S->Entries[S->Depth - 1].Frame == Frame &&
            Frame->EntryKind == S->Entries[S->Depth - 1].Kind &&
            ((Frame->Pal.Ps & 8) ? UserMode : KernelMode) == S->Entries[S->Depth - 1].Mode &&
            !S->Entries[S->Depth - 1].ContinuePending &&
            S->Entries[S->Depth - 1].ServiceState == ExpectedState &&
            (!S->Entries[S->Depth - 1].Published || (!S->ZwDepth && S->Owner->PreviousMode == UserMode)) &&
            Frame->Previous == (S->Depth > 1 ? S->Entries[S->Depth - 2].Frame : NULL) &&
            ((Frame->Flags & 1U)
                ? KiAlphaValidateUnwindTrap(S, Frame, (uint64_t)(uintptr_t)Frame + sizeof(*Frame) + 48)
                : KiAlphaValidateTrapReturn(Frame, (uint64_t)(uintptr_t)Frame + sizeof(*Frame) + 48)))
        {
            AlphaTrapEntry *E = S->Entries + S->Depth - 1;
            if (E->Published)
            {
                S->Owner->TrapFrame = E->PreviousThreadFrame;
                S->Owner->PreviousMode = E->PreviousMode;
            }
            --S->Depth;
            E->Frame = E->PreviousThreadFrame = NULL;
            E->Kind = 0; E->Mode = E->PreviousMode = KernelMode;
            E->Published = E->ContinuePending = FALSE; E->ServiceState = AlphaServiceNormal;
            return 1;
        }
    }
    return 0;
}
int NTAPI KiAlphaCompleteTrap(PKTRAP_FRAME Frame)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    if (KiAlphaPopTrapMasked(Frame, AlphaServiceNormal)) return 1;
    (void)KiAlphaRestoreInterrupts(Prior);
    return 0;
}
int NTAPI KiAlphaCompleteCallbackTrap(PKTRAP_FRAME Frame)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    int Popped = KiAlphaPopTrapMasked(Frame, AlphaServiceNormal) ||
                 KiAlphaPopTrapMasked(Frame, AlphaServiceEntered) ||
                 KiAlphaPopTrapMasked(Frame, AlphaServiceLeaving);
    (void)KiAlphaRestoreInterrupts(Prior);
    return Popped;
}
DECLSPEC_NORETURN VOID NTAPI KiExceptionExit(PKTRAP_FRAME TrapFrame, PKEXCEPTION_FRAME ExceptionFrame)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu = KeGetCurrentProcessorNumber();
    if (!ExceptionFrame && Cpu < RTL_NUMBER_OF(State) && TrapStack(&State[Cpu])->Owner &&
        TrapFrame && (TrapFrame->Pal.Ps & 8) && NT_SUCCESS(KiAlphaCheckUserReturn(Prior.Ipl)) &&
        KiAlphaPopTrapMasked(TrapFrame, AlphaServiceLeaving))
        KiAlphaReturnFromTrap(TrapFrame);
    KiAlphaTrapFailure();
}
int KiAlphaTrapHandler(KTRAP_FRAME *Frame)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    unsigned Cpu=KeGetCurrentProcessorNumber();
    ALPHA_TRAP_STATE *S;
    AlphaTrapStack *Stack;
    AlphaTrapEntry *Entry;
    KTRAP_FRAME *Previous;
    ALPHA_TRAP_HANDLER Handler;
    void *Context;
    int Handled;
    if (Cpu>=64) return 0;
    S=&State[Cpu];
    Stack=TrapStack(S);
    if ((Frame->EntryKind != AlphaInterrupt && Stack->Owner && !KiAlphaTrapStackBound(Stack)) || !PublicationValid(Stack) || !Owned(Stack, Frame))
    {
        extern VOID KiAlphaPrintHexLine(PCSTR, ULONG64);
        KiAlphaPrintHexLine("  TRAP0 cpu=", Cpu);
        KiAlphaPrintHexLine("  TRAP0 kind=", Frame->EntryKind);
        KiAlphaPrintHexLine("  TRAP0 pc=", Frame->Pal.Pc);
        KiAlphaPrintHexLine("  TRAP0 a0=", Frame->Arguments[0]);
        KiAlphaPrintHexLine("  TRAP0 owner=", (ULONG64)(ULONG_PTR)Stack->Owner);
        return 0;
    }
    Handler = S->Handler;
    Context = S->Context;
    if (Frame->EntryKind == AlphaSyscall && S->ServiceHandler)
    { Handler = S->ServiceHandler; Context = S->ServiceContext; }
    Frame->Context.Fpcr &= ALPHA_FPCR_MASK;
    if (!(Frame->EntryKind == AlphaInterrupt ? S->InterruptHandler != NULL : Handler != NULL) ||
        Stack->Depth>=RTL_NUMBER_OF(Stack->Entries) ||
        (!(Frame->Pal.Ps & 8) && !KiAlphaValidateTrapReturn(Frame,(uint64_t)(uintptr_t)Frame+sizeof(*Frame)+48)))
    {
        extern VOID KiAlphaPrintHexLine(PCSTR, ULONG64);
        KiAlphaPrintHexLine("  TRAP1 cpu=", Cpu);
        KiAlphaPrintHexLine("  TRAP1 kind=", Frame->EntryKind);
        KiAlphaPrintHexLine("  TRAP1 pc=", Frame->Pal.Pc);
        KiAlphaPrintHexLine("  TRAP1 depth=", Stack->Depth);
        return 0;
    }
    if (Stack->Owner && Frame->EntryKind == AlphaSyscall &&
        (!S->ServiceHandler || !(Frame->Pal.Ps & 8))) return 0;
    Previous=Stack->Depth ? Stack->Entries[Stack->Depth-1].Frame : NULL;
    Frame->Previous=Previous;
    Entry=Stack->Entries+Stack->Depth;
    Entry->Frame=Frame; Entry->Kind=Frame->EntryKind;
    Entry->Mode=(Frame->Pal.Ps & 8) ? UserMode : KernelMode;
    Entry->Published=Stack->Owner && Entry->Mode==UserMode && Frame->EntryKind!=AlphaInterrupt;
    Entry->ContinuePending=FALSE; Entry->ServiceState=AlphaServiceNormal;
    Entry->PreviousThreadFrame=NULL; Entry->PreviousMode=KernelMode;
    if (Entry->Published)
    {
        Entry->PreviousThreadFrame=Stack->Owner->TrapFrame;
        Entry->PreviousMode=Stack->Owner->PreviousMode;
        Stack->Owner->TrapFrame=Frame; Stack->Owner->PreviousMode=UserMode;
    }
    if (++Stack->Depth>S->MaximumDepth) S->MaximumDepth=Stack->Depth;
    if (Frame->EntryKind == AlphaInterrupt)
    {
        Handled = S->InterruptHandler(Frame, Prior.Ipl, S->InterruptContext);
        if (Handled && (Frame->Pal.Ps & 8) && KeGetCurrentIrql() == PASSIVE_LEVEL)
        {
            extern VOID NTAPI KiAlphaDrainTimerRequest(VOID);
            (void)KiAlphaRestoreInterrupts(Prior);
            KiAlphaDrainTimerRequest();
        }
    }
    else
    {
        (void)KiAlphaRestoreInterrupts(Prior);
        Handled = Handler(Frame, Context);
        if (Handled && Stack->Owner && Stack->Depth == 1 && Frame->EntryKind != AlphaSyscall &&
            (Frame->Pal.Ps & 8) && KeGetPcr()->CurrentIrql == PASSIVE_LEVEL)
            KiAlphaDeliverPendingUserApcs(Frame);
    }
    (void)KiAlphaSaveAndDisableInterrupts();
    return KiAlphaPopTrapMasked(Frame, AlphaServiceNormal) && Handled;
}
