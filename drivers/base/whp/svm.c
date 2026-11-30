/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Translate WHP guest state to and from AMD SVM
 */

#include <ntifs.h>
#include <libernt/whpdevice.h>
#include "vpstate.h"
#include "vpexit.h"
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

VOID
WhpSvmDecodeExit(WHP_VP_STATE *State, const WHP_SVM_VMCB *Vmcb,
                 WHP_EXIT_CONTEXT *Exit)
{
    WHP_REGISTER_VALUE *Reg = State->Registers;
    ULONG64 Length = Vmcb->NextRip - Vmcb->Rip;
    ULONG64 Info = Vmcb->ExitInfo1;

    RtlZeroMemory(Exit, sizeof(*Exit));
    Exit->Vp.ExecutionState = (Vmcb->Cpl & 3) |
        ((Vmcb->Cr0 & 1) ? 4 : 0) |
        ((Vmcb->Cr0 & (1 << 18)) ? 8 : 0) |
        ((Vmcb->Efer & (1 << 10)) ? 16 : 0);
    Exit->Vp.LengthCr8 = (UCHAR)((Reg[WhpCr8].Scalar & 15) << 4);
    Exit->Vp.Cs = Reg[WhpCs].Segment;
    Exit->Vp.Rip = Vmcb->Rip;
    Exit->Vp.Rflags = Vmcb->Rflags;

    switch (Vmcb->ExitCode)
    {
        case 0x60: /* Physical interrupt. Retry after the host handles it. */
            Exit->Reason = WhpExitNone;
            break;
        case 0x64: /* Virtual interrupt window */
            Exit->Reason = WhpExitInterruptWindow;
            break;
        case 0x78: /* HLT */
            if (Length == 0 || Length > 15)
                Length = 1;
            Exit->Reason = WhpExitHalt;
            Exit->Vp.LengthCr8 |= (UCHAR)Length;
            Reg[WhpRip].Scalar = Vmcb->Rip + Length;
            break;
        case 0x7b: /* I/O instruction */
        {
            WHP_EXIT_IO *Io = &Exit->Detail.Io;
            ULONG Size = (Info >> 4) & 7;

            Length = Vmcb->ExitInfo2 - Vmcb->Rip;
            if (!Length || Length > 15 || (Size != 1 && Size != 2 && Size != 4))
            {
                Exit->Reason = WhpExitUnsupported;
                break;
            }
            Exit->Reason = WhpExitIo;
            Exit->Vp.LengthCr8 |= (UCHAR)Length;
            Io->ByteCount = (UCHAR)Length;
            if (Vmcb->InstructionLength == Length)
                RtlCopyMemory(Io->Bytes, Vmcb->InstructionBytes, Length);
            Io->AccessInfo = !(Info & 1) | (Size << 1) | ((Info & 0xc) << 2);
            Io->Port = (USHORT)(Info >> 16);
            Io->Rax = Reg[WhpRax].Scalar;
            Io->Rcx = Reg[WhpRcx].Scalar;
            Io->Rsi = Reg[WhpRsi].Scalar;
            Io->Rdi = Reg[WhpRdi].Scalar;
            Io->Ds = Reg[WhpDs].Segment;
            Io->Es = Reg[WhpEs].Segment;
            break;
        }
        case 0x7f: /* Guest shutdown */
            Exit->Reason = WhpExitUnrecoverable;
            break;
        case 0x400: /* Nested page fault */
        {
            WHP_EXIT_MEMORY *Memory = &Exit->Detail.Memory;
            Length = Vmcb->InstructionLength;
            if (!Length || Length > sizeof(Vmcb->InstructionBytes) || (Info & (1ULL << 32)) == 0)
            {
                Exit->Reason = WhpExitUnsupported;
                break;
            }
            Exit->Reason = WhpExitMemory;
            Memory->ByteCount = (UCHAR)Length;
            RtlCopyMemory(Memory->Bytes, Vmcb->InstructionBytes, Length);
            Memory->AccessInfo = ((Info & 16) ? 2 : (Info & 2) ? 1 : 0) |
                                 ((Info & 1) ? 0 : 4);
            Memory->Gpa = Vmcb->ExitInfo2;
            break;
        }
        case MAXULONG64: /* VMRUN rejected the control block */
            Exit->Reason = WhpExitInvalidRegisters;
            break;
        default:
            Exit->Reason = WhpExitUnsupported;
            break;
    }
}

WHP_SVM_PAGES *
WhpSvmAllocate(ULONG64 NestedRoot)
{
    PHYSICAL_ADDRESS Lowest = {0}, Boundary = {0}, Highest;
    WHP_SVM_PAGES *Pages;
    WHP_SVM_VMCB *Vmcb;

    Highest.QuadPart = MAXLONGLONG;
    Pages = MmAllocateContiguousMemorySpecifyCache(sizeof(*Pages), Lowest, Highest,
                                                   Boundary, MmCached);
    if (!Pages)
        return NULL;

    RtlZeroMemory(Pages, sizeof(*Pages));
    RtlFillMemory(Pages->IoBitmap, sizeof(Pages->IoBitmap), 0xff);
    RtlFillMemory(Pages->MsrBitmap, sizeof(Pages->MsrBitmap), 0xff);

    Vmcb = &Pages->Guest;
    Vmcb->IoPermissions = MmGetPhysicalAddress(Pages->IoBitmap).QuadPart;
    Vmcb->MsrPermissions = MmGetPhysicalAddress(Pages->MsrBitmap).QuadPart;
    Vmcb->Asid = 1;
    /* Flush all ASIDs on entry. This vCPU can migrate and reuses ASID 1. */
    Vmcb->TlbControl = 1;
    Vmcb->InterruptControl = 1u << 24; /* Virtualize guest IF and TPR. */
    Vmcb->DrIntercept = 0xffffffff;
    Vmcb->Intercept =
        (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3) | /* INTR, NMI, SMI, INIT */
        (1u << 15) | (1u << 18) | (1u << 19) | (1u << 22) | /* RDPMC, CPUID, RSM, INVD */
        (1u << 24) | (1u << 26) | (1u << 27) | (1u << 28) | (1u << 31);
        /* HLT, INVLPGA, IOIO, MSR, shutdown */
    Vmcb->InterceptExtended =
        0x7f | (1u << 9) | (1u << 10) | (1u << 11) | (1u << 13);
        /* SVM operations, WBINVD, MONITOR, MWAIT, XSETBV */
    Vmcb->NestedControl = 1;
    Vmcb->NestedRoot = NestedRoot;
    Vmcb->Dr6 = 0xffff0ff0;
    Vmcb->Dr7 = 0x400;
    Vmcb->Pat = 0x0007040600070406ULL;
    return Pages;
}
