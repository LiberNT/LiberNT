/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/include/mm.h
 * PURPOSE:     Shared memory manager definitions and interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <mm/include/mienv.h>
#include <mm/include/mipfndb.h>
#include <mm/include/mivad.h>
#include <mm/include/miasync.h>

/* Session space is SessionTopLevelEntries entries of the level SessionLevelDepth below the top. */
FORCEINLINE
LONG
MiSessionLevel(
    _In_ const MI_ARCH_DESCRIPTOR *Arch)
{
    MI_ASSERT(Arch->SessionLevelDepth <= 1 && Arch->SessionLevelDepth < Arch->PagingLevels);
    return (LONG)Arch->PagingLevels - 1 - (LONG)Arch->SessionLevelDepth;
}

FORCEINLINE
ULONG64
MiSessionSpan(
    _In_ const MI_ARCH_DESCRIPTOR *Arch)
{
    return 1ULL << Arch->Level[MiSessionLevel(Arch)].Shift;
}

struct _MI_SYSTEM;
struct _MI_SECTION_VIEW;

#define MI_TLB_BATCH_SIZE 32
#define MI_EMPTY_TABLE_CACHE_SIZE 8
#define MI_VAD_CACHE_SIZE 16
#define MI_STALE_VIEW_LIMIT 32
#define MI_MAXIMUM_SEGMENT_PAGES (1ULL << 42)

#define MI_TLB_INVALIDATE_RANGES 0
#define MI_TLB_INVALIDATE_NONE   1
#define MI_TLB_INVALIDATE_ALL    2

typedef struct _MI_EMPTY_TABLE
{
    ULONG64 Va;
    ULONG Frame;
    BOOLEAN Present;
} MI_EMPTY_TABLE, *PMI_EMPTY_TABLE;

typedef struct _MI_TLB_BATCH_ENTRY
{
    ULONG64 Va;
    struct _MI_SEGMENT *Segment;
    PMI_PTE Proto;
    struct _MI_CLONE_PAGE *Clone;
    ULONG Frame;
    BOOLEAN Private;
} MI_TLB_BATCH_ENTRY, *PMI_TLB_BATCH_ENTRY;

typedef struct _MI_TLB_BATCH
{
    ULONG Count;
    BOOLEAN DeferTables;
    UCHAR Invalidate;
    ULONG64 CoverStart;
    ULONG64 CoverEnd;
    MI_TLB_BATCH_ENTRY Entry[MI_TLB_BATCH_SIZE];
} MI_TLB_BATCH, *PMI_TLB_BATCH;

typedef struct _MI_LOCK_RANGE
{
    ULONG64 Start;
    ULONG64 End;
} MI_LOCK_RANGE, *PMI_LOCK_RANGE;

typedef struct _MI_ADDRESS_SPACE
{
    struct _MI_SYSTEM *System;
    ULONG RootFrame;
    BOOLEAN IsSystem;
    BOOLEAN IsSession;
    MI_CACHE_ALIGNED MI_RWLOCK Lock;
    MI_CACHE_ALIGNED MI_VAD_ROOT VadRoot;
    struct _MI_VAD *CfgBitmap;
    BOOLEAN CfgExportSuppression;
    MI_VAD_ROOT AweRoot;
    MI_VAD_ROOT CloneRoot;
    MI_VAD_ROOT ResetRoot;
    struct _MI_CLONE_RANGE *volatile CloneHint;
    struct _MI_VAD *FreeVads;
    ULONG FreeVadCount;
    ULONG64 LowestVa;
    ULONG64 HighestVa;
    ULONG64 BottomUpVa;
    ULONG64 StackVa;
    ULONG64 TopDownVa;
    PVOID CommitOwner;
    BOOLEAN TrackExecutableWrites;
    BOOLEAN HasWriteWatch;
    BOOLEAN ExecuteData;

    MI_CACHE_ALIGNED volatile LONG64 CommittedPages;
    volatile LONG64 ResidentPages;
    volatile LONG64 ResidentPrivatePages;
    volatile LONG64 PageTablePages;
    volatile LONG64 Faults;
    volatile LONG64 DemandZeroFaults;
    volatile LONG64 TransitionFaults;
    volatile LONG64 PrivatePages;
    volatile LONG64 LargePages;
    volatile LONG64 AwePages;
    volatile LONG64 PageFileFaults;
    volatile LONG64 HardFaults;
    volatile LONG64 PageFileGeneration;
    PMI_TLB_BATCH TlbBatch;
    volatile LONG64 PrototypeFaults;
    volatile LONG64 CopyOnWriteFaults;
    volatile LONG64 DirtyFaults;
    volatile LONG64 AccessFaults;

    ULONG64 TrimCursor;
    MI_EMPTY_TABLE EmptyTable[MI_EMPTY_TABLE_CACHE_SIZE];
    ULONG EmptyTableNext;

    PMI_LOCK_RANGE LockRanges;
    ULONG LockRangeCount;
    ULONG LockRangeCapacity;
    ULONG64 LockedPages;
    ULONG64 Granularity;
} MI_ADDRESS_SPACE, *PMI_ADDRESS_SPACE;

typedef BOOLEAN (*PMI_EXPAND_COMMIT)(_Inout_ struct _MI_SYSTEM *System, _In_ LONG64 Pages,
                                      _In_ LONG64 Limit, _In_ BOOLEAN Wait);

typedef struct _MI_SYSTEM
{
    const MI_ARCH_DESCRIPTOR *Arch;
    MI_PFN_DATABASE Pfn;
    MI_ADDRESS_SPACE SystemSpace;
    ULONG64 SessionStart;
    ULONG64 SessionEnd;
    volatile LONG64 CommittedPages;
    LONG64 CommitLimit;
    volatile LONG64 AwePages;
    struct _MI_PAGEFILE *PageFile;
    struct _MI_SYSTEM_PTES *SystemPtes;
    struct _MI_SYSTEM_IMAGES *SystemImages;
    struct _MI_PROCESS_MANAGER *ProcessManager;
    MI_SPINLOCK SegmentListLock;
    MI_MUTEX CfgPageLock;
    LIST_ENTRY CfgPages;
    LIST_ENTRY SegmentList;
    LIST_ENTRY UnusedSegmentList;
    LIST_ENTRY SegmentChunkHash[1024];
    ULONG UnusedSegmentCount;
    ULONG UnusedSegmentLimit;
    volatile LONG64 UnusedSegmentHits;
    PLIST_ENTRY UnusedSegmentSweep;
    LONG64 UnusedSegmentSweepMark;
    ULONG64 LowMemoryPages;
    PVOID Context;
    BOOLEAN (*ChargeOwnerCommit)(_In_ PVOID Owner, _In_ LONG64 Pages);
    VOID (*ReturnOwnerCommit)(_In_ PVOID Owner, _In_ LONG64 Pages);
    ULONG64 (*OwnerProcessors)(_In_ PVOID Owner);
    PMI_EXPAND_COMMIT ExpandCommit;
    VOID (*UnusedSegmentsExceeded)(_Inout_ struct _MI_SYSTEM *System);
    struct _MI_VAD *StaleViews[MI_STALE_VIEW_LIMIT];
    ULONG StaleViewCount;
    struct _MI_VAD *StaleVadSpares;
} MI_SYSTEM, *PMI_SYSTEM;

FORCEINLINE
struct _MI_PAGEFILE *
MiSystemGetPageFile(_In_ PMI_SYSTEM System)
{
    return MI_ATOMIC_READ_POINTER(&System->PageFile);
}

