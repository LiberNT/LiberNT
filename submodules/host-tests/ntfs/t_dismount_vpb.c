/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check volume remount readiness after dismount, cleanup and allocation failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/fsctrl.c"
#include "drivers/filesystems/ntfs_new/volumelock.c"
#include "drivers/filesystems/ntfs_new/ntblockio.c"
#include <hostrt.h>

static DEVICE_OBJECT Device, Storage;
static FILE_OBJECT Object, Stream;
static VolumeContextBlock Volume;
static FileContextBlock File;
static VPB Old, Other;
static ULONG Flushes, FailFlush, Dismounts, RemoveAtFlush;
static ULONG MetadataQueries, LimitChanges;
static NTSTATUS QueryFailure;
static BOOLEAN CleanupOnMetadata, DismountOnMetadata, PrepareDuringFlush;
static ULONGLONG ClusterLimit;
static BOOLEAN SpinHeld, CleanupDuringFlush, UnlockDuringFlush, Tracked;
static PFILE_OBJECT Locking, Fresh;

static NTSTATUS Send(UCHAR Major, BOOLEAN FailPool);
static NTSTATUS Control(PFILE_OBJECT Target, ULONG Code);
static NTSTATUS Resize(PFILE_OBJECT Target, SHRINK_VOLUME_REQUEST_TYPES Action);

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
PIRP NTAPI IoGetTopLevelIrp(VOID) { return (PIRP)FSRTL_CACHE_TOP_LEVEL_IRP; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    if (CleanupOnMetadata && Lock == &Volume.MetadataGate)
    {
        CleanupOnMetadata = FALSE;
        HOST_CHECK(!Volume.VolumeStateMutex.Owner);
        HOST_CHECK(Send(IRP_MJ_CLEANUP, FALSE) == STATUS_SUCCESS);
        HOST_CHECK(File.CleanupComplete);
    }
    if (DismountOnMetadata && Lock == &Volume.MetadataGate)
    {
        DismountOnMetadata = FALSE;
        HOST_CHECK(!Volume.VolumeStateMutex.Owner);
        HOST_CHECK(Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE) == STATUS_SUCCESS);
        HOST_CHECK(Volume.Dismounted);
    }
}
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfAcquirePushLockShared(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfReleasePushLockShared(PEX_PUSH_LOCK Lock) { }
VOID NtfsTxfCleanup(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { }
VOID NtfsRemoveOpenLink(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { }
VOID NtfsUsnFinishClose(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PVOID Captured) { }
VOID NtfsUsnCleanupVolumeOpen(PVolumeContextBlock VolCB, PFILE_OBJECT FileObject) { }
VOID NtfsUsnDismountVolume(PVolumeContextBlock VolCB) { Dismounts++; }

BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Disk) { return FALSE; }
UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume Disk) { return 8; }
UINT64 NtfsVolumeGetClustersInVolume(PNtfsVolume Disk) { return 256; }

VOID NtfsVolumeSetAllocationLimit(PNtfsVolume Disk, ULONGLONG Limit)
{
    HOST_CHECK(Disk == Volume.DiskVolume && !Volume.VolumeStateMutex.Owner);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    ClusterLimit = Limit;
    LimitChanges++;
}

NTSTATUS NtfsVolumeQueryInformation(PNtfsVolume DiskVolume, PNtfsVolumeInformation Information)
{
    HOST_CHECK(DiskVolume == Volume.DiskVolume && !Volume.VolumeStateMutex.Owner);
    MetadataQueries++;
    RtlZeroMemory(Information, sizeof(*Information));
    Information->BytesPerSector = 512;
    Information->BytesPerFileRecordSegment = 32;
    Information->MftValidDataLength = 6 * 32;
    return STATUS_SUCCESS;
}

/* The marks go to the disk, so neither call may come once the device is gone */
NTSTATUS NtfsVolumeSettle(PNtfsVolume DiskVolume)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    HOST_CHECK(DiskVolume == Volume.DiskVolume && !Volume.VolumeStateMutex.Owner);
    HOST_CHECK(!Volume.DeviceRemoved);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsVolumeTrackUse(PNtfsVolume DiskVolume, BOOLEAN Enable)
{
    Tracked = Enable;
    return NtfsVolumeSettle(DiskVolume);
}

PNtfsLogFileService NtfsVolumeGetLFS(PNtfsVolume Disk) { return NULL; }
NTSTATUS NTAPI FsRtlGetSectorSizeInformation(PDEVICE_OBJECT Disk, PFILE_FS_SECTOR_SIZE_INFORMATION Sizes) { return STATUS_NOT_SUPPORTED; }

NTSTATUS NtfsVolumeSetFlags(PNtfsVolume DiskVolume, USHORT Set, USHORT Clear)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    HOST_CHECK(DiskVolume == Volume.DiskVolume && !Volume.VolumeStateMutex.Owner);
    HOST_CHECK(Set == (VOL_DIRTY | VOL_FULL_CHKDSK) && !Clear);
    MetadataQueries++;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsVolumeQueryFlags(PNtfsVolume DiskVolume, PUSHORT Flags)
{
    HOST_CHECK(DiskVolume == Volume.DiskVolume && !Volume.VolumeStateMutex.Owner);
    MetadataQueries++;
    *Flags = VOL_DIRTY;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsVolumeReadBitmap(PNtfsVolume Disk, ULONGLONG Start, PULONGLONG First, PULONGLONG Size,
                              PUCHAR Buffer, PULONG Length)
{
    HOST_CHECK(Disk == Volume.DiskVolume && !Volume.VolumeStateMutex.Owner);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    MetadataQueries++;
    HOST_CHECK(Start == 0 && *Length > 0);
    if (!NT_SUCCESS(QueryFailure))
        return QueryFailure;
    *First = 0;
    *Size = 8;
    *Length = 1;
    *Buffer = 0x34;
    return STATUS_SUCCESS;
}

PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume Disk)
{
    HOST_CHECK(Disk == Volume.DiskVolume && !Volume.VolumeStateMutex.Owner);
    MetadataQueries++;
    return (PNtfsMasterFileTable)Disk;
}

NTSTATUS NtfsMasterFileTableReadFileRecord(PNtfsMasterFileTable Mft, ULONGLONG Requested, PULONGLONG Returned,
                                          PUCHAR Buffer, PULONG Length)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    HOST_CHECK(Mft == (PNtfsMasterFileTable)Volume.DiskVolume && Requested == 5);
    HOST_CHECK(Buffer && *Length == 32);
    if (!NT_SUCCESS(QueryFailure))
        return QueryFailure;
    RtlFillMemory(Buffer, 32, 0xc3);
    *Returned = 5;
    return STATUS_SUCCESS;
}

