/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Initial native Alpha processor and kernel thread objects
 */
#include "objects.h"
#include <internal/alpha/interrupt-control.h>
#include <internal/alpha/interrupt.h>
#include <internal/alpha/ke.h>
#include "pseh-thread.h"
#include "seh.h"
extern VOID NTAPI KiAlphaPublishPcr(PKPCR);
extern PKNODE KeNodeBlock[];
extern KNODE KiNode0;
extern PKPRCB KiProcessorBlock[];
static int ValidSpan(ULONG_PTR Address,SIZE_T Size)
{
    const ULONG_PTR Base=UINT64_C(0xfffffc0000000000),End=UINT64_C(0xfffffd0000000000);
    return Address>=Base && Address<End && Size<=End-Address;
}
static int Overlap(ULONG_PTR A,SIZE_T As,ULONG_PTR B,SIZE_T Bs)
{return A<=B ? B-A<As : A-B<Bs;}

DECLSPEC_NORETURN VOID NTAPI KiAlphaInitialStackFailure(VOID)
{
    (void)KiAlphaSaveAndDisableInterrupts();
    KiAlphaInterruptControlFailure(STATUS_INVALID_DEVICE_STATE);
}

static NTSTATUS Initialize(PKPCR Pcr,PKPROCESS Process,PKTHREAD Thread,
    PLOADER_PARAMETER_BLOCK Loader,const AlphaStartupState *State,ULONG_PTR StackBase,ULONG_PTR StackTop,
    const AlphaBootPcr *Prefix,const VOID *Image,SIZE_T ImageBytes)
{
    ULONG_PTR Directory[2];
    const ULONG_PTR Addresses[]={(ULONG_PTR)Pcr,(ULONG_PTR)Process,(ULONG_PTR)Thread,(ULONG_PTR)Loader,(ULONG_PTR)State,StackBase};
    const SIZE_T Sizes[]={sizeof(*Pcr),sizeof(*Process),sizeof(*Thread),sizeof(*Loader),sizeof(*State),KERNEL_STACK_SIZE};
    ULONG i,j;
    NTSTATUS Status;
    KIRQL StartupIrql, ObjectIrql;
    AlphaSehImage ExceptionImage;
    for(i=0;i<RTL_NUMBER_OF(Addresses);++i)
    {
        if(!ValidSpan(Addresses[i],Sizes[i])||(Addresses[i]&((i<3)?15:7)))return STATUS_INVALID_PARAMETER;
        for(j=0;j<i;++j)
            if(!(i==5 && j==4) && Overlap(Addresses[i],Sizes[i],Addresses[j],Sizes[j]))return STATUS_INVALID_PARAMETER;
    }
    if(State->Cpu||!State->RootPfn||State->RootPfn>=(UINT64_C(1)<<29)||State->Ps!=7||
       !ValidSpan(State->Gp,1)||StackTop<StackBase||StackTop-StackBase!=KERNEL_STACK_SIZE||
       ((StackBase|StackTop|State->Sp)&15)||State->Sp<StackBase||State->Sp>=StackTop||
       Loader->Process||Loader->Thread||Loader->Prcb)return STATUS_INVALID_PARAMETER;
    Status = KiAlphaCheckInterruptControlRegistration();
    if (!NT_SUCCESS(Status)) return Status;
    if (Image || ImageBytes)
    {
        if (!Image || !ImageBytes || !ValidSpan((ULONG_PTR)Image, ImageBytes) ||
            State->Gp < (ULONG_PTR)Image || State->Gp - (ULONG_PTR)Image >= ImageBytes)
            return STATUS_INVALID_PARAMETER;
        if (AlphaSehImageInitialize(Image, ImageBytes, State->Gp, &ExceptionImage) != AlphaSehSuccess)
            return STATUS_INVALID_IMAGE_FORMAT;
    }
    RtlZeroMemory(Pcr,sizeof(*Pcr));RtlZeroMemory(Process,sizeof(*Process));RtlZeroMemory(Thread,sizeof(*Thread));
    Pcr->Boot.Self=(ULONG_PTR)Pcr;Pcr->Boot.Magic=ALPHA_BOOT_PCR_MAGIC;Pcr->Boot.Version=1;
    Pcr->Boot.Size=sizeof(Pcr->Boot);Pcr->Boot.StartupPalIpl=7;Pcr->Boot.BootRootPfn=State->RootPfn;
    Pcr->Boot.KernelGpVa=State->Gp;Pcr->Boot.LoaderBlockVa=(ULONG_PTR)Loader;
    Pcr->Boot.KernelStackBaseVa=StackBase;Pcr->Boot.KernelStackTopVa=StackTop;
    if(Prefix)
    {
        Pcr->Boot=*Prefix;Pcr->PanicStack=(PVOID)(ULONG_PTR)Prefix->PanicStackTopVa;
        Pcr->Prcb.DpcStack=(PVOID)(ULONG_PTR)Prefix->DpcStackTopVa;
    }
    Pcr->CurrentIrql=HIGH_LEVEL;
    Pcr->Prcb.ProcessorState.SpecialRegisters=*State;
    Pcr->Prcb.CurrentThread=Thread;Pcr->Prcb.IdleThread=Thread;Pcr->Prcb.SetMember=1;
    KiProcessorBlock[0]=&Pcr->Prcb;
    KeNodeBlock[0]=&KiNode0;
    Pcr->Prcb.ParentNode=KeNodeBlock[0];
    KeNodeBlock[0]->ProcessorMask|=1ULL;
    Pcr->Prcb.BuildType=PRCB_BUILD_UNIPROCESSOR;
    Pcr->Prcb.MultiThreadProcessorSet=1;Pcr->Prcb.MultiThreadSetMaster=&Pcr->Prcb;
    Pcr->Prcb.CoresPerPhysicalProcessor=Pcr->Prcb.LogicalProcessorsPerCore=1;
    Pcr->Prcb.CoreProcessorSet=1;
    InitializeListHead(&Pcr->Prcb.WaitListHead);
    for(i=0;i<MAXIMUM_PRIORITY;++i)InitializeListHead(&Pcr->Prcb.DispatcherReadyListHead[i]);
    for(i=0;i<2;++i)Pcr->Prcb.DpcData[i].DpcList.LastEntry=&Pcr->Prcb.DpcData[i].DpcList.ListHead;
    KeInitializeEvent(&Pcr->Prcb.DpcEvent,SynchronizationEvent,FALSE);
    Status = KiAlphaRegisterInterruptControl(Pcr);
    if (!NT_SUCCESS(Status)) return Status;
    KeMemoryBarrier();KiAlphaPublishPcr(Pcr);
    if (Image)
    {
        if (!KiAlphaEnablePseh(Image, ImageBytes, State->Gp)) KiAlphaInitialStackFailure();
        KiAlphaInstallExceptionEntries(State->Gp);
    }
    Status = KiAlphaChangeLogicalIrql(DISPATCH_LEVEL, FALSE, &StartupIrql);
    if (!NT_SUCCESS(Status)) KiAlphaInitialStackFailure();
    Directory[0]=State->RootPfn<<13;Directory[1]=0;
    {
        extern LIST_ENTRY KiProcessListHead;
        KAFFINITY BootAffinity = 1;
        if (!KiProcessListHead.Flink) InitializeListHead(&KiProcessListHead);
        KeInitializeProcess(Process,0,&BootAffinity,Directory,FALSE);
    }
    Process->QuantumReset=MAXCHAR;
    KeInitializeThread(Process,Thread,NULL,NULL,NULL,NULL,NULL,(PVOID)StackTop);
    Status = KiAlphaChangeLogicalIrql(StartupIrql, TRUE, &ObjectIrql);
    if (!NT_SUCCESS(Status) || ObjectIrql != DISPATCH_LEVEL) KiAlphaInitialStackFailure();
    if(Thread->State!=Initialized||Thread->Process!=Process)KiAlphaInitialStackFailure();
    Process->StackCount = 1;
    if (Image && (!KiAlphaPsehEmpty() || !NT_SUCCESS(KiAlphaPsehRegisterThread(Thread)) ||
        !NT_SUCCESS(KiAlphaPsehBindCurrentThread()))) KiAlphaInitialStackFailure();
    Thread->NextProcessor=Thread->IdealProcessor=0;Thread->Priority=HIGH_PRIORITY;
    Thread->State=Running;Thread->Running=TRUE;Thread->Affinity=1;Thread->WaitIrql=DISPATCH_LEVEL;
    Process->ActiveProcessors=1;
    Loader->Process=(ULONG_PTR)Process;Loader->Thread=(ULONG_PTR)Thread;
    Loader->Prcb=(ULONG_PTR)&Pcr->Prcb;Loader->KernelStack=StackTop;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KiAlphaInitializeKernelObjects(PKPCR P,PKPROCESS Q,PKTHREAD T,PLOADER_PARAMETER_BLOCK L,
    const AlphaStartupState *S,ULONG_PTR Base,ULONG_PTR Top)
{return Initialize(P,Q,T,L,S,Base,Top,NULL,NULL,0);}
NTSTATUS NTAPI KiAlphaInitializeValidatedObjects(const AlphaValidatedBoot *B)
{
    extern KPROCESS KiInitialProcess;
    if (!B || !B->Info.KernelBaseVa || !B->Info.KernelBytes) return STATUS_INVALID_PARAMETER;
    return Initialize((PKPCR)(ULONG_PTR)B->Info.PcrVa,&KiInitialProcess,
    (PKTHREAD)(ULONG_PTR)B->Objects.ThreadVa,(PLOADER_PARAMETER_BLOCK)(ULONG_PTR)B->LoaderVa,
    &B->State,B->Info.KernelStackBaseVa,B->Info.KernelStackTopVa,&B->Prefix,
    (const VOID *)(ULONG_PTR)B->Info.KernelBaseVa,(SIZE_T)B->Info.KernelBytes);
}