FORCEINLINE
PMI_EXPAND_COMMIT
MiSystemGetExpandCommit(_In_ PMI_SYSTEM System)
{
    return (PMI_EXPAND_COMMIT)MI_ATOMIC_READ_POINTER(&System->ExpandCommit);
}

NTSTATUS MiSystemInitialize(_Out_ PMI_SYSTEM System, _In_ PMI_PFN PfnArray, _In_ ULONG FirstFrame,
                            _In_ ULONG FrameCount, _In_ ULONG CpuCount, _In_ LONG64 CommitLimit);
NTSTATUS MiAddressSpaceCreate(_Inout_ PMI_SYSTEM System, _Out_ PMI_ADDRESS_SPACE Space);
VOID MiAddressSpaceDestroy(_Inout_ PMI_ADDRESS_SPACE Space);
NTSTATUS MiSessionSpaceCreate(_Inout_ PMI_SYSTEM System, _Out_ PMI_ADDRESS_SPACE Space);
VOID MiSessionSpaceDestroy(_Inout_ PMI_ADDRESS_SPACE Space);
VOID MiSessionSpaceLink(_In_ PMI_ADDRESS_SPACE Session, _Inout_ PMI_ADDRESS_SPACE Process, _In_ BOOLEAN Link);
NTSTATUS MiSystemReserveSessionRange(_Inout_ PMI_SYSTEM System);

#define MI_SPACE_LEAF_OWNER(Space) \
    ((Space)->IsSystem ? ((Space)->IsSession ? 0 : MI_LEAF_GLOBAL) : MI_LEAF_USER)
NTSTATUS MiAddressSpaceAdopt(_Inout_ PMI_SYSTEM System, _Out_ PMI_ADDRESS_SPACE Space, _In_ ULONG RootFrame,
                             _In_ BOOLEAN IsSystem);
NTSTATUS MiSystemAdoptBootMappings(_Inout_ PMI_SYSTEM System);
NTSTATUS MiSystemAttachFrameWindow(_Inout_ PMI_SYSTEM System, _In_ ULONG64 Base);
NTSTATUS MiSystemPopulateTopLevel(_Inout_ PMI_SYSTEM System);
NTSTATUS MiSystemReserveTopLevelHole(_Inout_ PMI_SYSTEM System);

PMI_PTE MiPtLookup(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _Out_opt_ PULONG TableFrame);
PMI_PTE MiPtEnsure(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _Out_ PULONG TableFrame);
PMI_PTE MiPtLookupLevel(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG Level,
                        _Out_opt_ PULONG TableFrame);
PMI_PTE MiPtEnsureLevel(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG Level,
                        _Out_ PULONG TableFrame);
NTSTATUS MiPtSplitBootBlock(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress,
                            _Inout_ PMI_PTE AliasSlot, _In_ ULONG ParentFrame);
VOID MiPtPruneEmpty(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress);
VOID MiPtFlushEmpty(_Inout_ PMI_ADDRESS_SPACE Space);
VOID MiPtReleaseEmptyRange(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End);
VOID MiPtCacheEmpty(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG TableFrame, _In_ ULONG64 VirtualAddress);
VOID MiPtWrite(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _Inout_ PMI_PTE Slot,
               _In_ ULONG TableFrame, _In_ MI_PTE Value);
MI_PTE MiPtInvalidate(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _Inout_ PMI_PTE Slot,
                      _In_ ULONG TableFrame, _In_ MI_PTE Value);
ULONG64 MiPtSlotAddress(_In_ PMI_PTE Slot, _In_ ULONG TableFrame, _In_ ULONG64 VirtualAddress);
ULONG64 MiPtNextTableBoundary(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress);
ULONG64 MiPtNextMappedBoundary(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress);
BOOLEAN MiPtVirtualAddressFromSlot(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 SlotAddress,
                                   _Out_ PULONG64 VirtualAddress);
BOOLEAN MiPtTranslate(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _Out_ PULONG64 PhysicalAddress,
                      _Out_opt_ PMI_PTE LeafPte);
BOOLEAN MiPtTranslateRoot(_In_ const MI_ARCH_DESCRIPTOR *Arch, _In_ ULONG64 RootFrame,
                          _In_ ULONG64 VirtualAddress, _Out_ PULONG64 PhysicalAddress,
                          _Out_opt_ PMI_PTE LeafPte);
ULONG MiPtCheck(_In_ PMI_ADDRESS_SPACE Space);
BOOLEAN MiPtIsUserFrame(_In_ PMI_SYSTEM System, _In_ ULONG Frame);
NTSTATUS MiPtPinRange(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG64 Length);
NTSTATUS MiPtPinSystemRange(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG64 Length,
                            _Inout_updates_opt_(*SpareCount) PULONG SpareFrames, _Inout_opt_ PULONG SpareCount);
VOID MiPtUnpinRange(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG64 Length);

FORCEINLINE
ULONG64
MiPtSlotOffset(
    _In_ const MI_ARCH_DESCRIPTOR *Arch,
    _In_ ULONG Level,
    _In_ ULONG Index)
{
    MI_ASSERT(Level < Arch->PagingLevels);
    MI_ASSERT(Index < Arch->Level[Level].EntryCount);
    MI_ASSERT(Arch->Level[Level].SlotPtes != 0);
    return (ULONG64)Index * Arch->Level[Level].SlotPtes * sizeof(MI_PTE);
}

FORCEINLINE
PMI_PTE
MiPtSlot(
    _In_ const MI_ARCH_DESCRIPTOR *Arch,
    _In_ PVOID Table,
    _In_ ULONG Level,
    _In_ ULONG Index)
{
    MI_ASSERT(Table != NULL);
    return (PMI_PTE)((PUCHAR)Table + (SIZE_T)MiPtSlotOffset(Arch, Level, Index));
}

FORCEINLINE
ULONG
MiPtRootFrames(
    _In_ const MI_ARCH_DESCRIPTOR *Arch)
{
    const MI_LEVEL_DESCRIPTOR *Top = &Arch->Level[Arch->PagingLevels - 1];

    MI_ASSERT(Top->SlotPtes != 0);
    return (ULONG)((Top->EntryCount * Top->SlotPtes * sizeof(MI_PTE) + Arch->PageSize - 1) >> Arch->PageShift);
}

#define MI_ALLOCATION_GRANULARITY   0x10000ULL

#define MI_MEM_COMMIT               0x00001000
#define MI_MEM_RESERVE              0x00002000
#define MI_MEM_DECOMMIT             0x00004000
#define MI_MEM_RELEASE              0x00008000
#define MI_MEM_FREE                 0x00010000
#define MI_MEM_PRIVATE              0x00020000
#define MI_MEM_MAPPED               0x00040000
#define MI_MEM_TOP_DOWN             0x00100000
#define MI_MEM_PHYSICAL             0x00400000
#define MI_MEM_IMAGE                0x01000000
#define MI_MEM_LARGE_PAGES          0x20000000
#define MI_MEM_PAGE_GRANULAR        0x40000000
#define MI_MEM_ROTATE               0x00800000
#define MI_MEM_RESERVE_PLACEHOLDER  0x00080000
#define MI_MEM_REPLACE_PLACEHOLDER  0x02000000
#define MI_MEM_WRITE_WATCH          0x04000000
#define MI_MEM_NO_EXECUTE_IMAGE     0x08000000
#define MI_MEM_CFG_SCP              0x10000000
#define MI_PROT_CFG_NO_UPDATE       0x80000000UL
#define MI_CFG_FID_SUPPRESSED       0x01
#define MI_CFG_EXPORT_SUPPRESSED    0x02
#define MI_MEM_COALESCE_PLACEHOLDERS 0x00000001
#define MI_MEM_PRESERVE_PLACEHOLDER 0x00000002

