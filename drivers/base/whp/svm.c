/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Translate WHP guest state to and from AMD SVM
 */

#include <ntifs.h>
#include <libernt/whpdevice.h>
#include "vpstate.h"
#include "svm.h"

static VOID
WhpSvmLoadSegment(WHP_SVM_SEGMENT *Dest, const WHP_SEGMENT *Source)
{
    Dest->Base = Source->Base;
    Dest->Limit = Source->Limit;
    Dest->Selector = Source->Selector;
    Dest->Attributes = (Source->Attributes & 0xff) | ((Source->Attributes >> 4) & 0xf00);
}

static VOID
WhpSvmSaveSegment(WHP_SEGMENT *Dest, const WHP_SVM_SEGMENT *Source)
{
    Dest->Base = Source->Base;
    Dest->Limit = Source->Limit;
    Dest->Selector = Source->Selector;
    Dest->Attributes = (Source->Attributes & 0xff) | ((Source->Attributes & 0xf00) << 4);
}

VOID
WhpSvmLoadState(WHP_SVM_VMCB *Vmcb, const WHP_VP_STATE *State)
{
    const WHP_REGISTER_VALUE *Reg = State->Registers;

    WhpSvmLoadSegment(&Vmcb->Es, &Reg[WhpEs].Segment);
    WhpSvmLoadSegment(&Vmcb->Cs, &Reg[WhpCs].Segment);
    WhpSvmLoadSegment(&Vmcb->Ss, &Reg[WhpSs].Segment);
    WhpSvmLoadSegment(&Vmcb->Ds, &Reg[WhpDs].Segment);
    WhpSvmLoadSegment(&Vmcb->Fs, &Reg[WhpFs].Segment);
    WhpSvmLoadSegment(&Vmcb->Gs, &Reg[WhpGs].Segment);
    WhpSvmLoadSegment(&Vmcb->Ldtr, &Reg[WhpLdtr].Segment);
    WhpSvmLoadSegment(&Vmcb->Tr, &Reg[WhpTr].Segment);
    Vmcb->Gdtr.Base = Reg[WhpGdtr].Table.Base;
    Vmcb->Gdtr.Limit = Reg[WhpGdtr].Table.Limit;
    Vmcb->Idtr.Base = Reg[WhpIdtr].Table.Base;
    Vmcb->Idtr.Limit = Reg[WhpIdtr].Table.Limit;
    Vmcb->Cpl = (Vmcb->Ss.Attributes >> 5) & 3;
    Vmcb->Rax = Reg[WhpRax].Scalar;
    Vmcb->Rsp = Reg[WhpRsp].Scalar;
    Vmcb->Rip = Reg[WhpRip].Scalar;
    Vmcb->Rflags = Reg[WhpRflags].Scalar;
    Vmcb->Cr0 = Reg[WhpCr0].Scalar;
    Vmcb->Cr2 = Reg[WhpCr2].Scalar;
    Vmcb->Cr3 = Reg[WhpCr3].Scalar;
    Vmcb->Cr4 = Reg[WhpCr4].Scalar;
    Vmcb->Efer = Reg[WhpEfer].Scalar | WHP_SVM_EFER_SVME;
    Vmcb->InterruptControl = (Vmcb->InterruptControl & ~0xfu) | (Reg[WhpCr8].Scalar & 0xf);
}

VOID
WhpSvmSaveState(WHP_VP_STATE *State, const WHP_SVM_VMCB *Vmcb)
{
    WHP_REGISTER_VALUE *Reg = State->Registers;

    WhpSvmSaveSegment(&Reg[WhpEs].Segment, &Vmcb->Es);
    WhpSvmSaveSegment(&Reg[WhpCs].Segment, &Vmcb->Cs);
    WhpSvmSaveSegment(&Reg[WhpSs].Segment, &Vmcb->Ss);
    WhpSvmSaveSegment(&Reg[WhpDs].Segment, &Vmcb->Ds);
    WhpSvmSaveSegment(&Reg[WhpFs].Segment, &Vmcb->Fs);
    WhpSvmSaveSegment(&Reg[WhpGs].Segment, &Vmcb->Gs);
    WhpSvmSaveSegment(&Reg[WhpLdtr].Segment, &Vmcb->Ldtr);
    WhpSvmSaveSegment(&Reg[WhpTr].Segment, &Vmcb->Tr);
    Reg[WhpGdtr].Table.Base = Vmcb->Gdtr.Base;
    Reg[WhpGdtr].Table.Limit = Vmcb->Gdtr.Limit;
    Reg[WhpIdtr].Table.Base = Vmcb->Idtr.Base;
    Reg[WhpIdtr].Table.Limit = Vmcb->Idtr.Limit;
    Reg[WhpRax].Scalar = Vmcb->Rax;
    Reg[WhpRsp].Scalar = Vmcb->Rsp;
    Reg[WhpRip].Scalar = Vmcb->Rip;
    Reg[WhpRflags].Scalar = Vmcb->Rflags;
    Reg[WhpCr0].Scalar = Vmcb->Cr0;
    Reg[WhpCr2].Scalar = Vmcb->Cr2;
    Reg[WhpCr3].Scalar = Vmcb->Cr3;
    Reg[WhpCr4].Scalar = Vmcb->Cr4;
    Reg[WhpEfer].Scalar = Vmcb->Efer & ~WHP_SVM_EFER_SVME;
    Reg[WhpCr8].Scalar = Vmcb->InterruptControl & 0xf;
}
