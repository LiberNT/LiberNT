/*
 * PROJECT:     LiberNT Cache Manager
 * FILE:        ntoskrnl/cc/api/ccmap.c
 * PURPOSE:     Cached file mapping interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "ccnt.h"

static
ULONG64
CcNtSectionSize(_In_ PCC_FILE_SIZES FileSizes)
{
    ULONG64 Size = (ULONG64)max(FileSizes->AllocationSize.QuadPart,
                              FileSizes->FileSize.QuadPart);

    /* Metadata streams use an unbounded VDL: their current size limits the
     * mapped range, not the valid bytes on disk. Preserve the whole last page
     * when faulting it in. FAT initially maps only its 62-byte BPB and then
     * extends that same stream to cover the boot sector and allocation table. */
    if (FileSizes->ValidDataLength.QuadPart == MAXLONGLONG)
        Size = ROUND_UP(Size, (ULONG64)PAGE_SIZE);

    return Size ? Size : PAGE_SIZE;
}

static
VOID
CcNtInitializeCacheMap(
    _In_ PFILE_OBJECT FileObject,
    _In_ PCC_FILE_SIZES FileSizes,
    _In_ BOOLEAN PinAccess,
    _In_opt_ PCACHE_MANAGER_CALLBACKS Callbacks,
    _In_opt_ PCACHE_MANAGER_CALLBACK_FUNCTIONS ExCallbacks,
    _In_ PVOID LazyWriteContext,
    _In_ ULONG Flags)
{
    PSECTION_OBJECT_POINTERS Pointers = FileObject->SectionObjectPointer;
    PCC_NT_PRIVATE Private;
    PCC_NT_MAP NtMap;
    PCC_NT_MAP Fresh = NULL;
    ULONG64 SectionSize;
    NTSTATUS Status;

    ASSERT(Pointers != NULL);

    if (FileObject->PrivateCacheMap != NULL)
        return;

    NtMap = CcNtReferenceMap(Pointers);

    if (NtMap == NULL)
    {
        Fresh = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Fresh), CC_NT_MAP_TAG);
        if (Fresh == NULL)
            ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);

        RtlZeroMemory(Fresh, sizeof(*Fresh));
        Fresh->Pointers = Pointers;
        Fresh->PinAccess = PinAccess;
        if (ExCallbacks != NULL)
        {
            Fresh->ExCallbacks = *ExCallbacks;
            Fresh->ExCallbacksValid = TRUE;
            Fresh->Callbacks.ReleaseFromLazyWrite = ExCallbacks->ReleaseFromLazyWrite;
            Fresh->Callbacks.AcquireForReadAhead = ExCallbacks->AcquireForReadAhead;
            Fresh->Callbacks.ReleaseFromReadAhead = ExCallbacks->ReleaseFromReadAhead;
        }
        else
        {
            ASSERT(Callbacks != NULL);
            Fresh->Callbacks = *Callbacks;
        }
        Fresh->LazyWriteContext = LazyWriteContext;
        Fresh->AllocationSize = FileSizes->AllocationSize;
        Fresh->ReferenceCount = 1;
        KeInitializeEvent(&Fresh->LazyWriteGate, SynchronizationEvent, TRUE);

        SectionSize = CcNtSectionSize(FileSizes);

        Status = MiCreateDataControlArea(FileObject, SectionSize, &Fresh->Control);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Fresh, CC_NT_MAP_TAG);
            ExRaiseStatus(Status);
        }

        ObReferenceObject(FileObject);
        Fresh->FileObject = FileObject;
        CcMapInitialize(&Fresh->Map, &CcNtCache, &CcNtBackingOps, Fresh, SectionSize,
                        (ULONG64)FileSizes->FileSize.QuadPart, (ULONG64)FileSizes->ValidDataLength.QuadPart);
        Fresh->Map.NodeByteSize = sizeof(*Fresh);

        NtMap = CcNtInsertMap(Fresh);
        if (NtMap == Fresh)
            Fresh = NULL;

        if (Fresh != NULL)
        {
            CcMapUninitialize(&Fresh->Map);
            MiDereferenceControlArea(Fresh->Control);
            ObDereferenceObject(Fresh->FileObject);
            ExFreePoolWithTag(Fresh, CC_NT_MAP_TAG);
        }
    }

    Private = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Private), CC_NT_PRIVATE_TAG);
    if (Private == NULL)
    {
        CcNtDereferenceMap(NtMap);
        ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);
    }

    CcReadAheadInitialize(&Private->ReadAhead);
    Private->FileObject = FileObject;
    if (Flags & CC_DISABLE_READ_AHEAD)
        Private->ReadAhead.Disabled = TRUE;
    /* TODO: CC_AGGRESSIVE_UNMAP_BEHIND, CC_DISABLE_WRITE_BEHIND, CC_DISABLE_DIRTY_PAGE_TRACKING, CC_ENABLE_DISK_IO_ACCOUNTING and CC_DISABLE_UNMAP_BEHIND do not change the cache map yet */

    InterlockedIncrement(&NtMap->Map.OpenCount);
    FileObject->PrivateCacheMap = Private;
    CcNtDereferenceMap(NtMap);
}

