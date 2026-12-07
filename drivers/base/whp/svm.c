/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Translate WHP guest state to and from AMD SVM
 */

#include <ntifs.h>
#include <immintrin.h>
#include <pseh/pseh2.h>
#include <libernt/whpdevice.h>
#include "vpstate.h"
#include "vpexit.h"
#include "svm.h"

#define WHP_SVM_CR_DECODE_VALID (1ULL << 63)
#define WHP_SVM_INTERCEPT_RDTSCP (1u << 7)
#define WHP_SVM_VINTR (1u << 4)
#define WHP_SVM_V_IRQ (1u << 8)
#define WHP_SVM_V_IGNORE_TPR (1u << 20)
#define WHP_SVM_EXIT_INT_VALID (1ULL << 31)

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
    Vmcb->TscOffset = Reg[WhpTsc].Scalar;
    Vmcb->InterruptState = !!(State->Interruptibility & 3);
    Vmcb->Pat = Reg[WhpPat].Scalar;
    Vmcb->Star = Reg[WhpStar].Scalar;
    Vmcb->Lstar = Reg[WhpLstar].Scalar;
    Vmcb->Cstar = Reg[WhpCstar].Scalar;
    Vmcb->Sfmask = Reg[WhpSfmask].Scalar;
    Vmcb->KernelGsBase = Reg[WhpKernelGsBase].Scalar;
    Vmcb->SysenterCs = Reg[WhpSysenterCs].Scalar;
    Vmcb->SysenterEsp = Reg[WhpSysenterEsp].Scalar;
    Vmcb->SysenterEip = Reg[WhpSysenterEip].Scalar;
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
    Reg[WhpRflags].Scalar = (ULONG)Vmcb->Rflags;
    Reg[WhpCr0].Scalar = Vmcb->Cr0;
    Reg[WhpCr2].Scalar = Vmcb->Cr2;
    Reg[WhpCr3].Scalar = Vmcb->Cr3;
    Reg[WhpCr4].Scalar = Vmcb->Cr4;
    Reg[WhpEfer].Scalar = Vmcb->Efer & ~WHP_SVM_EFER_SVME;
    State->Interruptibility = Vmcb->InterruptState & 1;
    Reg[WhpPat].Scalar = Vmcb->Pat;
    Reg[WhpStar].Scalar = Vmcb->Star;
    Reg[WhpLstar].Scalar = Vmcb->Lstar;
    Reg[WhpCstar].Scalar = Vmcb->Cstar;
    Reg[WhpSfmask].Scalar = Vmcb->Sfmask;
    Reg[WhpKernelGsBase].Scalar = Vmcb->KernelGsBase;
    Reg[WhpSysenterCs].Scalar = Vmcb->SysenterCs;
    Reg[WhpSysenterEsp].Scalar = Vmcb->SysenterEsp;
    Reg[WhpSysenterEip].Scalar = Vmcb->SysenterEip;
    Reg[WhpCr8].Scalar = Vmcb->InterruptControl & 0xf;
}