typedef enum _MI_VAD_KIND
{
    MiVadPrivate = 0,
    MiVadMapped,
    MiVadImage,
    MiVadSystem,
    MiVadPhysical,
    MiVadLarge,
    MiVadAwe,
    MiVadRotate,
    MiVadCfgBitmap
} MI_VAD_KIND;

struct _MI_SEGMENT;

typedef struct _MI_VAD
{
    MI_VAD_NODE Node;
    ULONG Protection;
    UCHAR Type;
    UCHAR MaximumProtection;
    BOOLEAN MemCommit;
    BOOLEAN CopyOnWrite;
    BOOLEAN Inherit;
    BOOLEAN CacheView;
    BOOLEAN WritableUser;
    BOOLEAN LockedPages;
    BOOLEAN EcCode;
    BOOLEAN Placeholder;
    BOOLEAN FromPlaceholder;
    BOOLEAN StaleView;
    BOOLEAN NoExecuteImage;
    BOOLEAN CfgScp;
    BOOLEAN CfgNeutral;
    BOOLEAN NoChange;
    volatile LONG PteTouched;
    struct _MI_SEGMENT *Segment;
    struct _MI_SEGMENT *CfgPage;
    ULONG64 SegmentPageOffset;
    volatile LONG64 CommitCharge;
    PMI_FRAME_NUMBER RotateFrames;
    PUCHAR WriteWatchBits;
    ULONG64 WriteWatchBase;
} MI_VAD, *PMI_VAD;

FORCEINLINE struct _MI_SEGMENT *
MiViewBackingPage(PMI_VAD Vad, ULONG64 Address, PULONG64 Page)
{
    ULONG64 Vpn = Address >> PAGE_SHIFT;
    if (Vad->CfgPage != NULL && Vpn == Vad->Node.EndingVpn)
    {
        *Page = 0;
        return Vad->CfgPage;
    }
    *Page = Vad->SegmentPageOffset + (Vpn - Vad->Node.StartingVpn);
    return Vad->Segment;
}

FORCEINLINE
VOID
MiAssertPlaceholderVad(_In_ PMI_VAD Vad)
{
    UNREFERENCED_PARAMETER(Vad);
    MI_ASSERT(Vad->Placeholder && !Vad->FromPlaceholder);
    MI_ASSERT(Vad->Type == MiVadPrivate && Vad->Protection == MI_PROT_NOACCESS);
    MI_ASSERT(!Vad->MemCommit && Vad->CommitCharge == 0);
    MI_ASSERT(Vad->Segment == NULL && Vad->WriteWatchBits == NULL);
    MI_ASSERT(Vad->Node.StartingVpn <= Vad->Node.EndingVpn);
}

#define MI_VAD_IS_DIRECT(v)   ((v)->Type == MiVadSystem || (v)->Type == MiVadPhysical || \
                              (v)->Type == MiVadLarge || (v)->Type == MiVadAwe || (v)->Type == MiVadRotate || \
                              (v)->Type == MiVadCfgBitmap)

typedef struct _MI_CLONE_PAGE
{
    MI_PTE Proto;
    MI_MUTEX Lock;
    volatile LONG References;
    PMI_SYSTEM System;
} MI_CLONE_PAGE, *PMI_CLONE_PAGE;

typedef struct _MI_CLONE_REF
{
    PMI_CLONE_PAGE Page;
    ULONG Protection;
} MI_CLONE_REF, *PMI_CLONE_REF;

typedef struct _MI_CLONE_RANGE
{
    MI_VAD_NODE Node;
    ULONG64 Live;
    MI_CLONE_REF Refs[1];
} MI_CLONE_RANGE, *PMI_CLONE_RANGE;

NTSTATUS MiCloneAddressSpace(_Inout_ PMI_ADDRESS_SPACE Source, _Inout_ PMI_ADDRESS_SPACE Target);
PMI_CLONE_REF MiCloneLookup(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Va);
BOOLEAN MiCloneIntersects(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End);
NTSTATUS MiCloneFault(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Va, _In_ ULONG Access,
                      _In_ BOOLEAN ConsumeGuard);
VOID MiCloneReleaseBatched(_Inout_ PMI_CLONE_PAGE Page, _In_ ULONG Frame);
BOOLEAN MiCloneDeletePage(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Va, _Inout_ PMI_PTE Slot,
                          _In_ ULONG TableFrame, _In_ MI_PTE NewValue);
BOOLEAN MiCloneProtectPage(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Va, _Inout_ PMI_PTE Slot,
                           _In_ ULONG TableFrame, _In_ ULONG Protection);
BOOLEAN MiCloneTrimPage(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Va, _Inout_ PMI_PTE Slot,
                        _In_ ULONG TableFrame);

typedef struct _MI_MEMORY_INFORMATION
{
    ULONG64 BaseAddress;
    ULONG64 AllocationBase;
    ULONG AllocationProtect;
    ULONG64 RegionSize;
    ULONG State;
    ULONG Protect;
    ULONG Type;
    BOOLEAN NoExecuteImage;
} MI_MEMORY_INFORMATION, *PMI_MEMORY_INFORMATION;

typedef struct _MI_WORKING_SET_EX_INFORMATION
{
    BOOLEAN Valid;
    BOOLEAN Shared;
    BOOLEAN Locked;
    BOOLEAN LargePage;
    ULONG ShareCount;
    ULONG Protection;
} MI_WORKING_SET_EX_INFORMATION, *PMI_WORKING_SET_EX_INFORMATION;

typedef struct _MI_WORKING_SET_ENTRY
{
    ULONG64 VirtualAddress;
    ULONG Protection;
    ULONG ShareCount;
    BOOLEAN Shared;
} MI_WORKING_SET_ENTRY, *PMI_WORKING_SET_ENTRY;

typedef enum _MI_FAULT_ACCESS
{
    MiFaultRead = 0,
    MiFaultWrite,
    MiFaultExecute
} MI_FAULT_ACCESS;

typedef struct _MI_FAULT_TRACE
{
    MI_SOFT_KIND Kind;
    BOOLEAN CopyOnWrite;
    ULONG Bytes;
    ULONG64 Offset;
    PVOID File;
} MI_FAULT_TRACE, *PMI_FAULT_TRACE;

typedef struct _MI_PAGEFILE_OPS
{
    NTSTATUS (*Read)(_In_opt_ PVOID Context, _In_ ULONG64 Slot, _Out_ PVOID PageBuffer);
    NTSTATUS (*Write)(_In_opt_ PVOID Context, _In_ ULONG64 Slot, _In_ PVOID PageBuffer);
    NTSTATUS (*WriteFrames)(_In_opt_ PVOID Context, _In_ ULONG64 Slot, _In_ const ULONG *Frames,
                            _In_ ULONG PageCount);
    NTSTATUS (*ReadFrames)(_In_opt_ PVOID Context, _In_ ULONG64 Slot, _In_ const ULONG *Frames,
                           _In_ ULONG PageCount);
} MI_PAGEFILE_OPS, *PMI_PAGEFILE_OPS;

