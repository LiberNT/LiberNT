/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Flush a cached size through a live handle when another file name is going away
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/ntfspch.h"
#include <hostrt.h>

static PVOID AllocateSnapshot(POOL_TYPE Pool, SIZE_T Size, ULONG Tag);
#define ExAllocatePoolWithTag AllocateSnapshot
#include "drivers/filesystems/ntfs_new/flushvolume.c"
#undef ExAllocatePoolWithTag
#include "drivers/filesystems/ntfs_new/pnp.c"

static VolumeContextBlock Volume;
static StreamContextBlock Stream, NewStream;
static FileContextBlock First, Second;
static FILE_OBJECT Old, Current;
static DEVICE_OBJECT Storage, Device;
static VPB Vpb;
static PFILE_OBJECT Closing;
static PFileContextBlock ExpectedFile;
static NTSTATUS SizeStatus, CacheStatus, DiskStatus;
static ULONG Sizes, Caches, NewCaches, Purges, Disks;
static BOOLEAN InsertStream, Mapped, Purging;
static enum { Mounted, DuringSize, DuringCache } Removal;

static PVOID AllocateSnapshot(POOL_TYPE Pool, SIZE_T Size, ULONG Tag)
{
    ULONG Index;

    if (InsertStream)
    {
        InsertStream = FALSE;
        for (Index = 0; Index < NTFS_STREAM_BUCKET_LOCKS; Index++)
            HOST_CHECK(!Volume.StreamBucketMutex[Index].Owner);
        InsertTailList(NtfsStreamHashBucket(&Volume, NewStream.FileReference), &NewStream.HashEntry);
    }
    return ExAllocatePoolWithTag(Pool, Size, Tag);
}

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockShared(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfReleasePushLockShared(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { }
VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { KeRaiseIrql(DISPATCH_LEVEL, Irql); }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { KeLowerIrql(Irql); }
VOID NtfsUsnDismountVolume(PVolumeContextBlock VolCB) { HOST_CHECK(VolCB->Dismounted); }

BOOLEAN FASTCALL ObReferenceObjectSafeWithTag(PVOID Object, ULONG Tag)
{
    HOST_CHECK(Volume.OpenLinkMutex.Owner == KeGetCurrentThread());
    HOST_CHECK(ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    if (Object == Closing)
        return FALSE;
    ObReferenceObjectWithTag(Object, Tag);
    return TRUE;
}

NTSTATUS NtfsPersistPendingSize(PVolumeContextBlock VolCB, PFileContextBlock FileCB, BOOLEAN LastHandle)
{
    HOST_CHECK(VolCB == &Volume && FileCB == ExpectedFile && !LastHandle);
    HOST_CHECK(HostObjectReferences == 1);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Stream.MainResource));
    HOST_CHECK(!Volume.OpenLinkMutex.Owner && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!Caches && !Disks);
    Sizes++;
    if (Removal == DuringSize)
        NtfsMarkVolumeRemoved(&Device, VolCB);
    if (NT_SUCCESS(SizeStatus))
        Stream.SizePending = FALSE;
    return SizeStatus;
}

VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Section, PLARGE_INTEGER Offset, ULONG Length, PIO_STATUS_BLOCK Io)
{
    PStreamContextBlock Item = CONTAINING_RECORD(Section, StreamContextBlock, SectionObjectPointers);

    HOST_CHECK(!Offset && !Length);
    HOST_CHECK(!Volume.Dismounted);
    HOST_CHECK(!HostObjectReferences && !Volume.OpenLinkMutex.Owner);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    if (Purging)
        HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Item->MainResource));
    if (Section == &NewStream.SectionObjectPointers)
        NewCaches++;
    else
    {
        HOST_CHECK(Section == &Stream.SectionObjectPointers);
        Caches++;
    }
    if (Removal == DuringCache)
        NtfsMarkVolumeRemoved(&Device, &Volume);
    Io->Status = CacheStatus;
    Io->Information = 0;
}

BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Section, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags)
{
    HOST_CHECK(Section == &Stream.SectionObjectPointers && !Offset && !Length && Flags == UNINITIALIZE_CACHE_MAPS);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Stream.MainResource));
    HOST_CHECK(!Volume.Dismounted && Caches == 1 && NT_SUCCESS(SizeStatus) && NT_SUCCESS(CacheStatus));
    Purges++;
    return !Mapped;
}

NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT Device)
{
    HOST_CHECK(Device == &Storage && Caches == 1);
    Disks++;
    return DiskStatus;
}

VOID NtfsDereferenceStreamContext(PVolumeContextBlock VolCB, PStreamContextBlock Item)
{
    HOST_CHECK(VolCB == &Volume && (Item == &Stream || Item == &NewStream) && Item->ReferenceCount == 2);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Item->MainResource));
    Item->ReferenceCount--;
}