VOID
NTAPI
CcInitializeCacheMap(
    _In_ PFILE_OBJECT FileObject,
    _In_ PCC_FILE_SIZES FileSizes,
    _In_ BOOLEAN PinAccess,
    _In_ PCACHE_MANAGER_CALLBACKS Callbacks,
    _In_ PVOID LazyWriteContext)
{
    CcNtInitializeCacheMap(FileObject, FileSizes, PinAccess, Callbacks, NULL, LazyWriteContext, 0);
}

VOID
NTAPI
CcInitializeCacheMapEx(
    _In_ PFILE_OBJECT FileObject,
    _In_ PCC_FILE_SIZES FileSizes,
    _In_ BOOLEAN PinAccess,
    _In_ PCACHE_MANAGER_CALLBACKS Callbacks,
    _In_ PVOID LazyWriteContext,
    _In_ ULONG Flags)
{
    CcNtInitializeCacheMap(FileObject, FileSizes, PinAccess, Callbacks, NULL, LazyWriteContext, Flags);
}

VOID
NTAPI
CcInitializeCacheMapEx2(
    _In_ PFILE_OBJECT FileObject,
    _In_ PCC_FILE_SIZES FileSizes,
    _In_ BOOLEAN PinAccess,
    _In_ PCACHE_MANAGER_CALLBACKS_EX AsyncCallbacks,
    _In_ PVOID LazyWriteContext,
    _In_ ULONG Flags)
{
    if (AsyncCallbacks == NULL || AsyncCallbacks->Version != CACHE_MANAGER_CALLBACKS_EX_V1 ||
        AsyncCallbacks->Size < sizeof(CACHE_MANAGER_CALLBACKS_EX))
        ExRaiseStatus(STATUS_INVALID_PARAMETER);

    CcNtInitializeCacheMap(FileObject, FileSizes, PinAccess, NULL, &AsyncCallbacks->Functions, LazyWriteContext, Flags);
}

