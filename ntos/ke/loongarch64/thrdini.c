/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 thread stacks, context switch and process switch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

typedef struct _KKINIT_FRAME
{
    KSWITCH_FRAME SwitchFrame;
    KSTART_FRAME StartFrame;
} KKINIT_FRAME, *PKKINIT_FRAME;

C_ASSERT((sizeof(KKINIT_FRAME) & 15) == 0);
C_ASSERT(sizeof(KTRAP_FRAME) == LA64_KTRAP_FRAME_LENGTH);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, PreviousMode) == LA64_KTRAP_FRAME_PREVIOUS_MODE);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, PreviousIrql) == LA64_KTRAP_FRAME_PREVIOUS_IRQL);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, TrapFrame) == LA64_KTRAP_FRAME_LINK);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Era) == LA64_KTRAP_FRAME_ERA);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Prmd) == LA64_KTRAP_FRAME_PRMD);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Estat) == LA64_KTRAP_FRAME_ESTAT);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Badv) == LA64_KTRAP_FRAME_BADV);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Badi) == LA64_KTRAP_FRAME_BADI);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Euen) == LA64_KTRAP_FRAME_EUEN);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Ra) == LA64_KTRAP_FRAME_GPR(1));
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Sp) == LA64_KTRAP_FRAME_GPR(3));
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, A0) == LA64_KTRAP_FRAME_GPR(4));
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, T0) == LA64_KTRAP_FRAME_GPR(12));
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, X0) == LA64_KTRAP_FRAME_GPR(21));
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Fp) == LA64_KTRAP_FRAME_GPR(22));
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, S8) == LA64_KTRAP_FRAME_GPR(31));
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Fcc) == LA64_KTRAP_FRAME_FCC);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, Fcsr) == LA64_KTRAP_FRAME_FCC + 8);
C_ASSERT(FIELD_OFFSET(KTRAP_FRAME, F) == LA64_KTRAP_FRAME_F);
C_ASSERT(sizeof(KSWITCH_FRAME) == LA64_KSWITCH_FRAME_LENGTH);
C_ASSERT(FIELD_OFFSET(KSWITCH_FRAME, Fp) == LA64_KSWITCH_FRAME_FP);
C_ASSERT(FIELD_OFFSET(KSWITCH_FRAME, Ra) == LA64_KSWITCH_FRAME_RA);
C_ASSERT(FIELD_OFFSET(KSWITCH_FRAME, F) == LA64_KSWITCH_FRAME_F);
C_ASSERT(FIELD_OFFSET(KSWITCH_FRAME, ApcBypass) == LA64_KSWITCH_FRAME_APC_BYPASS);
C_ASSERT(sizeof(KSTART_FRAME) == LA64_KSTART_FRAME_LENGTH);
C_ASSERT(FIELD_OFFSET(KSTART_FRAME, StartContext) == LA64_KSTART_FRAME_START_CONTEXT);
C_ASSERT(FIELD_OFFSET(KPCR, InitialStack) == LA64_KPCR_INITIAL_STACK);
C_ASSERT(FIELD_OFFSET(KPCR, TrapScratch) == LA64_KPCR_TRAP_SCRATCH);

BOOLEAN
KiLaSwitchStacks(
    _In_ KIRQL WaitIrql,
    _In_ PKTHREAD OldThread,
    _In_ PKTHREAD NewThread,
    _Out_ PVOID *OldKernelStack,
    _In_ PVOID NewKernelStack);

DECLSPEC_NORETURN VOID NTAPI KiLaStartUserThread(VOID);

VOID
NTAPI
KiInitializeContextThread(
    _Inout_ PKTHREAD Thread,
    _In_opt_ PKSYSTEM_ROUTINE SystemRoutine,
    _In_opt_ PKSTART_ROUTINE StartRoutine,
    _In_opt_ PVOID StartContext,
    _In_opt_ PCONTEXT Context)
{
    PKKINIT_FRAME InitFrame;
    PKTRAP_FRAME TrapFrame = NULL;
    ULONG_PTR StackPointer;
    SIZE_T FrameSize;

    Thread->CallbackStack = NULL;

    if ((Thread == KeGetCurrentThread()) && (SystemRoutine == NULL) &&
        (StartRoutine == NULL) && (StartContext == NULL) && (Context == NULL))
    {
        __asm__ __volatile__("move %0, $sp" : "=r"(StackPointer) :: "memory");
        if ((StackPointer < Thread->StackLimit) ||
            (StackPointer >= (ULONG_PTR)Thread->StackBase))
        {
            KiLaUnimplemented("KiInitializeContextThread/boot-stack");
        }

        Thread->PreviousMode = KernelMode;
        Thread->KernelStack = (PVOID)StackPointer;
        Thread->TrapFrame = NULL;
        return;
    }

    if (SystemRoutine == NULL)
        KiLaUnimplemented("KiInitializeContextThread/no-system-routine");

    FrameSize = sizeof(KKINIT_FRAME) + (Context ? sizeof(KTRAP_FRAME) : 0);
    if (((ULONG_PTR)Thread->InitialStack & 15) ||
        ((ULONG_PTR)Thread->InitialStack - Thread->StackLimit < FrameSize))
    {
        KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED,
                     STATUS_BAD_INITIAL_STACK,
                     (ULONG_PTR)Thread,
                     (ULONG_PTR)Thread->InitialStack,
                     Thread->StackLimit);
    }

    if (Context)
    {
        TrapFrame = ((PKTRAP_FRAME)Thread->InitialStack) - 1;
        RtlZeroMemory(TrapFrame, sizeof(*TrapFrame));
        TrapFrame->Prmd = KI_LA_PRMD_PIE | 3;
        TrapFrame->Euen = KI_LA_EUEN_FPE;
        KeContextToTrapFrame(Context, NULL, TrapFrame, Context->ContextFlags | CONTEXT_CONTROL | CONTEXT_INTEGER,
                             UserMode);
        TrapFrame->Tp = (ULONG_PTR)Thread->Teb;
        TrapFrame->PreviousMode = UserMode;
        TrapFrame->PreviousIrql = PASSIVE_LEVEL;
        InitFrame = ((PKKINIT_FRAME)TrapFrame) - 1;
    }
    else
    {
        InitFrame = ((PKKINIT_FRAME)Thread->InitialStack) - 1;
    }

    RtlZeroMemory(InitFrame, sizeof(*InitFrame));
    InitFrame->StartFrame.SystemRoutine = (ULONG64)SystemRoutine;
    InitFrame->StartFrame.StartRoutine = (ULONG64)StartRoutine;
    InitFrame->StartFrame.StartContext = (ULONG64)StartContext;
    InitFrame->SwitchFrame.Ra = (ULONG64)KiThreadStartup;
    InitFrame->SwitchFrame.ApcBypass = APC_LEVEL;

    Thread->PreviousMode = Context ? UserMode : KernelMode;
    Thread->KernelStack = &InitFrame->SwitchFrame;
    Thread->TrapFrame = TrapFrame;
}

