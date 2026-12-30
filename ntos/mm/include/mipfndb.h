/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/include/mipfndb.h
 * PURPOSE:     Physical page database structures and interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#define MI_FRAME_INVALID          0xFFFFFFFFUL

typedef ULONG_PTR MI_FRAME_NUMBER, *PMI_FRAME_NUMBER;
#define MI_PFN_SHARDS             16
#define MI_PFN_ZONES              2
#define MI_PFN_SHARD_SHIFT        10
#define MI_PFN_LIST_SHARD_SHIFT   10
#define MI_PFN_CPU_CACHES         64
#define MI_PFN_CACHE_DEPTH        64
#define MI_PFN_CACHE_BATCH        32
#define MI_PFN_CACHE_RUN          4

#define MI_PFN_FLAG_LOCK          0x01
#define MI_PFN_FLAG_MODIFIED      0x02
#define MI_PFN_FLAG_PROTOTYPE     0x04
#define MI_PFN_FLAG_DELETED       0x08
#define MI_PFN_FLAG_PAGE_TABLE    0x10
#define MI_PFN_FLAG_IN_FLIGHT     0x20
#define MI_PFN_FLAG_ZEROED        0x40
#define MI_PFN_FLAG_PINNED        0x80

#define MI_HIBERNATE_SKIP         0
#define MI_HIBERNATE_ZERO         1
#define MI_HIBERNATE_SAVE         2

#define MI_ALLOCATE_ZEROED        0x01
#define MI_ALLOCATE_NO_RECLAIM    0x02
#define MI_ALLOCATE_HIGH          0x04
#define MI_ALLOCATE_RESERVE       0x08
#define MI_RUN_BACKOFF            64
#define MI_PFN_CACHE_UNASSIGNED   (-1L)
#define MI_PFN_MODIFIED_EPOCHS    1024

typedef enum _MI_PAGE_STATE
{
    MiPageZeroed = 0,
    MiPageFree,
    MiPageStandby,
    MiPageModified,
    MiPageBad,
    MiPageListCount,
    MiPageActive = MiPageListCount,
    MiPageTransition,
    MiPageCached,
    MiPageUnusable
} MI_PAGE_STATE;

#define MI_PFN_LIST_MODIFIED_FILE MiPageListCount
#define MI_PFN_LIST_COUNT         (MiPageListCount + 1)

typedef struct _MI_PFN
{
    ULONG Flink;
    ULONG Blink;
    volatile LONG ShareCount;
    USHORT ReferenceCount;
    UCHAR State;
    volatile UCHAR Flags;
    ULONG64 PteAddress;
    union
    {
        MI_PTE OriginalPte;
        struct _MI_ADDRESS_SPACE *PageTableOwner;
    };
    union
    {
        ULONG PteFrame;
        ULONG WriteLocks; /* Prototype PFNs only. */
    };
    union
    {
        volatile LONG UsedEntries; /* Page-table PFNs only. */
        volatile LONG CacheFlags;  /* Data PFNs: MI_LEAF_CACHE_MASK or UNASSIGNED. */
    };
} MI_PFN, *PMI_PFN;

C_ASSERT(sizeof(MI_PFN) == 40);

#define MI_PFN_FLAGS(e)            ((UCHAR)MI_ATOMIC_READ8(&(e)->Flags))

typedef struct _MI_PFN_LIST
{
    ULONG Head;
    ULONG Tail;
    volatile LONG64 Count;
} MI_PFN_LIST, *PMI_PFN_LIST;

typedef struct MI_CACHE_ALIGNED _MI_PFN_SHARD
{
    MI_SPINLOCK Lock;
    MI_PFN_LIST List[MI_PFN_LIST_COUNT];
} MI_PFN_SHARD, *PMI_PFN_SHARD;

typedef struct MI_CACHE_ALIGNED _MI_PFN_CPU_CACHE
{
    MI_SPINLOCK Lock;
    ULONG Depth;
    ULONG Rotor;
    ULONG ZeroDepth;
    ULONG64 Allocations;
    ULONG64 Refills;
    ULONG64 Drains;
    ULONG Frame[MI_PFN_CACHE_DEPTH];
    ULONG ZeroFrame[MI_PFN_CACHE_BATCH];
} MI_PFN_CPU_CACHE, *PMI_PFN_CPU_CACHE;

typedef struct _MI_PFN_WINDOW
{
    MI_SPINLOCK Lock;
    ULONG64 Base;
    PMI_PTE *Slot;
    PUCHAR State;
    ULONG SlotCount;
    ULONG Hint;
    ULONG Busy;
    ULONG Stale;
    volatile LONG64 Maps;
    volatile LONG64 Flushes;
} MI_PFN_WINDOW, *PMI_PFN_WINDOW;

