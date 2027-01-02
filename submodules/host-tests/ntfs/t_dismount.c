/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failed disk flush leaves the volume mounted and writable, a disk without flush support is dismounted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/dismount.c"
#include "drivers/filesystems/ntfs_new/flushvolume.c"
#include <hostrt.h>

static VolumeContextBlock Volume;
static StreamContextBlock Stream;
static FileContextBlock File;
static FILE_OBJECT Object = { .FsContext = &File };
static DEVICE_OBJECT Device, Disk;
static VPB Vpb;
static ULONG Dismounts, Failed, Closed, Flushes, Gate, CacheFlushes, Purges, Settles, Tracked;
static BOOLEAN RemoveOnWriteback, SpinHeld, Mapped;
static NTSTATUS CacheStatus, FlushStatus, WriteStatus, DiskStatus;

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { HOST_CHECK(Lock == &Volume.MetadataGate); Gate++; }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { HOST_CHECK(Lock == &Volume.MetadataGate); Gate--; }
VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { HOST_CHECK(!SpinHeld); SpinHeld = TRUE; *Irql = KeGetCurrentIrql(); }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { HOST_CHECK(SpinHeld && Irql == KeGetCurrentIrql()); SpinHeld = FALSE; }

NTSTATUS NTAPI FsRtlNotifyVolumeEvent(PFILE_OBJECT FileObject, ULONG Event)
{
    HOST_CHECK(FileObject == &Object && !Volume.VolumeStateMutex.Owner);
    HOST_CHECK(Event == FSRTL_VOLUME_DISMOUNT || Event == FSRTL_VOLUME_DISMOUNT_FAILED);
    Dismounts += Event == FSRTL_VOLUME_DISMOUNT;
    Failed += Event == FSRTL_VOLUME_DISMOUNT_FAILED;
    return STATUS_SUCCESS;
}

VOID NtfsUsnDismountVolume(PVolumeContextBlock VolCB) { HOST_CHECK(VolCB == &Volume && VolCB->Dismounted); Closed++; }

/* Writing back and purging the streams still needs paging writes; only new file writes are stopped */
VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, PIO_STATUS_BLOCK Iosb)
{
    HOST_CHECK(Pointers == &Stream.SectionObjectPointers && !Offset && !Length);
    HOST_CHECK(Volume.Dismounting && Volume.FileWrites.Count == 1 && Volume.PagingWrites.Count == 0);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Stream.MainResource));
    CacheFlushes++;
    Iosb->Status = CacheStatus;
}

BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags)
{
    HOST_CHECK(Pointers == &Stream.SectionObjectPointers && !Offset && !Length && Flags == UNINITIALIZE_CACHE_MAPS);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Stream.MainResource));
    Purges++;
    return !Mapped;
}

VOID NtfsDereferenceStreamContext(PVolumeContextBlock VolCB, PStreamContextBlock StreamCB)
{
    HOST_CHECK(VolCB == &Volume && StreamCB == &Stream && Stream.ReferenceCount == 2);
    Stream.ReferenceCount--;
}

static VOID CheckDisk(PDEVICE_OBJECT Target)
{
    HOST_CHECK(Target == &Disk && Volume.FileWrites.Count == 1 && Volume.PagingWrites.Count == 1);
    HOST_CHECK(!Volume.VolumeStateMutex.Owner && !SpinHeld && Gate == 0);
}

NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT Target)
{
    if (Volume.PagingWrites.Count == 0)
    {
        HOST_CHECK(Target == &Disk && Volume.FileWrites.Count == 1);
        return FlushStatus;
    }
    CheckDisk(Target);
    if (RemoveOnWriteback)
        Volume.DeviceRemoved = Volume.Dismounted = TRUE;
    return WriteStatus;
}

NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT Target)
{
    CheckDisk(Target);
    Flushes++;
    return DiskStatus;
}