VOID NTAPI IoRemoveShareAccess(PFILE_OBJECT FileObject, PSHARE_ACCESS Access)
{
    HOST_CHECK(Volume.VolumeStateMutex.Owner == KeGetCurrentThread());
    HOST_CHECK(Access == &Volume.VolumeShareAccess && Access->OpenCount > 0);
    HOST_CHECK(FileObject == &Object || FileObject == Fresh);
    Access->OpenCount--;
}

VOID NtfsUsnCompleteVolumeReads(PVolumeContextBlock VolCB, PFILE_OBJECT FileObject, NTSTATUS Status)
{
    HOST_CHECK(!VolCB->VolumeStateMutex.Owner && VolCB->VolumeLockOwner == FileObject);
    HOST_CHECK(Status == STATUS_VOLUME_DISMOUNTED);
}

VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql)
{
    HOST_CHECK(!SpinHeld);
    SpinHeld = TRUE;
    *Irql = KeGetCurrentIrql();
}

VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql)
{
    HOST_CHECK(SpinHeld);
    SpinHeld = FALSE;
}

NTSTATUS NTAPI FsRtlNotifyVolumeEvent(PFILE_OBJECT FileObject, ULONG Code)
{
    HOST_CHECK(!Volume.VolumeStateMutex.Owner);
    HOST_CHECK(FileObject == &Object || (Fresh && FileObject == Fresh));
    if (Locking)
        HOST_CHECK(Code == FSRTL_VOLUME_LOCK || Code == FSRTL_VOLUME_LOCK_FAILED);
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI IoForwardIrpSynchronously(PDEVICE_OBJECT Lower, PIRP Irp)
{
    HOST_CHECK(Lower == &Storage && !Volume.VolumeStateMutex.Owner && !SpinHeld);
    HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_SURPRISE_REMOVAL);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    return TRUE;
}

static VOID RemoveDevice(VOID)
{
    PIRP Irp = IoAllocateIrp(2, FALSE);
    PIO_STACK_LOCATION Stack;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_SURPRISE_REMOVAL;
    HOST_CHECK(NtfsFsdPnp(&Device, Irp) == STATUS_SUCCESS);
    HOST_CHECK(Volume.Dismounted && !(Old.Flags & VPB_MOUNTED));
    IoFreeIrp(Irp);
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Lower, PIRP Irp)
{
    HOST_CHECK(Lower == &Storage && !Volume.Dismounted);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static VOID CheckControlAfterRemoval(VOID)
{
    PIRP Irp = IoAllocateIrp(2, FALSE);
    PIO_STACK_LOCATION Stack;
    ULONG Completed = HostCompletedIrps;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &Object;
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_DISK_GET_DRIVE_GEOMETRY;
    Irp->IoStatus.Information = 17;
    HOST_CHECK(NtfsFsdDeviceControl(&Device, Irp) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_VOLUME_DISMOUNTED && Irp->IoStatus.Information == 0);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    IoFreeIrp(Irp);
}

NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT Target)
{
    HOST_CHECK(Target == &Storage);
    if (Locking)
        HOST_CHECK(Volume.VolumeLockOwner == Locking && !Volume.Dismounting && !Volume.Dismounted);
    else
        HOST_CHECK(Volume.Dismounting != Volume.Dismounted);
    HOST_CHECK(Storage.Vpb == &Old);
    HOST_CHECK(!Volume.VolumeStateMutex.Owner);
    Flushes++;
    if (Flushes == RemoveAtFlush)
    {
        RemoveAtFlush = 0;
        RemoveDevice();
    }
    if (PrepareDuringFlush)
    {
        PrepareDuringFlush = FALSE;
        HOST_CHECK(Volume.Dismounting && !Volume.Dismounted);
        HOST_CHECK(Resize(&Object, ShrinkPrepare) == STATUS_VOLUME_DISMOUNTED);
    }
    if (CleanupDuringFlush)
    {
        NTSTATUS Status;
        CleanupDuringFlush = FALSE;
        Status = Send(IRP_MJ_CLEANUP, FALSE);
        HOST_CHECK(Status == STATUS_SUCCESS);
        HOST_CHECK(File.CleanupComplete);
    }
    if (UnlockDuringFlush)
    {
        UnlockDuringFlush = FALSE;
        HOST_CHECK(Control(&Object, FSCTL_UNLOCK_VOLUME) == STATUS_SUCCESS);
        HOST_CHECK(!Volume.VolumeLockOwner && !(Old.Flags & VPB_LOCKED));
    }
    return Flushes == FailFlush ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
}

NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT Target)
{
    HOST_CHECK(Target == &Storage && !Volume.VolumeStateMutex.Owner);
    HOST_CHECK(Volume.Dismounting != Volume.Dismounted);
    return STATUS_SUCCESS;
}

static NTSTATUS SendFile(PFILE_OBJECT Target, UCHAR Major, ULONG Code, BOOLEAN FailPool)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    ULONG Completed = HostCompletedIrps;
    BOOLEAN Nested = CleanupDuringFlush || RemoveAtFlush != 0 || UnlockDuringFlush || PrepareDuringFlush;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = Target;
    Stack->MajorFunction = Major;
    Stack->MinorFunction = IRP_MN_USER_FS_REQUEST;
    Stack->Parameters.FileSystemControl.FsControlCode = Code;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 17;
    HostPoolFailAfter = FailPool ? 0 : -1;
    Status = Major == IRP_MJ_CLEANUP ? NtfsFsdCleanup(&Device, Irp) : NtfsFsdFileSystemControl(&Device, Irp);
    HostPoolFailAfter = -1;
    HOST_CHECK(Status == Irp->IoStatus.Status);
    HOST_CHECK(Irp->IoStatus.Information == 0);
    HOST_CHECK(HostCompletedIrps == Completed + (Nested ? 2 : 1));
    HOST_CHECK(!SpinHeld && !Volume.VolumeStateMutex.Owner);
    IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS Send(UCHAR Major, BOOLEAN FailPool)
{
    return SendFile(&Object, Major, FSCTL_DISMOUNT_VOLUME, FailPool);
}

static NTSTATUS Control(PFILE_OBJECT Target, ULONG Code)
{
    NTSTATUS Status;
    Locking = Code == FSCTL_LOCK_VOLUME ? Target : NULL;
    Status = SendFile(Target, IRP_MJ_FILE_SYSTEM_CONTROL, Code, FALSE);
    Locking = NULL;
    return Status;
}

static VOID CheckVolumeQuery(PFILE_OBJECT Target, ULONG Code, NTSTATUS Expected)
{
    union
    {
        NTFS_VOLUME_DATA_BUFFER Data;
        ULONG Dirty;
        VOLUME_BITMAP_BUFFER Bitmap;
        NTFS_FILE_RECORD_INPUT_BUFFER Input;
        NTFS_FILE_RECORD_OUTPUT_BUFFER Record;
    } Output, Before;
    STARTING_LCN_INPUT_BUFFER Start = {0};
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    ULONG Completed = HostCompletedIrps;
    ULONG Queries = MetadataQueries;
    BOOLEAN Nested = DismountOnMetadata;
    NTSTATUS Status;

    RtlFillMemory(&Output, sizeof(Output), 0x5a);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = Target;
    Stack->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    Stack->MinorFunction = IRP_MN_USER_FS_REQUEST;
    Stack->Parameters.FileSystemControl.FsControlCode = Code;
    Stack->Parameters.FileSystemControl.OutputBufferLength = sizeof(Output);
    if (Code == FSCTL_GET_VOLUME_BITMAP)
    {
        Stack->Parameters.FileSystemControl.Type3InputBuffer = &Start;
        Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Start);
        Irp->UserBuffer = &Output;
    }
    else
    {
        Irp->AssociatedIrp.SystemBuffer = &Output;
        if (Code == FSCTL_GET_NTFS_FILE_RECORD)
        {
            Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Output.Input);
            if (Expected == STATUS_BUFFER_OVERFLOW)
                Stack->Parameters.FileSystemControl.OutputBufferLength =
                    FIELD_OFFSET(NTFS_FILE_RECORD_OUTPUT_BUFFER, FileRecordBuffer) + 31;
            Output.Input.FileReferenceNumber.QuadPart = 5;
        }
    }
    RtlCopyMemory(&Before, &Output, sizeof(Output));
    Irp->IoStatus.Information = 17;
    Status = NtfsFsdFileSystemControl(&Device, Irp);
    HOST_CHECK_MSG(Status == Expected && Irp->IoStatus.Status == Expected,
                   "FSCTL %x returned %08x", (unsigned)Code, (unsigned)Status);
    HOST_CHECK(!Volume.VolumeStateMutex.Owner && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(HostCompletedIrps == Completed + (Nested ? 2 : 1));
    HOST_CHECK((MetadataQueries != Queries) == (Expected != STATUS_VOLUME_DISMOUNTED));
    if (NT_ERROR(Expected))
    {
        HOST_CHECK(!Irp->IoStatus.Information && !memcmp(&Output, &Before, sizeof(Output)));
    }
    else if (Code == FSCTL_MARK_VOLUME_DIRTY)
    {
        HOST_CHECK(!Irp->IoStatus.Information && !memcmp(&Output, &Before, sizeof(Output)));
    }
    else if (Code == FSCTL_GET_NTFS_VOLUME_DATA)
    {
        HOST_CHECK(Irp->IoStatus.Information == sizeof(Output.Data) && Output.Data.BytesPerSector == 512);
    }
    else if (Code == FSCTL_GET_VOLUME_BITMAP)
    {
        HOST_CHECK(Irp->IoStatus.Information == FIELD_OFFSET(VOLUME_BITMAP_BUFFER, Buffer) + 1);
        HOST_CHECK(Output.Bitmap.BitmapSize.QuadPart == 8 && Output.Bitmap.Buffer[0] == 0x34);
    }
    else if (Code == FSCTL_GET_NTFS_FILE_RECORD)
    {
        HOST_CHECK(Irp->IoStatus.Information == FIELD_OFFSET(NTFS_FILE_RECORD_OUTPUT_BUFFER, FileRecordBuffer) +
                                                (Expected == STATUS_BUFFER_OVERFLOW ? 31 : 32));
        HOST_CHECK(Output.Record.FileReferenceNumber.QuadPart == 5 && Output.Record.FileRecordLength == 32);
        HOST_CHECK(Output.Record.FileRecordBuffer[0] == 0xc3);
    }
    else
    {
        HOST_CHECK(Irp->IoStatus.Information == sizeof(Output.Dirty) && Output.Dirty == VOLUME_IS_DIRTY);
    }
    Irp->AssociatedIrp.SystemBuffer = NULL;
    IoFreeIrp(Irp);
}

