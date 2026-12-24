/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Virtual processor registers and processor identification
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hvcompat.h"
#include "hvrun.h"
#include "hvops.h"
#include "vmm_host.h"
#include "vlapic.h"
#include "vlapic_priv.h"
#include "x86.h"

#define HV_XSTATE_X87 1
#define HV_XSTATE_SSE 2
#define HV_XSTATE_PACKED (1ULL << 63)

static
int
HvpPlainRegister(
    _In_ WHV_REGISTER_NAME Name)
{
    static const UCHAR Map[] =
    {
        VM_REG_GUEST_RAX, VM_REG_GUEST_RCX, VM_REG_GUEST_RDX, VM_REG_GUEST_RBX,
        VM_REG_GUEST_RSP, VM_REG_GUEST_RBP, VM_REG_GUEST_RSI, VM_REG_GUEST_RDI,
        VM_REG_GUEST_R8, VM_REG_GUEST_R9, VM_REG_GUEST_R10, VM_REG_GUEST_R11,
        VM_REG_GUEST_R12, VM_REG_GUEST_R13, VM_REG_GUEST_R14, VM_REG_GUEST_R15
    };

    if (Name <= WHvX64RegisterR15)
        return Map[Name];

    switch (Name)
    {
        case WHvX64RegisterRip: return VM_REG_GUEST_RIP;
        case WHvX64RegisterRflags: return VM_REG_GUEST_RFLAGS;
        case WHvX64RegisterCr0: return VM_REG_GUEST_CR0;
        case WHvX64RegisterCr2: return VM_REG_GUEST_CR2;
        case WHvX64RegisterCr3: return VM_REG_GUEST_CR3;
        case WHvX64RegisterCr4: return VM_REG_GUEST_CR4;
        case WHvX64RegisterDr0: return VM_REG_GUEST_DR0;
        case WHvX64RegisterDr1: return VM_REG_GUEST_DR1;
        case WHvX64RegisterDr2: return VM_REG_GUEST_DR2;
        case WHvX64RegisterDr3: return VM_REG_GUEST_DR3;
        case WHvX64RegisterDr6: return VM_REG_GUEST_DR6;
        case WHvX64RegisterDr7: return VM_REG_GUEST_DR7;
        case WHvX64RegisterEfer: return VM_REG_GUEST_EFER;
        default: return -1;
    }
}

static
int
HvpSegmentRegister(
    _In_ WHV_REGISTER_NAME Name)
{
    switch (Name)
    {
        case WHvX64RegisterEs: return VM_REG_GUEST_ES;
        case WHvX64RegisterCs: return VM_REG_GUEST_CS;
        case WHvX64RegisterSs: return VM_REG_GUEST_SS;
        case WHvX64RegisterDs: return VM_REG_GUEST_DS;
        case WHvX64RegisterFs: return VM_REG_GUEST_FS;
        case WHvX64RegisterGs: return VM_REG_GUEST_GS;
        case WHvX64RegisterLdtr: return VM_REG_GUEST_LDTR;
        case WHvX64RegisterTr: return VM_REG_GUEST_TR;
        default: return -1;
    }
}

static
ULONG
HvpMsrRegister(
    _In_ WHV_REGISTER_NAME Name)
{
    switch (Name)
    {
        case WHvX64RegisterTsc: return MSR_TSC;
        case WHvX64RegisterKernelGsBase: return MSR_KGSBASE;
        case WHvX64RegisterPat: return MSR_PAT;
        case WHvX64RegisterSysenterCs: return MSR_SYSENTER_CS_MSR;
        case WHvX64RegisterSysenterEip: return MSR_SYSENTER_EIP_MSR;
        case WHvX64RegisterSysenterEsp: return MSR_SYSENTER_ESP_MSR;
        case WHvX64RegisterStar: return MSR_STAR;
        case WHvX64RegisterLstar: return MSR_LSTAR;
        case WHvX64RegisterCstar: return MSR_CSTAR;
        case WHvX64RegisterSfmask: return MSR_SF_MASK;
        case WHvX64RegisterTscAux: return MSR_TSC_AUX;
        case WHvX64RegisterMsrMtrrDefType: return MSR_MTRRdefType;
        default: return 0;
    }
}

static
int
HvpAccessMsr(
    _In_ struct vcpu *vcpu,
    _In_ ULONG Msr,
    _Inout_ uint64_t *Value,
    _In_ bool Write)
{
    return vmm_is_intel() ? vmx_hv_msr(vcpu->cookie, Msr, Value, Write) : svm_hv_msr(vcpu->cookie, Msr, Value, Write);
}