DECLSPEC_NORETURN
VOID
NTAPI
KiLaStartUserThread(VOID)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PKTRAP_FRAME TrapFrame = Thread->TrapFrame;

    if ((TrapFrame == NULL) || !KiUserTrap(TrapFrame) ||
        (TrapFrame != ((PKTRAP_FRAME)Thread->InitialStack) - 1))
    {
        KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED, STATUS_INVALID_THREAD, (ULONG_PTR)Thread,
                     (ULONG_PTR)TrapFrame, 0);
    }

    KeLowerIrql(PASSIVE_LEVEL);
    KiLaDeliverUserApc(TrapFrame);
    _disable();
    Thread->TrapFrame = TrapFrame->TrapFrame;
    KiLaExitToTrapFrame(TrapFrame);
}

BOOLEAN
FASTCALL
KiSwapContext(
    _In_ KIRQL WaitIrql,
    _In_ PKTHREAD OldThread)
{
    PKPCR Pcr = KeGetPcr();
    PKTHREAD NewThread = Pcr->Prcb.CurrentThread;
    BOOLEAN Enabled;
    BOOLEAN Result;

    Enabled = KeDisableInterrupts();
    Pcr->InitialStack = (ULONG64)NewThread->InitialStack;
    Result = KiLaSwitchStacks(WaitIrql, OldThread, NewThread, &OldThread->KernelStack, NewThread->KernelStack);
    KeRestoreInterrupts(Enabled);
    return Result;
}

BOOLEAN
NTAPI
KiSwapContextResume(
    _In_ BOOLEAN ApcBypass,
    _In_ PKTHREAD OldThread,
    _In_ PKTHREAD NewThread)
{
    PKPRCB Prcb = KeGetCurrentPrcb();
    PKPROCESS OldProcess, NewProcess;

    ASSERT(Prcb->CurrentThread == NewThread);
    if (Prcb->DpcRoutineActive)
    {
        KeBugCheckEx(ATTEMPTED_SWITCH_FROM_DPC,
                     (ULONG_PTR)OldThread,
                     (ULONG_PTR)NewThread,
                     (ULONG_PTR)OldThread->InitialStack,
                     0);
    }

    OldProcess = OldThread->ApcState.Process;
    NewProcess = NewThread->ApcState.Process;
    if (OldProcess != NewProcess)
        KiSwapProcess(NewProcess, OldProcess);

#if (NTDDI_VERSION >= NTDDI_LONGHORN)
    KiChargeThreadCycleTime(Prcb, OldThread);
#endif
    Prcb->KeContextSwitches++;
    NewThread->ContextSwitches++;
#if KI_THREAD_HANDOFF_USES_RUNNING
    KiCompleteThreadSwitch(OldThread, NewThread);
#endif

    if (NewThread->ApcState.KernelApcPending)
    {
        if ((NewThread->SpecialApcDisable == 0) && !ApcBypass)
            return TRUE;
        HalRequestSoftwareInterrupt(APC_LEVEL);
    }
    return FALSE;
}

VOID
NTAPI
KiSwapProcess(
    _In_ PKPROCESS NewProcess,
    _In_ PKPROCESS OldProcess)
{
    KAFFINITY Member = KeGetCurrentPrcb()->SetMember;
    ULONG_PTR Low, High;

    InterlockedOr64((PLONG64)&NewProcess->ActiveProcessors, Member);
    ASSERT((NewProcess->DirectoryTableBase & (PAGE_SIZE - 1)) == 0);
    ASSERT(NewProcess->DirectoryTableBase != 0);

    Low = NewProcess->DirectoryTableBase;
    High = NewProcess->DirectoryTableBase;
    __asm__ __volatile__("dbar 0\n\t"
                         "csrwr %0, 0x19\n\t"
                         "csrwr %1, 0x1A\n\t"
                         "invtlb 0, $zero, $zero\n\t"
                         "ibar 0"
                         : "+r"(Low), "+r"(High)
                         :
                         : "memory");
    InterlockedAnd64((PLONG64)&OldProcess->ActiveProcessors, ~Member);
}
