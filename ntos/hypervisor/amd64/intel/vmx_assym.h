/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Structure offsets for the VMX entry code, checked in hvvmcs.c
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define VMXCTX_GUEST_RDI 0
#define VMXCTX_GUEST_RSI 8
#define VMXCTX_GUEST_RDX 16
#define VMXCTX_GUEST_RCX 24
#define VMXCTX_GUEST_R8 32
#define VMXCTX_GUEST_R9 40
#define VMXCTX_GUEST_RAX 48
#define VMXCTX_GUEST_RBX 56
#define VMXCTX_GUEST_RBP 64
#define VMXCTX_GUEST_R10 72
#define VMXCTX_GUEST_R11 80
#define VMXCTX_GUEST_R12 88
#define VMXCTX_GUEST_R13 96
#define VMXCTX_GUEST_R14 104
#define VMXCTX_GUEST_R15 112
#define VMXCTX_GUEST_CR2 120
#define VMXCTX_HOST_R15 168
#define VMXCTX_HOST_R14 176
#define VMXCTX_HOST_R13 184
#define VMXCTX_HOST_R12 192
#define VMXCTX_HOST_RBP 200
#define VMXCTX_HOST_RSP 208
#define VMXCTX_HOST_RBX 216
#define VMXCTX_INST_FAIL_STATUS 284

#define VM_FAIL_INVALID 1
#define VM_FAIL_VALID 2
#define VMX_GUEST_VMEXIT 0
#define VMX_VMRESUME_ERROR 1
#define VMX_VMLAUNCH_ERROR 2
#define KERNEL_SS 0x18
#define KERNEL_CS 0x10
