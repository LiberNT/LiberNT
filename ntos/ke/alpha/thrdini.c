/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Alpha initial kernel stack and boot-thread adoption
 */
#include "objects.h"
#include <internal/alpha/ke.h>
#include "service.h"
extern VOID NTAPI KiAlphaThreadStart(VOID);
extern VOID NTAPI KiAlphaInitialStackFailure(VOID);
extern DECLSPEC_NORETURN VOID KiAlphaTrapFailure(VOID);
extern int KiAlphaContextToTrap(const CONTEXT *,KTRAP_FRAME *,uint32_t,int);

DECLSPEC_NORETURN VOID NTAPI KiAlphaFinishUserThreadStart(PKSTART_ROUTINE StartRoutine,
                                                          PVOID StartContext,
                                                          PKSYSTEM_ROUTINE SystemRoutine)
{
    PKTHREAD Thread=KeGetCurrentThread();
    PKTRAP_FRAME TrapFrame;
    KI_SERVICE_EXCEPTION_STATE State={0};
    if(!Thread||!SystemRoutine)KiAlphaInitialStackFailure();
    TrapFrame=(PKTRAP_FRAME)((ULONG_PTR)Thread->InitialStack-(sizeof(KTRAP_FRAME)+48));
    if(Thread->PreviousMode!=UserMode||Thread->TrapFrame!=TrapFrame||
       !KiAlphaServiceFrameActive(Thread,TrapFrame))
        KiAlphaInitialStackFailure();
    if(KeGetCurrentIrql()>APC_LEVEL)KeLowerIrql(APC_LEVEL);
    SystemRoutine(StartRoutine,StartContext);
    KiAlphaDeliverPendingUserApcs(TrapFrame);
    if(KeGetCurrentIrql()!=PASSIVE_LEVEL||Thread->ApcStateIndex!=OriginalApcEnvironment||
       Thread->CombinedApcDisable||Thread->PreviousMode!=UserMode||Thread->TrapFrame!=TrapFrame||
       !KiAlphaServiceFrameActive(Thread,TrapFrame))
        KiAlphaTrapFailure();
    (void)KiEnterServiceException(Thread,TrapFrame,&TrapFrame->Context,UserMode,NULL,&State);
    KiLeaveServiceException(Thread,TrapFrame);
    KiExceptionExit(TrapFrame,NULL);
}

VOID NTAPI KiInitializeContextThread(PKTHREAD Thread,PKSYSTEM_ROUTINE SystemRoutine,
                                    PKSTART_ROUTINE StartRoutine,PVOID StartContext,PCONTEXT Context)
{
    ULONG_PTR Sp,Top=(ULONG_PTR)Thread->InitialStack;
    struct {KSWITCH_FRAME Switch;KSTART_FRAME Start;} *Frame;
    PKTRAP_FRAME TrapFrame=NULL;
    SIZE_T Needed=sizeof(*Frame)+(Context?sizeof(KTRAP_FRAME)+48:0);
    Thread->CallbackStack=NULL;
    if(Thread==KeGetCurrentThread() && !SystemRoutine && !StartRoutine && !StartContext && !Context)
    {
        __asm__ volatile("mov $30,%0":"=r"(Sp)::"memory");
        if((Sp&15)||Sp<Thread->StackLimit||Sp>=(ULONG_PTR)Thread->StackBase)KiAlphaInitialStackFailure();
        Thread->PreviousMode=KernelMode;Thread->KernelStack=(PVOID)Sp;Thread->TrapFrame=NULL;
        return;
    }
    if(!SystemRoutine||(Top&15)||Top<Thread->StackLimit||Top-Thread->StackLimit<Needed)
        KiAlphaInitialStackFailure();
    if(Context)
    {
        ULONG_PTR Teb=(ULONG_PTR)Thread->Teb;
        if((Context->ContextFlags&CONTEXT_CONTROL)!=CONTEXT_CONTROL||
           (Context->ContextFlags&~CONTEXT_FULL)||
           (Teb&&(Teb<0x10000||Teb>=(UINT64_C(1)<<42)||(Teb&15))))
            KiAlphaRaiseStatus(STATUS_INVALID_PARAMETER);
        TrapFrame=(PKTRAP_FRAME)(Top-(sizeof(KTRAP_FRAME)+48));
        RtlZeroMemory(TrapFrame,sizeof(*TrapFrame)+48);
        TrapFrame->Context.ContextFlags=CONTEXT_FULL;
        TrapFrame->Pal.Ps=8;
        TrapFrame->EntryKind=AlphaSyscall;
        TrapFrame->Fen=1;
        if(!KiAlphaContextToTrap(Context,TrapFrame,Context->ContextFlags,1))
            KiAlphaRaiseStatus(STATUS_INVALID_PARAMETER);
        TrapFrame->Pal.Pc=TrapFrame->Context.Fir;
        TrapFrame->Pal.Gp=TrapFrame->Context.IntGp;
        TrapFrame->Arguments[0]=TrapFrame->Context.IntA0;
        TrapFrame->Arguments[1]=TrapFrame->Context.IntA1;
        TrapFrame->Arguments[2]=TrapFrame->Context.IntA2;
        TrapFrame->Unique=Teb;
        TrapFrame->UserSp=TrapFrame->Context.IntSp;
        Frame=(void *)((ULONG_PTR)TrapFrame-sizeof(*Frame));
    }
    else Frame=(void *)(Top-sizeof(*Frame));
    RtlZeroMemory(Frame,sizeof(*Frame));
    Frame->Switch.Ra=(ULONG_PTR)KiAlphaThreadStart;
    __asm__ volatile("mov $29,%0":"=r"(Frame->Switch.Gp));
    if(TrapFrame)
    {
        Frame->Switch.Fpcr=TrapFrame->Context.Fpcr;
        Frame->Switch.Unique=TrapFrame->Unique;
        Frame->Switch.UserSp=TrapFrame->UserSp;
    }
    Frame->Start.SystemRoutine=(ULONG_PTR)SystemRoutine;
    Frame->Start.StartRoutine=(ULONG_PTR)StartRoutine;
    Frame->Start.StartContext=(ULONG_PTR)StartContext;
    Frame->Start.Return=Context?(ULONG_PTR)KiAlphaFinishUserThreadStart:0;
    Thread->PreviousMode=Context?UserMode:KernelMode;
    Thread->KernelStack=Frame;Thread->TrapFrame=TrapFrame;
}
