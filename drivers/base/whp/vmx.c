/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Translate WHP register state to and from the Intel VMCS
 */

#include <ntifs.h>
#include <immintrin.h>
#include <pseh/pseh2.h>
#include <libernt/whpdevice.h>
#include "vpstate.h"
#include "vpexit.h"
#include "vmx.h"

/* VMCS encodings from the Intel SDM, appendix B. */
enum
{
    WhpVmcsEsSelector = 0x0800,
    WhpVmcsEfer = 0x2806,
    WhpVmcsEsLimit = 0x4800,
    WhpVmcsGdtrLimit = 0x4810,
    WhpVmcsIdtrLimit = 0x4812,
    WhpVmcsEsAccess = 0x4814,
    WhpVmcsCr0Mask = 0x6000,
    WhpVmcsCr4Mask = 0x6002,
    WhpVmcsCr0Shadow = 0x6004,
    WhpVmcsCr4Shadow = 0x6006,
    WhpVmcsCr0 = 0x6800,
    WhpVmcsCr3 = 0x6802,
    WhpVmcsCr4 = 0x6804,
    WhpVmcsEsBase = 0x6806,
    WhpVmcsGdtrBase = 0x6816,
    WhpVmcsIdtrBase = 0x6818,
    WhpVmcsRsp = 0x681c,
    WhpVmcsRip = 0x681e,
    WhpVmcsRflags = 0x6820
};

typedef struct
{
    WHP_REGISTER_SLOT Index;
    ULONG Field;
} WHP_VMX_REGISTER;

static const WHP_VMX_REGISTER WhpVmxScalar[] =
{
    {WhpRsp, WhpVmcsRsp},
    {WhpRip, WhpVmcsRip},
    {WhpRflags, WhpVmcsRflags},
    {WhpCr3, WhpVmcsCr3},
    {WhpEfer, WhpVmcsEfer}
};

static ULONG
WhpVmxSegmentAccess(USHORT Attributes)
{
    if (!(Attributes & 0x80))
        return 1u << 16; /* VMCS unusable flag */
    return Attributes & 0xf0ff;
}

BOOLEAN
WhpVmxLoadState(const WHP_VP_STATE *State, const WHP_VMX_FIXED_BITS *Fixed)
{
    const WHP_REGISTER_VALUE *Reg = State->Registers;
    /* Unrestricted guest execution allows clearing CR0.PE and CR0.PG. */
    ULONG64 Cr0Fixed0 = Fixed->Cr0Fixed0 & ~((1ULL << 31) | 1);
    ULONG64 Cr0Mask = Cr0Fixed0 | ~Fixed->Cr0Fixed1;
    /* Retain control of host-managed extended state features. */
    ULONG64 Cr4Mask = Fixed->Cr4Fixed0 | ~0x7ffULL | ~Fixed->Cr4Fixed1;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(WhpVmxScalar); Index++)
    {
        if (WhpVmxWrite(WhpVmxScalar[Index].Field, Reg[WhpVmxScalar[Index].Index].Scalar))
            return FALSE;
    }

    for (Index = WhpEs; Index <= WhpTr; Index++)
    {
        const WHP_SEGMENT *Segment = &Reg[Index].Segment;
        ULONG Offset = 2 * (Index - WhpEs);
        ULONG Access = WhpVmxSegmentAccess(Segment->Attributes);

        /* Intel permits type 3 for real-mode CS only with unrestricted guest. */
        if (Index == WhpCs && !(Reg[WhpCr0].Scalar & 1))
            Access = (Access & ~0xfu) | 3;

        if (WhpVmxWrite(WhpVmcsEsSelector + Offset, Segment->Selector) ||
            WhpVmxWrite(WhpVmcsEsBase + Offset, Segment->Base) ||
            WhpVmxWrite(WhpVmcsEsLimit + Offset, Segment->Limit) ||
            WhpVmxWrite(WhpVmcsEsAccess + Offset, Access))
            return FALSE;
    }

    return !(WhpVmxWrite(WhpVmcsGdtrBase, Reg[WhpGdtr].Table.Base) ||
             WhpVmxWrite(WhpVmcsGdtrLimit, Reg[WhpGdtr].Table.Limit) ||
             WhpVmxWrite(WhpVmcsIdtrBase, Reg[WhpIdtr].Table.Base) ||
             WhpVmxWrite(WhpVmcsIdtrLimit, Reg[WhpIdtr].Table.Limit) ||
             WhpVmxWrite(WhpVmcsCr0Mask, Cr0Mask) ||
             WhpVmxWrite(WhpVmcsCr4Mask, Cr4Mask) ||
             WhpVmxWrite(WhpVmcsCr0Shadow, Reg[WhpCr0].Scalar) ||
             WhpVmxWrite(WhpVmcsCr4Shadow, Reg[WhpCr4].Scalar) ||
             WhpVmxWrite(WhpVmcsCr0, (Reg[WhpCr0].Scalar | Cr0Fixed0) & Fixed->Cr0Fixed1) ||
             WhpVmxWrite(WhpVmcsCr4, ((Reg[WhpCr4].Scalar & 0x7ff) |
                                        Fixed->Cr4Fixed0) & Fixed->Cr4Fixed1));
}