typedef struct _MI_PAGEFILE
{
    MI_SPINLOCK Lock;
    MI_PAGEFILE_OPS Ops;
    PVOID Context;
    PULONG64 Bitmap;
    ULONG64 SlotCount;
    ULONG64 SlotsInUse;
    ULONG64 PeakSlotsInUse;
    ULONG64 Hint;
    volatile LONG64 PagesWritten;
    volatile LONG64 PagesRead;
} MI_PAGEFILE, *PMI_PAGEFILE;

#define MI_PAGEFILE_SLOT_LIMIT (((ULONG64)(MI_PTE)~(MI_PTE)0 >> MI_SOFT_VALUE_SHIFT) + 1)

FORCEINLINE
ULONG64
MiPageFileSlotCount(_Inout_ PMI_PAGEFILE PageFile)
{
    ULONG64 SlotCount;

    MI_ASSERT(PageFile != NULL);
    SlotCount = (ULONG64)MI_ATOMIC_READ64((volatile LONG64 *)&PageFile->SlotCount);
    MI_ASSERT(SlotCount != 0);
    return SlotCount;
}

BOOLEAN MiSpaceFindEmptyRange(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 PageCount, _In_ ULONG64 Alignment,
                              _In_ ULONG64 LowestVpn, _In_ ULONG64 HighestVpn, _In_ BOOLEAN TopDown,
                              _Out_ PULONG64 StartingVpn);
ULONG64 MiSpaceFreeBytes(_Inout_ PMI_ADDRESS_SPACE Space);
NTSTATUS MiAllocateVirtualMemory(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG64 BaseAddress,
                                 _Inout_ PULONG64 RegionSize, _In_ ULONG AllocationType, _In_ ULONG Protection);
NTSTATUS MiAllocateVirtualMemoryEx(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG64 BaseAddress,
                                   _Inout_ PULONG64 RegionSize, _In_ ULONG AllocationType, _In_ ULONG Protection,
                                   _In_ ULONG64 HighestAddress);
NTSTATUS MiAllocateVirtualMemoryBounded(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG64 BaseAddress,
                                        _Inout_ PULONG64 RegionSize, _In_ ULONG AllocationType,
                                        _In_ ULONG Protection, _In_ ULONG64 LowestAddress,
                                        _In_ ULONG64 HighestAddress, _In_ ULONG64 Alignment,
                                        _In_ BOOLEAN DenyDynamicCode);
NTSTATUS MiFreeVirtualMemory(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG64 BaseAddress,
                             _Inout_ PULONG64 RegionSize, _In_ ULONG FreeType);
NTSTATUS MiProtectVirtualMemory(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG64 BaseAddress,
                                _Inout_ PULONG64 RegionSize, _In_ ULONG NewProtection, _Out_ PULONG OldProtection);
NTSTATUS MiProtectVirtualMemoryEx(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG64 BaseAddress,
                                  _Inout_ PULONG64 RegionSize, _In_ ULONG NewProtection, _Out_ PULONG OldProtection,
                                  _In_ BOOLEAN DenyDynamicCode);
NTSTATUS MiQueryVirtualMemory(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Address,
                              _Out_ PMI_MEMORY_INFORMATION Information);
NTSTATUS MiQueryWorkingSetEx(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Address,
                             _Out_ PMI_WORKING_SET_EX_INFORMATION Information);
NTSTATUS MiQueryWorkingSetList(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG64 Address,
                               _Out_ PMI_WORKING_SET_ENTRY Entries, _In_ ULONG Capacity, _Out_ PULONG Count,
                               _Out_ PBOOLEAN More);
NTSTATUS MiRotatePopulateLocked(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_VAD Vad, _Inout_ PMI_FRAME_NUMBER Frames);
VOID MiRotateReleaseLocked(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_VAD Vad);
NTSTATUS MiRotateQuery(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG64 Size,
                       _Out_ PMI_FRAME_NUMBER Mapped, _Out_ PMI_FRAME_NUMBER Regular);
NTSTATUS MiRotateApply(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG64 Size,
                       _In_opt_ const MI_FRAME_NUMBER *Frames, _In_ ULONG LeafFlags);
VOID MiCleanAddressSpace(_Inout_ PMI_ADDRESS_SPACE Space);
NTSTATUS MiCfgCreateBitmapLocked(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Base, _In_ ULONG64 Size);
NTSTATUS MiCfgGetBitmapPageLocked(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Offset, _In_ BOOLEAN Create,
                                  _Out_ PULONG Frame);
VOID MiCfgDeleteBitmapLocked(_Inout_ PMI_ADDRESS_SPACE Space);
NTSTATUS MiCfgPrepareRangeLocked(PMI_ADDRESS_SPACE Space, ULONG64 Start, ULONG64 End);
VOID MiCfgFillRangeLocked(PMI_ADDRESS_SPACE Space, ULONG64 Start, ULONG64 End, UCHAR Value);
NTSTATUS MiCfgSetTargetLocked(PMI_ADDRESS_SPACE Space, ULONG64 Address, UCHAR Value);
NTSTATUS MiCfgInitializeImageLocked(PMI_ADDRESS_SPACE Space, PMI_VAD Vad);
BOOLEAN MiCfgIsSuppressedExport(PMI_VAD Vad, ULONG64 Address);
VOID MiPageStatus(PMI_ADDRESS_SPACE Space, PMI_VAD Vad, ULONG64 VirtualAddress, BOOLEAN Shared,
                  PBOOLEAN Committed, PULONG Protection);
NTSTATUS MiCfgCloneBitmapLocked(_Inout_ PMI_ADDRESS_SPACE Source, _Inout_ PMI_ADDRESS_SPACE Target);
ULONG64 MiCfgBitmapRegionEndLocked(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Address, _In_ BOOLEAN Committed);
NTSTATUS MiMapFramesUser(_Inout_ PMI_ADDRESS_SPACE Space, _In_ const MI_FRAME_NUMBER *Frames, _In_ ULONG PageCount,
                         _In_ ULONG Protection, _In_ ULONG LeafFlags, _In_ BOOLEAN LockedPages,
                         _Inout_ PULONG64 BaseAddress);
NTSTATUS MiUnmapFramesUser(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 BaseAddress, _In_ BOOLEAN LockedPages);
VOID MiUnmapFramesUserLocked(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_VAD Vad);
NTSTATUS MiAllocateLargePages(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG64 BaseAddress,
                              _Inout_ PULONG64 RegionSize, _In_ ULONG AllocationType, _In_ ULONG Protection,
                              _In_ ULONG64 HighestAddress);
struct _MI_SEGMENT *MiReleaseLargePagesLocked(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_VAD Vad);
NTSTATUS MiProtectLargePagesLocked(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End,
                                   _In_ ULONG Protection, _Out_ PULONG OldProtection);
NTSTATUS MiAweAllocatePages(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG Count, _Out_ PMI_FRAME_NUMBER Frames);
NTSTATUS MiAweFreePages(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG Count, _In_ const MI_FRAME_NUMBER *Frames);
NTSTATUS MiAweMapPages(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Base,
                       _In_opt_ const ULONG64 *Addresses, _In_ ULONG Count,
                       _In_opt_ const MI_FRAME_NUMBER *Frames);
VOID MiAweReleaseWindowLocked(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_VAD Vad);
VOID MiAweDestroyPagesLocked(_Inout_ PMI_ADDRESS_SPACE Space);