static VOID CheckVolumeQueries(PFILE_OBJECT Target, NTSTATUS Expected)
{
    ULONG Codes[] = {FSCTL_GET_NTFS_VOLUME_DATA, FSCTL_IS_VOLUME_DIRTY,
                     FSCTL_GET_VOLUME_BITMAP, FSCTL_GET_NTFS_FILE_RECORD, FSCTL_MARK_VOLUME_DIRTY};
    ULONG Changes = LimitChanges;
    ULONG Index;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(Codes); Index++)
        CheckVolumeQuery(Target, Codes[Index], Expected);
    Status = Resize(Target, ShrinkPrepare);
    HOST_CHECK_MSG(Status == Expected, "prepare returned %08x instead of %08x", (unsigned)Status, (unsigned)Expected);
    if (NT_SUCCESS(Status))
        HOST_CHECK(Resize(Target, ShrinkAbort) == STATUS_SUCCESS);
    HOST_CHECK(LimitChanges == Changes + (NT_SUCCESS(Expected) ? 2 : 0));
    HOST_CHECK(!Volume.ShrinkOwner && !Volume.ShrinkVolumeSectors && !ClusterLimit);
}

static VOID CheckQueryFailures(VOID)
{
    CheckVolumeQuery(&Object, FSCTL_GET_NTFS_FILE_RECORD, STATUS_BUFFER_OVERFLOW);
    QueryFailure = STATUS_IO_DEVICE_ERROR;
    CheckVolumeQuery(&Object, FSCTL_GET_NTFS_FILE_RECORD, QueryFailure);
    CheckVolumeQuery(&Object, FSCTL_GET_VOLUME_BITMAP, QueryFailure);
    QueryFailure = STATUS_SUCCESS;
}

static VOID Mount(VOID)
{
    ULONG Index;

    RtlZeroMemory(&Volume, sizeof(Volume));
    RtlZeroMemory(&File, sizeof(File));
    RtlZeroMemory(&Object, sizeof(Object));
    Device.DeviceExtension = &Volume;
    Device.Vpb = Storage.Vpb = &Old;
    Old.Type = IO_TYPE_VPB;
    Old.Size = sizeof(VPB);
    Old.Flags = VPB_MOUNTED | VPB_REMOVE_PENDING;
    Old.RealDevice = &Storage;
    Old.DeviceObject = &Device;
    Object.FsContext2 = &File;
    File.IsVolumeOpen = TRUE;
    File.DesiredAccess = FILE_READ_DATA | FILE_WRITE_DATA;
    File.ManageVolumeAccess = TRUE;
    Volume.StorageDevice = &Storage;
    Volume.DiskVolume = (PNtfsVolume)&Volume;
    Volume.OpenHandleCount = 1;
    Volume.StreamFileObject = &Stream;
    ObReferenceObject(&Stream);
    ExInitializeFastMutex(&Volume.VolumeStateMutex);
    ExInitializeFastMutex(&Volume.OpenLinkMutex);
    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeRundownProtection(&Volume.FileWrites);
    ExInitializeRundownProtection(&Volume.PagingWrites);
    for (Index = 0; Index < NTFS_STREAM_BUCKET_LOCKS; Index++)
        ExInitializeFastMutex(&Volume.StreamBucketMutex[Index]);
    for (Index = 0; Index < NTFS_STREAM_HASH_BUCKETS; Index++)
        InitializeListHead(&Volume.StreamHash[Index]);
    Flushes = FailFlush = Dismounts = RemoveAtFlush = 0;
    Tracked = TRUE;
}

static VOID CheckMounted(VOID)
{
    HOST_CHECK(!Volume.Dismounting && !Volume.Dismounted);
    HOST_CHECK(!File.DismountedVolume);
    HOST_CHECK(!Volume.FileWrites.Count && !Volume.PagingWrites.Count);
    HOST_CHECK(!Dismounts && Tracked);
    HOST_CHECK(Volume.StreamFileObject == &Stream && HostObjectReferences == 1);
    HOST_CHECK(Storage.Vpb == &Old);
    HOST_CHECK(Old.Flags == (VPB_MOUNTED | VPB_REMOVE_PENDING));
}