static VOID Attach(PFileContextBlock File, PFILE_OBJECT Object)
{
    File->StreamCB = &Stream;
    File->FileRec = (PNtfsFileRecord)File;
    File->NativeCcb.FileObject = Object;
    Object->Flags = FO_HANDLE_CREATED;
    Object->FsContext2 = File;
    InsertTailList(&Stream.NativeScb.CcbList, &File->NativeCcb.StreamEntry);
}

static VOID Flush(PFileContextBlock Through, NTSTATUS Expected)
{
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Status;

    Sizes = Caches = Disks = 0;
    ExpectedFile = Through;
    Status = NtfsFlushVolume(&Volume, FALSE);
    HOST_CHECK(Status == Expected);
    HOST_CHECK(Sizes == (Through != NULL) && Caches == 1 && Disks == 1);
    HOST_CHECK(Stream.SizePending == (!Through || !NT_SUCCESS(SizeStatus)));
    HOST_CHECK(!HostObjectReferences && Stream.ReferenceCount == 1);
    HOST_CHECK(!Volume.OpenLinkMutex.Owner && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
}

static VOID CheckStreamGrowth(BOOLEAN FailGrowth)
{
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Status;

    Sizes = Caches = NewCaches = Disks = 0;
    NewStream.FileReference = 16;
    NewStream.ReferenceCount = 1;
    InsertStream = TRUE;
    ExpectedFile = &Second;
    Stream.SizePending = TRUE;
    HostPoolFailAfter = FailGrowth ? 1 : -1;
    Status = NtfsFlushVolume(&Volume, FALSE);
    HostPoolFailAfter = -1;
    HOST_CHECK(!InsertStream);
    if (FailGrowth)
    {
        HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(!Sizes && !Caches && !NewCaches && !Disks && Stream.SizePending);
        Flush(&Second, STATUS_SUCCESS);
    }
    else
        HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Sizes == 1 && Caches == 1 && NewCaches == 1 && Disks == 1);
    HOST_CHECK(Stream.ReferenceCount == 1 && NewStream.ReferenceCount == 1);
    HOST_CHECK(!Stream.SizePending && !HostObjectReferences);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    RemoveEntryList(&NewStream.HashEntry);
}

static VOID CheckPurge(NTSTATUS Persistence, NTSTATUS Write, BOOLEAN IsMapped, NTSTATUS Expected)
{
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Status;

    Sizes = Caches = Purges = Disks = 0;
    SizeStatus = Persistence;
    CacheStatus = Write;
    Mapped = IsMapped;
    Stream.SizePending = TRUE;
    ExpectedFile = &Second;
    Status = NtfsFlushVolume(&Volume, TRUE);
    HOST_CHECK(Status == Expected && Sizes == 1 && Caches == 1 && Disks == 1);
    HOST_CHECK(Purges == (NT_SUCCESS(Persistence) && NT_SUCCESS(Write)));
    HOST_CHECK(Stream.SizePending == !NT_SUCCESS(Persistence));
    HOST_CHECK(Stream.ReferenceCount == 1 && !HostObjectReferences);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    SizeStatus = CacheStatus = STATUS_SUCCESS;
    Mapped = FALSE;
    if (!NT_SUCCESS(Expected))
    {
        Caches = Purges = Disks = 0;
        Status = NtfsFlushVolume(&Volume, TRUE);
        HOST_CHECK(Status == STATUS_SUCCESS && Caches == 1 && Purges == 1 && Disks == 1);
        HOST_CHECK(Sizes == 1 + !NT_SUCCESS(Persistence) && !Stream.SizePending);
        HOST_CHECK(Stream.ReferenceCount == 1 && !HostObjectReferences);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    }
}

static VOID Mount(VOID)
{
    ULONG Index;

    RtlZeroMemory(&Volume, sizeof(Volume));
    Vpb.Flags = VPB_MOUNTED;
    Device.Vpb = &Vpb;
    Volume.StorageDevice = &Storage;
    ExInitializeFastMutex(&Volume.VolumeStateMutex);
    ExInitializeFastMutex(&Volume.OpenLinkMutex);
    ExInitializeResourceLite(&Volume.MetadataResource);
    for (Index = 0; Index < NTFS_STREAM_BUCKET_LOCKS; Index++)
        ExInitializeFastMutex(&Volume.StreamBucketMutex[Index]);
    for (Index = 0; Index < NTFS_STREAM_HASH_BUCKETS; Index++)
        InitializeListHead(&Volume.StreamHash[Index]);
    InsertTailList(NtfsStreamHashBucket(&Volume, Stream.FileReference), &Stream.HashEntry);
}