#define STATUS_PENDING_COPY ((NTSTATUS)0x40000FF1)
#define STATUS_PENDING_PAGE_IN ((NTSTATUS)0x40000FF2)

NTSTATUS MiCopyOnWrite(_Inout_ PMI_ADDRESS_SPACE Space, _In_ PMI_VAD Vad, _In_ ULONG64 VirtualAddress,
                       _Inout_ PMI_PTE Slot, _In_ ULONG TableFrame, _In_ MI_PTE Pte);
NTSTATUS MiResolvePrototypeFault(_Inout_ PMI_ADDRESS_SPACE Space, _In_ PMI_VAD Vad, _In_ ULONG64 VirtualAddress,
                                 _Inout_ PMI_PTE Slot, _In_ ULONG TableFrame, _In_ MI_FAULT_ACCESS Access,
                                 _In_ BOOLEAN ConsumeGuard);
VOID MiPrefaultCacheView(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG64 Length,
                         _In_ MI_FAULT_ACCESS Access);
NTSTATUS MiMakePageValid(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _Inout_ PMI_PTE Slot,
                         _In_ ULONG TableFrame, _In_ ULONG Frame, _In_ ULONG Protection, _In_ BOOLEAN Dirty);
VOID MiReleasePageBacking(_Inout_ struct _MI_SYSTEM *System, _In_ ULONG Frame);
NTSTATUS MiSetPrivatePageProtection(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress,
                                    _In_ ULONG Protection);
BOOLEAN MiViewPageCommitted(_In_ PMI_VAD Vad, _In_ ULONG64 VirtualAddress);
ULONG64 MiViewUncommittedEnd(_In_ PMI_VAD Vad, _In_ ULONG64 VirtualAddress);
ULONG MiViewPageProtection(_In_ PMI_ADDRESS_SPACE Space, _In_ PMI_VAD Vad, _In_ ULONG64 VirtualAddress,
                           _In_ MI_PTE Pte);
ULONG MiViewPteProtection(_In_ PMI_ADDRESS_SPACE Space, _In_ PMI_VAD Vad, _In_ ULONG64 VirtualAddress,
                          _In_ MI_PTE Pte);
BOOLEAN MiViewPteIsDefault(_In_ PMI_ADDRESS_SPACE Space, _In_ PMI_VAD Vad, _In_ ULONG64 VirtualAddress,
                           _In_ MI_PTE Pte);

NTSTATUS MiFault(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ MI_FAULT_ACCESS Access,
                 _In_ BOOLEAN UserMode);
NTSTATUS MiFaultWithWriteAllowance(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress,
                                   _In_ MI_FAULT_ACCESS Access, _In_ BOOLEAN UserMode,
                                   _In_ BOOLEAN AllowExecutableWrite);
NTSTATUS MiTraceFault(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress,
                      _In_ MI_FAULT_ACCESS Access, _In_ BOOLEAN UserMode,
                      _In_ BOOLEAN AllowExecutableWrite, _Out_opt_ PMI_FAULT_TRACE Trace);
NTSTATUS MiFaultForCopy(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress,
                        _In_ BOOLEAN UserMode, _In_ BOOLEAN WriteAccess,
                        _Out_opt_ PMI_FAULT_TRACE Trace);
NTSTATUS MiGrantUserExecute(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress);
NTSTATUS MiSetExecutableWriteTracking(_Inout_ PMI_ADDRESS_SPACE Space, _In_ BOOLEAN Enable);
VOID MiSetUserExecuteDataLocked(_Inout_ PMI_ADDRESS_SPACE Space, _In_ BOOLEAN Enable);
NTSTATUS MiWriteWatchAttach(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_VAD Vad);
NTSTATUS MiWriteWatchDuplicate(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_VAD Vad);
VOID MiWriteWatchRelease(_Inout_ PMI_VAD Vad);
VOID MiWriteWatchMarkLocked(_Inout_ PMI_VAD Vad, _In_ ULONG64 VirtualAddress);
VOID MiWriteWatchNoteWrite(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress);
VOID MiWriteWatchNoteWriteLocked(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress);
NTSTATUS MiGetWriteWatch(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Base, _In_ ULONG64 Size, _In_ BOOLEAN Reset,
                         _Out_ PULONG64 Addresses, _Inout_ PULONG64 Count);
NTSTATUS MiResetWriteWatch(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Base, _In_ ULONG64 Size);
BOOLEAN MiResetTestPageLocked(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress);
VOID MiResetNoteWriteLocked(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress);
VOID MiResetForgetLocked(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End);
VOID MiResetInitializeSegment(_Out_ struct _MI_SEGMENT *Segment);
VOID MiResetDeleteSegment(_Inout_ struct _MI_SEGMENT *Segment);
NTSTATUS MiResetVirtualMemory(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End,
                              _In_ BOOLEAN Undo);
NTSTATUS MiResetExecutableWriteTracking(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Base,
                                        _In_ ULONG64 Size);
VOID MiArmExecutableWriteRangeLocked(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start,
                                     _In_ ULONG64 End, _In_ BOOLEAN ResetWriteWatch);
