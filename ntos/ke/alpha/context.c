/* SPDX-License-Identifier: GPL-3.0-only */
#include <ntifs.h>
#include <ndk/ketypes.h>
#include <internal/alpha/ke.h>
#include "seh.h"
#include "service.h"

static int FlagsValid(uint32_t Flags)
{ return (Flags & CONTEXT_ALPHA) && !(Flags & ~CONTEXT_FULL); }
static int Canonical(uint64_t Va)
{ return (Va >> 42)==0 || (Va >> 42)==((UINT64_C(1)<<22)-1); }
static int UserAddress(uint64_t Va)
{ return Va>=0x10000 && Va<(UINT64_C(1)<<42); }
static void Copy(CONTEXT *D,const CONTEXT *S,uint32_t Flags)
{
    unsigned i;
    if (Flags & 1)
    { D->Fir=S->Fir; D->Psr=S->Psr; D->IntRa=S->IntRa; D->IntGp=S->IntGp; D->IntSp=S->IntSp; }
    if (Flags & 4)
        for (i=0;i<31;++i) if (i!=26 && i!=29 && i!=30) D->R[i]=S->R[i];
    if (Flags & 2)
    {
        for (i=0;i<31;++i) D->F[i]=S->F[i];
        D->Fpcr=S->Fpcr & ALPHA_FPCR_MASK; D->SoftFpcr=S->SoftFpcr;
    }
    D->IntZero=0; D->FltF31=0;
    for (i=0;i<4;++i) D->Fill[i]=0;
}
int KiAlphaContextToTrap(const CONTEXT *S,KTRAP_FRAME *D,uint32_t Flags,int UserMode)
{
    CONTEXT Candidate;
    if (!S || !D || !FlagsValid(Flags)) return 0;
    Candidate=D->Context; Copy(&Candidate,S,Flags);
    if (UserMode || (D->Pal.Ps & 8)) Candidate.Psr=8;
    else Candidate.Psr=(uint32_t)D->Pal.Ps;
    if (Flags & 1)
    {
        if ((Candidate.Fir & 3) || (Candidate.IntSp & 15)) return 0;
        if ((Candidate.Psr & 8) && (!UserAddress(Candidate.Fir) || !UserAddress(Candidate.IntSp) ||
                                  Candidate.IntGp >= (UINT64_C(1)<<42))) return 0;
        if (!(Candidate.Psr & 8) && (!Canonical(Candidate.Fir) || !Canonical(Candidate.IntSp) || !Canonical(Candidate.IntGp) ||
                                    Candidate.IntSp!=D->Context.IntSp || Candidate.IntGp<UINT64_C(0xfffffc0000000000) ||
                                    Candidate.Fir<UINT64_C(0xfffffc0000000000) || Candidate.IntSp<UINT64_C(0xfffffc0000000000))) return 0;
    }
    Candidate.ContextFlags=(D->Context.ContextFlags & CONTEXT_FULL) | Flags;
    D->Context=Candidate;
    return 1;
}
int KiAlphaTrapToContext(const KTRAP_FRAME *S,CONTEXT *D,uint32_t Flags)
{
    if (!S || !D || !FlagsValid(Flags) || (Flags & 7 & ~S->Context.ContextFlags)) return 0;
    Copy(D,&S->Context,Flags); D->ContextFlags=Flags;
    return 1;
}
VOID NTAPI KeTrapFrameToContext(PKTRAP_FRAME TrapFrame,
    PKEXCEPTION_FRAME ExceptionFrame,PCONTEXT Context)
{
    UNREFERENCED_PARAMETER(ExceptionFrame);
    (VOID)KiAlphaTrapToContext(TrapFrame,Context,Context->ContextFlags);
}
VOID NTAPI KeContextToTrapFrame(PCONTEXT Context,PKEXCEPTION_FRAME ExceptionFrame,
    PKTRAP_FRAME TrapFrame,ULONG ContextFlags,KPROCESSOR_MODE PreviousMode)
{
    KI_ALPHA_INTERRUPT_STATE Prior=KiAlphaSaveAndDisableInterrupts();
    int Reject=KiAlphaConsumeContinuePending(TrapFrame);
    int Applied=!ExceptionFrame &&
        KiAlphaContextToTrap(Context,TrapFrame,ContextFlags,PreviousMode!=KernelMode);
    (void)KiAlphaRestoreInterrupts(Prior);
    if (Reject && !Applied) KiAlphaRaiseStatus(STATUS_INVALID_PARAMETER);
}
int KiAlphaValidateTrapReturn(const KTRAP_FRAME *F,uint64_t OriginalKernelSp)
{
    const CONTEXT *C=&F->Context;
    int StackValid=C->IntSp==OriginalKernelSp;
    if (C->ContextFlags!=CONTEXT_FULL || C->IntZero || C->FltF31 || (C->Fpcr & ~ALPHA_FPCR_MASK) ||
        (C->Fir & 3) || (C->IntSp & 15) || (C->Psr & 8)!=(F->Pal.Ps & 8) || F->Fen!=1 ||
        (F->Flags & ~ALPHA_UNWIND_TRAP)) return 0;
    if (C->Psr & 8)
        return !F->Flags && C->Psr==8 && UserAddress(C->Fir) && UserAddress(C->IntSp) && C->IntGp<(UINT64_C(1)<<42);
    if (F->Flags & ALPHA_UNWIND_TRAP)
    {
        const KPCR *Pcr=KeGetPcr();
        const KTHREAD *Thread=Pcr->Prcb.CurrentThread;
        uint64_t Low=Pcr->Boot.KernelStackBaseVa,High=Pcr->Boot.KernelStackTopVa;
        if (Thread)
        {
            uint64_t Address=(uintptr_t)Thread;
            if (Address<UINT64_C(0xfffffc0000000000) || Address>=UINT64_C(0xfffffd0000000000) ||
                sizeof(*Thread)>UINT64_C(0xfffffd0000000000)-Address || Thread->Header.Type!=ThreadObject ||
                (Thread->PreviousMode!=KernelMode && Thread->PreviousMode!=UserMode)) return 0;
            Low=Thread->StackLimit; High=(uintptr_t)Thread->StackBase;
            if (High<Low || High-Low!=KERNEL_STACK_SIZE || ((Low|High)&15)) return 0;
        }
        StackValid=Pcr->Boot.Self==(uintptr_t)Pcr && Pcr->Boot.Magic==ALPHA_BOOT_PCR_MAGIC &&
            Pcr->Boot.Version==1 && Pcr->Boot.Size==sizeof(Pcr->Boot) &&
            Low>=UINT64_C(0xfffffc0000000000) && High<=UINT64_C(0xfffffd0000000000) && Low<High &&
            OriginalKernelSp>=Low && C->IntSp>=OriginalKernelSp && C->IntSp<=High;
    }
    return C->Psr==F->Pal.Ps && StackValid && Canonical(C->Fir) &&
           C->Fir>=UINT64_C(0xfffffc0000000000) && Canonical(C->IntGp) && C->IntGp>=UINT64_C(0xfffffc0000000000);
}