static BOOLEAN
WhpVmxReadControl(ULONG ValueField, ULONG MaskField, ULONG ShadowField, ULONG64 *Value)
{
    ULONG_PTR Active, Mask, Shadow;

    if (WhpVmxRead(ValueField, &Active) ||
        WhpVmxRead(MaskField, &Mask) ||
        WhpVmxRead(ShadowField, &Shadow))
        return FALSE;
    *Value = (Active & ~Mask) | (Shadow & Mask);
    return TRUE;
}

BOOLEAN
WhpVmxSaveState(WHP_VP_STATE *State)
{
    WHP_REGISTER_VALUE *Reg = State->Registers;
    ULONG_PTR GdtrLimit, IdtrLimit;
    ULONG Index;


    if (!WhpVmxReadControl(WhpVmcsCr0, WhpVmcsCr0Mask, WhpVmcsCr0Shadow, &Reg[WhpCr0].Scalar) ||
        !WhpVmxReadControl(WhpVmcsCr4, WhpVmcsCr4Mask, WhpVmcsCr4Shadow, &Reg[WhpCr4].Scalar))
        return FALSE;

    for (Index = 0; Index < RTL_NUMBER_OF(WhpVmxScalar); Index++)
    {
        if (WhpVmxRead(WhpVmxScalar[Index].Field, &Reg[WhpVmxScalar[Index].Index].Scalar))
            return FALSE;
    }

    for (Index = WhpEs; Index <= WhpTr; Index++)
    {
        WHP_SEGMENT *Segment = &Reg[Index].Segment;
        ULONG Offset = 2 * (Index - WhpEs);
        ULONG_PTR Selector, Limit, Access;

        if (WhpVmxRead(WhpVmcsEsSelector + Offset, &Selector) ||
            WhpVmxRead(WhpVmcsEsBase + Offset, &Segment->Base) ||
            WhpVmxRead(WhpVmcsEsLimit + Offset, &Limit) ||
            WhpVmxRead(WhpVmcsEsAccess + Offset, &Access))
            return FALSE;
        Segment->Selector = (USHORT)Selector;
        Segment->Limit = (ULONG)Limit;
        Segment->Attributes = (Access & (1u << 16)) ? 0 : (USHORT)(Access & 0xf0ff);
        if (Index == WhpCs && !(Reg[WhpCr0].Scalar & 1) && (Segment->Attributes & 0x80))
            Segment->Attributes |= 8;
    }

    if (WhpVmxRead(WhpVmcsGdtrBase, &Reg[WhpGdtr].Table.Base) ||
        WhpVmxRead(WhpVmcsGdtrLimit, &GdtrLimit) ||
        WhpVmxRead(WhpVmcsIdtrBase, &Reg[WhpIdtr].Table.Base) ||
        WhpVmxRead(WhpVmcsIdtrLimit, &IdtrLimit))
        return FALSE;
    Reg[WhpGdtr].Table.Limit = (USHORT)GdtrLimit;
    Reg[WhpIdtr].Table.Limit = (USHORT)IdtrLimit;
    return TRUE;
}

