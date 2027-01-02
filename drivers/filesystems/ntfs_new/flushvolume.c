/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Write what the streams of a volume still hold in the cache
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

/*
 * A stream grown through the cache keeps its size in memory until cleanup.
 * One of its open files carries the record the size goes to; the reference
 * on that file object keeps the file context alive without the link lock.
 */
static
NTSTATUS
NtfsPersistStreamSize(
    _In_ PVolumeContextBlock VolCB,
    _In_ PStreamContextBlock StreamCB)
{
    PFILE_OBJECT FileObject = NULL;
    PFileContextBlock FileCB;
    PLIST_ENTRY Entry;
    BOOLEAN Acquired;
    BOOLEAN Locked;
    BOOLEAN OnlyDeleting;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&StreamCB->MainResource, TRUE);
    Acquired = NtfsAcquireMetadataSharedUnlessHeld(VolCB);
    Locked = NtfsLockOpenLinks(VolCB);
    OnlyDeleting = !IsListEmpty(&StreamCB->NativeScb.CcbList);
    for (Entry = StreamCB->NativeScb.CcbList.Flink;
         Entry != &StreamCB->NativeScb.CcbList;
         Entry = Entry->Flink)
    {
        PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, StreamEntry);
        PFileContextBlock Candidate = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);

        if (Candidate->DeletePending || (Candidate->CreateOptions & FILE_DELETE_ON_CLOSE))
            continue;
        OnlyDeleting = FALSE;
        if (!Ccb->FileObject || !(ReadULongAcquire(&Ccb->FileObject->Flags) & FO_HANDLE_CREATED))
            continue;
        if (ObReferenceObjectSafeWithTag(Ccb->FileObject, TAG_NTFS))
        {
            FileObject = Ccb->FileObject;
            break;
        }
    }
    NtfsUnlockOpenLinks(VolCB, Locked);
    if (Acquired)
        NtfsReleaseMetadataShared(VolCB);

    /* TODO: a stream whose size stayed pending after its last cleanup failed to persist it has no open file to carry it */
    if (FileObject)
    {
        FileCB = FileObject->FsContext2;
        ASSERT(FileCB != NULL);
        ASSERT(FileCB->StreamCB == StreamCB);
        if (!StreamCB->Deleted)
            Status = NtfsPersistPendingSize(VolCB, FileCB, FALSE);
    }
    else if (StreamCB->SizePending && !StreamCB->Deleted && !StreamCB->DeletePending && !OnlyDeleting)
    {
        Status = STATUS_DEVICE_BUSY;
    }
    ExReleaseResourceLite(&StreamCB->MainResource);
    KeLeaveCriticalRegion();
    if (FileObject)
        ObDereferenceObjectWithTag(FileObject, TAG_NTFS);
    return Status;
}

NTSTATUS
NtfsFlushVolume(
    _In_ PVolumeContextBlock VolCB,
    _In_ BOOLEAN Purge)
{
    PStreamContextBlock *Streams = NULL;
    PLIST_ENTRY Entry;
    ULONG Bucket;
    SIZE_T Capacity = 0;
    SIZE_T StreamCount;
    SIZE_T Index;
    NTSTATUS Status = STATUS_SUCCESS;
    NTSTATUS DiskStatus;

    if (ReadBooleanAcquire(&VolCB->DeviceRemoved))
        return STATUS_VOLUME_DISMOUNTED;

    for (;;)
    {
        StreamCount = 0;
        NtfsLockAllStreamBuckets(VolCB);
        for (Bucket = 0; Bucket < NTFS_STREAM_HASH_BUCKETS; Bucket++)
        {
            for (Entry = VolCB->StreamHash[Bucket].Flink;
                 Entry != &VolCB->StreamHash[Bucket];
                 Entry = Entry->Flink)
            {
                if (StreamCount < Capacity)
                    Streams[StreamCount] = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);
                StreamCount++;
            }
        }
        if (StreamCount <= Capacity)
        {
            for (Index = 0; Index < StreamCount; Index++)
            {
                ASSERT(Streams[Index]->ReferenceCount > 0);
                Streams[Index]->ReferenceCount++;
            }
            NtfsUnlockAllStreamBuckets(VolCB);
            break;
        }
        NtfsUnlockAllStreamBuckets(VolCB);
        if (Streams)
            ExFreePoolWithTag(Streams, TAG_NTFS);
        Capacity = max(StreamCount, Capacity * 2);
        if (Capacity > MAXSIZE_T / sizeof(*Streams))
            return STATUS_INSUFFICIENT_RESOURCES;
        Streams = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(*Streams), TAG_NTFS);
        if (!Streams)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    for (Index = 0; Index < StreamCount; Index++)
    {
        PStreamContextBlock Stream = Streams[Index];
        IO_STATUS_BLOCK IoStatus;
        NTSTATUS StreamStatus = STATUS_SUCCESS;

        if (ReadBooleanAcquire(&VolCB->DeviceRemoved))
            break;

        /* The size goes first: data flushed past a size still in memory is written beyond the recorded file */
        if (ReadBooleanAcquire(&Stream->SizePending))
            StreamStatus = NtfsPersistStreamSize(VolCB, Stream);

        if (Purge)
        {
            KeEnterCriticalRegion();
            ExAcquireResourceExclusiveLite(&Stream->MainResource, TRUE);
        }

        if (!ReadBooleanAcquire(&VolCB->DeviceRemoved))
        {
            CcFlushCache(&Stream->SectionObjectPointers, NULL, 0, &IoStatus);
            if (NT_SUCCESS(StreamStatus))
                StreamStatus = IoStatus.Status;
            if (Purge && NT_SUCCESS(StreamStatus) && !ReadBooleanAcquire(&VolCB->DeviceRemoved))
            {
                ASSERT(ExIsResourceAcquiredExclusiveLite(&Stream->MainResource));
                if (!CcPurgeCacheSection(&Stream->SectionObjectPointers, NULL, 0, UNINITIALIZE_CACHE_MAPS))
                    StreamStatus = STATUS_USER_MAPPED_FILE;
            }
        }

        if (Purge)
        {
            ExReleaseResourceLite(&Stream->MainResource);
            KeLeaveCriticalRegion();
        }
        if (!NT_SUCCESS(StreamStatus) && NT_SUCCESS(Status))
            Status = StreamStatus;
        NtfsDereferenceStreamContext(VolCB, Stream);
    }

    for (; Index < StreamCount; Index++)
        NtfsDereferenceStreamContext(VolCB, Streams[Index]);
    if (Streams)
        ExFreePoolWithTag(Streams, TAG_NTFS);

    if (ReadBooleanAcquire(&VolCB->DeviceRemoved))
        return NT_SUCCESS(Status) ? STATUS_VOLUME_DISMOUNTED : Status;
    DiskStatus = NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
    if (!NT_SUCCESS(DiskStatus) && NT_SUCCESS(Status))
        Status = DiskStatus;
    return Status;
}
