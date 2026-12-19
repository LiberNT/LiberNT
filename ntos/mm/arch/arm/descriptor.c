/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/arch/arm/descriptor.c
 * PURPOSE:     ARMv7 short-descriptor memory manager architecture descriptor
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/include/mienv.h>
#include "hardware.h"
#include <mm/include/miarchcheck.h>

ULONG MiArmDirectFirstFrame;

static MI_ARCH_DESCRIPTOR MiArchDescriptor =
{
    MI_ARCH_ID_VALUE,
    MI_ARCH_NAME,
    MI_ARCH_PAGING_LEVELS,
    MI_ARCH_VA_BITS,
    MI_ARCH_PA_BITS,
    MI_ARCH_PTE_BYTES,
    PAGE_SIZE,
    MI_ARCH_PAGE_SHIFT,
    (4ULL * 1024 * 1024),
    MI_ARCH_LARGE_LEVEL,
    {
        { MI_ARCH_L0_SHIFT, MI_ARCH_L0_BITS, (1ULL << MI_ARCH_L0_BITS) - 1, 1ULL << MI_ARCH_L0_BITS, 1 },
        { MI_ARCH_L1_SHIFT, MI_ARCH_L1_BITS, (1ULL << MI_ARCH_L1_BITS) - 1, 1ULL << MI_ARCH_L1_BITS,
          MI_ARCH_L1_SLOT_PTES },
        { MI_ARCH_L2_SHIFT, MI_ARCH_L2_BITS, (1ULL << MI_ARCH_L2_BITS) - 1, 1ULL << MI_ARCH_L2_BITS, 1 },
        { MI_ARCH_L3_SHIFT, MI_ARCH_L3_BITS, (1ULL << MI_ARCH_L3_BITS) - 1, 1ULL << MI_ARCH_L3_BITS, 1 },
        { MI_ARCH_L4_SHIFT, MI_ARCH_L4_BITS, (1ULL << MI_ARCH_L4_BITS) - 1, 1ULL << MI_ARCH_L4_BITS, 1 },
    },
    0x0000000000010000ULL,
    0x000000007FFEFFFFULL,
    0x0000000080000000ULL,
    0x00000000FFFFFFFFULL,
    FALSE,
    FALSE,
    FALSE,
    TRUE,
    TRUE,
    TRUE,
    TRUE,
    TRUE,
    TRUE,
    FALSE,
    NULL,
    0,
    0x00000000C0000000ULL,
    TRUE,
    FALSE,
    MI_ARM_DIRECT_PAGES,
    FALSE,
    MI_ARM_SESSION_TOP_ENTRIES,
    0,
    MI_ARM_SYSTEM_PTE_BYTES
};

VOID
MiArmSetDirectFirstFrame(
    _In_ ULONG Frame)
{
    MI_ASSERT(MiArmDirectFirstFrame == 0);
    MI_ASSERT(Frame <= MAXULONG - MI_ARM_DIRECT_PAGES);
    MiArmDirectFirstFrame = Frame;
    MiArchDescriptor.DirectFrameCount = (ULONG64)Frame + MI_ARM_DIRECT_PAGES;
}

const MI_ARCH_DESCRIPTOR *
MiArchDescribe(VOID)
{
    return &MiArchDescriptor;
}
