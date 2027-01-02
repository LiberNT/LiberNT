/*
 * PROJECT:     LiberNT Alpha64 Native 64-bit NTVDM (subsystems/mvdm/ntvdm64)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Unified XMS 3.0 (lifted from XMMx86: coalescing EMB allocator,
 *              ref-counted A20, HMA, UMB, SMC-safe g_xfer) + DPMI 0.9 host
 *              (INT 2Fh AX=1687h, BOP 0x53 mode switch, INT 31h LDT & linear mem).
 */

#ifndef _NTVDM64_DPMI_XMS_H_
#define _NTVDM64_DPMI_XMS_H_

#pragma once

#include <windef.h>
#include <x86jit.h>

/* Unified extended-memory pool inside 32 MB SAS64: 0x110000 .. 0x1FFFFFF (30.9 MB) */
#define NTVDM64_EXT_POOL_BASE_KB   1088U   /* 0x110000 / 1024 (above HMA) */
#define NTVDM64_EXT_POOL_END_KB    32768U  /* 32 MB */
#define NTVDM64_XMS_MAX_HANDLES    128U
#define NTVDM64_DPMI_MAX_LDT       512U
#define NTVDM64_DPMI_MAX_BLOCKS    128U

/* Reserved ROM stub offsets in F000:xxxx */
#define NTVDM64_DPMI_SWITCH_OFF    0x0700  /* F000:0700: C4 C4 53 CB (BOP 0x53; RETF) */

typedef struct _VDM_EMB_HANDLE
{
    UCHAR Used;
    UCHAR LockCount;
    ULONG BaseKb;
    ULONG SizeKb;
} VDM_EMB_HANDLE;

typedef struct _VDM_EXT_EXTENT
{
    ULONG BaseKb;
    ULONG SizeKb;
} VDM_EXT_EXTENT;

typedef struct _VDM_LDT_ENTRY
{
    BOOLEAN Used;
    ULONG   Base;
    ULONG   Limit;
    UCHAR   Access;   /* P, DPL, S, Type */
    UCHAR   Flags;    /* G, D/B (bit 6 = 32-bit!), L, AVL */
    USHORT  RmSegTag; /* Cached real-mode segment for 0002h dedup (from fabiXMM dpmi.rs) */
} VDM_LDT_ENTRY;

typedef struct _VDM_DPMI_BLOCK
{
    BOOLEAN Used;
    ULONG   BaseKb;
    ULONG   SizeKb;
} VDM_DPMI_BLOCK;

typedef struct _VDM_DPMI_XMS_STATE
{
    /* XMMx86-derived unified extended-memory extent free list */
    VDM_EXT_EXTENT FreeList[NTVDM64_XMS_MAX_HANDLES + NTVDM64_DPMI_MAX_BLOCKS + 2];
    INT            FreeCount;

    /* XMS 3.0 state (lifted from XMMx86 xms_a20.c / xms_emb.c / xms_hma.c) */
    VDM_EMB_HANDLE EmbHandles[NTVDM64_XMS_MAX_HANDLES];
    ULONG          A20LocalCount;
    BOOLEAN        A20Global;
    BOOLEAN        HmaAllocated;
    BOOLEAN        UmbAllocated; /* 96 KB UMA block at 0xC800..0xDFFF */

    /* DPMI 0.90 state (parity with fabiXMM pm/crates/mem-core/src/dpmi.rs) */
    BOOLEAN        PmActive;
    BOOLEAN        PmIs32;
    BOOLEAN        VirtualIf;
    VDM_LDT_ENTRY  Ldt[NTVDM64_DPMI_MAX_LDT];
    VDM_DPMI_BLOCK DpmiBlocks[NTVDM64_DPMI_MAX_BLOCKS];
    ULONG          PmIntOff[256];
    USHORT         PmIntSel[256];
    ULONG          PmExcOff[32];
    USHORT         PmExcSel[32];
} VDM_DPMI_XMS_STATE, *PVDM_DPMI_XMS_STATE;

VOID VdmDpmiXmsInit(PVDM_DPMI_XMS_STATE State, PX86JIT_ENGINE Engine);
VOID VdmHandleXmsCall(PVDM_DPMI_XMS_STATE State, PX86JIT_ENGINE Engine);
BOOL VdmHandleInt2FhDpmiXms(PVDM_DPMI_XMS_STATE State, PX86JIT_ENGINE Engine);
VOID VdmHandleDpmiModeSwitch(PVDM_DPMI_XMS_STATE State, PX86JIT_ENGINE Engine);
VOID VdmHandleInt31h(PVDM_DPMI_XMS_STATE State, PX86JIT_ENGINE Engine,
                     VOID (*OnSimRealInt)(PX86JIT_ENGINE, UCHAR));
VOID VdmDpmiPmIret16(PVDM_DPMI_XMS_STATE State, PX86JIT_ENGINE Engine);

#endif /* _NTVDM64_DPMI_XMS_H_ */