static NTSTATUS Resize(PFILE_OBJECT Target, SHRINK_VOLUME_REQUEST_TYPES Action)
{
    SHRINK_VOLUME_INFORMATION Request = {0};
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    ULONG Completed = HostCompletedIrps;
    BOOLEAN Nested = CleanupOnMetadata || DismountOnMetadata;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = Target;
    Stack->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    Stack->MinorFunction = IRP_MN_USER_FS_REQUEST;
    Stack->Parameters.FileSystemControl.FsControlCode = FSCTL_SHRINK_VOLUME;
    Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Request);
    Request.ShrinkRequestType = Action;
    Request.NewNumberOfSectors = Action == ShrinkPrepare ? 1025 : 0;
    Irp->AssociatedIrp.SystemBuffer = &Request;
    Irp->IoStatus.Information = 17;
    Status = NtfsFsdFileSystemControl(&Device, Irp);
    HOST_CHECK(Status == Irp->IoStatus.Status && !Irp->IoStatus.Information);
    HOST_CHECK(HostCompletedIrps == Completed + (Nested ? 2 : 1));
    HOST_CHECK(!Volume.VolumeStateMutex.Owner && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    Irp->AssociatedIrp.SystemBuffer = NULL;
    IoFreeIrp(Irp);
    return Status;
}

