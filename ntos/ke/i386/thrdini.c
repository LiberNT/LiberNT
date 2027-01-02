/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The first stack of an i386 thread, and the C side of a thread switch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* The x87 and SSE control words of a new thread: every exception masked, 53-bit precision */
#define KI_FIRST_FPU_CONTROL 0x27F
#define KI_FIRST_MXCSR       0x1F80
#define KI_FNSAVE_ALL_EMPTY  0xFFFFFFFF

/* The CR0 bits that belong to the thread, not to the processor */
#define KI_THREAD_CR0_BITS (CR0_MP | CR0_EM | CR0_TS)

/* What a thread leaves on its stack while another one runs. ke/i386/switch.S builds it as well. */
typedef struct _KSWITCHFRAME
{
    PVOID ExceptionList;
    BOOLEAN ApcBypassDisable;
    PVOID RetAddr;
} KSWITCHFRAME, *PKSWITCHFRAME;

/* The low end of a stack nothing ran on yet. A trap frame follows for a user thread, then the FPU state. */
typedef struct _KI_FIRST_FRAME
{
    KSWITCHFRAME Switch;
    PKSYSTEM_ROUTINE SystemRoutine;
    PKSTART_ROUTINE StartRoutine;
    PVOID StartContext;
    BOOLEAN EntersUserMode;
} KI_FIRST_FRAME, *PKI_FIRST_FRAME;

C_ASSERT(FIELD_OFFSET(KSWITCHFRAME, RetAddr) == 8);

VOID FASTCALL KiSwitchThreads(_In_ PKTHREAD OldThread, _In_ PVOID NewThreadStack);
VOID FASTCALL KiRetireDpcListInDpcStack(_In_ PKPRCB Prcb, _In_ PVOID DpcStack);

/* Empties an FPU state. The registers can keep old values, since all are marked empty. */
static
VOID
KiResetFpuState(
    _Inout_ PVOID State)
{
    if (KeI386FxsrPresent)
    {
        PFXSAVE_FORMAT Extended = State;

        RtlZeroMemory(Extended, FIELD_OFFSET(FXSAVE_FORMAT, MXCsr));
        Extended->MXCsr = KI_FIRST_MXCSR;
        Extended->ControlWord = KI_FIRST_FPU_CONTROL;
    }
    else
    {
        PFNSAVE_FORMAT Legacy = State;

        RtlZeroMemory(Legacy, FIELD_OFFSET(FNSAVE_FORMAT, RegisterArea));
        Legacy->TagWord = KI_FNSAVE_ALL_EMPTY;
        Legacy->ControlWord = KI_FIRST_FPU_CONTROL;
    }
}

/* Gives a user thread the registers it starts with. Its trap frame and FPU state are zero so far. */
static
VOID
KiBuildFirstTrapFrame(
    _Out_ PKTRAP_FRAME TrapFrame,
    _In_ PCONTEXT InitialContext)
{
    CONTEXT Registers = *InitialContext;
    ULONG Parts;

    C_ASSERT(sizeof(FLOATING_SAVE_AREA) >= FIELD_OFFSET(FNSAVE_FORMAT, RegisterArea));
    C_ASSERT(sizeof(Registers.ExtendedRegisters) >= FIELD_OFFSET(FXSAVE_FORMAT, RegisterArea));

    /* A thread never inherits breakpoints, but it always gets its stack, its start and an empty FPU */
    Registers.ContextFlags &= ~CONTEXT_DEBUG_REGISTERS;
    Registers.FloatSave.Cr0NpxState = 0;
    if (KeI386FxsrPresent)
    {
        Parts = CONTEXT_CONTROL | CONTEXT_EXTENDED_REGISTERS;
        KiResetFpuState(Registers.ExtendedRegisters);
    }
    else
    {
        Parts = CONTEXT_CONTROL | CONTEXT_FLOATING_POINT;
        KiResetFpuState(&Registers.FloatSave);
    }

    KeContextToTrapFrame(&Registers, NULL, TrapFrame, Registers.ContextFlags | Parts, UserMode);

    TrapFrame->Dr7 = 0;
    TrapFrame->DbgArgMark = 0xBADB0D00;
    TrapFrame->ExceptionList = EXCEPTION_CHAIN_END;
    TrapFrame->PreviousPreviousMode = UserMode | KI_EXCEPTION_ACTIVE_FRAME;

    TrapFrame->SegEs |= RPL_MASK;
    TrapFrame->SegDs |= RPL_MASK;
    TrapFrame->HardwareSegSs |= RPL_MASK;
}

