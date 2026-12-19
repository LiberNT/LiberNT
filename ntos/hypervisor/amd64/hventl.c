/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Guest interface of the Hypervisor Top Level Functional Specification
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hvcompat.h"
#include "hvrun.h"
#include "hvops.h"
#include "vlapic.h"
#include "x86.h"

#define HV_MSR_GUEST_OS_ID 0x40000000
#define HV_MSR_HYPERCALL 0x40000001
#define HV_MSR_VP_INDEX 0x40000002
#define HV_MSR_VP_RUNTIME 0x40000010
#define HV_MSR_TIME_REF_COUNT 0x40000020
#define HV_MSR_REFERENCE_TSC 0x40000021
#define HV_MSR_TSC_FREQUENCY 0x40000022
#define HV_MSR_APIC_FREQUENCY 0x40000023

/* CPUID leaf 40000003h, EAX */
#define HV_ACCESS_VP_RUNTIME 0x0001
#define HV_ACCESS_TIME_REF_COUNT 0x0002
#define HV_ACCESS_HYPERCALL 0x0020
#define HV_ACCESS_VP_INDEX 0x0040
#define HV_ACCESS_REFERENCE_TSC 0x0200
#define HV_ACCESS_FREQUENCY 0x0800
#define HV_FEATURE_FREQUENCY_MSRS 0x0100

#define HV_RECOMMEND_RELAXED_TIMING 0x0020

#define HV_STATUS_INVALID_HYPERCALL_CODE 2

typedef struct _HV_REFERENCE_TSC
{
    ULONG Sequence;
    ULONG Reserved;
    ULONG64 Scale;
    LONG64 Offset;
} HV_REFERENCE_TSC, *PHV_REFERENCE_TSC;

BOOLEAN
HvpEnlightenedCpuid(
    struct vcpu *vcpu,
    uint32_t Leaf,
    uint32_t Regs[4])
{
    struct vm *vm = vcpu->vm;

    if (!vm->Enlightened || Leaf < 0x40000000 || Leaf > 0x40000006)
        return FALSE;

    Regs[0] = Regs[1] = Regs[2] = Regs[3] = 0;
    switch (Leaf)
    {
        case 0x40000000:
            Regs[0] = 0x40000006;
            Regs[1] = 0x7263694D;
            Regs[2] = 0x666F736F;
            Regs[3] = 0x76482074;
            break;

        case 0x40000001:
            Regs[0] = 0x31237648;
            break;

        case 0x40000002:
            Regs[0] = 26100;
            Regs[1] = 10 << 16;
            break;

        case 0x40000003:
            Regs[0] = HV_ACCESS_VP_RUNTIME | HV_ACCESS_TIME_REF_COUNT | HV_ACCESS_HYPERCALL |
                      HV_ACCESS_VP_INDEX | HV_ACCESS_REFERENCE_TSC | HV_ACCESS_FREQUENCY;
            Regs[3] = HV_FEATURE_FREQUENCY_MSRS;
            break;

        case 0x40000004:
            Regs[0] = HV_RECOMMEND_RELAXED_TIMING;
            Regs[1] = MAXULONG;
            break;

        case 0x40000005:
            Regs[0] = HV_MAXIMUM_VPS;
            Regs[1] = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
            break;

        default:
            break;
    }
    return TRUE;
}

static
ULONG64
HvpReferenceTime(
    _In_ struct vcpu *vcpu)
{
    struct vm *vm = vcpu->vm;
    ULONG64 Tsc = __rdtsc() + vcpu->tsc_offset, High;

    High = __umulh(Tsc, vm->ReferenceScale);
    return High + vm->ReferenceOffset;
}

static
BOOLEAN
HvpWriteGuestPage(
    _In_ struct vcpu *vcpu,
    _In_ ULONG64 Page,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    PVOID Cookie, Target = vm_gpa_hold(vcpu, Page, PAGE_SIZE, VM_PROT_RW, &Cookie);

    if (Target == NULL)
        return FALSE;
    memset(Target, 0, PAGE_SIZE);
    memcpy(Target, Data, Length);
    vm_gpa_release(Cookie);
    return TRUE;
}