#define WHP_CR4_VMXE (1ULL << 13)
#define WHP_MSR_FEATURE_CONTROL 0x3a
#define WHP_MSR_VMX_BASIC 0x480
#define WHP_MSR_VMX_CR0_FIXED0 0x486
#define WHP_MSR_VMX_CR4_FIXED0 0x488
#define WHP_MSR_VMX_SECONDARY 0x48b
#define WHP_MSR_VMX_EPT_CAP 0x48c
#define WHP_MSR_VMX_TRUE_PIN 0x48d
#define WHP_MSR_PAT 0x277
#define WHP_MSR_EFER 0xc0000080
#define WHP_MSR_FS_BASE 0xc0000100
#define WHP_MSR_GS_BASE 0xc0000101

/* Require timer exits so a guest cannot hold the host CPU indefinitely. */
#define WHP_VMX_PIN ((1u << 0) | (1u << 3) | (1u << 6))
#define WHP_VMX_PRIMARY ((1u << 7) | (1u << 11) | (1u << 19) | (1u << 20) | \
                         (1u << 23) | (1u << 24) | (1u << 29) | (1u << 31))
#define WHP_VMX_SECONDARY ((1u << 1) | (1u << 7))
#define WHP_VMX_EXIT ((1u << 9) | (1u << 19) | (1u << 21))
#define WHP_VMX_ENTRY ((1u << 14) | (1u << 15))
#define WHP_VMX_EPT_CAP ((1ULL << 6) | (1ULL << 14) | (1ULL << 20) | (1ULL << 25))

BOOLEAN WhpVmxOn(const ULONG64 *Physical);
VOID WhpVmxOff(VOID);
BOOLEAN WhpVmxClear(const ULONG64 *Physical);
BOOLEAN WhpVmxLoad(const ULONG64 *Physical);
BOOLEAN WhpVmxInvalidate(ULONG_PTR Type, const ULONG64 *Descriptor);
VOID WhpVmxReadHostSegments(UCHAR *Tables, USHORT *Selectors);
VOID WhpWriteCr2(ULONG64 Value);

static BOOLEAN
WhpVmxControl(ULONG Msr, ULONG Required, PULONG Value)
{
    ULONG64 Bits = __readmsr(Msr);
    ULONG Allowed = (ULONG)(Bits >> 32);

    *Value = ((ULONG)Bits | Required) & Allowed;
    return (*Value & Required) == Required;
}

BOOLEAN
WhpVmxAvailable(VOID)
{
    INT Cpu[4];
    ULONG Value;
    BOOLEAN Available = FALSE;
    ULONG64 Basic;

    __cpuid(Cpu, 0);
    if (Cpu[1] != 0x756e6547 || Cpu[3] != 0x49656e69 || Cpu[2] != 0x6c65746e)
        return FALSE;
    __cpuid(Cpu, 1);
    if (!(Cpu[2] & (1u << 5)) || (__readcr4() & WHP_CR4_VMXE))
        return FALSE;

    _SEH2_TRY
    {
        Basic = __readmsr(WHP_MSR_VMX_BASIC);
        Available = (Basic & (1ULL << 55)) &&
                    ((Basic >> 50) & 15) == 6 &&
                    (__readmsr(WHP_MSR_FEATURE_CONTROL) & 5) == 5 &&
                    WhpVmxControl(WHP_MSR_VMX_TRUE_PIN, WHP_VMX_PIN, &Value) &&
                    WhpVmxControl(WHP_MSR_VMX_TRUE_PIN + 1, WHP_VMX_PRIMARY, &Value) &&
                    WhpVmxControl(WHP_MSR_VMX_TRUE_PIN + 2, WHP_VMX_EXIT, &Value) &&
                    WhpVmxControl(WHP_MSR_VMX_TRUE_PIN + 3, WHP_VMX_ENTRY, &Value) &&
                    WhpVmxControl(WHP_MSR_VMX_SECONDARY, WHP_VMX_SECONDARY, &Value) &&
                    (__readmsr(WHP_MSR_VMX_EPT_CAP) & WHP_VMX_EPT_CAP) == WHP_VMX_EPT_CAP;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Available = FALSE;
    }
    _SEH2_END;
    return Available;
}

WHP_VMX_PAGES *
WhpVmxAllocate(VOID)
{
    PHYSICAL_ADDRESS Lowest = {0}, Boundary = {0}, Highest;
    WHP_VMX_PAGES *Pages;

    Highest.QuadPart = MAXULONG; /* Accommodate CPUs with 32-bit VMX physical pointers. */
    Pages = MmAllocateContiguousMemorySpecifyCache(sizeof(*Pages), Lowest, Highest,
                                                   Boundary, MmCached);
    if (Pages)
    {
        RtlZeroMemory(Pages, sizeof(*Pages));
        *(PUSHORT)&Pages->GuestFx[0] = 0x037f;
        *(PULONG)&Pages->GuestFx[24] = 0x1f80;
    }
    return Pages;
}