VOID
NTAPI
KiInitializeContextThread(
    _In_ PKTHREAD Thread,
    _In_ PKSYSTEM_ROUTINE SystemRoutine,
    _In_ PKSTART_ROUTINE StartRoutine,
    _In_ PVOID StartContext,
    _In_ PCONTEXT Context)
{
    const BOOLEAN IsUserThread = (Context != NULL);
    PFX_SAVE_AREA FpuState = KiGetThreadNpxArea(Thread);
    PKTRAP_FRAME TrapFrame = (PKTRAP_FRAME)FpuState - 1;
    PKI_FIRST_FRAME First = IsUserThread ? (PKI_FIRST_FRAME)TrapFrame - 1 : (PKI_FIRST_FRAME)FpuState - 1;

    RtlZeroMemory(First, (ULONG_PTR)Thread->InitialStack - (ULONG_PTR)First);

    /* The state on the stack is loaded when the thread first uses the FPU */
    Thread->NpxState = NPX_STATE_NOT_LOADED;
    Thread->PreviousMode = IsUserThread ? UserMode : KernelMode;

    if (IsUserThread)
        KiBuildFirstTrapFrame(TrapFrame, Context);
    else
        KiResetFpuState(&FpuState->U);

    *First = (KI_FIRST_FRAME)
    {
        .Switch = { .ExceptionList = EXCEPTION_CHAIN_END, .ApcBypassDisable = TRUE, .RetAddr = KiThreadStartup },
        .SystemRoutine = SystemRoutine,
        .StartRoutine = StartRoutine,
        .StartContext = StartContext,
        .EntersUserMode = IsUserThread,
    };

    Thread->KernelStack = First;
}

/* Where a new thread comes out of its first switch, still at the IRQL of the dispatcher */
VOID
NTAPI
KiThreadStartup(VOID)
{
    PKI_FIRST_FRAME First = KeGetCurrentThread()->KernelStack;

    KfLowerIrql(APC_LEVEL);
    First->SystemRoutine(First->StartRoutine, First->StartContext);

    /* The system routine of a kernel thread never returns */
    if (First->EntersUserMode)
        KiServiceExit2((PKTRAP_FRAME)(First + 1));

    KeBugCheck(NO_USER_MODE_CONTEXT);
}

/*
 * The outgoing thread's FPU state is in this processor's registers. It is saved
 * now and the processor lets go of it, so that the thread can go on anywhere.
 */
static
VOID
KiSaveOutgoingFpuState(
    _Inout_ PKPRCB Prcb,
    _In_ PKTHREAD OldThread,
    _In_ ULONG Cr0)
{
    PKTHREAD Owner = Prcb->NpxThread;

    if (Owner == NULL)
        return;

    ASSERT(Owner == OldThread);
    if (Owner->NpxState == NPX_STATE_LOADED)
    {
        PFX_SAVE_AREA State = KiGetThreadNpxArea(Owner);

        /* With any of these bits set, the save itself would trap */
        __writecr0(Cr0 & ~KI_THREAD_CR0_BITS);
        Ke386SaveFpuState(State);
        State->NpxSavedCpu = 0;
        Owner->NpxState = NPX_STATE_NOT_LOADED;
    }

    Prcb->NpxThread = NULL;
}

/* The first half of a switch, on the stack of the old thread */
VOID
FASTCALL
KiSwapContextEntry(
    _In_ PKSWITCHFRAME SwitchFrame,
    _In_ ULONG_PTR OldThreadAndWaitIrql)
{
    PKIPCR Pcr = (PKIPCR)KeGetPcr();
    PKPRCB Prcb = &Pcr->PrcbData;
    PKTHREAD NewThread = Prcb->CurrentThread;
    PKTHREAD OldThread = (PKTHREAD)(OldThreadAndWaitIrql & ~(ULONG_PTR)3);
    ULONG Cr0, WantedCr0;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(OldThread != NewThread);

    SwitchFrame->ExceptionList = Pcr->NtTib.ExceptionList;
    SwitchFrame->ApcBypassDisable = (BOOLEAN)(OldThreadAndWaitIrql & 3);
    OldThread->KernelStack = SwitchFrame;
    Pcr->ContextSwitches++;

    _disable();
    KiChargeThreadCycleTime(Prcb, OldThread);

    Cr0 = __readcr0();
    KiSaveOutgoingFpuState(Prcb, OldThread, Cr0);

    WantedCr0 = (Cr0 & ~KI_THREAD_CR0_BITS) | KiGetThreadNpxArea(NewThread)->Cr0NpxState | NewThread->NpxState;
    if (WantedCr0 != Cr0)
        __writecr0(WantedCr0);
    _enable();

    KiSwitchThreads(OldThread, NewThread->KernelStack);
}