VOID MiRepurposeStandbyPage(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
VOID MiDeletePte(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _Inout_ PMI_PTE Slot,
                 _In_ ULONG TableFrame, _In_ MI_PTE NewValue);
VOID MiDeleteUnclonedPte(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _Inout_ PMI_PTE Slot,
                         _In_ ULONG TableFrame, _In_ MI_PTE NewValue);
PMI_VAD MiVadLocate(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress);
VOID MiSetVadNoChange(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Base, _In_ BOOLEAN NoChange);
BOOLEAN MiClearVadNoChangeIfPresent(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Base);
PMI_VAD MiVadAllocateAndLock(_Inout_ PMI_ADDRESS_SPACE Space);
PMI_VAD MiVadPopFree(_Inout_ PMI_ADDRESS_SPACE Space);
BOOLEAN MiVadCacheFree(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_VAD Vad);
VOID MiVadFlushCache(_Inout_ PMI_ADDRESS_SPACE Space);

typedef enum _MI_SEGMENT_KIND
{
    MiSegmentDataFile = 0,
    MiSegmentImage,
    MiSegmentPageFileBacked
} MI_SEGMENT_KIND;

typedef VOID (*MI_READ_COMPLETION)(_In_opt_ PVOID Context, _In_ NTSTATUS Status);

typedef struct _MI_FILE_OPS
{
    NTSTATUS (*Read)(_In_opt_ PVOID Context, _In_ ULONG64 Offset, _In_ ULONG Length, _Out_ PVOID Buffer);
    NTSTATUS (*Write)(_In_opt_ PVOID Context, _In_ ULONG64 Offset, _In_ ULONG Length, _In_ PVOID Buffer);
    VOID (*Release)(_In_opt_ PVOID Context);
    NTSTATUS (*WriteFrames)(_In_opt_ PVOID Context, _In_ ULONG64 Offset, _In_ ULONG Length,
                            _In_ const ULONG *Frames, _In_ ULONG PageCount);
    NTSTATUS (*ReadAsync)(_In_opt_ PVOID Context, _In_ ULONG64 Offset, _In_ ULONG Frame,
                          _In_ PVOID Buffer, _In_ MI_READ_COMPLETION Completion,
                          _In_opt_ PVOID CompletionContext);
    BOOLEAN WholePageReads;
    /* Optional synchronous clustered read. Bytes past Transferred lie beyond the end of the file. */
    NTSTATUS (*ReadPages)(_In_opt_ PVOID Context, _In_ ULONG64 Offset,
                          _In_ const ULONG *Frames, _In_ ULONG PageCount, _Out_ PULONG Transferred);
    /* Optional. Writers that do not come from the file system claim the file
     * before taking segment locks: file system locks order before them, and a
     * truncating writer can hold those while it waits on a segment. The
     * modified page writer does not wait for the file. */
    NTSTATUS (*AcquireForModWrite)(_In_opt_ PVOID Context, _In_ ULONG64 EndingOffset,
                                   _Out_ PVOID *Token);
    VOID (*ReleaseForModWrite)(_In_opt_ PVOID Context, _In_opt_ PVOID Token);
    NTSTATUS (*AcquireForFlush)(_In_opt_ PVOID Context);
    VOID (*ReleaseForFlush)(_In_opt_ PVOID Context);
    struct _MI_SEGMENT *(*ReferenceData)(_In_opt_ PVOID Context);
} MI_FILE_OPS, *PMI_FILE_OPS;

#define MI_MAX_FILE_IO_PAGES 16
#define MI_MAX_FILE_WRITE_PAGES 64
#define MI_MAX_FILE_FLUSH_PAGES 256
#define MI_MAX_FILE_PREFETCH_PAGES 256

typedef struct _MI_SEGMENT_LAYOUT
{
    ULONG64 FirstPage;
    ULONG64 PageCount;
    ULONG64 FileOffset;
    ULONG64 FileBytes;
    ULONG Protection;
} MI_SEGMENT_LAYOUT, *PMI_SEGMENT_LAYOUT;

typedef struct _MI_CHUNK_LINK
{
    LIST_ENTRY Link;
    struct _MI_CHUNK_INDEX *Index;
} MI_CHUNK_LINK, *PMI_CHUNK_LINK;

typedef struct _MI_CHUNK_INDEX
{
    MI_CHUNK_LINK Page[2];
    struct _MI_CHUNK_INDEX *Next;
    struct _MI_SEGMENT *Segment;
    ULONG64 Base;
    ULONG64 Number;
    ULONG PageCount;
    BOOLEAN Linked;
} MI_CHUNK_INDEX, *PMI_CHUNK_INDEX;

#define MI_SECTOR_SHIFT 9

#define MI_FIXUP_ABSOLUTE       0
#define MI_FIXUP_HIGH           1
#define MI_FIXUP_LOW            2
#define MI_FIXUP_HIGHLOW        3
#define MI_FIXUP_HIGHADJ        4
#define MI_FIXUP_THUMB_MOV32    7
#define MI_FIXUP_DIR64          10

#define MI_FIXUP_EDGE_BYTES     8
#define MI_FIXUP_CARRIED_MASK   0x0F
#define MI_FIXUP_NEEDS_AFTER    0x10

typedef struct _MI_FIXUP_ORIGINAL
{
    struct _MI_FIXUP_ORIGINAL *Next;
    ULONG64 Page;
    UCHAR Head[MI_FIXUP_EDGE_BYTES];
    UCHAR Tail[MI_FIXUP_EDGE_BYTES];
} MI_FIXUP_ORIGINAL, *PMI_FIXUP_ORIGINAL;

typedef struct _MI_IMAGE_FIXUPS
{
    ULONG64 PageCount;
    ULONG64 Delta;
    ULONG64 NewBase;
    ULONG64 BaseOffset;
    ULONG BaseBytes;
    ULONG Types;
    PUCHAR Table;
    PULONG Block;
    PUCHAR Edges;
    PMI_FIXUP_ORIGINAL Originals;
} MI_IMAGE_FIXUPS, *PMI_IMAGE_FIXUPS;

#define MI_SEGMENT_ACTIVE    0
#define MI_SEGMENT_UNUSED    1
#define MI_SEGMENT_DELETING  2

typedef struct _MI_SEGMENT
{
    LIST_ENTRY SystemLink;
    LIST_ENTRY UnusedLink;
    UCHAR State;
    struct _MI_SYSTEM *System;
    MI_MUTEX Lock;
    MI_MUTEX FlushLock;
    volatile LONG ReferenceCount;
    volatile LONG MappedViews;
    volatile LONG TruncationViews;
    volatile LONG TruncationViewChanges;
    volatile LONG WritableViews;
    volatile LONG SectionObjects;
    volatile LONG WritableUserViews;
    volatile LONG WritableSections;
    volatile LONG WriteLockedPages;
    ULONG ActiveWriters;
    UCHAR Kind;
    BOOLEAN Reserved;
    BOOLEAN CloseWhenUnused;
    /* Unused without frames: the segment thread deletes it, so no caller's transient reference closes its file */
    BOOLEAN DeleteWhenIdle;
    VOID (*BuildCfgPage)(PVOID Page, ULONG64 Bitmap, BOOLEAN ExportSuppression);
    BOOLEAN CfgInstrumented;
    BOOLEAN CfgSystemDll;
    BOOLEAN CfgExportSuppression;
    UCHAR CfgEntrySize;
    ULONG CfgEntryCount;
    PUCHAR CfgEntries;
    ULONG Protection;
    volatile LONG64 SizeInBytes;
    volatile LONG64 PageCount;
    PVOID volatile ChunkRoot;
    LONG64 CommitCharge;
    MI_FILE_OPS FileOps;
    PVOID FileContext;
    PMI_SEGMENT_LAYOUT Layout;
    ULONG LayoutCount;
    PMI_IMAGE_FIXUPS Fixups;
    struct _MI_SEGMENT *CachedData;
    ULONG64 HeldPage;
    PULONG LargeFrames;
    volatile LONG64 PagesRead;
    volatile LONG64 PagesWritten;
    LIST_ENTRY PendingReads;
    LIST_ENTRY ReadDrains;
    ULONG PendingReadCount;
    ULONG64 ReadGeneration;
    MI_SPINLOCK ReadsLock;
    LIST_ENTRY Reads;
    PMI_CHUNK_INDEX ChunkIndex;
    MI_MUTEX ResetLock;
    MI_VAD_ROOT ResetRoot;
} MI_SEGMENT, *PMI_SEGMENT;

FORCEINLINE
VOID
MiAdjustSegmentCount(_Inout_ volatile LONG *Count, _In_ LONG Delta)
{
    LONG Previous;

    MI_ASSERT(Delta == 1 || Delta == -1);
    Previous = MI_ATOMIC_ADD32(Count, Delta);
    MI_ASSERT(Previous >= (Delta < 0 ? 1 : 0));
    MI_ASSERT(Delta < 0 || Previous < 0x7fffffff);
    UNREFERENCED_PARAMETER(Previous);
}

FORCEINLINE
VOID
MiAdjustTruncationViews(_Inout_ PMI_SEGMENT Segment, _In_ LONG Delta)
{
    MiAdjustSegmentCount(&Segment->TruncationViews, Delta);
    MI_ATOMIC_ADD32(&Segment->TruncationViewChanges, 1);
}

FORCEINLINE
BOOLEAN
MiViewWritesFile(_In_ PMI_VAD Vad)
{
    return (BOOLEAN)(!Vad->CacheView && !MI_VAD_IS_DIRECT(Vad) && !Vad->CopyOnWrite &&
                     MI_PROT_IS_WRITABLE(Vad->Protection));
}

#define MI_IMAGE_WINDOW_MAXIMUM_SLOTS 0x100000ULL

typedef struct _MI_IMAGE_WINDOW
{
    MI_MUTEX Lock;
    ULONG64 Lowest;
    ULONG64 Highest;
    ULONG64 SlotCount;
    PULONG64 Bits;
} MI_IMAGE_WINDOW, *PMI_IMAGE_WINDOW;

VOID MiImageWindowInitialize(_Out_ PMI_IMAGE_WINDOW Window, _In_ ULONG64 Lowest, _In_ ULONG64 Highest);
VOID MiImageWindowUninitialize(_Inout_ PMI_IMAGE_WINDOW Window);
BOOLEAN MiImageWindowReserve(_Inout_ PMI_IMAGE_WINDOW Window, _In_ ULONG64 Size, _In_ ULONG64 HintSlot,
                             _Out_ PULONG64 Base);
BOOLEAN MiImageWindowReserveTopDown(_Inout_ PMI_IMAGE_WINDOW Window, _In_ ULONG64 Size, _In_ ULONG64 TopSlot,
                                    _Out_ PULONG64 Base);
VOID MiImageWindowRelease(_Inout_ PMI_IMAGE_WINDOW Window, _In_ ULONG64 Base, _In_ ULONG64 Size);

NTSTATUS MiSegmentCreate(_Inout_ struct _MI_SYSTEM *System, _In_ UCHAR Kind, _In_ ULONG64 SizeInBytes,
                         _In_ ULONG Protection, _In_opt_ PMI_FILE_OPS FileOps, _In_opt_ PVOID FileContext,
                         _In_opt_ PMI_SEGMENT_LAYOUT Layout, _In_ ULONG LayoutCount, _Out_ PMI_SEGMENT *Segment);
NTSTATUS MiSegmentAdoptFrame(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Page, _In_ ULONG Frame);
NTSTATUS MiSegmentCreateReserved(_Inout_ struct _MI_SYSTEM *System, _In_ ULONG64 SizeInBytes, _In_ ULONG Protection,
                                 _In_opt_ PMI_FILE_OPS FileOps, _In_opt_ PVOID FileContext,
                                 _Out_ PMI_SEGMENT *SegmentOut);
NTSTATUS MiSegmentCommitPages(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 FirstPage, _In_ ULONG64 PageCount);
NTSTATUS MiSegmentCreateLarge(_Inout_ PMI_SYSTEM System, _In_ ULONG64 SizeInBytes, _In_ ULONG Protection,
                              _In_opt_ PMI_FILE_OPS FileOps, _In_opt_ PVOID FileContext,
                              _Out_ PMI_SEGMENT *SegmentOut);
VOID MiSegmentReleaseAdoptedFrame(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Page);
VOID MiSegmentWriteLockFrame(_Inout_ struct _MI_SYSTEM *System, _In_ ULONG Frame);
VOID MiSegmentWriteUnlockFrame(_Inout_ struct _MI_SYSTEM *System, _In_ ULONG Frame);
VOID MiSegmentReference(_Inout_ PMI_SEGMENT Segment);
BOOLEAN MiSegmentTryReference(_Inout_ PMI_SEGMENT Segment);
BOOLEAN MiTlbBatchBegin(_Inout_ PMI_ADDRESS_SPACE Space, _Out_ PMI_TLB_BATCH Batch);
VOID MiTlbBatchCover(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End);
VOID MiTlbBatchEnd(_Inout_ PMI_ADDRESS_SPACE Space, _In_ BOOLEAN Owner);
VOID MiTlbBatchAdd(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG Frame,
                   _In_opt_ PMI_SEGMENT Segment, _In_opt_ PMI_PTE Proto, _In_ BOOLEAN Private);
VOID MiTlbBatchAddClone(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG Frame,
                        _Inout_ struct _MI_CLONE_PAGE *Page);
BOOLEAN MiSegmentDereferenceAndClose(_Inout_ PMI_SEGMENT Segment);
VOID MiSegmentDereferenceAndCut(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset);
VOID MiSegmentCloseWhenUnused(_Inout_ PMI_SEGMENT Segment);
ULONG MiSegmentPurgeUnused(_Inout_ PMI_SYSTEM System, _In_ ULONG MaximumCount);
ULONG MiSegmentTrimUnused(_Inout_ PMI_SYSTEM System);
VOID MiSegmentDereference(_Inout_ PMI_SEGMENT Segment);
VOID MiSegmentDereferenceCloseLater(_Inout_ PMI_SEGMENT Segment);
NTSTATUS MiSegmentExtend(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 NewSizeInBytes);
NTSTATUS MiSegmentFlush(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length);
BOOLEAN MiSegmentPurge(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length);
BOOLEAN MiSegmentPurgeUnmodified(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length);
BOOLEAN MiSegmentPurgeTruncation(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length);
VOID MiSegmentZeroPageTail(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset);
BOOLEAN MiSegmentCut(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ BOOLEAN Discard);
BOOLEAN MiSegmentHoldsFrames(_Inout_ PMI_SEGMENT Segment);
BOOLEAN MiSegmentIsResident(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length);
NTSTATUS MiSegmentMakeResident(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length);
NTSTATUS MiSegmentFaultIn(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Page, _In_ ULONG ReadAhead,
                          _Out_opt_ PBOOLEAN InPage);
NTSTATUS MiSegmentFaultInEx(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Page, _In_ ULONG ReadAhead,
                            _Out_opt_ PBOOLEAN InPage, _Inout_opt_ PMI_FAULT_TRACE Trace);
NTSTATUS MiSegmentMakeResidentBeyond(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length,
                                     _In_ ULONG64 ValidDataLength);
NTSTATUS MiSegmentZeroAbsent(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length);
NTSTATUS MiSegmentPrefetch(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length);
NTSTATUS MiPrefetchVirtualRange(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Base, _In_ ULONG64 Size);
VOID MiSegmentDrainReads(_Inout_ PMI_SEGMENT Segment, _Inout_ PMI_ASYNC_DRAIN Drain);
NTSTATUS MiSegmentMarkDirty(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length);
BOOLEAN MiSegmentCopyResident(_Inout_ PMI_SEGMENT Segment, _Inout_ PVOID Buffer,
                              _In_ ULONG Length);

NTSTATUS MiReadImageSegment(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset,
                            _Out_ PVOID Buffer, _In_ ULONG Length);
BOOLEAN MiImagePageExists(_In_ PMI_SEGMENT Segment, _In_ ULONG64 Page);
NTSTATUS MiCreateImageFixups(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG Length,
                             _In_ ULONG Types, _Out_ PMI_IMAGE_FIXUPS *FixupsOut);
VOID MiDeleteImageFixups(_In_ PMI_IMAGE_FIXUPS Fixups);
BOOLEAN MiPageHasFixups(_In_ const MI_IMAGE_FIXUPS *Fixups, _In_ ULONG64 Page);
BOOLEAN MiSavePageEdges(_Inout_ PMI_IMAGE_FIXUPS Fixups, _In_ ULONG64 PageNumber,
                        _In_reads_bytes_(PAGE_SIZE) const UCHAR *Page);
const MI_FIXUP_ORIGINAL *MiFindPageEdges(_In_ const MI_IMAGE_FIXUPS *Fixups, _In_ ULONG64 PageNumber);
UCHAR MiPageFixupEdges(_In_ const MI_IMAGE_FIXUPS *Fixups, _In_ ULONG64 Page);
VOID MiApplyPageFixups(_In_ const MI_IMAGE_FIXUPS *Fixups, _In_ ULONG64 PageNumber,
                       _Inout_updates_bytes_(PAGE_SIZE) PUCHAR Page,
                       _In_reads_bytes_(MI_FIXUP_EDGE_BYTES) const UCHAR *Before,
                       _In_reads_bytes_(MI_FIXUP_EDGE_BYTES) const UCHAR *After);
NTSTATUS MiRelocateImageSegment(_Inout_ PMI_SEGMENT Segment, _In_ PMI_IMAGE_FIXUPS Fixups, _In_ ULONG64 Delta,
                                _In_ ULONG64 NewBase, _In_ ULONG64 BaseOffset, _In_ ULONG BaseBytes);
NTSTATUS MiDetachImageFromFile(_Inout_ PMI_SEGMENT Segment);
NTSTATUS MiReplaceImagePages(_Inout_ PMI_SEGMENT Segment, _In_reads_(PageCount) PUCHAR *Pages,
                             _In_ ULONG PageCount);

NTSTATUS MiMapView(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_SEGMENT Segment, _Inout_ PULONG64 BaseAddress,
                   _In_ ULONG64 SectionOffset, _Inout_ PULONG64 ViewSize, _In_ ULONG Protection,
                   _In_ ULONG AllocationType);
NTSTATUS MiMapViewEx(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_SEGMENT Segment, _Inout_ PULONG64 BaseAddress,
                     _In_ ULONG64 SectionOffset, _Inout_ PULONG64 ViewSize, _In_ ULONG Protection,
                     _In_ ULONG AllocationType, _In_ ULONG64 HighestAddress, _In_ ULONG MaximumProtection,
                     _In_ BOOLEAN Inherit);
NTSTATUS MiMapViewBounded(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_SEGMENT Segment, _Inout_ PULONG64 BaseAddress,
                          _In_ ULONG64 SectionOffset, _Inout_ PULONG64 ViewSize, _In_ ULONG Protection,
                          _In_ ULONG AllocationType, _In_ ULONG64 LowestAddress, _In_ ULONG64 HighestAddress,
                          _In_ ULONG MaximumProtection, _In_ BOOLEAN Inherit);
NTSTATUS MiUnmapView(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 BaseAddress);
VOID MiFlushStaleViewsLocked(_Inout_ PMI_ADDRESS_SPACE Space);
VOID MiFlushStaleViews(_Inout_ PMI_ADDRESS_SPACE Space);
NTSTATUS MiUnmapViewEx(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 BaseAddress, _In_ BOOLEAN PreservePlaceholder);
NTSTATUS MiMapCacheView(_Inout_ PMI_SEGMENT Segment, _Inout_ PULONG64 BaseAddress,
                        _In_ ULONG64 SectionOffset, _Inout_ PULONG64 ViewSize);
NTSTATUS MiMapLargeSection(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_SEGMENT Segment,
                           _Inout_ PULONG64 BaseAddress, _In_ ULONG64 SectionOffset, _Inout_ PULONG64 ViewSize,
                           _In_ ULONG Protection, _In_ ULONG AllocationType, _In_ ULONG64 HighestAddress,
                           _In_ ULONG MaximumProtection, _In_ BOOLEAN Inherit);
NTSTATUS MiCloneLargeViewLocked(_Inout_ PMI_ADDRESS_SPACE Source, _Inout_ PMI_ADDRESS_SPACE Target,
                                _Inout_ PMI_VAD Vad);
BOOLEAN MiViewProtectionAllowed(_In_ PMI_SEGMENT Segment, _In_ ULONG Maximum, _In_ ULONG Protection);
BOOLEAN MiViewProtectionCompatible(_In_ PMI_VAD Vad, _In_ ULONG Protection);
NTSTATUS MiFlushVirtualMemory(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PULONG64 BaseAddress,
                              _Inout_ PULONG64 RegionSize, _In_ BOOLEAN AcquireFile);
VOID MiCollectRangeModifiedLocked(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 BaseAddress, _In_ ULONG64 Length);
NTSTATUS MiSetRangeModified(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 BaseAddress, _In_ ULONG64 Length);

NTSTATUS MiProtectMappedView(_Inout_ PMI_ADDRESS_SPACE Space, _In_ PMI_VAD Vad, _In_ ULONG64 Start, _In_ ULONG64 End,
                             _In_ ULONG Protection);
NTSTATUS MiSetMappedViewProtection(_Inout_ PMI_ADDRESS_SPACE Space, _In_ PMI_VAD Vad, _In_ ULONG64 Start,
                                   _In_ ULONG64 End, _In_ ULONG Protection);
VOID MiRemoveMappedView(_Inout_ PMI_ADDRESS_SPACE Space, _Inout_ PMI_VAD Vad);
BOOLEAN MiTrimPrototypePage(_Inout_ PMI_ADDRESS_SPACE Space, _In_ PMI_VAD Vad, _In_ ULONG64 VirtualAddress,
                            _Inout_ PMI_PTE Slot, _In_ ULONG TableFrame);
NTSTATUS MiWritePrototypePage(_Inout_ struct _MI_SYSTEM *System, _In_ ULONG Frame);

ULONG MiTrimAddressSpace(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG PageTarget, _In_ BOOLEAN Aggressive);
LONG MiVisitSegmentViews(_Inout_ PMI_ADDRESS_SPACE Space, _In_ PMI_SEGMENT Segment, _In_ ULONG64 Offset,
                         _In_ ULONG64 Length, _In_ BOOLEAN Release);
VOID MiVisitSegment(_Inout_ PMI_SEGMENT Segment, _In_ ULONG64 Offset, _In_ ULONG64 Length, _In_ BOOLEAN Release);
ULONG MiTrimRange(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End);
BOOLEAN MiLockRangeLocked(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _Out_ PULONG64 Next);
ULONG64 MiLockRangePages(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End);
NTSTATUS MiLockRangeAdd(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End);
NTSTATUS MiLockRangeRemove(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End);
NTSTATUS MiUnlockVirtualRange(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 Start, _In_ ULONG64 End);
VOID MiLockRangeReset(_Inout_ PMI_ADDRESS_SPACE Space);
ULONG MiWriteModifiedPages(_Inout_ PMI_SYSTEM System, _In_ ULONG MaximumPages);
ULONG MiWriteModifiedFilePages(_Inout_ PMI_SYSTEM System, _In_ ULONG MaximumPages);

NTSTATUS MiPageFileInitialize(_Out_ PMI_PAGEFILE PageFile, _In_ PMI_PAGEFILE_OPS Ops, _In_opt_ PVOID Context,
                              _In_ ULONG64 SlotCount);
VOID MiPageFileUninitialize(_Inout_ PMI_PAGEFILE PageFile);
ULONG64 MiPageFileReserveSlot(_Inout_ PMI_PAGEFILE PageFile);
VOID MiPageFileReleaseSlot(_Inout_ PMI_PAGEFILE PageFile, _In_ ULONG64 Slot);
NTSTATUS MiPageFileExtend(_Inout_ PMI_PAGEFILE PageFile, _In_ ULONG64 SlotCount);

BOOLEAN MiChargeSystemCommit(_Inout_ PMI_SYSTEM System, _In_ LONG64 Pages, _In_ BOOLEAN Wait);
BOOLEAN MiChargeCommit(_Inout_ PMI_ADDRESS_SPACE Space, _In_ LONG64 Pages);
VOID MiReturnCommit(_Inout_ PMI_ADDRESS_SPACE Space, _In_ LONG64 Pages);
VOID MiTlbInvalidateSpace(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG64 PageCount);