VOID
WhpSvmDecodeExit(WHP_VP_STATE *State, const WHP_SVM_VMCB *Vmcb,
                 ULONG64 ExtendedExits, BOOLEAN DecodeAssist, WHP_EXIT_CONTEXT *Exit)
{
    WHP_REGISTER_VALUE *Reg = State->Registers;
    ULONG64 Length = Vmcb->NextRip - Vmcb->Rip;
    ULONG64 Info = Vmcb->ExitInfo1;

    RtlZeroMemory(Exit, sizeof(*Exit));
    Exit->Vp.ExecutionState = (Vmcb->Cpl & 3) |
        ((Vmcb->Cr0 & 1) ? 4 : 0) |
        ((Vmcb->Cr0 & (1 << 18)) ? 8 : 0) |
        ((Vmcb->Efer & (1 << 10)) ? 16 : 0) |
        ((Vmcb->InterruptState & 1) ? (1u << 12) : 0);
    Exit->Vp.LengthCr8 = (UCHAR)((Reg[WhpCr8].Scalar & 15) << 4);
    Exit->Vp.Cs = Reg[WhpCs].Segment;
    Exit->Vp.Rip = Vmcb->Rip;
    Exit->Vp.Rflags = (ULONG)Vmcb->Rflags;

    Exit->Reason = WhpExitUnsupported;
    switch (Vmcb->ExitCode)
    {
        case 0x14: /* MOV to CR4 */
            if (DecodeAssist && (Info & WHP_SVM_CR_DECODE_VALID) &&
                !Vmcb->Cpl && Length >= 3 && Length <= 15 &&
                !(Reg[Info & 15].Scalar & ~WhpGuestCr4Mask()))
            {
                Reg[WhpCr4].Scalar = Reg[Info & 15].Scalar;
                Reg[WhpRip].Scalar = Vmcb->NextRip;
                Exit->Reason = WhpExitNone;
            }
            break;
        case 0x20: case 0x21: case 0x22: case 0x23:
        case 0x24: case 0x25: case 0x26: case 0x27:
        case 0x30: case 0x31: case 0x32: case 0x33:
        case 0x34: case 0x35: case 0x36: case 0x37: /* MOV DR */
            if (DecodeAssist && Length >= 3 && Length <= 15 &&
                WhpMoveDebugRegister(State, Vmcb->ExitCode & 7, Info & 15,
                                     Vmcb->ExitCode < 0x30))
            {
                Reg[WhpRip].Scalar = Vmcb->NextRip;
                Exit->Reason = WhpExitNone;
            }
            break;
        case 0x41: case 0x43: case 0x46: case 0x4d:
            if (ExtendedExits & WHP_EXTENDED_EXIT_EXCEPTION)
            {
                WHP_EXIT_EXCEPTION *Exception = &Exit->Detail.Exception;
                Exception->Vector = (UCHAR)(Vmcb->ExitCode - 0x40);
                if (Exception->Vector == 13)
                {
                    Exception->ExceptionInfo = 1; /* Error code valid. */
                    Exception->ErrorCode = (ULONG)Info;
                }
                Exit->Reason = WhpExitException;
            }
            break;
        case 0x60: /* Physical interrupt. Retry after the host handles it. */
            Exit->Reason = WhpExitNone;
            break;
        case 0x64: /* Virtual interrupt window */
            Reg[WhpDeliverability].Scalar = 0;
            Exit->Reason = WhpExitInterruptWindow;
            break;
        case 0x72: /* CPUID */
            if (!Length || Length > 15)
                Length = Vmcb->InstructionLength;
            if (Length >= 2 && Length <= 15)
            {
                if (ExtendedExits & WHP_EXTENDED_EXIT_CPUID)
                {
                    WHP_EXIT_CPUID *Cpuid = &Exit->Detail.Cpuid;
                    INT Cpu[4];

                    WhpCpuidDefaults((ULONG)Reg[WhpRax].Scalar, Cpu);
                    Cpuid->Rax = Reg[WhpRax].Scalar;
                    Cpuid->Rcx = Reg[WhpRcx].Scalar;
                    Cpuid->Rdx = Reg[WhpRdx].Scalar;
                    Cpuid->Rbx = Reg[WhpRbx].Scalar;
                    Cpuid->DefaultRax = (ULONG)Cpu[0];
                    Cpuid->DefaultRbx = (ULONG)Cpu[1];
                    Cpuid->DefaultRcx = (ULONG)Cpu[2];
                    Cpuid->DefaultRdx = (ULONG)Cpu[3];
                    Exit->Vp.LengthCr8 |= (UCHAR)Length;
                    Exit->Reason = WhpExitCpuid;
                }
                else
                {
                    WhpEmulateCpuid(State, (UCHAR)Length);
                    Exit->Reason = WhpExitNone;
                }
            }
            else
                Exit->Reason = WhpExitUnsupported;
            break;
        case 0x81: /* VMMCALL, intercepted because nested SVM is not exposed. */
            if (Vmcb->ExceptionIntercept & (1u << 6))
            {
                /* WHP clients emulate guest hypercalls through the #UD exit. */
                Exit->Detail.Exception.Vector = 6;
                Exit->Reason = WhpExitException;
            }
            break;
        case 0x78: /* HLT */
            if (Length == 0 || Length > 15)
                Length = 1;
            Exit->Reason = WhpExitHalt;
            Exit->Vp.LengthCr8 |= (UCHAR)Length;
            Reg[WhpRip].Scalar = Vmcb->Rip + Length;
            /* Retiring HLT ends the one-instruction shadow from STI or MOV SS. */
            State->Interruptibility &= ~3u;
            Exit->Vp.ExecutionState &= ~(1u << 12);
            Exit->Vp.Rip = Reg[WhpRip].Scalar;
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
        case 0x7c: /* RDMSR / WRMSR */
            if ((ExtendedExits & WHP_EXTENDED_EXIT_MSR) && Length >= 2 && Length <= 15)
            {
                WHP_EXIT_MSR *Msr = &Exit->Detail.Msr;
                Msr->AccessInfo = Info & 1;
                Msr->Number = (ULONG)Reg[WhpRcx].Scalar;
                Msr->Rax = Reg[WhpRax].Scalar;
                Msr->Rdx = Reg[WhpRdx].Scalar;
                Exit->Vp.LengthCr8 |= (UCHAR)Length;
                Exit->Reason = WhpExitMsr;
            }
            break;
        case 0x7f: /* Guest shutdown */
            Exit->Reason = WhpExitUnrecoverable;
            break;
        case 0x87: /* RDTSCP */
            if (Length >= 3 && Length <= 15 &&
                (!Vmcb->Cpl || !(Vmcb->Cr4 & (1u << 2))))
            {
                ULONG64 Tsc = __rdtsc() + Reg[WhpTsc].Scalar;

                Reg[WhpRax].Scalar = (ULONG)Tsc;
                Reg[WhpRdx].Scalar = (ULONG)(Tsc >> 32);
                Reg[WhpRcx].Scalar = (ULONG)Reg[WhpTscAux].Scalar;
                Reg[WhpRip].Scalar = Vmcb->NextRip;
                Exit->Reason = WhpExitNone;
            }
            break;
        case 0x89: /* WBINVD */
            if (!Vmcb->Cpl && Length >= 2 && Length <= 15)
            {
                /* Guest memory is coherent RAM. No physical devices are assigned. */
                KeMemoryBarrier();
                Reg[WhpRip].Scalar = Vmcb->NextRip;
                Exit->Reason = WhpExitNone;
            }
            break;
        case 0x400: /* Nested page fault */
        {
            WHP_EXIT_MEMORY *Memory = &Exit->Detail.Memory;
            Length = Vmcb->InstructionLength;
            /* Guest-page-table accesses are never MMIO. A flat guest
             * requires no guest page walk, even when exit info omits bit 32. */
            if ((Info & (1ULL << 33)) ||
                ((Vmcb->Cr0 & (1ULL << 31)) && !(Info & (1ULL << 32))))
            {
                Exit->Reason = WhpExitUnsupported;
                break;
            }
            Exit->Reason = WhpExitMemory;
            if (Length && Length <= sizeof(Vmcb->InstructionBytes))
            {
                Memory->ByteCount = (UCHAR)Length;
                RtlCopyMemory(Memory->Bytes, Vmcb->InstructionBytes, Length);
            }
            Memory->AccessInfo = ((Info & 16) ? 2 : (Info & 2) ? 1 : 0) |
                                 ((Info & 1) ? 0 : 4);
            Memory->Gpa = Vmcb->ExitInfo2;
            break;
        }
        case MAXULONG64: /* VMRUN rejected the control block */
            Exit->Reason = WhpExitInvalidRegisters;
            break;
        default:
            break;
    }
    if (Exit->Reason == WhpExitUnsupported)
    {
        Exit->Detail.Unsupported.FeatureCode = 1;
        Exit->Detail.Unsupported.FeatureParameter = Vmcb->ExitCode;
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
    /* CR4 cannot enable guest state managed outside the legacy x87/SSE area. */
    Vmcb->CrIntercept = 1u << (16 + 4);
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
    *(PUSHORT)&Pages->GuestFx[0] = 0x037f; /* x87 control word */
    *(PULONG)&Pages->GuestFx[24] = 0x1f80; /* MXCSR */
    return Pages;
}

#define WHP_MSR_EFER 0xc0000080
#define WHP_MSR_VM_CR 0xc0010114
#define WHP_MSR_VM_HSAVE 0xc0010117
#define WHP_SVM_VM_CR_DISABLED (1ULL << 4)
#define WHP_HOST_IF (1ULL << 9)

VOID WhpWriteCr2(ULONG64 Value);

BOOLEAN
WhpSvmAvailable(VOID)
{
    INT Cpu[4];
    BOOLEAN Available = FALSE;

    __cpuid(Cpu, 0);
    if (Cpu[1] != 0x68747541 || Cpu[3] != 0x69746e65 || Cpu[2] != 0x444d4163)
        return FALSE;
    __cpuid(Cpu, 0x80000000);
    if ((ULONG)Cpu[0] < 0x8000000a)
        return FALSE;
    __cpuid(Cpu, 0x80000001);
    if (!(Cpu[2] & (1 << 2)) || !(Cpu[3] & (1 << 20)))
        return FALSE;
    __cpuid(Cpu, 0x8000000a);
    if (!(Cpu[3] & 1) || (ULONG)Cpu[1] <= 1)
        return FALSE;

    _SEH2_TRY
    {
        Available = !(__readmsr(WHP_MSR_VM_CR) & WHP_SVM_VM_CR_DISABLED) &&
                    !(__readmsr(WHP_MSR_EFER) & WHP_SVM_EFER_SVME);
        (VOID)__readmsr(WHP_MSR_VM_HSAVE);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Available = FALSE;
    }
    _SEH2_END;
    return Available;
}

static ULONG
WhpSvmFeatures(VOID)
{
    INT Cpu[4];
    __cpuid(Cpu, 0x8000000a);
    return (ULONG)Cpu[3];
}

BOOLEAN
WhpSvmHasNextRip(VOID)
{
    return WhpSvmAvailable() && (WhpSvmFeatures() & (1u << 3));
}

#ifdef __clang__
__attribute__((target("fxsr")))
#endif
NTSTATUS
WhpSvmRun(WHP_SVM_PAGES *Pages, WHP_VP_STATE *State,
          ULONG64 ExtendedExits, ULONG ExceptionBitmap, WHP_EXIT_CONTEXT *Exit)
{
    DECLSPEC_ALIGN(16) UCHAR HostFx[512];
    WHP_SVM_VMCB *Vmcb = &Pages->Guest;
    ULONG64 GuestPa = MmGetPhysicalAddress(Vmcb).QuadPart;
    ULONG64 VmloadPa = MmGetPhysicalAddress(Pages->HostVmload).QuadPart;
    ULONG64 SavePa = MmGetPhysicalAddress(Pages->HostSave).QuadPart;
    ULONG64 HostEfer, HostSavePa, HostFlags, HostCr2, HostDr6;
    KIRQL OldIrql;
    BOOLEAN DecodeAssist;
    ULONG Features;

    if (State->Registers[WhpCr4].Scalar & ~WhpGuestCr4Mask())
        return STATUS_NOT_SUPPORTED;

    WhpSvmLoadState(Vmcb, State);
    Vmcb->ExceptionIntercept = (ExtendedExits & WHP_EXTENDED_EXIT_EXCEPTION) ? ExceptionBitmap : 0;
    Vmcb->Intercept &= ~WHP_SVM_VINTR;
    Vmcb->InterruptControl &= ~(WHP_SVM_V_IRQ | WHP_SVM_V_IGNORE_TPR | (0xfu << 16));
    if (State->InterruptPending)
    {
        Vmcb->InterruptControl |= WHP_SVM_V_IRQ | WHP_SVM_V_IGNORE_TPR |
                                  ((State->PendingVector >> 4) << 16);
        Vmcb->InterruptVector = State->PendingVector;
    }
    else if (State->Registers[WhpDeliverability].Scalar & WHP_NOTIFY_EXTERNAL_INTERRUPT)
    {
        ULONG Priority = (State->Registers[WhpDeliverability].Scalar &
                          WHP_NOTIFY_INTERRUPT_PRIORITY) >> WHP_NOTIFY_INTERRUPT_PRIORITY_SHIFT;

        /* Intercept delivery of this dummy vector before the guest sees it. */
        Vmcb->Intercept |= WHP_SVM_VINTR;
        Vmcb->InterruptControl |= WHP_SVM_V_IRQ | (Priority << 16);
        if (!Priority)
            Vmcb->InterruptControl |= WHP_SVM_V_IGNORE_TPR;
        Vmcb->InterruptVector = Priority << 4;
    }
    Vmcb->TlbControl = 1;
    Vmcb->NextRip = 0;
    Vmcb->InstructionLength = 0;

    OldIrql = KeRaiseIrqlToDpcLevel();
    HostFlags = __readeflags();
    if (!(HostFlags & WHP_HOST_IF) || !WhpSvmAvailable())
    {
        KeLowerIrql(OldIrql);
        return STATUS_NOT_SUPPORTED;
    }

    Features = WhpSvmFeatures();
    DecodeAssist = !!(Features & (1u << 7));
    Vmcb->InterceptExtended &= ~WHP_SVM_INTERCEPT_RDTSCP;
    if (Features & (1u << 3))
        Vmcb->InterceptExtended |= WHP_SVM_INTERCEPT_RDTSCP;
    HostEfer = __readmsr(WHP_MSR_EFER);
    HostSavePa = __readmsr(WHP_MSR_VM_HSAVE);
    HostCr2 = __readcr2();
    HostDr6 = __readdr(6);

    __writemsr(WHP_MSR_EFER, HostEfer | WHP_SVM_EFER_SVME);
    __writemsr(WHP_MSR_VM_HSAVE, SavePa);

    _fxsave64(HostFx);
    _fxrstor64(Pages->GuestFx);
    WhpSvmEnter(State, GuestPa, VmloadPa);
    _fxsave64(Pages->GuestFx);
    _fxrstor64(HostFx);

    __writedr(6, HostDr6);
    WhpWriteCr2(HostCr2);
    __writemsr(WHP_MSR_VM_HSAVE, HostSavePa);
    __writemsr(WHP_MSR_EFER, HostEfer);
    __writeeflags(HostFlags);
    KeLowerIrql(OldIrql);

    if (Vmcb->ExitCode != MAXULONG64)
    {
        WhpSvmSaveState(State, Vmcb);
        if (State->InterruptPending && !(Vmcb->InterruptControl & WHP_SVM_V_IRQ) &&
            (Vmcb->ExitInterrupt & (WHP_SVM_EXIT_INT_VALID | 0x7ff)) !=
                (WHP_SVM_EXIT_INT_VALID | State->PendingVector))
            State->InterruptPending = FALSE;
    }
    WhpSvmDecodeExit(State, Vmcb, ExtendedExits, DecodeAssist, Exit);
    return STATUS_SUCCESS;
}
