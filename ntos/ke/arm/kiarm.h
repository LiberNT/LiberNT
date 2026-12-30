/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ARMv7 frame offsets shared by the assembly and C code
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define KI_VFP_FPSCR        0x004
#define KI_VFP_D            0x010
#define KI_VFP_SIZE         0x110

#define KI_EF_R4            0x014
#define KI_EF_R11           0x030
#define KI_EF_RETURN        0x034
#define KI_EF_SIZE          0x038

#define KI_TF_FAULT_STATUS  0x004
#define KI_TF_FAULT_ADDRESS 0x008
#define KI_TF_FLAGS         0x010
#define KI_TF_PREVIOUS_MODE 0x013
#define KI_TF_VFP_STATE     0x014
#define KI_TF_R0            0x060
#define KI_TF_R2            0x068
#define KI_TF_R12           0x070
#define KI_TF_SP            0x074
#define KI_TF_LR            0x078
#define KI_TF_R11           0x07C
#define KI_TF_PC            0x080
#define KI_TF_CPSR          0x084
#define KI_TF_SIZE          0x088

#define KI_REC_EF           KI_VFP_SIZE
#define KI_REC_TF           (KI_VFP_SIZE + KI_EF_SIZE)
#define KI_REC_SIZE         (KI_REC_TF + KI_TF_SIZE)

#define KI_PCR_CURRENT_PRCB 0x010
#define KI_PRCB_PANIC_STACK 0xFF0

#define KI_BUGCHECK_UNEXPECTED_KERNEL_MODE_TRAP 0x7F
#define KI_EXCEPTION_DOUBLE_FAULT 8

#define KI_VECTOR_UNDEFINED 1
#define KI_VECTOR_SVC       2
#define KI_VECTOR_PABORT    3
#define KI_VECTOR_DABORT    4
#define KI_VECTOR_IRQ       6
#define KI_VECTOR_FIQ       7

/* Secondary processor startup block (KI_ARM_STARTUP_BLOCK), read by the PSCI entry with the MMU off. */
#define KI_SB_TEMPORARY_TTBR0     0x000
#define KI_SB_SYSTEM_TTBR0        0x004
#define KI_SB_PRRR                0x008
#define KI_SB_NMRR                0x00C
#define KI_SB_DACR                0x010
#define KI_SB_TTBCR               0x014
#define KI_SB_SCTLR               0x018
#define KI_SB_SELF                0x01C
#define KI_SB_CONTINUATION        0x020
#define KI_SB_PCR                 0x024
#define KI_SB_KERNEL_STACK        0x028

#define KI_ARM_SPIN_SLOT_MASK     0x7

/* Firmware call record (KI_ARM_FIRMWARE_CALL) the protected firmware thunk reads and writes. */
#define KI_FC_STACK               0x000
#define KI_FC_FUNCTION            0x004
#define KI_FC_ARGUMENTS           0x008
#define KI_FC_RESULT              0x01C

/* Switch frame: d8-d15, pad, r4-r11, lr. */
#define KI_SWITCH_FRAME_SIZE (8 * 8 + 4 + 9 * 4)