BOOLEAN
NTAPI
CcUninitializeCacheMap(
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PLARGE_INTEGER TruncateSize,
    _In_opt_ PCACHE_UNINITIALIZE_EVENT UninitializeEvent)
{
    PCC_NT_PRIVATE Private = FileObject->PrivateCacheMap;
    PCC_NT_MAP NtMap = CcNtReferenceFileMap(FileObject);

    if (NtMap == NULL)
    {
        if (UninitializeEvent != NULL)
            KeSetEvent(&UninitializeEvent->Event, IO_NO_INCREMENT, FALSE);

        return FALSE;
    }

    if (TruncateSize != NULL)
    {
        ULONG64 NewSize = (ULONG64)TruncateSize->QuadPart;

        if (NewSize < NtMap->Map.FileSize)
        {
            CcDirtyDiscard(&NtMap->Map, NewSize, (ULONG64)-1);
            CcMapSetSizes(&NtMap->Map, NtMap->Map.SectionSize, NewSize, min(NtMap->Map.ValidDataLength, NewSize));
        }
    }

    if (Private != NULL)
    {
        FileObject->PrivateCacheMap = NULL;
        ExFreePoolWithTag(Private, CC_NT_PRIVATE_TAG);

        if (UninitializeEvent != NULL && NtMap->Map.OpenCount == 1)
            NtMap->UninitializeEvent = &UninitializeEvent->Event;
        else if (UninitializeEvent != NULL)
            KeSetEvent(&UninitializeEvent->Event, IO_NO_INCREMENT, FALSE);

        InterlockedDecrement(&NtMap->Map.OpenCount);
    }
    else if (UninitializeEvent != NULL)
    {
        KeSetEvent(&UninitializeEvent->Event, IO_NO_INCREMENT, FALSE);
    }

    CcNtDereferenceMap(NtMap);
    return TRUE;
}

static
NTSTATUS
CcNtSetFileSizes(
    _In_ PFILE_OBJECT FileObject,
    _In_ PCC_FILE_SIZES FileSizes,
    _Out_ PBOOLEAN Purged)
{
    PCC_NT_MAP NtMap = CcNtReferenceFileMap(FileObject);
    ULONG64 NewFileSize = (ULONG64)FileSizes->FileSize.QuadPart;
    ULONG64 SectionSize;

    *Purged = TRUE;
    if (NtMap == NULL)
        return STATUS_SUCCESS;

    SectionSize = CcNtSectionSize(FileSizes);
    if (SectionSize < NtMap->Map.SectionSize)
        SectionSize = NtMap->Map.SectionSize;

    if (SectionSize > NtMap->Map.SectionSize)
    {
        NTSTATUS Status = MiSegmentExtend(NtMap->Control->Segment, SectionSize);

        if (!NT_SUCCESS(Status))
        {
            CcNtDereferenceMap(NtMap);
            return Status;
        }
    }

    if (NewFileSize < NtMap->Map.FileSize)
    {
        ULONG64 Boundary = (NewFileSize + PAGE_SIZE - 1) & ~((ULONG64)PAGE_SIZE - 1);
        ULONG64 ViewStart = Boundary & ~(ULONG64)CC_VIEW_MASK;
        BOOLEAN Detached;
        BOOLEAN SegmentPurged;

        if (!CcBcbTruncateDetach(&NtMap->Map, ViewStart, Boundary))
        {
            *Purged = FALSE;
        }
        else
        {
            Detached = CcMapDetachViews(&NtMap->Map, Boundary, (ULONG64)-1);
            if (!Detached)
            {
                *Purged = FALSE;
            }
            else
            {
                SegmentPurged = MiSegmentPurgeTruncation(NtMap->Control->Segment, Boundary, 0);
                *Purged = SegmentPurged;
            }
        }
    }

    if (*Purged)
    {
        NtMap->AllocationSize = FileSizes->AllocationSize;
        CcMapSetSizes(&NtMap->Map, SectionSize, NewFileSize, (ULONG64)FileSizes->ValidDataLength.QuadPart);
    }
    CcNtDereferenceMap(NtMap);
    return STATUS_SUCCESS;
}

VOID
NTAPI
CcSetFileSizes(
    _In_ PFILE_OBJECT FileObject,
    _In_ PCC_FILE_SIZES FileSizes)
{
    BOOLEAN Purged;
    NTSTATUS Status = CcNtSetFileSizes(FileObject, FileSizes, &Purged);

    if (!NT_SUCCESS(Status))
        ExRaiseStatus(Status);
    if (!Purged)
        ExRaiseStatus(STATUS_PURGE_FAILED);
}