static
void
HvpFinishMsr(
    _In_ struct vcpu *vcpu,
    _In_ BOOLEAN Write,
    _In_ ULONG64 Value)
{
    if (!Write)
    {
        vm_set_register(vcpu, VM_REG_GUEST_RAX, (ULONG)Value);
        vm_set_register(vcpu, VM_REG_GUEST_RDX, Value >> 32);
    }
    vcpu->nextrip += 2;
}

/* Returns FALSE when the MSR is not one of the specification's, or not one offered to this guest */
BOOLEAN
HvpEnlightenedMsr(
    struct vcpu *vcpu,
    ULONG Msr,
    BOOLEAN Write,
    ULONG64 Value)
{
    /* vmcall; ret */
    static const UCHAR HypercallPage[] = { 0x0F, 0x01, 0xC1, 0xC3 };
    /* vmmcall; ret */
    static const UCHAR HypercallPageAmd[] = { 0x0F, 0x01, 0xD9, 0xC3 };
    struct vm *vm = vcpu->vm;

    if (!vm->Enlightened || Msr < 0x40000000 || Msr > 0x40000023)
        return FALSE;

    switch (Msr)
    {
        case HV_MSR_GUEST_OS_ID:
            if (Write)
            {
                vm->GuestOsId = Value;
                if (Value == 0)
                    vm->HypercallMsr &= ~1ULL;
            }
            Value = vm->GuestOsId;
            break;

        case HV_MSR_HYPERCALL:
            if (Write && (Value & 1) != 0 && vm->GuestOsId != 0)
            {
                if (!HvpWriteGuestPage(vcpu,
                                       Value & ~(ULONG64)PAGE_MASK,
                                       vmm_is_intel() ? HypercallPage : HypercallPageAmd,
                                       sizeof(HypercallPage)))
                {
                    vm_inject_gp(vcpu);
                    return TRUE;
                }
            }
            if (Write)
                vm->HypercallMsr = vm->GuestOsId != 0 ? Value : Value & ~1ULL;
            Value = vm->HypercallMsr;
            break;

        case HV_MSR_REFERENCE_TSC:
            if (Write && (Value & 1) != 0)
            {
                HV_REFERENCE_TSC Reference = { 1, 0, vm->ReferenceScale, vm->ReferenceOffset };

                if (!HvpWriteGuestPage(vcpu, Value & ~(ULONG64)PAGE_MASK, &Reference, sizeof(Reference)))
                {
                    vm_inject_gp(vcpu);
                    return TRUE;
                }
            }
            if (Write)
                vm->ReferenceTscMsr = Value;
            Value = vm->ReferenceTscMsr;
            break;

        case HV_MSR_VP_INDEX:
        case HV_MSR_VP_RUNTIME:
        case HV_MSR_TIME_REF_COUNT:
        case HV_MSR_TSC_FREQUENCY:
        case HV_MSR_APIC_FREQUENCY:
            if (Write)
            {
                vm_inject_gp(vcpu);
                return TRUE;
            }
            Value = Msr == HV_MSR_VP_INDEX ? (ULONG64)vcpu->vcpuid :
                    Msr == HV_MSR_TSC_FREQUENCY ? tsc_freq :
                    Msr == HV_MSR_APIC_FREQUENCY ? HV_APIC_TIMER_FREQUENCY :
                    Msr == HV_MSR_VP_RUNTIME ? __umulh(vcpu->RunCycles, vm->ReferenceScale) :
                    HvpReferenceTime(vcpu);
            break;

        default:
            return FALSE;
    }

    HvpFinishMsr(vcpu, Write, Value);
    return TRUE;
}

/* TODO: no hypercall is implemented; a guest learns that from the status */
BOOLEAN
HvpEnlightenedCall(
    struct vcpu *vcpu)
{
    if (!vcpu->vm->Enlightened || (vcpu->vm->HypercallMsr & 1) == 0)
        return FALSE;
    vm_set_register(vcpu, VM_REG_GUEST_RAX, HV_STATUS_INVALID_HYPERCALL_CODE);
    vcpu->nextrip += 3;
    return TRUE;
}

void
HvpStartReferenceTime(
    struct vm *vm)
{
    /* Hundreds of nanoseconds in 64.64 fixed point for one tick of the time stamp counter */
    vm->ReferenceScale = HvpDivide128(10000000, 0, tsc_freq);
    vm->ReferenceOffset = 0;
}
