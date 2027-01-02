/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "objects.h"
extern VOID NTAPI KiAlphaInitialStackFailure(VOID);
enum AlphaStartupError KiAlphaStartKernel(uint64_t LoaderVa,uint64_t InfoVa,
    const AlphaStartupOps *Ops,const struct _MI_ALPHA_PLATFORM *Platform,AlphaStartupReport *Report)
{
    AlphaValidatedBoot Boot;
    AlphaOsfPcb *Pcb;
    enum AlphaStartupError Error=KiAlphaPrepareKernelMemory(LoaderVa,InfoVa,Ops,Platform,&Boot,Report);
    if(Error)
    {
        if(Report && Report->Phase>=3)KiAlphaInitialStackFailure();
        return Error;
    }
    Pcb=Ops->Resolve(UINT64_C(0xfffffc0000000000)+Boot.Info.PcbPa,sizeof(*Pcb));
    if(!Pcb){Report->Error=AlphaStartupAddress;KiAlphaInitialStackFailure();return AlphaStartupAddress;}
    Report->Phase=3;
    Pcb->Unique=0;Pcb->UserSp=0;Pcb->Fen=1;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    {
        register uint64_t FenOne __asm__("$16") = 1;
        __asm__ __volatile__("call_pal 0x2b" : "+r"(FenOne) : : "memory");
    }
    Ops->WriteKgp(Boot.State.Gp);Ops->WriteUnique(0);Ops->WriteUserSp(0);
    if(!NT_SUCCESS(KiAlphaInitializeValidatedObjects(&Boot)))KiAlphaInitialStackFailure();
    if(Ops->ReadSysval()!=Boot.Info.PcrVa||Ops->ReadUnique()||Ops->ReadUserSp())KiAlphaInitialStackFailure();
    Report->Phase=4;
    return AlphaStartupOk;
}
