/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Running virtual processors for the Windows Hypervisor Platform interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef int BOOL;
#include <winhvplatformdefs.h>

NTSTATUS HvpStartEngine(void);
NTSTATUS HvpCreateVm(struct vm *vm);
void HvpDestroyVm(struct vm *vm);
NTSTATUS HvpCreateVp(struct vm *vm, ULONG Index);
void HvpSuspendTime(struct vm *vm);
void HvpResumeTime(struct vm *vm);
NTSTATUS HvpResetVp(struct vcpu *vcpu);
void HvpDeleteVp(struct vm *vm, ULONG Index);
NTSTATUS HvpRetireVp(struct vcpu *vcpu);
NTSTATUS HvpRunVp(struct vcpu *vcpu, WHV_RUN_VP_EXIT_CONTEXT *Exit);
NTSTATUS HvpGetRegister(struct vcpu *vcpu, WHV_REGISTER_NAME Name, WHV_REGISTER_VALUE *Value);
NTSTATUS HvpSetRegister(struct vcpu *vcpu, WHV_REGISTER_NAME Name, const WHV_REGISTER_VALUE *Value);
NTSTATUS HvpRequestInterrupt(struct vm *vm, const WHV_INTERRUPT_CONTROL *Interrupt);
struct _HV_PCI_REQUEST;
NTSTATUS HvpPciControl(struct vm *vm, ULONG ControlCode, struct _HV_PCI_REQUEST *Request);
NTSTATUS HvpTranslateGva(struct vcpu *vcpu, ULONG64 Gva, ULONG Flags, WHV_TRANSLATE_GVA_RESULT *Result, ULONG64 *Gpa);
ULONG HvpXsaveSize(void);
BOOLEAN HvpEnlightenedCpuid(struct vcpu *vcpu, uint32_t Leaf, uint32_t Regs[4]);
BOOLEAN HvpEnlightenedMsr(struct vcpu *vcpu, ULONG Msr, BOOLEAN Write, ULONG64 Value);
BOOLEAN HvpEnlightenedCall(struct vcpu *vcpu);
void HvpStartReferenceTime(struct vm *vm);
NTSTATUS HvpGetState(struct vcpu *vcpu, WHV_VIRTUAL_PROCESSOR_STATE_TYPE Type, PVOID Buffer, ULONG Length, PULONG Written);
NTSTATUS HvpSetState2(struct vcpu *vcpu, WHV_VIRTUAL_PROCESSOR_STATE_TYPE Type, const VOID *Buffer, ULONG Length);
BOOLEAN HvpClaimVp(struct vcpu *vcpu);
void HvpReleaseVp(struct vcpu *vcpu);
void HvpNoteCr4(struct vcpu *vcpu);
void HvpDefaultCpuid(struct vcpu *vcpu, uint32_t Leaf, uint32_t Index, uint32_t Regs[4]);