static VOID CheckRemoval(BOOLEAN RemoveDuringSize, NTSTATUS Persistence)
{
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Status;

    Sizes = Caches = NewCaches = Purges = Disks = 0;
    SizeStatus = Persistence;
    Stream.SizePending = TRUE;
    ExpectedFile = &Second;
    NewStream.FileReference = RemoveDuringSize ? 48 : 16;
    NewStream.ReferenceCount = 1;
    InsertTailList(NtfsStreamHashBucket(&Volume, NewStream.FileReference), &NewStream.HashEntry);
    Removal = RemoveDuringSize ? DuringSize : DuringCache;
    Status = NtfsFlushVolume(&Volume, TRUE);
    HOST_CHECK(Status == (NT_SUCCESS(Persistence) ? STATUS_VOLUME_DISMOUNTED : Persistence));
    HOST_CHECK(Volume.Dismounted && !(Vpb.Flags & VPB_MOUNTED));
    HOST_CHECK(Sizes == RemoveDuringSize && !Caches && NewCaches == !RemoveDuringSize && !Purges && !Disks);
    HOST_CHECK(Stream.ReferenceCount == 1 && NewStream.ReferenceCount == 1);
    HOST_CHECK(!Volume.OpenLinkMutex.Owner && !ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    HOST_CHECK(!HostObjectReferences && HostPoolAllocations - HostPoolFrees == Outstanding);
    RemoveEntryList(&NewStream.HashEntry);
    RemoveEntryList(&Stream.HashEntry);
    ExDeleteResourceLite(&Volume.MetadataResource);
    Mount();
    Removal = Mounted;
    SizeStatus = STATUS_SUCCESS;
}

int main(void)
{
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&NewStream.MainResource);
    InitializeListHead(&Stream.NativeScb.CcbList);
    Stream.FileReference = 42;
    Stream.ReferenceCount = 1;
    Mount();
    Attach(&First, &Old);
    Attach(&Second, &Current);

    Stream.SizePending = TRUE;
    Flush(&First, STATUS_SUCCESS);
    Stream.SizePending = TRUE;
    First.DeletePending = TRUE;
    Flush(&Second, STATUS_SUCCESS);
    Stream.SizePending = TRUE;
    SizeStatus = STATUS_IO_DEVICE_ERROR;
    DiskStatus = STATUS_DEVICE_NOT_READY;
    Flush(&Second, STATUS_IO_DEVICE_ERROR);
    DiskStatus = SizeStatus = STATUS_SUCCESS;
    Flush(&Second, STATUS_SUCCESS);
    Stream.SizePending = TRUE;
    First.DeletePending = FALSE;
    First.CreateOptions = FILE_DELETE_ON_CLOSE;
    Flush(&Second, STATUS_SUCCESS);
    Stream.SizePending = TRUE;
    First.CreateOptions = 0;
    Old.Flags = 0;
    Flush(&Second, STATUS_SUCCESS);
    Stream.SizePending = TRUE;
    Old.Flags = FO_HANDLE_CREATED;
    Closing = &Old;
    Flush(&Second, STATUS_SUCCESS);
    Stream.SizePending = TRUE;
    First.DeletePending = TRUE;
    Closing = &Current;
    Flush(NULL, STATUS_DEVICE_BUSY);
    First.DeletePending = FALSE;
    RemoveEntryList(&First.NativeCcb.StreamEntry);
    Stream.SizePending = TRUE;
    Closing = &Current;
    Flush(NULL, STATUS_DEVICE_BUSY);
    Closing = NULL;
    Flush(&Second, STATUS_SUCCESS);
    Stream.SizePending = TRUE;
    RemoveEntryList(&Second.NativeCcb.StreamEntry);
    Flush(NULL, STATUS_DEVICE_BUSY);
    Attach(&Second, &Current);
    Flush(&Second, STATUS_SUCCESS);
    Stream.SizePending = TRUE;
    Second.CreateOptions = FILE_DELETE_ON_CLOSE;
    Flush(NULL, STATUS_SUCCESS);
    Second.CreateOptions = 0;
    Second.DeletePending = TRUE;
    Flush(NULL, STATUS_SUCCESS);
    Second.DeletePending = FALSE;
    Flush(&Second, STATUS_SUCCESS);
    CheckStreamGrowth(FALSE);
    CheckStreamGrowth(TRUE);
    Purging = TRUE;
    CheckPurge(STATUS_SUCCESS, STATUS_SUCCESS, FALSE, STATUS_SUCCESS);
    CheckPurge(STATUS_DISK_FULL, STATUS_SUCCESS, FALSE, STATUS_DISK_FULL);
    CheckPurge(STATUS_SUCCESS, STATUS_IO_DEVICE_ERROR, FALSE, STATUS_IO_DEVICE_ERROR);
    CheckPurge(STATUS_DISK_FULL, STATUS_IO_DEVICE_ERROR, FALSE, STATUS_DISK_FULL);
    CheckPurge(STATUS_SUCCESS, STATUS_SUCCESS, TRUE, STATUS_USER_MAPPED_FILE);
    CheckRemoval(TRUE, STATUS_SUCCESS);
    CheckRemoval(TRUE, STATUS_IO_DEVICE_ERROR);
    CheckRemoval(FALSE, STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