PFILE_OBJECT
NTAPI
CcGetFileObjectFromSectionPtrs(
    _In_ PSECTION_OBJECT_POINTERS SectionObjectPointer)
{
    PCC_NT_MAP NtMap = CcNtReferenceMap(SectionObjectPointer);
    PFILE_OBJECT FileObject = NULL;

    if (NtMap != NULL)
    {
        FileObject = NtMap->FileObject;
        CcNtDereferenceMap(NtMap);
    }

    return FileObject;
}

/* As CcGetFileObjectFromSectionPtrs, with a reference the caller releases with ObDereferenceObject. */
PFILE_OBJECT
NTAPI
CcGetFileObjectFromSectionPtrsRef(
    _In_ PSECTION_OBJECT_POINTERS SectionObjectPointer)
{
    PCC_NT_MAP NtMap = CcNtReferenceMap(SectionObjectPointer);
    PFILE_OBJECT FileObject = NULL;

    if (NtMap != NULL)
    {
        FileObject = NtMap->FileObject;
        if (FileObject != NULL)
            ObReferenceObject(FileObject);
        CcNtDereferenceMap(NtMap);
    }

    return FileObject;
}

PFILE_OBJECT
NTAPI
CcGetFileObjectFromBcb(
    _In_ PVOID Bcb)
{
    PCC_NT_BCB NtBcb = CC_NT_BCB_FROM_PUBLIC((PPUBLIC_BCB)Bcb);

    return CONTAINING_RECORD(NtBcb->Engine.Map, CC_NT_MAP, Map)->FileObject;
}

VOID
NTAPI
CcSetLogHandleForFile(
    _In_ PFILE_OBJECT FileObject,
    _In_ PVOID LogHandle,
    _In_ PFLUSH_TO_LSN FlushToLsnRoutine)
{
    PCC_NT_MAP NtMap = CcNtReferenceFileMap(FileObject);

    if (NtMap == NULL)
        return;

    NtMap->LogHandle = LogHandle;
    NtMap->FlushToLsn = FlushToLsnRoutine;
    CcNtDereferenceMap(NtMap);
}

LARGE_INTEGER
NTAPI
CcGetLsnForFileObject(
    _In_ PFILE_OBJECT FileObject,
    _Out_opt_ PLARGE_INTEGER OldestLsn)
{
    PCC_NT_MAP NtMap = CcNtReferenceFileMap(FileObject);
    LARGE_INTEGER Result;
    ULONG64 Oldest = 0, Newest = 0;
    ULONG DirtyBcbs;

    if (NtMap != NULL)
    {
        CcBcbDirtyLsns(&NtMap->Map, &Oldest, &Newest, &DirtyBcbs);
        CcNtDereferenceMap(NtMap);
    }

    if (OldestLsn != NULL)
        OldestLsn->QuadPart = (LONGLONG)Oldest;

    Result.QuadPart = (LONGLONG)Newest;
    return Result;
}

typedef struct _CC_NT_DIRTY_SCAN
{
    PFILE_OBJECT FileObject;
    PDIRTY_PAGE_ROUTINE Routine;
    PVOID Context1;
    PVOID Context2;
} CC_NT_DIRTY_SCAN, *PCC_NT_DIRTY_SCAN;

static
VOID
CcNtReportDirtyBcb(
    _In_opt_ PVOID Context,
    _In_ ULONG64 FileOffset,
    _In_ ULONG Length,
    _In_ ULONG64 OldestLsn,
    _In_ ULONG64 NewestLsn)
{
    PCC_NT_DIRTY_SCAN Scan = Context;
    LARGE_INTEGER Offset, Oldest, Newest;

    ASSERT(Scan != NULL && Scan->FileObject != NULL);
    Offset.QuadPart = (LONGLONG)FileOffset;
    Oldest.QuadPart = (LONGLONG)OldestLsn;
    Newest.QuadPart = (LONGLONG)NewestLsn;
    Scan->Routine(Scan->FileObject, &Offset, Length, &Oldest, &Newest, Scan->Context1, Scan->Context2);
}