NTSTATUS NtfsSettleVolume(PVolumeContextBlock VolCB)
{
    CheckDisk(VolCB->StorageDevice);
    HOST_CHECK(Flushes == 1);
    Settles++;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsUpdateUseTracking(PVolumeContextBlock VolCB)
{
    HOST_CHECK(VolCB == &Volume && VolCB->Dismounted && !Closed && !Volume.VolumeStateMutex.Owner);
    Tracked++;
    return STATUS_SUCCESS;
}

static VOID Reset(NTSTATUS Write, NTSTATUS Media)
{
    ULONG Bucket;

    if (Volume.DismountVpb)
        ExFreePoolWithTag(Volume.DismountVpb, TAG_NTFS);
    RtlZeroMemory(&Volume, sizeof(Volume));
    RtlZeroMemory(&File, sizeof(File));
    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeFastMutex(&Volume.VolumeStateMutex);
    for (Bucket = 0; Bucket < NTFS_STREAM_HASH_BUCKETS; Bucket++)
        InitializeListHead(&Volume.StreamHash[Bucket]);
    for (Bucket = 0; Bucket < NTFS_STREAM_BUCKET_LOCKS; Bucket++)
        ExInitializeFastMutex(&Volume.StreamBucketMutex[Bucket]);
    ExInitializeResourceLite(&Stream.MainResource);
    Stream.ReferenceCount = 1;
    InsertTailList(&Volume.StreamHash[3], &Stream.HashEntry);
    Volume.StorageDevice = &Disk;
    File.IsVolumeOpen = TRUE;
    Vpb.Flags = VPB_MOUNTED;
    WriteStatus = Write;
    DiskStatus = Media;
    RemoveOnWriteback = FALSE;
}

static VOID Dismount(NTSTATUS Expected, ULONG MediaFlushes)
{
    LONG Allocated = HostPoolAllocations - HostPoolFrees;
    BOOLEAN Done = NT_SUCCESS(Expected);

    Dismounts = Failed = Closed = Flushes = CacheFlushes = Purges = Settles = Tracked = 0;
    HOST_CHECK(NtfsDismountVolume(&Device, &Object) == Expected);
    HOST_CHECK(Dismounts == 1 && Failed == !Done && Closed == Done && Flushes == MediaFlushes);
    HOST_CHECK(Settles == Done && Tracked == Done);
    HOST_CHECK(CacheFlushes == 1 && Purges == (CacheStatus == STATUS_SUCCESS) && Stream.ReferenceCount == 1);
    HOST_CHECK(!Volume.Dismounting && Volume.Dismounted == (Done || Volume.DeviceRemoved));
    HOST_CHECK(Volume.FileWrites.Count == Done && Volume.PagingWrites.Count == Done);
    HOST_CHECK(File.DismountedVolume == Done && !!Volume.DismountVpb == Done);
    HOST_CHECK(Vpb.Flags == (Done ? VPB_MOUNTED | VPB_DIRECT_WRITES_ALLOWED : VPB_MOUNTED));
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocated + Done);
    HOST_CHECK(!Volume.VolumeStateMutex.Owner && !SpinHeld && KeGetCurrentIrql() == PASSIVE_LEVEL && !KeAreApcsDisabled());
}

static VOID Refuse(NTSTATUS Expected)
{

    Dismounts = 0;
    HOST_CHECK(NtfsDismountVolume(&Device, &Object) == Expected);
    HOST_CHECK(Dismounts == 0 && !File.DismountedVolume && Volume.FileWrites.Count == 0 && !Volume.VolumeStateMutex.Owner);
}

int main(void)
{
    Device.DeviceExtension = &Volume;
    Device.Vpb = &Vpb;
    Reset(STATUS_DISK_FULL, STATUS_SUCCESS);
    Dismount(STATUS_DISK_FULL, 0);
    WriteStatus = STATUS_SUCCESS;
    DiskStatus = STATUS_IO_DEVICE_ERROR;
    Dismount(STATUS_IO_DEVICE_ERROR, 1);
    DiskStatus = STATUS_SUCCESS;
    Dismount(STATUS_SUCCESS, 1);

    /* A disk without a write cache refuses the flush, but only the media flush may say so */
    Reset(STATUS_SUCCESS, STATUS_INVALID_DEVICE_REQUEST);
    Dismount(STATUS_SUCCESS, 1);
    Reset(STATUS_INVALID_DEVICE_REQUEST, STATUS_SUCCESS);
    Dismount(STATUS_INVALID_DEVICE_REQUEST, 0);
    WriteStatus = STATUS_SUCCESS;
    RemoveOnWriteback = TRUE;
    Dismount(STATUS_VOLUME_DISMOUNTED, 0);

    /* A stream that cannot be written back or purged keeps the volume */
    Reset(STATUS_SUCCESS, STATUS_SUCCESS);
    CacheStatus = STATUS_IO_DEVICE_ERROR;
    Dismount(STATUS_IO_DEVICE_ERROR, 0);
    CacheStatus = STATUS_SUCCESS;
    Mapped = TRUE;
    Dismount(STATUS_USER_MAPPED_FILE, 0);
    Mapped = FALSE;
    FlushStatus = STATUS_DISK_FULL;
    Dismount(STATUS_DISK_FULL, 0);
    FlushStatus = STATUS_SUCCESS;

    Volume.Dismounting = TRUE;
    Refuse(STATUS_DEVICE_BUSY);
    Volume.Dismounting = FALSE;
    HostPoolFailAfter = 0;
    Refuse(STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;
    HOST_CHECK(!Volume.Dismounting);
    Volume.Dismounted = TRUE;
    Refuse(STATUS_VOLUME_DISMOUNTED);
    return HOST_CHECK_DONE();
}
