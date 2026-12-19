#pragma once

#include "archdef.h"

#define MI_ARM_DIRECT_BASE        ARM_LOADER_KSEG0_BASE
#define MI_ARM_DIRECT_PAGES       (ARM_LOADER_KSEG0_SIZE >> PAGE_SHIFT)
#define MI_ARM_SYSTEM_PTE_BYTES   (256ULL << 20)
#define MI_ARM_SESSION_TOP_ENTRIES 32
#define MI_ARM_ROOT_ENTRIES       (1u << MI_ARCH_L1_BITS)
#define MI_ARM_ROOT_KERNEL_INDEX  (MI_ARM_ROOT_ENTRIES / 2)
#define MI_ARM_ROOT_WORDS         (MI_ARM_ROOT_ENTRIES * MI_ARCH_L1_SLOT_PTES)
#define MI_ARM_ROOT_FRAME_MASK    0xFFFFC000u

/* Small page (ARM ARM B3.5.1) with SCTLR.TRE and SCTLR.AFE set: TEX[2:1] belong to software, AP[0] is the access flag. */
#define MI_ARM_PTE_XN             (1u << 0)
#define MI_ARM_PTE_SMALL          (1u << 1)
#define MI_ARM_PTE_B              (1u << 2)
#define MI_ARM_PTE_C              (1u << 3)
#define MI_ARM_PTE_AF             (1u << 4)
#define MI_ARM_PTE_USER           (1u << 5)
#define MI_ARM_PTE_TEX0           (1u << 6)
#define MI_ARM_PTE_SW_WRITE       (1u << 7)
#define MI_ARM_PTE_SW_COPY        (1u << 8)
#define MI_ARM_PTE_READONLY       (1u << 9)
#define MI_ARM_PTE_S              (1u << 10)
#define MI_ARM_PTE_NG             (1u << 11)
#define MI_ARM_PTE_FRAME          0xFFFFF000u
#define MI_ARM_PTE_TYPE_MASK      (MI_ARM_PTE_TEX0 | MI_ARM_PTE_C | MI_ARM_PTE_B)

/* Memory type indexes TEX[0]:C:B, as ARM_LOADER_PRRR and ARM_LOADER_NMRR define them. */
#define MI_ARM_TYPE_NORMAL        0u
#define MI_ARM_TYPE_DEVICE        MI_ARM_PTE_B
#define MI_ARM_TYPE_NOCACHE       MI_ARM_PTE_C
#define MI_ARM_TYPE_WRITECOMBINE  (MI_ARM_PTE_C | MI_ARM_PTE_B)

/* First-level page table descriptor (ARM ARM B3.5.1), domain 0. */
#define MI_ARM_PDE_TYPE_MASK      0x3u
#define MI_ARM_PDE_TABLE          0x1u
#define MI_ARM_PDE_BASE           0xFFFFFC00u
#define MI_ARM_L2_TABLE_BYTES     0x400u

extern ULONG MiArmDirectFirstFrame;

VOID MiArmSetDirectFirstFrame(_In_ ULONG Frame);