static
VOID
KiLoadProcessAddressSpace(
    _In_ PKPROCESS From,
    _In_ PKPROCESS To)
{
    /* Only processes that run 16-bit code have a local descriptor table */
    if (!RtlEqualMemory(&From->LdtDescriptor, &To->LdtDescriptor, sizeof(To->LdtDescriptor)))
    {
        const ULONG *Halves = (const ULONG *)&To->LdtDescriptor;
        const USHORT Selector = (To->LdtDescriptor.LimitLow != 0) ? KGDT_LDT : 0;

        C_ASSERT(sizeof(To->LdtDescriptor) == 2 * sizeof(ULONG));

        if (Selector != 0)
            KeSetGdtSelector(Selector, Halves[0], Halves[1]);
        Ke386SetLocalDescriptorTable(Selector);
    }

    __writecr3(KPROCESS_DTB0(To));
}

/*
 * The second half, on the stack of the new thread. TRUE tells the thread to
 * deliver its kernel APCs itself, since it goes back to an IRQL that allows it.
 */
BOOLEAN
FASTCALL
KiSwapContextExit(
    _In_ PKTHREAD OldThread,
    _In_ PKSWITCHFRAME SwitchFrame)
{
    PKIPCR Pcr = (PKIPCR)KeGetPcr();
    PKTHREAD NewThread = Pcr->PrcbData.CurrentThread;
    PKPROCESS Process = NewThread->ApcState.Process;

    /* A DPC has no thread of its own to come back to, so it can never switch */
    if (Pcr->PrcbData.DpcRoutineActive)
    {
        KeBugCheckEx(ATTEMPTED_SWITCH_FROM_DPC, (ULONG_PTR)OldThread, (ULONG_PTR)NewThread,
                     (ULONG_PTR)OldThread->InitialStack, 0);
    }

    if (Process != OldThread->ApcState.Process)
        KiLoadProcessAddressSpace(OldThread->ApcState.Process, Process);

    ASSERT(KiI386IsValidIopmOffset(Process->IopmOffset));
    Pcr->TSS->IoMapBase = Process->IopmOffset;
    Ki386AdjustEsp0(KeGetTrapFrame(NewThread));

    Ke386SetGs(0);
    KiSetTebBase((PKPCR)Pcr, &NewThread->Teb->NtTib);
    Pcr->NtTib.ExceptionList = SwitchFrame->ExceptionList;
    NewThread->ContextSwitches++;

    /* Only now, off the outgoing thread's stack, can its handoff complete */
    ASSERT(OldThread->Running);
    KiCompleteThreadSwitch(OldThread, NewThread);

    if (!NewThread->ApcState.KernelApcPending || NewThread->SpecialApcDisable)
        return FALSE;

    if (!SwitchFrame->ApcBypassDisable)
        return TRUE;

    HalRequestSoftwareInterrupt(APC_LEVEL);
    return FALSE;
}

VOID
NTAPI
KiDispatchInterrupt(VOID)
{
    PKIPCR Pcr = (PKIPCR)KeGetPcr();

    _disable();
    if (KiDpcWorkPending(&Pcr->PrcbData))
    {
        /* DPCs run on their own stack, outside the SEH chain of the interrupted code */
        PVOID Interrupted = Pcr->NtTib.ExceptionList;

        Pcr->NtTib.ExceptionList = EXCEPTION_CHAIN_END;
        KiRetireDpcListInDpcStack(&Pcr->PrcbData, Pcr->PrcbData.DpcStack);
        Pcr->NtTib.ExceptionList = Interrupted;
    }
    _enable();

    KiFinishDispatchInterrupt(&Pcr->PrcbData);
}
