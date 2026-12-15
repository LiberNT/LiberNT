/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeping a VMCS loaded on the processor it last ran on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hvcompat.h"
#include "vmx_cpufunc.h"
#include "vmcs.h"
#include "vmx.h"

enum
{
    HvVmFailInvalid = VM_FAIL_INVALID,
    HvVmFailValid = VM_FAIL_VALID,
    HvGuestVmexit = VMX_GUEST_VMEXIT,
    HvVmresumeError = VMX_VMRESUME_ERROR,
    HvVmlaunchError = VMX_VMLAUNCH_ERROR
};

#undef VM_FAIL_INVALID
#undef VM_FAIL_VALID
#undef VMX_GUEST_VMEXIT
#undef VMX_VMRESUME_ERROR
#undef VMX_VMLAUNCH_ERROR
#include "vmx_assym.h"

C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_rdi) == VMXCTX_GUEST_RDI);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_rsi) == VMXCTX_GUEST_RSI);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_rdx) == VMXCTX_GUEST_RDX);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_rcx) == VMXCTX_GUEST_RCX);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_r8) == VMXCTX_GUEST_R8);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_r9) == VMXCTX_GUEST_R9);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_rax) == VMXCTX_GUEST_RAX);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_rbx) == VMXCTX_GUEST_RBX);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_rbp) == VMXCTX_GUEST_RBP);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_r10) == VMXCTX_GUEST_R10);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_r11) == VMXCTX_GUEST_R11);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_r12) == VMXCTX_GUEST_R12);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_r13) == VMXCTX_GUEST_R13);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_r14) == VMXCTX_GUEST_R14);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_r15) == VMXCTX_GUEST_R15);
C_ASSERT(FIELD_OFFSET(struct vmxctx, guest_cr2) == VMXCTX_GUEST_CR2);
C_ASSERT(FIELD_OFFSET(struct vmxctx, host_r15) == VMXCTX_HOST_R15);
C_ASSERT(FIELD_OFFSET(struct vmxctx, host_r14) == VMXCTX_HOST_R14);
C_ASSERT(FIELD_OFFSET(struct vmxctx, host_r13) == VMXCTX_HOST_R13);
C_ASSERT(FIELD_OFFSET(struct vmxctx, host_r12) == VMXCTX_HOST_R12);
C_ASSERT(FIELD_OFFSET(struct vmxctx, host_rbp) == VMXCTX_HOST_RBP);
C_ASSERT(FIELD_OFFSET(struct vmxctx, host_rsp) == VMXCTX_HOST_RSP);
C_ASSERT(FIELD_OFFSET(struct vmxctx, host_rbx) == VMXCTX_HOST_RBX);
C_ASSERT(FIELD_OFFSET(struct vmxctx, inst_fail_status) == VMXCTX_INST_FAIL_STATUS);
C_ASSERT(HvVmFailInvalid == VM_FAIL_INVALID && HvVmFailValid == VM_FAIL_VALID);
C_ASSERT(HvGuestVmexit == VMX_GUEST_VMEXIT);
C_ASSERT(HvVmresumeError == VMX_VMRESUME_ERROR && HvVmlaunchError == VMX_VMLAUNCH_ERROR);
C_ASSERT(KERNEL_CS == KGDT64_R0_CODE && KERNEL_SS == KGDT64_R0_DATA);

static struct vmcs *HvpCurrentVmcs[KE_MAXIMUM_PROCESSORS];

typedef struct _HV_VMCS_EVICTION
{
    struct vmcs *Vmcs;
    int Processor;
} HV_VMCS_EVICTION;

static
ULONG_PTR
NTAPI
HvpVmcsEvictWorker(
    _In_ ULONG_PTR Argument)
{
    HV_VMCS_EVICTION *Eviction = (HV_VMCS_EVICTION *)Argument;
    int Processor = curcpu;

    if (Processor == Eviction->Processor)
    {
        if (vmclear(Eviction->Vmcs) != 0)
            panic("vmclear");
        if (HvpCurrentVmcs[Processor] == Eviction->Vmcs)
            HvpCurrentVmcs[Processor] = NULL;
    }
    return 0;
}

/* The caller owns the virtual processor, so nothing loads its VMCS meanwhile */
void
HvpVmcsEvict(
    struct vmcs *vmcs)
{
    struct hv_vmcs_state *State = hv_vmcs_state(vmcs);
    HV_VMCS_EVICTION Eviction = { vmcs, State->cpu };

    if (State->cpu == NOCPU)
        return;
    KeIpiGenericCall(HvpVmcsEvictWorker, (ULONG_PTR)&Eviction);
    State->cpu = NOCPU;
    State->launched = 0;
}

void
HvpVmcsLoad(
    struct vmcs *vmcs)
{
    struct hv_vmcs_state *State = hv_vmcs_state(vmcs);
    int Processor = curcpu;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    if (State->cpu != Processor)
    {
        HvpVmcsEvict(vmcs);
        ASSERT(HvpCurrentVmcs[Processor] != vmcs);
        State->cpu = Processor;
    }
    if (HvpCurrentVmcs[Processor] != vmcs)
    {
        if (vmptrld(vmcs) != 0)
            panic("vmptrld");
        HvpCurrentVmcs[Processor] = vmcs;
    }
}