static BOOLEAN
WhpVmxLoadHost(VOID)
{
    UCHAR Tables[20];
    USHORT Selectors[7];
    ULONG64 Gdt, Idt, TrLow, TrHigh, TrBase;
    USHORT TrOffset, GdtLimit;
    ULONG Index;

    WhpVmxReadHostSegments(Tables, Selectors);
    RtlCopyMemory(&GdtLimit, Tables, sizeof(GdtLimit));
    RtlCopyMemory(&Gdt, Tables + 2, sizeof(Gdt));
    RtlCopyMemory(&Idt, Tables + 12, sizeof(Idt));
    TrOffset = Selectors[6] & ~7u;
    if (!TrOffset || TrOffset + 15 > GdtLimit)
        return FALSE;

    RtlCopyMemory(&TrLow, (PVOID)(Gdt + TrOffset), sizeof(TrLow));
    RtlCopyMemory(&TrHigh, (PVOID)(Gdt + TrOffset + 8), sizeof(TrHigh));
    TrBase = ((TrLow >> 16) & 0xffffff) | ((TrLow >> 32) & 0xff000000) |
             ((TrHigh & 0xffffffff) << 32);
    for (Index = 0; Index < RTL_NUMBER_OF(Selectors); Index++)
    {
        if (WhpVmxWrite(0xc00 + 2 * Index, Selectors[Index] & ~7u))
            return FALSE;
    }

    return !(WhpVmxWrite(0x6c00, __readcr0()) ||
             WhpVmxWrite(0x6c02, __readcr3()) ||
             WhpVmxWrite(0x6c04, __readcr4()) ||
             WhpVmxWrite(0x6c06, __readmsr(WHP_MSR_FS_BASE)) ||
             WhpVmxWrite(0x6c08, __readmsr(WHP_MSR_GS_BASE)) ||
             WhpVmxWrite(0x6c0a, TrBase) ||
             WhpVmxWrite(0x6c0c, Gdt) ||
             WhpVmxWrite(0x6c0e, Idt) ||
             WhpVmxWrite(0x4c00, __readmsr(0x174)) ||
             WhpVmxWrite(0x6c10, __readmsr(0x175)) ||
             WhpVmxWrite(0x6c12, __readmsr(0x176)) ||
             WhpVmxWrite(0x2c00, __readmsr(WHP_MSR_PAT)) ||
             WhpVmxWrite(0x2c02, __readmsr(WHP_MSR_EFER)));
}

static BOOLEAN
WhpVmxLoadControls(ULONG64 Eptp, const WHP_VP_STATE *State, PBOOLEAN Injected)
{
    ULONG Pin, Primary, Secondary, Exit, Entry;

    if (!WhpVmxControl(WHP_MSR_VMX_TRUE_PIN, WHP_VMX_PIN, &Pin) ||
        !WhpVmxControl(WHP_MSR_VMX_TRUE_PIN + 1, WHP_VMX_PRIMARY, &Primary) ||
        !WhpVmxControl(WHP_MSR_VMX_TRUE_PIN + 2, WHP_VMX_EXIT, &Exit) ||
        !WhpVmxControl(WHP_MSR_VMX_TRUE_PIN + 3, WHP_VMX_ENTRY, &Entry) ||
        !WhpVmxControl(WHP_MSR_VMX_SECONDARY, WHP_VMX_SECONDARY, &Secondary))
        return FALSE;

    *Injected = State->InterruptPending &&
                (State->Registers[WhpRflags].Scalar & (1u << 9)) &&
                !(State->Interruptibility & 3);
    if (State->InterruptPending && !*Injected)
        Primary |= 1u << 2; /* Interrupt-window exiting. */

    return !(WhpVmxWrite(0x4000, Pin) ||
             WhpVmxWrite(0x4002, Primary) ||
             WhpVmxWrite(0x4004, 0) || /* Deliver ordinary guest exceptions. */
             WhpVmxWrite(0x400a, 0) || /* CR3 targets */
             WhpVmxWrite(0x400c, Exit) ||
             WhpVmxWrite(0x400e, 0) ||
             WhpVmxWrite(0x4010, 0) ||
             WhpVmxWrite(0x4012, Entry) ||
             WhpVmxWrite(0x4014, 0) ||
             WhpVmxWrite(0x4016, *Injected ? (1u << 31) | State->PendingVector : 0) ||
             WhpVmxWrite(0x401e, Secondary) ||
             WhpVmxWrite(0x201a, Eptp) ||
             WhpVmxWrite(0x482e, 0x10000) || /* VMX preemption timer */
             WhpVmxWrite(0x2800, MAXULONG64) || /* No linked VMCS. */
             WhpVmxWrite(0x2802, 0) || /* Guest DEBUGCTL */
             WhpVmxWrite(0x2804, 0x0007040600070406ULL) ||
             WhpVmxWrite(0x4824, State->Interruptibility) ||
             WhpVmxWrite(0x4826, 0) || /* Active */
             WhpVmxWrite(0x482a, 0) || /* SYSENTER_CS */
             WhpVmxWrite(0x681a, 0x400) || /* DR7 */
             WhpVmxWrite(0x6822, 0) || /* Pending debug exceptions */
             WhpVmxWrite(0x6824, 0) ||
             WhpVmxWrite(0x6826, 0));
}