struct _MI_PFN_DATABASE;

typedef VOID (*MI_PFN_REPURPOSE_ROUTINE)(_Inout_ struct _MI_PFN_DATABASE *Db, _In_ ULONG Frame);
typedef VOID (*MI_PFN_NOTIFY_ROUTINE)(_Inout_ struct _MI_PFN_DATABASE *Db);
typedef ULONG (*MI_PFN_FLOOR_ROUTINE)(_In_ struct _MI_PFN_DATABASE *Db);

typedef struct _MI_PFN_DATABASE
{
    PMI_PFN Pfn;
    ULONG FrameCount;
    ULONG FirstFrame;
    ULONG CacheCount;
    ULONG RegionShift;
    BOOLEAN RegionRotation;
    MI_PFN_REPURPOSE_ROUTINE Repurpose;
    MI_PFN_NOTIFY_ROUTINE FreeNotify;
    MI_PFN_FLOOR_ROUTINE ReserveFloor;
    PVOID Owner;
    ULONG DirectFrames;
    MI_PFN_WINDOW Window;
    MI_PFN_SHARD Shard[MI_PFN_ZONES * MI_PFN_SHARDS];
    MI_PFN_CPU_CACHE Cache[MI_PFN_CPU_CACHES];
    volatile LONG64 Repurposed;
    ULONG ContiguousHint;
    volatile LONG RunBackoff;
    volatile LONG64 ZeroedOnDemand;
    volatile LONG ModifiedCursor;
    volatile LONG ZeroingPaused;
    volatile LONG *ExecClean;
    volatile LONG64 ModifiedEpoch[MI_PFN_MODIFIED_EPOCHS];
} MI_PFN_DATABASE, *PMI_PFN_DATABASE;

static __inline BOOLEAN
MiPfnTracked(_In_ PMI_PFN_DATABASE Db, _In_ ULONG64 Frame)
{
    return Frame >= Db->FirstFrame && Frame < Db->FrameCount;
}

static __inline volatile LONG64 *
MiPfnModifiedEpoch(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG64 PteAddress)
{
    return &Db->ModifiedEpoch[(PteAddress >> PAGE_SHIFT) & (MI_PFN_MODIFIED_EPOCHS - 1)];
}

static __inline BOOLEAN
MiPfnExecCleanTest(_In_ PMI_PFN_DATABASE Db, _In_ ULONG Frame)
{
    return Db->ExecClean != NULL && MiPfnTracked(Db, Frame) &&
           (MI_ATOMIC_READ32(&Db->ExecClean[(Frame - Db->FirstFrame) >> 5]) &
            (1UL << ((Frame - Db->FirstFrame) & 31))) != 0;
}

static __inline VOID
MiPfnExecCleanSet(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame)
{
    if (Db->ExecClean != NULL && MiPfnTracked(Db, Frame))
        MI_ATOMIC_OR32(&Db->ExecClean[(Frame - Db->FirstFrame) >> 5], 1UL << ((Frame - Db->FirstFrame) & 31));
}

static __inline VOID
MiPfnExecCleanClear(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame)
{
    if (MiPfnExecCleanTest(Db, Frame))
        MI_ATOMIC_AND32(&Db->ExecClean[(Frame - Db->FirstFrame) >> 5], ~(1UL << ((Frame - Db->FirstFrame) & 31)));
}

/* MDL aliases of managed RAM must retain the allocation's cache attributes.
 * Device PFNs outside the RAM database still use the caller's cache type. */
NTSTATUS MiPfnMappingFlags(_Inout_ PMI_PFN_DATABASE Db, _In_ MI_FRAME_NUMBER Frame, _In_ ULONG Flags,
                           _Out_ PULONG MappingFlags);

VOID MiPfnDbInitialize(_Out_ PMI_PFN_DATABASE Db, _In_ PMI_PFN Array, _In_ ULONG FirstFrame, _In_ ULONG FrameCount,
                       _In_ ULONG CpuCount);
VOID MiPfnDbSetExecClean(_Inout_ PMI_PFN_DATABASE Db, _In_ volatile LONG *Bitmap);
VOID MiPfnDbSetDirectFrames(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG64 DirectFrames);
VOID MiPfnDbSetRegionRotation(_Inout_ PMI_PFN_DATABASE Db, _In_ BOOLEAN Enable);
VOID MiPfnWindowAttach(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG64 Base, _In_ PMI_PTE *Slots, _In_ PUCHAR States,
                       _In_ ULONG SlotCount);