static VOID CheckShrinkLock(VOID)
{
    FILE_OBJECT Another = {0};
    FileContextBlock Next = {0};

    Mount();
    Volume.VolumeHandleCount = Volume.VolumeShareAccess.OpenCount = 1;
    ClusterLimit = LimitChanges = 0;
    HOST_CHECK(Resize(&Object, ShrinkPrepare) == STATUS_SUCCESS);
    FailFlush = 1;
    HOST_CHECK(Control(&Object, FSCTL_LOCK_VOLUME) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(!Volume.VolumeLockOwner && ClusterLimit == 128 && LimitChanges == 1);
    HOST_CHECK(Volume.ShrinkOwner == &Object && Volume.ShrinkVolumeSectors == 1024);

    HOST_CHECK(Control(&Object, FSCTL_LOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(Resize(&Object, ShrinkAbort) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Control(&Object, FSCTL_UNLOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(!Volume.ShrinkOwner && !Volume.ShrinkVolumeSectors && !ClusterLimit && LimitChanges == 2);

    Fresh = &Another;
    Another.FsContext2 = &Next;
    Next.IsVolumeOpen = TRUE;
    Next.ManageVolumeAccess = TRUE;
    Volume.VolumeHandleCount++;
    Volume.VolumeShareAccess.OpenCount++;
    HOST_CHECK(NtfsAddOpenHandle(&Volume) == STATUS_SUCCESS);
    HOST_CHECK(Resize(&Another, ShrinkPrepare) == STATUS_SUCCESS);
    HOST_CHECK(Send(IRP_MJ_CLEANUP, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Volume.ShrinkOwner == &Another && ClusterLimit == 128 && LimitChanges == 3);
    HOST_CHECK(Resize(&Another, ShrinkAbort) == STATUS_SUCCESS);
    HOST_CHECK(!Volume.ShrinkOwner && !Volume.ShrinkVolumeSectors && !ClusterLimit && LimitChanges == 4);
    HOST_CHECK(SendFile(&Another, IRP_MJ_CLEANUP, 0, FALSE) == STATUS_SUCCESS);
    Fresh = NULL;
    CheckMounted();
    ObDereferenceObject(&Stream);
}

static VOID CheckShrinkCleanup(BOOLEAN Early)
{
    NTSTATUS Status;

    Mount();
    Volume.VolumeHandleCount = 1;
    Volume.VolumeShareAccess.OpenCount = 1;
    ClusterLimit = LimitChanges = 0;
    CleanupOnMetadata = Early;
    Status = Resize(&Object, ShrinkPrepare);
    if (Early)
    {
        HOST_CHECK_MSG(Status == STATUS_FILE_CLOSED, "prepare after cleanup returned %08x", (unsigned)Status);
        HOST_CHECK(!CleanupOnMetadata && !LimitChanges);
    }
    else
    {
        HOST_CHECK(Status == STATUS_SUCCESS);
        HOST_CHECK(Volume.ShrinkOwner == &Object && Volume.ShrinkVolumeSectors == 1024);
        HOST_CHECK(ClusterLimit == 128 && LimitChanges == 1);
        HOST_CHECK(Resize(&Object, ShrinkAbort) == STATUS_SUCCESS);
        HOST_CHECK(!Volume.ShrinkOwner && !Volume.ShrinkVolumeSectors && !ClusterLimit);
        HOST_CHECK(Resize(&Object, ShrinkPrepare) == STATUS_SUCCESS);
        HOST_CHECK(ClusterLimit == 128 && LimitChanges == 3);
        HOST_CHECK(Send(IRP_MJ_CLEANUP, FALSE) == STATUS_SUCCESS);
        HOST_CHECK(LimitChanges == 4);
    }
    HOST_CHECK(File.CleanupComplete && !Volume.OpenHandleCount && !Volume.VolumeHandleCount);
    HOST_CHECK(!Volume.ShrinkOwner && !Volume.ShrinkVolumeSectors && !ClusterLimit);
    CheckMounted();
    ObDereferenceObject(&Stream);
}

static VOID CheckRemount(VOID)
{
    PVPB Next = Storage.Vpb;
    HOST_CHECK(Volume.Dismounted && !Volume.Dismounting);
    HOST_CHECK(Volume.OpenHandleCount == 0 && File.CleanupComplete);
    HOST_CHECK(Dismounts == 1 && !Tracked);
    HOST_CHECK(Volume.StreamFileObject == NULL);
    HOST_CHECK(HostObjectReferences == 0);
    NtfsReleaseDismountedVolume(&Device);
    HOST_CHECK(HostObjectReferences == 0);
    HOST_CHECK(Device.Vpb == &Old && !(Old.Flags & (VPB_MOUNTED | VPB_LOCKED | VPB_DIRECT_WRITES_ALLOWED)));
    HOST_CHECK(Next && Next != &Old);
    if (Next && Next != &Old && Next != &Other)
    {
        HOST_CHECK(Next->Type == IO_TYPE_VPB && Next->Size == sizeof(VPB));
        HOST_CHECK(Next->RealDevice == &Storage && !Next->DeviceObject);
        HOST_CHECK(Next->Flags == VPB_REMOVE_PENDING);
        ExFreePoolWithTag(Next, TAG_NTFS);
    }
}

static VOID CheckDismountDuringQuery(ULONG Code)
{
    Mount();
    Volume.VolumeHandleCount = 1;
    Volume.VolumeShareAccess.OpenCount = 1;
    DismountOnMetadata = TRUE;
    CheckVolumeQuery(&Object, Code, STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(!DismountOnMetadata && Volume.Dismounted);
    if (DismountOnMetadata)
    {
        DismountOnMetadata = FALSE;
        HOST_CHECK(Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE) == STATUS_SUCCESS);
    }
    HOST_CHECK(Send(IRP_MJ_CLEANUP, FALSE) == STATUS_SUCCESS);
    CheckRemount();
}

static VOID CheckShrinkDismount(BOOLEAN DuringFlush)
{
    Mount();
    Volume.VolumeHandleCount = 1;
    Volume.VolumeShareAccess.OpenCount = 1;
    ClusterLimit = LimitChanges = 0;
    if (DuringFlush)
    {
        PrepareDuringFlush = TRUE;
        HOST_CHECK(Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE) == STATUS_SUCCESS);
        HOST_CHECK(!PrepareDuringFlush);
    }
    else
    {
        DismountOnMetadata = TRUE;
        HOST_CHECK(Resize(&Object, ShrinkPrepare) == STATUS_VOLUME_DISMOUNTED);
        HOST_CHECK(!DismountOnMetadata);
    }
    HOST_CHECK(Volume.Dismounted && !LimitChanges && !ClusterLimit);
    HOST_CHECK(!Volume.ShrinkOwner && !Volume.ShrinkVolumeSectors);
    HOST_CHECK(Send(IRP_MJ_CLEANUP, FALSE) == STATUS_SUCCESS);
    CheckRemount();
}

static VOID CheckUnlock(BOOLEAN CloseOldFirst)
{
    FILE_OBJECT Another = {0};
    FileContextBlock Next = {0};

    Mount();
    Volume.VolumeHandleCount = 1;
    Volume.VolumeShareAccess.OpenCount = 1;
    HOST_CHECK(Control(&Object, FSCTL_UNLOCK_VOLUME) == STATUS_NOT_LOCKED);
    HOST_CHECK(Control(&Object, FSCTL_IS_VOLUME_MOUNTED) == STATUS_SUCCESS);
    CheckQueryFailures();
    CheckVolumeQueries(&Object, STATUS_SUCCESS);
    HOST_CHECK(Control(&Object, FSCTL_LOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(Control(&Object, FSCTL_IS_VOLUME_MOUNTED) == STATUS_VOLUME_DISMOUNTED);
    CheckVolumeQueries(&Object, STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Control(&Object, FSCTL_LOCK_VOLUME) == STATUS_ACCESS_DENIED);
    HOST_CHECK(Control(&Object, FSCTL_UNLOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(Control(&Object, FSCTL_IS_VOLUME_MOUNTED) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Control(&Object, FSCTL_LOCK_VOLUME) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Control(&Object, FSCTL_UNLOCK_VOLUME) == STATUS_VOLUME_DISMOUNTED);
    CheckVolumeQueries(&Object, STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, FALSE) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, TRUE) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Flushes == 1 && NtfsQueryVolumeOpenState(&Volume) == STATUS_SUCCESS);

    Fresh = &Another;
    Another.FsContext2 = &Next;
    Next.IsVolumeOpen = TRUE;
    Next.ManageVolumeAccess = TRUE;
    Volume.VolumeHandleCount++;
    Volume.VolumeShareAccess.OpenCount++;
    HOST_CHECK(NtfsAddOpenHandle(&Volume) == STATUS_SUCCESS);
    HOST_CHECK(Control(Fresh, FSCTL_IS_VOLUME_MOUNTED) == STATUS_SUCCESS);
    CheckVolumeQueries(Fresh, STATUS_SUCCESS);
    HOST_CHECK(Resize(Fresh, ShrinkPrepare) == STATUS_SUCCESS);
    HOST_CHECK(Resize(&Object, ShrinkAbort) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Volume.ShrinkOwner == Fresh && Volume.ShrinkVolumeSectors == 1024 && ClusterLimit == 128);
    HOST_CHECK(Resize(Fresh, ShrinkAbort) == STATUS_SUCCESS);
    HOST_CHECK(NtfsAddOpenHandle(&Volume) == STATUS_SUCCESS);
    HOST_CHECK(Control(Fresh, FSCTL_LOCK_VOLUME) == STATUS_ACCESS_DENIED);
    NtfsRemoveOpenHandle(&Volume);
    HOST_CHECK(Control(Fresh, FSCTL_LOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(Volume.VolumeLockOwner == Fresh && (Old.Flags & VPB_LOCKED));
    CheckVolumeQueries(&Object, STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Control(&Object, FSCTL_UNLOCK_VOLUME) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, TRUE) == STATUS_VOLUME_DISMOUNTED);
    if (CloseOldFirst)
    {
        HOST_CHECK(Send(IRP_MJ_CLEANUP, FALSE) == STATUS_SUCCESS);
        HOST_CHECK(Volume.VolumeLockOwner == Fresh && (Old.Flags & VPB_LOCKED));
        HOST_CHECK(Volume.OpenHandleCount == 1 && Volume.VolumeHandleCount == 1);
    }
    HOST_CHECK(Control(Fresh, FSCTL_UNLOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(SendFile(Fresh, IRP_MJ_CLEANUP, 0, FALSE) == STATUS_SUCCESS);
    Fresh = NULL;
    if (!CloseOldFirst)
    {
        HOST_CHECK(Control(&Object, FSCTL_LOCK_VOLUME) == STATUS_VOLUME_DISMOUNTED);
        HOST_CHECK(Send(IRP_MJ_CLEANUP, FALSE) == STATUS_SUCCESS);
    }
    HOST_CHECK(Flushes == 2 && !Volume.OpenHandleCount && !Volume.VolumeHandleCount && !Volume.VolumeLockOwner);
    HOST_CHECK(!Volume.VolumeShareAccess.OpenCount);
    CheckMounted();
    ObDereferenceObject(&Stream);
}

static VOID CheckDismountAfterUnlock(VOID)
{
    Mount();
    HOST_CHECK(Control(&Object, FSCTL_LOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(Control(&Object, FSCTL_UNLOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(Control(&Object, FSCTL_DISMOUNT_VOLUME) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Flushes == 1 && !Dismounts && !Volume.Dismounted);
    HOST_CHECK(Send(IRP_MJ_CLEANUP, FALSE) == STATUS_SUCCESS);
    if (Volume.Dismounted)
        CheckRemount();
    else
    {
        CheckMounted();
        ObDereferenceObject(&Stream);
    }
}

static VOID CheckCloseLocked(VOID)
{
    Mount();
    HOST_CHECK(Control(&Object, FSCTL_LOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(!Tracked);
    HOST_CHECK(Send(IRP_MJ_CLEANUP, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(!Volume.VolumeLockOwner);
    CheckMounted();
    ObDereferenceObject(&Stream);
}

static VOID CheckUnlockAfterDismount(VOID)
{
    Mount();
    HOST_CHECK(Control(&Object, FSCTL_LOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(Control(&Object, FSCTL_DISMOUNT_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(Control(&Object, FSCTL_DISMOUNT_VOLUME) == STATUS_VOLUME_DISMOUNTED);
    CheckVolumeQueries(&Object, STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Storage.Vpb == &Old && (Old.Flags & VPB_LOCKED));
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Control(&Object, FSCTL_UNLOCK_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(Storage.Vpb != &Old);
    HOST_CHECK(!(Old.Flags & (VPB_MOUNTED | VPB_LOCKED | VPB_DIRECT_WRITES_ALLOWED)));
    HOST_CHECK(Volume.OpenHandleCount == 1 && Volume.StreamFileObject == &Stream);
    HOST_CHECK(!File.CleanupComplete && HostObjectReferences == 1);
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, FALSE) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, TRUE) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Control(&Object, FSCTL_DISMOUNT_VOLUME) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Send(IRP_MJ_CLEANUP, TRUE) == STATUS_SUCCESS);
    CheckRemount();
}

static VOID CheckUnlockDuringDismount(VOID)
{
    Mount();
    HOST_CHECK(Control(&Object, FSCTL_LOCK_VOLUME) == STATUS_SUCCESS);
    UnlockDuringFlush = TRUE;
    HOST_CHECK(Control(&Object, FSCTL_DISMOUNT_VOLUME) == STATUS_SUCCESS);
    HOST_CHECK(!UnlockDuringFlush && Volume.Dismounted && !Volume.Dismounting);
    HOST_CHECK(Storage.Vpb != &Old && !(Old.Flags & (VPB_MOUNTED | VPB_DIRECT_WRITES_ALLOWED)));
    HOST_CHECK(Volume.OpenHandleCount == 1 && !File.CleanupComplete);
    HOST_CHECK(!Volume.VolumeLockOwner);
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, FALSE) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, TRUE) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Send(IRP_MJ_CLEANUP, TRUE) == STATUS_SUCCESS);
    CheckRemount();
}

static VOID CheckRemoval(ULONG AtFlush)
{
    NTSTATUS Status;
    ULONG Expected = AtFlush ? AtFlush : 2;

    Mount();
    RemoveAtFlush = AtFlush;
    Status = Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE);
    if (AtFlush)
    {
        HOST_CHECK(Status == STATUS_VOLUME_DISMOUNTED && !File.DismountedVolume);
    }
    else
    {
        HOST_CHECK(Status == STATUS_SUCCESS && File.DismountedVolume);
        HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, TRUE) == STATUS_SUCCESS);
        HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, FALSE) == STATUS_SUCCESS);
        RemoveDevice();
    }
    HOST_CHECK(!Volume.Dismounting && Volume.Dismounted);
    HOST_CHECK(!(Old.Flags & (VPB_DIRECT_WRITES_ALLOWED | VPB_MOUNTED)));
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, TRUE) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(NtfsCheckVolumeIoAccess(&Volume, &File, &Object, FALSE) == STATUS_VOLUME_DISMOUNTED);
    CheckControlAfterRemoval();
    HOST_CHECK(NtfsFlushVolume(&Volume, FALSE) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Flushes == Expected);
    HOST_CHECK(Send(IRP_MJ_CLEANUP, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(!Volume.OpenHandleCount && !Volume.StreamFileObject && !HostObjectReferences);
    HOST_CHECK(Flushes == Expected && Storage.Vpb == &Old);
    if (Storage.Vpb != &Old)
        ExFreePoolWithTag(Storage.Vpb, TAG_NTFS);
}

int main(void)
{
    static FILE_OBJECT Second;
    static FileContextBlock SecondFile;
    NTSTATUS Status;
    ULONG Allocations = HostPoolAllocations, Frees = HostPoolFrees;

    Mount();
    CleanupDuringFlush = TRUE;
    Status = Control(&Object, FSCTL_LOCK_VOLUME);
    HOST_CHECK(Status == STATUS_FILE_CLOSED);
    HOST_CHECK(Flushes == 1 && File.CleanupComplete && !Volume.OpenHandleCount);
    HOST_CHECK(!Volume.VolumeLockOwner && NtfsQueryVolumeOpenState(&Volume) == STATUS_SUCCESS);
    CheckMounted();
    ObDereferenceObject(&Stream);

    Mount();
    Status = Send(IRP_MJ_FILE_SYSTEM_CONTROL, TRUE);
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);
    CheckMounted();
    HOST_CHECK(Flushes == 0);

    FailFlush = 1;
    Status = Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE);
    HOST_CHECK(Status == STATUS_IO_DEVICE_ERROR);
    CheckMounted();
    FailFlush = Flushes + 2;
    Status = Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE);
    HOST_CHECK(Status == STATUS_IO_DEVICE_ERROR);
    CheckMounted();
    HOST_CHECK(HostPoolAllocations - Allocations == HostPoolFrees - Frees);
    Status = Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(File.DismountedVolume && (Old.Flags & VPB_DIRECT_WRITES_ALLOWED));
    HOST_CHECK(Storage.Vpb == &Old && (Old.Flags & VPB_MOUNTED));
    Status = Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE);
    HOST_CHECK(Status == STATUS_VOLUME_DISMOUNTED);
    Status = Send(IRP_MJ_CLEANUP, TRUE);
    HOST_CHECK(Status == STATUS_SUCCESS);
    CheckRemount();

    Mount();
    Status = Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE);
    HOST_CHECK(Status == STATUS_SUCCESS);
    Storage.Vpb = &Other;
    Status = Send(IRP_MJ_CLEANUP, FALSE);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Storage.Vpb == &Other);
    CheckRemount();

    Mount();
    CleanupDuringFlush = TRUE;
    Status = Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE);
    HOST_CHECK(Status == STATUS_SUCCESS);
    CheckRemount();

    Mount();
    Volume.OpenHandleCount++;
    Second.FsContext2 = &SecondFile;
    SecondFile.IsVolumeOpen = TRUE;
    CleanupDuringFlush = TRUE;
    Status = Send(IRP_MJ_FILE_SYSTEM_CONTROL, FALSE);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Volume.OpenHandleCount == 1 && !SecondFile.CleanupComplete);
    HOST_CHECK(Volume.StreamFileObject == &Stream && HostObjectReferences == 1);
    Status = SendFile(&Second, IRP_MJ_CLEANUP, 0, FALSE);
    HOST_CHECK(Status == STATUS_SUCCESS && SecondFile.CleanupComplete);
    CheckRemount();
    CheckDismountDuringQuery(FSCTL_GET_VOLUME_BITMAP);
    CheckDismountDuringQuery(FSCTL_GET_NTFS_FILE_RECORD);
    CheckDismountDuringQuery(FSCTL_GET_NTFS_VOLUME_DATA);
    CheckDismountDuringQuery(FSCTL_IS_VOLUME_DIRTY);
    CheckDismountDuringQuery(FSCTL_MARK_VOLUME_DIRTY);
    CheckShrinkLock();
    CheckShrinkCleanup(FALSE);
    CheckShrinkCleanup(TRUE);
    CheckShrinkDismount(TRUE);
    CheckShrinkDismount(FALSE);
    CheckRemoval(1);
    CheckRemoval(2);
    CheckRemoval(0);
    CheckUnlock(FALSE);
    CheckUnlock(TRUE);
    CheckCloseLocked();
    CheckDismountAfterUnlock();
    CheckUnlockAfterDismount();
    CheckUnlockDuringDismount();
    HOST_CHECK(HostPoolAllocations - Allocations == HostPoolFrees - Frees);
    return HOST_CHECK_DONE();
}