static VOID
WhpVmxDecodeExit(WHP_VP_STATE *State, WHP_EXIT_CONTEXT *Exit)
{
    WHP_REGISTER_VALUE *Reg = State->Registers;
    ULONG_PTR Reason, Length = 0, Info = 0;
    WHP_EXIT_IO *Io = &Exit->Detail.Io;
    ULONG Size;

    RtlZeroMemory(Exit, sizeof(*Exit));
    Exit->Reason = WhpExitUnsupported;
    Exit->Vp.ExecutionState = ((Reg[WhpSs].Segment.Attributes >> 5) & 3) |
        ((Reg[WhpCr0].Scalar & 1) ? 4 : 0) |
        ((Reg[WhpCr0].Scalar & (1 << 18)) ? 8 : 0) |
        ((Reg[WhpEfer].Scalar & (1 << 10)) ? 16 : 0);
    Exit->Vp.LengthCr8 = (UCHAR)((Reg[WhpCr8].Scalar & 15) << 4);
    Exit->Vp.Cs = Reg[WhpCs].Segment;
    Exit->Vp.Rip = Reg[WhpRip].Scalar;
    Exit->Vp.Rflags = Reg[WhpRflags].Scalar;

    if (WhpVmxRead(0x4402, &Reason))
        return;
    if (Reason & (1u << 31))
    {
        Exit->Reason = WhpExitInvalidRegisters;
        return;
    }
    switch (Reason & 0xffff)
    {
        case 1: /* External interrupt */
        case 52: /* Preemption timer */
            Exit->Reason = WhpExitNone;
            break;
        case 7: /* Interrupt window */
            Exit->Reason = WhpExitInterruptWindow;
            break;
        case 2: /* Triple fault */
            Exit->Reason = WhpExitUnrecoverable;
            break;
        case 12: /* HLT */
            if (!WhpVmxRead(0x440c, &Length) && Length && Length <= 15)
            {
                Exit->Reason = WhpExitHalt;
                Exit->Vp.LengthCr8 |= (UCHAR)Length;
                Reg[WhpRip].Scalar += Length;
            }
            break;
        case 48: /* EPT violation */
        {
            WHP_EXIT_MEMORY *Memory = &Exit->Detail.Memory;

            if (WhpVmxRead(0x6400, &Info) || !(Info & (1u << 8)) ||
                WhpVmxRead(0x2400, &Memory->Gpa))
                break;
            Memory->AccessInfo = (Info & 4) ? 2 : (Info & 2) ? 1 : 0;
            if (!(Info & 0x38))
                Memory->AccessInfo |= 4; /* Unmapped GPA */
            if ((Info & 0x80) && !WhpVmxRead(0x640a, &Memory->Gva))
                Memory->AccessInfo |= 8;
            Exit->Reason = WhpExitMemory;
            break;
        }
        case 30: /* Port I/O */
            if (WhpVmxRead(0x440c, &Length) || !Length || Length > 15 ||
                WhpVmxRead(0x6400, &Info))
                break;
            Size = (Info & 7) + 1;
            if (Size != 1 && Size != 2 && Size != 4)
                break;
            Exit->Reason = WhpExitIo;
            Exit->Vp.LengthCr8 |= (UCHAR)Length;
            Io->ByteCount = (UCHAR)Length;
            Io->AccessInfo = !(Info & 8) | (Size << 1) | ((Info & 0x30));
            Io->Port = (USHORT)(Info >> 16);
            Io->Rax = Reg[WhpRax].Scalar;
            Io->Rcx = Reg[WhpRcx].Scalar;
            Io->Rsi = Reg[WhpRsi].Scalar;
            Io->Rdi = Reg[WhpRdi].Scalar;
            Io->Ds = Reg[WhpDs].Segment;
            Io->Es = Reg[WhpEs].Segment;
            break;
    }
}

