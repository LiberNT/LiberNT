/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/arch/arm/archdef.h
 * PURPOSE:     ARMv7 short-descriptor memory manager architecture definitions
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#define MI_ARCH_ID_VALUE        0x00000007
#define MI_ARCH_NAME            "arm"
#define MI_ARCH_PAGING_LEVELS   2
#define MI_ARCH_VA_BITS         32
#define MI_ARCH_PA_BITS         32
#define MI_ARCH_PTE_BYTES       4
#define MI_ARCH_PAGE_SHIFT      12
#define MI_ARCH_LARGE_LEVEL     1

/* A fault entry needs bits 1:0 clear (ARM ARM B3.5.1): software entries keep them zero. */
#define MI_ARCH_SOFT_RESERVED_BITS 2

/* A leaf page holds four 1 KB second-level tables; a root slot is the four first-level entries that point at them. */
#define MI_ARCH_L0_SHIFT       12
#define MI_ARCH_L0_BITS        10
#define MI_ARCH_L1_SHIFT       22
#define MI_ARCH_L1_BITS        10
#define MI_ARCH_L1_SLOT_PTES   4
#define MI_ARCH_L2_SHIFT       0
#define MI_ARCH_L2_BITS        0
#define MI_ARCH_L3_SHIFT       0
#define MI_ARCH_L3_BITS        0
#define MI_ARCH_L4_SHIFT       0
#define MI_ARCH_L4_BITS        0