LARGE_INTEGER
NTAPI
CcGetDirtyPages(
    _In_ PVOID LogHandle,
    _In_ PDIRTY_PAGE_ROUTINE DirtyPageRoutine,
    _In_ PVOID Context1,
    _In_ PVOID Context2)
{
    LARGE_INTEGER Result;
    ULONG64 OldestOverall = 0;
    PCC_NT_MAP Previous = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    ULONG Index;

    for (Index = 0; Index < CC_NT_MAP_BUCKETS; Index++)
    {
        PCC_NT_MAP_BUCKET Bucket = &CcNtMapBuckets[Index];

        KeAcquireSpinLock(&Bucket->Lock, &OldIrql);
        Entry = Bucket->List.Flink;

        while (Entry != &Bucket->List)
        {
            PCC_NT_MAP NtMap = CONTAINING_RECORD(Entry, CC_NT_MAP, Link);
            CC_NT_DIRTY_SCAN Scan;
            ULONG64 Oldest;

            if (NtMap->LogHandle != LogHandle)
            {
                Entry = Entry->Flink;
                continue;
            }

            InterlockedIncrement(&NtMap->ReferenceCount);
            KeReleaseSpinLock(&Bucket->Lock, OldIrql);

            if (Previous != NULL)
                CcNtDereferenceMap(Previous);

            Previous = NtMap;

            Scan.FileObject = NtMap->FileObject;
            Scan.Routine = DirtyPageRoutine;
            Scan.Context1 = Context1;
            Scan.Context2 = Context2;
            Oldest = CcBcbEnumerateDirty(&NtMap->Map, CcNtReportDirtyBcb, &Scan);
            if (Oldest != 0 && (OldestOverall == 0 || Oldest < OldestOverall))
                OldestOverall = Oldest;

            KeAcquireSpinLock(&Bucket->Lock, &OldIrql);
            Entry = NtMap->Link.Flink;
        }

        KeReleaseSpinLock(&Bucket->Lock, OldIrql);
    }

    if (Previous != NULL)
        CcNtDereferenceMap(Previous);

    Result.QuadPart = (LONGLONG)OldestOverall;
    return Result;
}

BOOLEAN
NTAPI
CcIsThereDirtyData(
    _In_ PVPB Vpb)
{
    KIRQL OldIrql;
    BOOLEAN Dirty = FALSE;
    PLIST_ENTRY Entry;
    ULONG Index;

    for (Index = 0; (Index < CC_NT_MAP_BUCKETS) && !Dirty; Index++)
    {
        PCC_NT_MAP_BUCKET Bucket = &CcNtMapBuckets[Index];

        KeAcquireSpinLock(&Bucket->Lock, &OldIrql);
        for (Entry = Bucket->List.Flink; Entry != &Bucket->List && !Dirty; Entry = Entry->Flink)
        {
            PCC_NT_MAP NtMap = CONTAINING_RECORD(Entry, CC_NT_MAP, Link);

            if (NtMap->FileObject->Vpb == Vpb && !(NtMap->FileObject->Flags & FO_TEMPORARY_FILE) &&
                CC_ATOMIC_READ64(&NtMap->Map.DirtyPages) != 0)
            {
                Dirty = TRUE;
            }
        }
        KeReleaseSpinLock(&Bucket->Lock, OldIrql);
    }

    return Dirty;
}

VOID
NTAPI
CcSetAdditionalCacheAttributes(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN DisableReadAhead,
    _In_ BOOLEAN DisableWriteBehind)
{
    PCC_NT_PRIVATE Private = FileObject->PrivateCacheMap;

    UNREFERENCED_PARAMETER(DisableWriteBehind);

    if (Private != NULL)
        Private->ReadAhead.Disabled = DisableReadAhead;
}

VOID
NTAPI
CcSetAdditionalCacheAttributesEx(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(Flags);
}

VOID
NTAPI
CcSetReadAheadGranularity(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG Granularity)
{
    PCC_NT_PRIVATE Private = FileObject->PrivateCacheMap;

    if (Private != NULL && Granularity >= PAGE_SIZE)
        Private->ReadAhead.Granularity = Granularity;
}

