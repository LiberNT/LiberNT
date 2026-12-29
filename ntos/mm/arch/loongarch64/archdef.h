/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 page table geometry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "bootmap.h"

#define MI_ARCH_SOFT_RESERVED_BITS 2
#define MI_ARCH_NAME          "loongarch64"
#define MI_ARCH_PAGING_LEVELS 4
#define MI_ARCH_VA_BITS       MI_LA_VA_BITS
#define MI_ARCH_PA_BITS       48
#define MI_ARCH_PTE_BYTES     8
#define MI_ARCH_PAGE_SHIFT    PAGE_SHIFT
#define MI_ARCH_LARGE_LEVEL   1
#define MI_ARCH_L0_SHIFT      MI_LA_LEVEL_SHIFT(0)
#define MI_ARCH_L0_BITS       MI_LA_TABLE_BITS
#define MI_ARCH_L1_SHIFT      MI_LA_LEVEL_SHIFT(1)
#define MI_ARCH_L1_BITS       MI_LA_TABLE_BITS
#define MI_ARCH_L2_SHIFT      MI_LA_LEVEL_SHIFT(2)
#define MI_ARCH_L2_BITS       MI_LA_TABLE_BITS
#define MI_ARCH_L3_SHIFT      MI_LA_LEVEL_SHIFT(3)
#define MI_ARCH_L3_BITS       MI_LA_TABLE_BITS
#define MI_ARCH_L4_SHIFT      0
#define MI_ARCH_L4_BITS       0

VOID MiLaConfigurePageSizes(ULONG64 PageSizes);