#ifdef __clang__
__attribute__((target("fxsr")))
#endif
NTSTATUS
WhpVmxRun(WHP_VMX_PAGES *Pages, ULONG64 NestedRoot,
          WHP_VP_STATE *State, WHP_EXIT_CONTEXT *Exit)
{
    DECLSPEC_ALIGN(16) UCHAR HostFx[512];
    ULONG64 OnPa = MmGetPhysicalAddress(Pages->On).QuadPart;
    ULONG64 VmcsPa = MmGetPhysicalAddress(Pages->Vmcs).QuadPart;
    ULONG64 Ept[2] = {NestedRoot | 0x1e, 0}; /* WB, four-level walk */
    WHP_VMX_FIXED_BITS Fixed;
    ULONG64 HostCr4, HostCr0, HostCr2, HostDr6, HostFlags, Revision;
    NTSTATUS Status = STATUS_NOT_SUPPORTED;
    KIRQL OldIrql;
    BOOLEAN Injected;
    ULONG_PTR Interruptibility, Vectoring;

    if ((State->Registers[WhpCr4].Scalar & ~0x7ffULL) ||
        (State->Registers[WhpEfer].Scalar & (1u << 10)))
        return STATUS_NOT_SUPPORTED;

    OldIrql = KeRaiseIrqlToDpcLevel();
    if (!WhpVmxAvailable())
        goto LowerIrql;

    Fixed.Cr0Fixed0 = __readmsr(WHP_MSR_VMX_CR0_FIXED0);
    Fixed.Cr0Fixed1 = __readmsr(WHP_MSR_VMX_CR0_FIXED0 + 1);
    Fixed.Cr4Fixed0 = __readmsr(WHP_MSR_VMX_CR4_FIXED0);
    Fixed.Cr4Fixed1 = __readmsr(WHP_MSR_VMX_CR4_FIXED0 + 1);
    HostCr0 = __readcr0();
    HostCr4 = __readcr4();
    if (((HostCr0 | Fixed.Cr0Fixed0) & Fixed.Cr0Fixed1) != HostCr0 ||
        (((HostCr4 | WHP_CR4_VMXE) | Fixed.Cr4Fixed0) & Fixed.Cr4Fixed1) != (HostCr4 | WHP_CR4_VMXE))
        goto LowerIrql;

    Revision = __readmsr(WHP_MSR_VMX_BASIC) & 0x7fffffff;
    *(PULONG)Pages->On = (ULONG)Revision;
    *(PULONG)Pages->Vmcs = (ULONG)Revision;
    HostFlags = __readeflags();
    _disable();
    __writecr4(HostCr4 | WHP_CR4_VMXE);
    if (WhpVmxOn(&OnPa))
        goto RestoreHost;
    if (WhpVmxClear(&VmcsPa) || WhpVmxLoad(&VmcsPa))
        goto LeaveVmx;

    if (!WhpVmxLoadHost() || !WhpVmxLoadControls(Ept[0], State, &Injected) ||
        !WhpVmxLoadState(State, &Fixed) || WhpVmxInvalidate(1, Ept))
        goto ClearVmcs;

    HostCr2 = __readcr2();
    HostDr6 = __readdr(6);
    _fxsave64(HostFx);
    _fxrstor64(Pages->GuestFx);
    WhpWriteCr2(State->Registers[WhpCr2].Scalar);
    Status = WhpVmxLaunch(State) ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    State->Registers[WhpCr2].Scalar = __readcr2();
    WhpWriteCr2(HostCr2);
    __writedr(6, HostDr6);
    _fxsave64(Pages->GuestFx);
    _fxrstor64(HostFx);
    if (NT_SUCCESS(Status))
    {
        if (WhpVmxSaveState(State) &&
            !WhpVmxRead(0x4824, &Interruptibility) &&
            !WhpVmxRead(0x4408, &Vectoring))
        {
            State->Interruptibility = (ULONG)Interruptibility;
            WhpVmxDecodeExit(State, Exit);
            if (Injected && Exit->Reason != WhpExitInvalidRegisters &&
                (Vectoring & ((1u << 31) | 0x7ff)) != ((1u << 31) | State->PendingVector))
                State->InterruptPending = FALSE;
        }
        else
            Status = STATUS_UNSUCCESSFUL;
    }

ClearVmcs:
    WhpVmxClear(&VmcsPa);
LeaveVmx:
    WhpVmxOff();
RestoreHost:
    __writecr4(HostCr4);
    __writeeflags(HostFlags);
LowerIrql:
    KeLowerIrql(OldIrql);
    return Status;
}

