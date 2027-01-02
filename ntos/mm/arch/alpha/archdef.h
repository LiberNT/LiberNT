/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once

#define MI_ARCH_ID_VALUE 7 /* Historical PROCESSOR_ARCHITECTURE_ALPHA64. */
#define MI_ARCH_NAME "alpha-osf43"
#define MI_ARCH_PAGE_SHIFT 13
#define MI_ARCH_PTE_BYTES 8
#define MI_ARCH_PAGING_LEVELS 3
#define MI_ARCH_VA_BITS 43
#define MI_ARCH_PA_BITS 41
#define MI_ARCH_LARGE_LEVEL 1
#define MI_ARCH_L0_SHIFT 13
#define MI_ARCH_L0_BITS 10
#define MI_ARCH_L1_SHIFT 23
#define MI_ARCH_L1_BITS 10
#define MI_ARCH_L2_SHIFT 33
#define MI_ARCH_L2_BITS 10
#define MI_ARCH_L3_SHIFT 0
#define MI_ARCH_L3_BITS 0
#define MI_ARCH_L4_SHIFT 0
#define MI_ARCH_L4_BITS 0

#if PAGE_SHIFT != MI_ARCH_PAGE_SHIFT
#error Alpha OSF backend requires 8 KiB architecture pages
#endif
