/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "switch.h"
#include "switch-budget.h"
#include "pseh-thread.h"
extern VOID alpha_startup_capture(AlphaStartupState *);
extern VOID NTAPI KiAlphaSwapKernelStack(PKTHREAD,PKTHREAD,PKPCR);
extern VOID NTAPI KiAlphaThreadStart(VOID),KiAlphaInitialStackFailure(VOID);
extern int KiAlphaPsehPrepareSwitch(PKTHREAD,PKTHREAD);
extern int KiAlphaPsehThreadRegistered(PKTHREAD),KiAlphaPsehNeedsInitialFrame(PKTHREAD);
extern int KiAlphaValidateTrapReturn(const KTRAP_FRAME *,uint64_t);
static int KernelSpan(ULONG_PTR A,SIZE_T N)
{
    const ULONG_PTR Base=UINT64_C(0xfffffc0000000000),Limit=UINT64_C(0xfffffffffffff000);
    return A>=Base&&A<Limit&&N<=Limit-A;
}
NTSTATUS NTAPI KiAlphaValidateKernelSwitch(PKTHREAD Current,PKTHREAD Next,BOOLEAN Scheduler,BOOLEAN Initial)
{
    PKPCR Pcr=KeGetPcr();
    KSWITCH_FRAME *Frame;AlphaStartupState State;
    const AlphaBootInfo *Info;const AlphaOsfPcb *Pcb;
    ULONG_PTR Sp,Top;
    alpha_startup_capture(&State);
    if(Pcr->Boot.Self!=(ULONG_PTR)Pcr||Pcr->Boot.Magic!=ALPHA_BOOT_PCR_MAGIC||State.Sysval!=(ULONG_PTR)Pcr||
       State.Cpu>=MAXIMUM_PROCESSORS||State.Ps!=7||(!Scheduler&&Pcr->CurrentIrql!=HIGH_LEVEL))return STATUS_NOT_SUPPORTED;
    if(!KernelSpan(Pcr->Boot.BootInfoVa,sizeof(*Info)))return STATUS_NOT_SUPPORTED;
    Info=(const AlphaBootInfo *)(ULONG_PTR)Pcr->Boot.BootInfoVa;
    if(Info->PcbPa>=(UINT64_C(1)<<40)||(Info->PcbPa&63))return STATUS_NOT_SUPPORTED;
    Pcb=(const AlphaOsfPcb *)(ULONG_PTR)(UINT64_C(0xfffffc0000000000)+Info->PcbPa);
    if(!KernelSpan((ULONG_PTR)Pcb,sizeof(*Pcb))||Pcb->Asn||Pcb->Fen!=1)
        return STATUS_NOT_SUPPORTED;
    if(!KernelSpan((ULONG_PTR)Current,sizeof(*Current))||!KernelSpan((ULONG_PTR)Next,sizeof(*Next))||
       Current==Next)return STATUS_INVALID_PARAMETER;
    if((Current->Header.Type&KOBJECT_TYPE_MASK)!=ThreadObject||(Next->Header.Type&KOBJECT_TYPE_MASK)!=ThreadObject||!Current->Running||Next->Running||
       (Scheduler?(Next->State!=Running||(Current==Pcr->Prcb.IdleThread?Current->State!=Running:
        (Current->State!=Ready&&Current->State!=Waiting&&Current->State!=Terminated&&Current->State!=DeferredReady&&Current->State!=GateWait))):
        (Current->State!=Running||(Next->State!=Initialized&&Next->State!=Ready))))
        return STATUS_INVALID_PARAMETER;
    if(!KiAlphaPsehThreadContextValid(Current)||!KiAlphaPsehThreadContextValid(Next)||
       !KernelSpan((ULONG_PTR)Current->ApcState.Process,sizeof(KPROCESS))||
       !KernelSpan((ULONG_PTR)Next->ApcState.Process,sizeof(KPROCESS))||
       Current->ApcState.Process->DirectoryTableBase!=(State.RootPfn<<13)||
       !Next->ApcState.Process->DirectoryTableBase||(Next->ApcState.Process->DirectoryTableBase&(PAGE_SIZE-1)))
        return STATUS_NOT_SUPPORTED;
    {
        SIZE_T CurSz=(ULONG_PTR)Current->StackBase-Current->StackLimit;
        if((ULONG_PTR)Current->StackBase<Current->StackLimit||CurSz<PAGE_SIZE||CurSz>KERNEL_LARGE_STACK_SIZE||
           !KernelSpan(Current->StackLimit,CurSz)||State.Sp<Current->StackLimit||
           State.Sp-Current->StackLimit<sizeof(KSWITCH_FRAME)||State.Sp>=(ULONG_PTR)Current->StackBase||(State.Sp&15))
            return STATUS_INVALID_PARAMETER;
    }
    Sp=(ULONG_PTR)Next->KernelStack;Top=(ULONG_PTR)Next->StackBase;
    {
        SIZE_T NxtSz=Top-Next->StackLimit;
        if(Top<Next->StackLimit||NxtSz<PAGE_SIZE||NxtSz>KERNEL_LARGE_STACK_SIZE||
           !KernelSpan(Next->StackLimit,NxtSz)||
           Next->StackBase!=Next->InitialStack||Sp<Next->StackLimit||Sp-Next->StackLimit<ALPHA_SWITCH_COMPLETION_RESERVE||
           Sp>Top||Top-Sp<sizeof(*Frame)||(Sp&15))
            return STATUS_INVALID_PARAMETER;
    }
    if(Current->StackLimit<(ULONG_PTR)Next->StackBase && Next->StackLimit<(ULONG_PTR)Current->StackBase)
        return STATUS_INVALID_PARAMETER;
    Frame=(KSWITCH_FRAME *)Sp;
    if(!KernelSpan(Frame->Ra,4)||(Frame->Ra&3)||!KernelSpan(Frame->Gp,1)||
       (Frame->Fpcr&~ALPHA_FPCR_MASK)||(Frame->UserSp&15)||Frame->UserSp>=(UINT64_C(1)<<42))return STATUS_INVALID_PARAMETER;
    if(Initial||Next->State==Initialized||Frame->Ra==(ULONG_PTR)KiAlphaThreadStart)
    {
        KSTART_FRAME *Start=(KSTART_FRAME *)(Frame+1);
        if(Frame->Ra!=(ULONG_PTR)KiAlphaThreadStart||!KernelSpan(Start->SystemRoutine,4)||(Start->SystemRoutine&3))
            return STATUS_INVALID_PARAMETER;
        if(!Start->Return)
        {
            if(Top-Sp!=sizeof(*Frame)+sizeof(*Start)||Next->PreviousMode!=KernelMode||Next->TrapFrame)
                return STATUS_INVALID_PARAMETER;
        }
        else
        {
            PKTRAP_FRAME Trap=(PKTRAP_FRAME)(Top-(sizeof(KTRAP_FRAME)+48));
            ULONG_PTR Teb=(ULONG_PTR)Next->Teb;
            if(Top-Sp!=sizeof(*Frame)+sizeof(*Start)+sizeof(KTRAP_FRAME)+48||
               !KernelSpan(Start->Return,4)||(Start->Return&3)||
               Next->PreviousMode!=UserMode||Next->TrapFrame!=Trap||
               (Teb&&(Teb<0x10000||Teb>=(UINT64_C(1)<<42)||(Teb&15)))||
               Frame->Unique!=Teb||Trap->Unique!=Teb||
               Frame->UserSp!=Trap->Context.IntSp||Trap->UserSp!=Trap->Context.IntSp||
               Trap->EntryKind!=AlphaSyscall||Trap->Pal.Ps!=8||Trap->Previous||Trap->Flags||
               !KiAlphaValidateTrapReturn(Trap,Top))
                return STATUS_INVALID_PARAMETER;
        }
    }
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI KiAlphaSwitchKernelThread(PKTHREAD Next)
{
    PKPCR Pcr=KeGetPcr();PKTHREAD Current=Pcr->Prcb.CurrentThread;
    NTSTATUS Status=KiAlphaValidateKernelSwitch(Current,Next,FALSE,
        KiAlphaPsehThreadRegistered(Next)&&KiAlphaPsehNeedsInitialFrame(Next));
    if(!NT_SUCCESS(Status))return Status;
    if(!KiAlphaPsehPrepareSwitch(Current,Next))return STATUS_NOT_SUPPORTED;
    Current->State=Ready;Current->Running=FALSE;Next->State=Running;Next->Running=TRUE;
    ++Current->ContextSwitches;++Pcr->Prcb.KeContextSwitches;
    KiAlphaSwapKernelStack(Current,Next,Pcr);
    if(KeGetCurrentThread()!=Current||Current->State!=Running||!Current->Running)KiAlphaInitialStackFailure();
    return STATUS_SUCCESS;
}