VOID
NTAPI
CcSetDirtyPageThreshold(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG DirtyPageThreshold)
{
    PCC_NT_MAP NtMap = CcNtReferenceFileMap(FileObject);

    if (NtMap == NULL)
        return;

    NtMap->Map.DirtyPageThreshold = DirtyPageThreshold;
    CcNtDereferenceMap(NtMap);
}

LARGE_INTEGER
NTAPI
CcGetFlushedValidData(
    _In_ PSECTION_OBJECT_POINTERS SectionObjectPointer,
    _In_ BOOLEAN BcbListHeld)
{
    PCC_NT_MAP NtMap = CcNtReferenceMap(SectionObjectPointer);
    LARGE_INTEGER Result;

    UNREFERENCED_PARAMETER(BcbListHeld);

    Result.QuadPart = MAXLONGLONG;

    if (NtMap != NULL)
    {
        if (CC_ATOMIC_READ64(&NtMap->Map.DirtyPages) != 0)
            Result.QuadPart = 0;

        CcNtDereferenceMap(NtMap);
    }

    return Result;
}

NTSTATUS
NTAPI
CcSetFileSizesEx(
    _In_ PFILE_OBJECT FileObject,
    _In_ PCC_FILE_SIZES FileSizes)
{
    BOOLEAN Purged;
    NTSTATUS Status = CcNtSetFileSizes(FileObject, FileSizes, &Purged);

    if (!NT_SUCCESS(Status))
        ExRaiseStatus(Status);

    return Purged ? STATUS_SUCCESS : STATUS_PURGE_FAILED;
}

BOOLEAN
NTAPI
CcIsThereDirtyDataEx(
    _In_ PVPB Vpb,
    _In_opt_ PULONG NumberOfDirtyPages)
{
    KIRQL OldIrql;
    ULONG64 Dirty = 0;
    PLIST_ENTRY Entry;
    ULONG Index;

    for (Index = 0; Index < CC_NT_MAP_BUCKETS; Index++)
    {
        PCC_NT_MAP_BUCKET Bucket = &CcNtMapBuckets[Index];

        KeAcquireSpinLock(&Bucket->Lock, &OldIrql);
        for (Entry = Bucket->List.Flink; Entry != &Bucket->List; Entry = Entry->Flink)
        {
            PCC_NT_MAP NtMap = CONTAINING_RECORD(Entry, CC_NT_MAP, Link);

            if ((Vpb == NULL || NtMap->FileObject->Vpb == Vpb) && !(NtMap->FileObject->Flags & FO_TEMPORARY_FILE))
                Dirty += CC_ATOMIC_READ64(&NtMap->Map.DirtyPages);
        }
        KeReleaseSpinLock(&Bucket->Lock, OldIrql);
    }

    if (Dirty != 0 && NumberOfDirtyPages != NULL)
        *NumberOfDirtyPages = (Dirty > MAXULONG) ? MAXULONG : (ULONG)Dirty;
    return Dirty != 0;
}

VOID
NTAPI
CcSetParallelFlushFile(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN EnableParallelFlush)
{
    ASSERT(FileObject != NULL);
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(EnableParallelFlush);
    /* TODO: the lazy writer flushes one file at a time, so the hint changes nothing */
}

BOOLEAN
NTAPI
CcIsCacheManagerCallbackNeeded(
    _In_ NTSTATUS Status)
{
    return Status == STATUS_CC_NEEDS_CALLBACK_SECTION_DRAIN;
}

NTSTATUS
NTAPI
CcErrorCallbackRoutine(
    _In_ PCC_ERROR_CALLBACK_CONTEXT Context)
{
    ASSERT(Context != NULL);
    UNREFERENCED_PARAMETER(Context);
    /* TODO: STATUS_CC_NEEDS_CALLBACK_SECTION_DRAIN waits for the lazy writer's section drain on Windows; ours has none to wait for */
    return STATUS_SUCCESS;
}