/*
 * EPT violations do not provide a reliable VM-exit instruction length.
 * Identify the DOS memory-access forms for which WHP can report bytes.
 */
UCHAR
WhpVmxMmioInstructionLength(const UCHAR *Bytes, ULONG Count, BOOLEAN Default32)
{
    ULONG Index = 0, Immediate = 0, Opcode, Modrm, Mode, Rm;
    BOOLEAN Op32 = Default32, Addr32 = Default32;

    while (Index < Count)
    {
        switch (Bytes[Index])
        {
            case 0x66:
                Op32 = !Default32;
                break;
            case 0x67:
                Addr32 = !Default32;
                break;
            case 0x26: case 0x2e: case 0x36: case 0x3e: case 0x64: case 0x65:
                break;
            default:
                goto OpcodeFound;
        }
        Index++;
    }

OpcodeFound:
    if (Index >= Count)
        return 0;
    Opcode = Bytes[Index++];
    switch (Opcode)
    {
        case 0xa0: case 0xa1: case 0xa2: case 0xa3: /* MOV moffs */
            Index += Addr32 ? 4 : 2;
            goto Done;
        case 0xaa: case 0xab: /* STOS */
        case 0x06: case 0x07: case 0x0e: case 0x16: case 0x17: case 0x1e: case 0x1f:
        case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
        case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f:
        case 0x9c: case 0x9d:
            goto Done;
        case 0x68: case 0x6a: /* PUSH immediate */
            Index += (Opcode == 0x6a) ? 1 : Op32 ? 4 : 2;
            goto Done;
        case 0x0f:
            if (Index >= Count)
                return 0;
            switch (Bytes[Index++])
            {
                case 0xa0: case 0xa1: case 0xa8: case 0xa9: /* PUSH/POP FS/GS */
                    goto Done;
                case 0xb6: case 0xb7: case 0xbe: case 0xbf: /* MOVZX/MOVSX */
                    break;
                default:
                    return 0;
            }
            break;
        case 0xc6: case 0xc7:
            Immediate = (Opcode == 0xc6) ? 1 : Op32 ? 4 : 2;
            break;
        case 0x88: case 0x89: case 0x8a: case 0x8b: case 0x8c: case 0x8e:
        case 0xff:
            break;
        default:
            return 0;
    }

    if (Index >= Count)
        return 0;
    Modrm = Bytes[Index++];
    if ((Opcode == 0xff && ((Modrm >> 3) & 7) != 6) ||
        (Immediate && (Modrm & 0x38)))
        return 0;
    Mode = Modrm >> 6;
    Rm = Modrm & 7;
    if (Mode != 3)
    {
        if (Addr32 && Rm == 4)
        {
            if (Index >= Count)
                return 0;
            Rm = Bytes[Index++] & 7;
        }
        if (Mode == 1)
            Index++;
        else if (Mode == 2 || (Mode == 0 && Rm == (Addr32 ? 5 : 6)))
            Index += Addr32 ? 4 : 2;
    }
    Index += Immediate;

Done:
    return Index <= Count && Index <= 15 ? (UCHAR)Index : 0;
}