PVOID MiPfnWindowMap(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
VOID MiPfnWindowUnmap(_Inout_ PMI_PFN_DATABASE Db, _In_ PVOID Mapping);

static __inline PVOID
MiPfnMapFrame(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame)
{
    if (Frame < Db->DirectFrames)
        return MiArchMapFrame(Frame);
    return MiPfnWindowMap(Db, Frame);
}

static __inline VOID
MiPfnUnmapFrame(_Inout_ PMI_PFN_DATABASE Db, _In_ PVOID Mapping)
{
    if (Db->DirectFrames >= Db->FrameCount)
        MiArchUnmapFrame(Mapping);
    else
        MiPfnWindowUnmap(Db, Mapping);
}
VOID MiPfnMarkInUse(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG FirstFrame, _In_ ULONG Count);
VOID MiPfnDbAddRange(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG FirstFrame, _In_ ULONG Count);
ULONG MiPfnAllocateContiguous(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Count, _In_ ULONG LowestFrame,
                              _In_ ULONG HighestFrame, _In_ ULONG BoundaryFrames);
ULONG MiPfnAllocatePageInRange(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG LowestFrame, _In_ ULONG HighestFrame,
                               _Inout_ PULONG Cursor);
ULONG MiPfnAllocatePage(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Flags);
VOID MiPfnInitializePage(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame, _In_ ULONG64 PteAddress,
                         _In_ ULONG PteFrame, _In_ MI_PTE OriginalPte, _In_ UCHAR Flags);
NTSTATUS MiPfnSetCache(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame, _In_ ULONG Flags);
NTSTATUS MiPfnSetCacheFrames(_Inout_ PMI_PFN_DATABASE Db, _In_reads_(Count) const MI_FRAME_NUMBER *Frames, _In_ ULONG Count,
                         _In_ ULONG Flags);
KIRQL MiPfnLock(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
VOID MiPfnUnlock(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame, _In_ KIRQL OldIrql);
VOID MiPfnLockAtDispatch(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
VOID MiPfnUnlockAtDispatch(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
VOID MiPfnSetModified(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
ULONG MiPfnMarkMappedPagesModified(_Inout_ PMI_PFN_DATABASE Db, _In_ PMI_PTE *Slots, _In_ ULONG Count);
VOID MiPfnShareIncrement(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
VOID MiPfnShareDecrement(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame, _In_ BOOLEAN Delete);
VOID MiPfnShareDecrementEx(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame, _In_ BOOLEAN Delete,
                           _Inout_opt_ PMI_PTE LastShareSlot, _In_ MI_PTE LastShareValue);
BOOLEAN MiPfnShareIncrementIfMapped(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame, _In_ PMI_PTE Slot,
                                    _In_ MI_PTE Expected);
VOID MiPfnReferenceLocked(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
VOID MiPfnDereference(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
BOOLEAN MiPfnReactivate(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame, _In_ ULONG64 PteAddress);
BOOLEAN MiPfnReactivateEx(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame, _In_ ULONG64 PteAddress,
                          _Inout_opt_ PMI_PTE Slot, _In_ MI_PTE Expected, _In_ MI_PTE NewValue);
ULONG MiPfnTakeModified(_Inout_ PMI_PFN_DATABASE Db, _In_ BOOLEAN FilePages);
BOOLEAN MiPfnTakeModifiedFrame(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame, _In_ ULONG64 PteAddress);
BOOLEAN MiPfnClearModified(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
BOOLEAN MiPfnWriteComplete(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame, _In_ MI_PTE NewOriginalPte,
                        _In_ BOOLEAN Success);
VOID MiPfnFreePage(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
ULONG64 MiPfnListCount(_In_ PMI_PFN_DATABASE Db, _In_ UCHAR State);
ULONG64 MiPfnAvailablePages(_In_ PMI_PFN_DATABASE Db);
UCHAR MiPfnHibernationClass(_In_ PMI_PFN_DATABASE Db, _In_ ULONG Frame);
ULONG64 MiPfnPurgeStandby(_Inout_ PMI_PFN_DATABASE Db);
ULONG64 MiPfnDemoteZeroed(_Inout_ PMI_PFN_DATABASE Db);
VOID MiPfnPauseZeroing(_Inout_ PMI_PFN_DATABASE Db, _In_ BOOLEAN Pause);
ULONG64 MiPfnAllocationCount(_In_ PMI_PFN_DATABASE Db);
VOID MiPfnDrainCaches(_Inout_ PMI_PFN_DATABASE Db);
ULONG MiPfnZeroFreePages(_Inout_ PMI_PFN_DATABASE Db, _In_ ULONG MaximumPages);
ULONG MiPfnDbCheck(_In_ PMI_PFN_DATABASE Db);