NTSTATUS
HvpGetRegister(
    struct vcpu *vcpu,
    WHV_REGISTER_NAME Name,
    WHV_REGISTER_VALUE *Value)
{
    PXSAVE_AREA Fpu = vcpu->GuestFpu;
    struct seg_desc Descriptor;
    uint64_t Data = 0;
    int Register;

    RtlZeroMemory(Value, sizeof(*Value));

    if (Name == WHvX64RegisterRip)
    {
        Value->Reg64 = vcpu->nextrip;
        return STATUS_SUCCESS;
    }
    Register = HvpPlainRegister(Name);
    if (Register >= 0)
        return vm_get_register(vcpu, Register, &Value->Reg64) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

    Register = HvpSegmentRegister(Name);
    if (Register >= 0)
    {
        if (vm_get_seg_desc(vcpu, Register, &Descriptor) != 0 || vm_get_register(vcpu, Register, &Data) != 0)
            return STATUS_INVALID_PARAMETER;
        Value->Segment.Base = Descriptor.base;
        Value->Segment.Limit = Descriptor.limit;
        Value->Segment.Selector = (UINT16)Data;
        Value->Segment.Attributes = SEG_DESC_UNUSABLE(Descriptor.access) ? 0 : (UINT16)Descriptor.access;
        return STATUS_SUCCESS;
    }

    if (HvpMsrRegister(Name) == MSR_TSC)
    {
        Value->Reg64 = __rdtsc() + vcpu->tsc_offset;
        return STATUS_SUCCESS;
    }
    if (HvpMsrRegister(Name) != 0)
        return HvpAccessMsr(vcpu, HvpMsrRegister(Name), &Value->Reg64, false) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

    if (Name >= WHvX64RegisterXmm0 && Name <= WHvX64RegisterXmm15)
    {
        if (Fpu->Header.Mask & HV_XSTATE_SSE)
            RtlCopyMemory(Value, &Fpu->LegacyState.XmmRegisters[Name - WHvX64RegisterXmm0], sizeof(M128A));
        return STATUS_SUCCESS;
    }
    if (Name >= WHvX64RegisterFpMmx0 && Name <= WHvX64RegisterFpMmx7)
    {
        if (Fpu->Header.Mask & HV_XSTATE_X87)
            RtlCopyMemory(Value, &Fpu->LegacyState.FloatRegisters[Name - WHvX64RegisterFpMmx0], 10);
        return STATUS_SUCCESS;
    }

    switch (Name)
    {
        case WHvX64RegisterIdtr:
        case WHvX64RegisterGdtr:
            if (vm_get_seg_desc(vcpu, Name == WHvX64RegisterIdtr ? VM_REG_GUEST_IDTR : VM_REG_GUEST_GDTR, &Descriptor) != 0)
                return STATUS_INVALID_PARAMETER;
            Value->Table.Base = Descriptor.base;
            Value->Table.Limit = (UINT16)Descriptor.limit;
            return STATUS_SUCCESS;

        case WHvX64RegisterCr8:
            Value->Reg64 = vlapic_get_cr8(vcpu->vlapic);
            return STATUS_SUCCESS;

        case WHvX64RegisterXCr0:
            Value->Reg64 = vcpu->guest_xcr0;
            return STATUS_SUCCESS;

        case WHvX64RegisterFpControlStatus:
            Value->FpControlStatus.FpControl = Fpu->LegacyState.ControlWord;
            Value->FpControlStatus.FpStatus = Fpu->LegacyState.StatusWord;
            Value->FpControlStatus.FpTag = Fpu->LegacyState.TagWord;
            Value->FpControlStatus.LastFpOp = Fpu->LegacyState.ErrorOpcode;
            Value->FpControlStatus.LastFpRip = *(ULONG64 UNALIGNED *)&Fpu->LegacyState.ErrorOffset;
            return STATUS_SUCCESS;

        case WHvX64RegisterXmmControlStatus:
            Value->XmmControlStatus.LastFpRdp = *(ULONG64 UNALIGNED *)&Fpu->LegacyState.DataOffset;
            Value->XmmControlStatus.XmmStatusControl = Fpu->LegacyState.MxCsr;
            Value->XmmControlStatus.XmmStatusControlMask = Fpu->LegacyState.MxCsr_Mask;
            return STATUS_SUCCESS;

        case WHvX64RegisterApicBase:
            Value->Reg64 = vlapic_get_apicbase(vcpu->vlapic);
            return STATUS_SUCCESS;

        case WHvX64RegisterInitialApicId:
        case WHvX64RegisterApicId:
            Value->Reg64 = vcpu->ApicId;
            return STATUS_SUCCESS;

        case WHvX64RegisterMsrMtrrCap:
            return HvpAccessMsr(vcpu, MSR_MTRRcap, &Value->Reg64, false) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

        case WHvRegisterPendingInterruption:
            if (vcpu->exitintinfo & VM_INTINFO_VALID)
            {
                Value->PendingInterruption.InterruptionPending = 1;
                Value->PendingInterruption.InterruptionType = (vcpu->exitintinfo & VM_INTINFO_TYPE) >> 8;
                Value->PendingInterruption.DeliverErrorCode = (vcpu->exitintinfo & VM_INTINFO_DEL_ERRCODE) != 0;
                Value->PendingInterruption.InterruptionVector = VM_INTINFO_VECTOR(vcpu->exitintinfo);
                Value->PendingInterruption.ErrorCode = (UINT32)(vcpu->exitintinfo >> 32);
            }
            return STATUS_SUCCESS;

        case WHvRegisterInterruptState:
            vm_get_register(vcpu, VM_REG_GUEST_INTR_SHADOW, &Data);
            Value->InterruptState.InterruptShadow = Data != 0;
            return STATUS_SUCCESS;

        case WHvRegisterPendingEvent:
            if (vcpu->extint_pending)
            {
                Value->ExtIntEvent.EventPending = 1;
                Value->ExtIntEvent.EventType = WHvX64PendingEventExtInt;
                Value->ExtIntEvent.Vector = vcpu->ExtIntVector;
            }
            else if (vcpu->exception_pending)
            {
                Value->ExceptionEvent.EventPending = 1;
                Value->ExceptionEvent.EventType = WHvX64PendingEventException;
                Value->ExceptionEvent.DeliverErrorCode = vcpu->exc_errcode_valid;
                Value->ExceptionEvent.Vector = vcpu->exc_vector;
                Value->ExceptionEvent.ErrorCode = vcpu->exc_errcode;
            }
            return STATUS_SUCCESS;

        case WHvX64RegisterDeliverabilityNotifications:
            Value->DeliverabilityNotifications.InterruptNotification = vcpu->InterruptWindow == HV_WINDOW_REQUESTED;
            return STATUS_SUCCESS;

        case WHvRegisterInternalActivityState:
            Value->InternalActivity.StartupSuspend = vcpu->WaitForSipi;
            Value->InternalActivity.HaltSuspend = vcpu->Halted;
            return STATUS_SUCCESS;

        case WHvX64RegisterPendingDebugException:
        case WHvX64RegisterTscDeadline:
            return STATUS_SUCCESS;

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

NTSTATUS
HvpSetRegister(
    struct vcpu *vcpu,
    WHV_REGISTER_NAME Name,
    const WHV_REGISTER_VALUE *Value)
{
    PXSAVE_AREA Fpu = vcpu->GuestFpu;
    struct seg_desc Descriptor;
    uint64_t Data = Value->Reg64;
    int Register;

    Register = HvpPlainRegister(Name);
    if (Register >= 0)
    {
        if (vm_set_register(vcpu, Register, Data) != 0)
            return STATUS_INVALID_PARAMETER;
        if (Register == VM_REG_GUEST_CR4)
            HvpNoteCr4(vcpu);
        return STATUS_SUCCESS;
    }

    Register = HvpSegmentRegister(Name);
    if (Register >= 0)
    {
        Descriptor.base = Value->Segment.Base;
        Descriptor.limit = Value->Segment.Limit;
        Descriptor.access = Value->Segment.Attributes;
        if (!Value->Segment.Present && Register != VM_REG_GUEST_TR)
            Descriptor.access |= 0x10000;
        if (vm_set_seg_desc(vcpu, Register, &Descriptor) != 0 ||
            vm_set_register(vcpu, Register, Value->Segment.Selector) != 0)
        {
            return STATUS_INVALID_PARAMETER;
        }
        return STATUS_SUCCESS;
    }

    if (HvpMsrRegister(Name) != 0)
    {
        if (HvpMsrRegister(Name) == MSR_TSC)
        {
            LONG64 FrozenAt = ReadNoFence64(&vcpu->vm->TscFrozenAt);

            InterlockedExchange64(&vcpu->TscAdjust, 0);
            if (FrozenAt != 0)
                Data += __rdtsc() - FrozenAt;
        }
        return HvpAccessMsr(vcpu, HvpMsrRegister(Name), &Data, true) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    }

    if (Name >= WHvX64RegisterXmm0 && Name <= WHvX64RegisterXmm15)
    {
        if ((Fpu->Header.Mask & HV_XSTATE_SSE) == 0)
            RtlZeroMemory(Fpu->LegacyState.XmmRegisters, sizeof(Fpu->LegacyState.XmmRegisters));
        RtlCopyMemory(&Fpu->LegacyState.XmmRegisters[Name - WHvX64RegisterXmm0], Value, sizeof(M128A));
        Fpu->Header.Mask |= HV_XSTATE_SSE;
        return STATUS_SUCCESS;
    }
    if (Name >= WHvX64RegisterFpMmx0 && Name <= WHvX64RegisterFpMmx7)
    {
        RtlCopyMemory(&Fpu->LegacyState.FloatRegisters[Name - WHvX64RegisterFpMmx0], Value, 10);
        Fpu->Header.Mask |= HV_XSTATE_X87;
        return STATUS_SUCCESS;
    }

    switch (Name)
    {
        case WHvX64RegisterIdtr:
        case WHvX64RegisterGdtr:
            Descriptor.base = Value->Table.Base;
            Descriptor.limit = Value->Table.Limit;
            Descriptor.access = 0;
            return vm_set_seg_desc(vcpu,
                                   Name == WHvX64RegisterIdtr ? VM_REG_GUEST_IDTR : VM_REG_GUEST_GDTR,
                                   &Descriptor) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

        case WHvX64RegisterCr8:
            if (Data > 15)
                return STATUS_INVALID_PARAMETER;
            vlapic_set_cr8(vcpu->vlapic, Data);
            return STATUS_SUCCESS;

        case WHvX64RegisterXCr0:
            if ((Data & XFEATURE_ENABLED_X87) == 0 || (Data & ~vmm_get_host_xcr0()) != 0)
                return STATUS_INVALID_PARAMETER;
            vcpu->guest_xcr0 = Data;
            return STATUS_SUCCESS;

        case WHvX64RegisterFpControlStatus:
            Fpu->LegacyState.ControlWord = Value->FpControlStatus.FpControl;
            Fpu->LegacyState.StatusWord = Value->FpControlStatus.FpStatus;
            Fpu->LegacyState.TagWord = Value->FpControlStatus.FpTag;
            Fpu->LegacyState.ErrorOpcode = Value->FpControlStatus.LastFpOp;
            *(ULONG64 UNALIGNED *)&Fpu->LegacyState.ErrorOffset = Value->FpControlStatus.LastFpRip;
            Fpu->Header.Mask |= HV_XSTATE_X87;
            return STATUS_SUCCESS;

        case WHvX64RegisterXmmControlStatus:
            if (Value->XmmControlStatus.XmmStatusControl & 0xFFFF0000)
                return STATUS_INVALID_PARAMETER;
            *(ULONG64 UNALIGNED *)&Fpu->LegacyState.DataOffset = Value->XmmControlStatus.LastFpRdp;
            Fpu->LegacyState.MxCsr = Value->XmmControlStatus.XmmStatusControl;
            return STATUS_SUCCESS;

        case WHvX64RegisterApicBase:
            return HvpSetApicBase(vcpu, Data) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

        case WHvX64RegisterInitialApicId:
        case WHvX64RegisterApicId:
            /* TODO: an APIC identifier other than the index of the virtual processor is not supported */
            return Data == vcpu->ApicId ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

        case WHvRegisterPendingInterruption:
            if (!Value->PendingInterruption.InterruptionPending)
                return vm_exit_intinfo(vcpu, 0) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
            Data = VM_INTINFO_VALID |
                   ((uint64_t)Value->PendingInterruption.InterruptionType << 8) |
                   (Value->PendingInterruption.InterruptionVector & 0xFF);
            if (Value->PendingInterruption.DeliverErrorCode)
                Data |= VM_INTINFO_DEL_ERRCODE | ((uint64_t)Value->PendingInterruption.ErrorCode << 32);
            return vm_exit_intinfo(vcpu, Data) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

        case WHvRegisterInterruptState:
            if (Value->InterruptState.InterruptShadow)
                return STATUS_NOT_SUPPORTED;
            return vm_set_register(vcpu, VM_REG_GUEST_INTR_SHADOW, 0) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

        case WHvRegisterPendingEvent:
            if (!Value->ExceptionEvent.EventPending)
            {
                vcpu->exception_pending = 0;
                if (vcpu->extint_pending)
                    vm_extint_clear(vcpu);
                return STATUS_SUCCESS;
            }
            if (Value->ExtIntEvent.EventType == WHvX64PendingEventExtInt)
            {
                vcpu->ExtIntVector = (int)Value->ExtIntEvent.Vector;
                return vm_inject_extint(vcpu) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
            }
            if (Value->ExceptionEvent.EventType != WHvX64PendingEventException || Value->ExceptionEvent.Vector >= 32)
                return STATUS_INVALID_PARAMETER;
            if (Value->ExceptionEvent.Vector == IDT_PF)
                vm_set_register(vcpu, VM_REG_GUEST_CR2, Value->ExceptionEvent.ExceptionParameter);
            vcpu->exception_pending = 0;
            return vm_inject_exception(vcpu,
                                       Value->ExceptionEvent.Vector,
                                       Value->ExceptionEvent.DeliverErrorCode,
                                       Value->ExceptionEvent.ErrorCode,
                                       0) == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

        case WHvX64RegisterDeliverabilityNotifications:
            vcpu->InterruptWindow = Value->DeliverabilityNotifications.InterruptNotification ? HV_WINDOW_REQUESTED : HV_WINDOW_CLOSED;
            return STATUS_SUCCESS;

        case WHvRegisterInternalActivityState:
            vcpu->WaitForSipi = Value->InternalActivity.StartupSuspend;
            vcpu->Halted = Value->InternalActivity.HaltSuspend;
            vcpu->DeepHalt = FALSE;
            return STATUS_SUCCESS;

        /* TODO: the TSC deadline mode of the APIC timer; it is not offered to guests */
        case WHvX64RegisterTscDeadline:
        case WHvX64RegisterPendingDebugException:
            return Data == 0 ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

/* Size of the XSAVE area for these components, in the standard or the compacted format (Intel SDM volume 1, 13.4) */
static
ULONG
HvpXsaveAreaSize(
    _In_ ULONG64 Components,
    _In_ BOOLEAN Compacted)
{
    uint32_t Component[4];
    ULONG Size = 576, Index;

    for (Index = 2; Index < 63; Index++)
    {
        if ((Components & (1ULL << Index)) == 0)
            continue;
        cpuid_count(0xD, Index, Component);
        if (!Compacted)
        {
            Size = max(Size, Component[0] + Component[1]);
            continue;
        }
        if (Component[2] & 2)
            Size = ROUND_UP(Size, 64);
        Size += Component[0];
    }
    return Size;
}

/* The components that a guest's state has a place for; the first two are in the area that every processor has */
static
ULONG64
HvpStateComponents(VOID)
{
    return vmm_get_host_xcr0() | HV_XSTATE_X87 | HV_XSTATE_SSE;
}

/* Copies the components that are present between the packed form of the interface and the standard one of the processor */
static
VOID
HvpCopyComponents(
    _Inout_ PUCHAR Packed,
    _Inout_ PUCHAR Standard,
    _In_ ULONG64 Components,
    _In_ ULONG64 Present,
    _In_ BOOLEAN Pack)
{
    ULONG Offset = sizeof(XSAVE_AREA), Index;
    uint32_t Component[4];

    ASSERT((Present & ~Components) == 0);
    ASSERT((Present & ~HvpStateComponents()) == 0);
    for (Index = 2; Index < 63; Index++)
    {
        if ((Components & (1ULL << Index)) == 0)
            continue;
        cpuid_count(0xD, Index, Component);
        if (Component[2] & 2)
            Offset = ROUND_UP(Offset, 64);
        if (Present & (1ULL << Index))
        {
            ASSERT(Component[1] >= sizeof(XSAVE_AREA));
            ASSERT(Component[0] + Component[1] <= HvpXsaveSize());
            if (Pack)
                RtlCopyMemory(Packed + Offset, Standard + Component[1], Component[0]);
            else
                RtlCopyMemory(Standard + Component[1], Packed + Offset, Component[0]);
        }
        Offset += Component[0];
    }
}

static
NTSTATUS
HvpGetExtendedState(
    _In_ struct vcpu *vcpu,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Written)
{
    ULONG64 Components = HvpStateComponents();
    PXSAVE_AREA Area = vcpu->GuestFpu, Packed = Buffer;

    *Written = HvpXsaveAreaSize(Components, TRUE);
    if (Length < *Written)
        return STATUS_BUFFER_TOO_SMALL;

    RtlZeroMemory(Buffer, *Written);
    Packed->LegacyState = Area->LegacyState;
    Packed->Header.Mask = Area->Header.Mask;
    Packed->Header.CompactionMask = Components | HV_XSTATE_PACKED;
    HvpCopyComponents(Buffer, vcpu->GuestFpu, Components, Area->Header.Mask, TRUE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
HvpSetExtendedState(
    _Inout_ struct vcpu *vcpu,
    _In_reads_bytes_(Length) const VOID *Buffer,
    _In_ ULONG Length)
{
    const XSAVE_AREA *Packed = Buffer;
    PXSAVE_AREA Area = vcpu->GuestFpu;
    ULONG64 Components;

    if (Length < sizeof(XSAVE_AREA))
        return STATUS_INVALID_PARAMETER;
    Components = Packed->Header.CompactionMask & ~HV_XSTATE_PACKED;
    if ((Packed->Header.CompactionMask & HV_XSTATE_PACKED) == 0 || Length < HvpXsaveAreaSize(Components, TRUE))
        return STATUS_INVALID_PARAMETER;
    /* XRSTOR faults on any of these, and it runs in the host */
    if ((Packed->Header.Mask & ~(Components & HvpStateComponents())) != 0 || (Packed->LegacyState.MxCsr & 0xFFFF0000) != 0)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Area, max(HvpXsaveSize(), sizeof(XSAVE_AREA)));
    Area->LegacyState = Packed->LegacyState;
    Area->Header.Mask = Packed->Header.Mask;
    HvpCopyComponents((PUCHAR)Buffer, vcpu->GuestFpu, Components, Packed->Header.Mask, FALSE);
    return STATUS_SUCCESS;
}

NTSTATUS
HvpGetState(
    struct vcpu *vcpu,
    WHV_VIRTUAL_PROCESSOR_STATE_TYPE Type,
    PVOID Buffer,
    ULONG Length,
    PULONG Written)
{
    switch (Type)
    {
        case WHvVirtualProcessorStateTypeInterruptControllerState2:
            *Written = PAGE_SIZE;
            if (Length < PAGE_SIZE)
                return STATUS_BUFFER_TOO_SMALL;
            if (!vcpu->vm->LocalApic)
                return STATUS_INVALID_DEVICE_REQUEST;
            HvpGetLocalApicState(vcpu, Buffer);
            return STATUS_SUCCESS;

        case WHvVirtualProcessorStateTypeXsaveState:
            return HvpGetExtendedState(vcpu, Buffer, Length, Written);

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

NTSTATUS
HvpSetState2(
    struct vcpu *vcpu,
    WHV_VIRTUAL_PROCESSOR_STATE_TYPE Type,
    const VOID *Buffer,
    ULONG Length)
{
    switch (Type)
    {
        case WHvVirtualProcessorStateTypeInterruptControllerState2:
            if (Length < PAGE_SIZE)
                return STATUS_INVALID_PARAMETER;
            if (!vcpu->vm->LocalApic)
                return STATUS_INVALID_DEVICE_REQUEST;
            HvpSetLocalApicState(vcpu, Buffer);
            return STATUS_SUCCESS;

        case WHvVirtualProcessorStateTypeXsaveState:
            return HvpSetExtendedState(vcpu, Buffer, Length);

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

bool
HvpCpuidExits(
    struct vcpu *vcpu,
    uint32_t leaf)
{
    struct vm *vm = vcpu->vm;
    ULONG Index;

    if ((vm->ExtendedVmExits & 1) == 0)
        return false;
    for (Index = 0; Index < vm->CpuidExitCount; Index++)
    {
        if (vm->CpuidExits[Index] == leaf)
            return true;
    }
    return false;
}

/* What a guest gets when the owner of the virtual machine has no opinion of its own */
/* A guest cannot use registers that this system does not save, so it is not told about the instructions either */
static
void
HvpHideStatelessFeatures(
    _In_ uint32_t Leaf,
    _In_ uint32_t Index,
    _Inout_ uint32_t Regs[4])
{
    uint64_t States = vmm_get_host_xcr0();

    if (Leaf == 1 && (States & XFEATURE_ENABLED_AVX) == 0)
        Regs[2] &= ~(CPUID2_AVX | CPUID2_FMA | CPUID2_F16C);
    if (Leaf == 0x80000001 && (States & XFEATURE_ENABLED_AVX) == 0)
        Regs[2] &= ~(AMDID2_XOP | AMDID2_FMA4);
    if (Leaf == 0x80000021 && (States & XFEATURE_AVX512) != XFEATURE_AVX512)
        Regs[0] &= ~AMDFE2_AVX512_BMM;
    if (Leaf != 7)
        return;

    if (Index == 0)
    {
        Regs[1] &= ~CPUID_STDEXT_MPX;
        if ((States & XFEATURE_ENABLED_PKRU) == 0)
            Regs[2] &= ~CPUID_STDEXT2_PKU;
        if ((States & XFEATURE_ENABLED_AVX) == 0)
        {
            Regs[1] &= ~CPUID_STDEXT_AVX2;
            Regs[2] &= ~(CPUID_STDEXT2_VAES | CPUID_STDEXT2_VPCLMULQDQ);
        }
        if ((States & XFEATURE_AVX512) != XFEATURE_AVX512)
        {
            Regs[1] &= ~(CPUID_STDEXT_AVX512F | CPUID_STDEXT_AVX512DQ | CPUID_STDEXT_AVX512IFMA | CPUID_STDEXT_AVX512PF |
                         CPUID_STDEXT_AVX512ER | CPUID_STDEXT_AVX512CD | CPUID_STDEXT_AVX512BW | CPUID_STDEXT_AVX512VL);
            Regs[2] &= ~(CPUID_STDEXT2_AVX512VBMI | CPUID_STDEXT2_AVX512VBMI2 | CPUID_STDEXT2_AVX512VNNI |
                         CPUID_STDEXT2_AVX512BITALG | CPUID_STDEXT2_AVX512VPOPCNTDQ);
            Regs[3] &= ~(CPUID_STDEXT3_AVX5124VNNIW | CPUID_STDEXT3_AVX5124FMAPS | CPUID_STDEXT3_AVX512VP2INTERSECT);
        }
    }
    else if (Index == 1)
    {
        /* AVX-VNNI and AVX512-BF16 */
        if ((States & XFEATURE_ENABLED_AVX) == 0)
            Regs[0] &= ~0x00000010;
        if ((States & XFEATURE_AVX512) != XFEATURE_AVX512)
            Regs[0] &= ~0x00000020;
    }
}

/* Only the owner of a virtual processor can read its CR4, so it leaves the value where any thread can */
void
HvpNoteCr4(
    struct vcpu *vcpu)
{
    uint64_t Cr4 = 0;

    ASSERT(vcpu->Claimed != 0);
    vm_get_register(vcpu, VM_REG_GUEST_CR4, &Cr4);
    WriteNoFence64(&vcpu->KnownCr4, (LONG64)Cr4);
}

/* Leaf 4 has six bits for the number of cores */
C_ASSERT(HV_MAXIMUM_VPS <= 64);

/* The virtual processors are the cores of one package, with one thread each, and share the caches from level 3 on */
static
uint32_t
HvpCacheSharing(
    _In_ struct vm *vm,
    _In_ uint32_t Properties)
{
    uint32_t Level = (Properties >> 5) & 7;

    ASSERT(vm->ProcessorCount != 0);
    return Level >= 3 ? (vm->ProcessorCount - 1) << 14 : 0;
}

/* A leaf that is not listed says nothing: what it means is not known, or the guest has no use for it */
static
void
HvpExtendedCpuid(
    _In_ struct vcpu *vcpu,
    _In_ uint32_t Leaf,
    _Inout_ uint32_t Regs[4])
{
    struct vm *vm = vcpu->vm;

    switch (Leaf)
    {
        case 0x80000000:
        case 0x80000002:
        case 0x80000003:
        case 0x80000004:
        case 0x80000005:
        case 0x80000006:
        case 0x80000019:
        case 0x8000001A:
            break;

        case 0x80000001:
            Regs[2] &= AMDID2_LAHF | AMDID2_CR8 | AMDID2_ABM | AMDID2_SSE4A | AMDID2_MAS | AMDID2_PREFETCH | AMDID2_XOP |
                       AMDID2_FMA4 | AMDID2_TCE | AMDID2_TBM | AMDID2_TOPOLOGY |
                       (vm->ProcessorCount > 1 ? AMDID2_CMP : 0);
            Regs[3] &= ~(CPUID_MCE | CPUID_MCA);
            break;

        case 0x80000007:
            Regs[0] = Regs[1] = Regs[2] = 0;
            Regs[3] &= AMDPM_TSC_INVARIANT;
            break;

        case 0x80000008:
            Regs[0] &= 0xFFFF;
            /* TODO: SPEC_CTRL and PRED_CMD of a guest on AMD; until then it has no IBPB, IBRS, STIBP, SSBD and PSFD */
            Regs[1] &= AMDFEID_CLZERO | AMDFEID_XSAVEERPTR | AMDFEID_WBNOINVD | AMDFEID_INT_WBINVD | AMDFEID_NO_LMSLE |
                       AMDFEID_SSB_NO | AMDFEID_BTC_NO;
            /* The same width of the APIC ID as in leaf 0xB */
            Regs[2] = vmm_is_svm() ? (7 << AMDID_COREID_SIZE_SHIFT) | (vm->ProcessorCount - 1) : 0;
            Regs[3] = 0;
            break;

        case 0x8000001D:
            Regs[0] = (Regs[0] & 0x3FFF) | HvpCacheSharing(vm, Regs[0]);
            break;

        case 0x8000001E:
            Regs[0] = Regs[1] = (amd_feature2 & AMDID2_TOPOLOGY) ? vcpu->ApicId : 0;
            Regs[2] = Regs[3] = 0;
            break;

        case 0x80000021:
            /* Not what goes with an MSR the guest lacks, and no upper address ignore, which EFER refuses */
            Regs[0] &= AMDFE2_NO_NESTED_DATA_BP | AMDFE2_FSGSKGSBASE_NS | AMDFE2_LFENCE_SERIALIZE | AMDFE2_VERW_CLEAR |
                       AMDFE2_NULL_SEL_CLR_BASE | AMDFE2_AUTOIBRS | AMDFE2_NO_SMM_CTL_MSR | AMDFE2_L2TLB_SIZE_X32 |
                       AMDFE2_PREFETCHI | AMDFE2_AVX512_BMM | AMDFE2_SRSO_NO | AMDFE2_SRSO_USER_KERNEL_NO |
                       HV_CPUID_FAST_STRINGS | HV_CPUID_OPCODE_0F017 | HV_CPUID_EPSF;
            Regs[1] = Regs[3] = 0;
            Regs[2] &= AMDFE2_ECX_TSA_SQ_NO | AMDFE2_ECX_TSA_L1_NO | AMDFE2_ECX_BTB_CTX_ISOLATION;
            break;

        default:
            Regs[0] = Regs[1] = Regs[2] = Regs[3] = 0;
            break;
    }
}

/* Called for a virtual processor that may be running: nothing here may depend on owning it */
void
HvpDefaultCpuid(
    struct vcpu *vcpu,
    uint32_t Leaf,
    uint32_t Index,
    uint32_t Regs[4])
{
    /* FIXME: what a running guest has done to CR4 since its last exit to the owner or its last CPUID is not seen */
    uint64_t Cr4 = (uint64_t)ReadNoFence64(&vcpu->KnownCr4);

    if (HvpEnlightenedCpuid(vcpu, Leaf, Regs))
        return;
    if ((Leaf < 0x40000000 && Leaf > cpu_high) ||
        (Leaf >= 0x40000000 && Leaf < 0x80000000) ||
        (Leaf >= 0x80000000 && Leaf > cpu_exthigh))
    {
        Regs[0] = Regs[1] = Regs[2] = Regs[3] = 0;
        return;
    }

    cpuid_count(Leaf, Index, Regs);
    HvpHideStatelessFeatures(Leaf, Index, Regs);
    if (Leaf >= 0x80000000)
    {
        HvpExtendedCpuid(vcpu, Leaf, Regs);
        return;
    }

    switch (Leaf)
    {
        case 0:
        case 2:
        case 0x15:
        case 0x16:
            break;

        case 1:
            Regs[1] = (Regs[1] & 0x0000FFFF) | (vcpu->vm->ProcessorCount << 16) | (vcpu->ApicId << 24);
            Regs[2] &= ~(CPUID2_VMX | CPUID2_SMX | CPUID2_MON | CPUID2_EST | CPUID2_TM2 | CPUID2_PDCM |
                         CPUID2_DTES64 | CPUID2_DS_CPL | CPUID2_OSXSAVE | CPUID2_TSCDLT | CPUID2_SDBG);
            Regs[2] |= CPUID2_HV;
            if (vcpu->vm->LocalApic)
                Regs[2] |= CPUID2_X2APIC;
            else
                Regs[2] &= ~CPUID2_X2APIC;
            if (Cr4 & CR4_XSAVE)
                Regs[2] |= CPUID2_OSXSAVE;
            Regs[3] &= ~(CPUID_DS | CPUID_ACPI | CPUID_TM | CPUID_MCE | CPUID_MCA);
            if (vcpu->vm->ProcessorCount > 1)
                Regs[3] |= CPUID_HTT;
            break;

        case 4:
            if ((Regs[0] & 0x1F) != 0)
                Regs[0] = (Regs[0] & 0x3FFF) | HvpCacheSharing(vcpu->vm, Regs[0]) | ((vcpu->vm->ProcessorCount - 1) << 26);
            break;

        case 7:
            if (Index != 0)
            {
                Regs[0] &= Index == 1 ? 0x00000030 : 0;
                Regs[3] &= (Index == 2 && (cpu_stdext_feature3 & CPUID_STDEXT3_IBPB)) ? HV_CPUID_BHI_CTRL : 0;
                Regs[1] = Regs[2] = 0;
                break;
            }
            /* Subleaf 2 tells whether the guest can stop branch history from steering the kernel without clearing it in software */
            Regs[0] = ((HvpStdextSubleaf2 & HV_CPUID_BHI_CTRL) && (cpu_stdext_feature3 & CPUID_STDEXT3_IBPB)) ? 2 : 1;
            Regs[1] &= ~(CPUID_STDEXT_TSC_ADJUST | CPUID_STDEXT_SGX | CPUID_STDEXT_PQM | CPUID_STDEXT_PQE |
                         CPUID_STDEXT_PROCTRACE | CPUID_STDEXT_RTM | CPUID_STDEXT_HLE);
            /* UMIP, OSPKE, WAITPKG, shadow stacks, TME, LA57, KL, bus lock, ENQCMD, SGX_LC and PKS need support the engine lacks */
            Regs[2] &= ~(0x00000004 | 0x00000010 | 0x00000020 | 0x00000080 | 0x00002000 | 0x00010000 | 0x00800000 |
                         0x01000000 | 0x20000000 | 0x40000000 | 0x80000000);
            if ((Regs[2] & CPUID_STDEXT2_PKU) && (Cr4 & CR4_PKE))
                Regs[2] |= CPUID_STDEXT2_OSPKE;
            Regs[3] &= 0x00000010 | 0x00004000 | CPUID_STDEXT3_MD_CLEAR | CPUID_STDEXT3_ARCH_CAP | CPUID_STDEXT3_IBPB |
                       CPUID_STDEXT3_STIBP | CPUID_STDEXT3_SSBD | 0x00000004 | 0x00000008 | 0x00000100;
            break;

        case 0xB:
        case 0x1F:
            Regs[0] = Index == 0 ? 0 : Index == 1 ? 7 : 0;
            Regs[1] = Index == 0 ? 1 : Index == 1 ? vcpu->vm->ProcessorCount : 0;
            Regs[2] = Index | (Index == 0 ? 0x100 : Index == 1 ? 0x200 : 0);
            Regs[3] = vcpu->ApicId;
            break;

        case 0xD:
            if (Index == 0)
            {
                Regs[0] = (uint32_t)vmm_get_host_xcr0();
                Regs[3] = (uint32_t)(vmm_get_host_xcr0() >> 32);
                Regs[1] = HvpXsaveAreaSize(vcpu->guest_xcr0, FALSE);
            }
            else if (Index == 1)
            {
                /* XSAVEOPT, XSAVEC and XGETBV with ECX 1; no supervisor states and no XFD */
                Regs[0] &= 7;
                Regs[1] = (Regs[0] & 2) ? HvpXsaveAreaSize(vcpu->guest_xcr0, TRUE) : 0;
                Regs[2] = Regs[3] = 0;
            }
            else if (Index >= 63 || (vmm_get_host_xcr0() & (1ULL << Index)) == 0)
            {
                Regs[0] = Regs[1] = Regs[2] = Regs[3] = 0;
            }
            break;

        /* As with the extended leaves, one that is not listed says nothing */
        default:
            Regs[0] = Regs[1] = Regs[2] = Regs[3] = 0;
            break;
    }
}

void
vcpu_emulate_cpuid(
    struct vcpu *vcpu,
    uint64_t *rax,
    uint64_t *rbx,
    uint64_t *rcx,
    uint64_t *rdx)
{
    uint32_t Leaf = (uint32_t)*rax, Index = (uint32_t)*rcx, Regs[4];
    struct vm *vm = vcpu->vm;
    ULONG Entry, Part;

    HvpNoteCr4(vcpu);
    HvpDefaultCpuid(vcpu, Leaf, Index, Regs);
    for (Entry = 0; Entry < vm->CpuidResultCount; Entry++)
    {
        PHV_CPUID_RESULT Result = &vm->CpuidResults[Entry];

        if (Result->Function != Leaf)
            continue;
        for (Part = 0; Part < 4; Part++)
            Regs[Part] = (Regs[Part] & ~Result->Mask[Part]) | (Result->Registers[Part] & Result->Mask[Part]);
        break;
    }
    *rax = Regs[0];
    *rbx = Regs[1];
    *rcx = Regs[2];
    *rdx = Regs[3];
}
