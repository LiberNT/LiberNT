/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a write-through rename is on the disk before it completes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/setinfo.c"
#include "drivers/filesystems/ntfs_new/fileinfo.c"
#include "drivers/filesystems/ntfs_new/flush.c"
#include <hostrt.h>

struct NtfsFileRecord
{
    FileRecordHeader Header;
};

static VolumeContextBlock Volume;
static FileContextBlock File;
static StreamContextBlock Stream, Parent;
static NtfsFileRecord Record, Renamed;
static FILE_OBJECT Object;
static DEVICE_OBJECT Device, Storage;
static ULONG Steps, RenamedAt, MetadataAt, MediaAt;
static NTSTATUS RenameResult, MetadataResult, MediaResult;
static BOOLEAN RemoveInFlush;

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Disk) { return FALSE; }
PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume Disk) { return (PNtfsMasterFileTable)Disk; }
ULONG NtfsFileRecordGetNumber(PNtfsFileRecord Rec) { return 42; }
PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Rec) { return &Rec->Header; }
VOID NtfsFileRecordDestroy(PNtfsFileRecord Rec) { HOST_CHECK(Rec == &Renamed); }
NTSTATUS NtfsFileRecordRefresh(PNtfsFileRecord Rec, PNtfsFileRecord Fresh) { return STATUS_SUCCESS; }
NTSTATUS NtfsPersistPendingSize(PVolumeContextBlock VolCB, PFileContextBlock FileCB, BOOLEAN Last) { return STATUS_SUCCESS; }
NTSTATUS NtfsTxfCheckNewName(PVolumeContextBlock VolCB, PCUNICODE_STRING Name) { return STATUS_SUCCESS; }
VOID NtfsDereferenceStreamContext(PVolumeContextBlock VolCB, PStreamContextBlock StreamCB) { HOST_CHECK(StreamCB == &Parent); }

VOID NtfsEvictCachedRecord(PVolumeContextBlock VolCB, PCWSTR Name, USHORT Length, BOOLEAN Freed) { }
VOID NtfsRecordNameMissing(PVolumeContextBlock VolCB, PCWSTR Name, USHORT Length) { }
VOID NtfsForgetMissingName(PVolumeContextBlock VolCB, PCWSTR Name, USHORT Length) { }
VOID NtfsCaptureTunnelName(PVolumeContextBlock VolCB, PNtfsFileRecord Rec, PUNICODE_STRING Name, PNTFS_TUNNEL_NAME Tunnel) { }
VOID NtfsAddTunnelName(PVolumeContextBlock VolCB, PNTFS_TUNNEL_NAME Tunnel) { }
VOID NtfsApplyTunnelTime(PNtfsFileRecord Rec, PNTFS_TUNNEL_NAME Tunnel) { }
VOID NtfsUsnPostChange(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONG Reason, PNTFS_USN_LINK Link) { }

BOOLEAN NtfsFindTunnelName(PVolumeContextBlock VolCB, ULONGLONG Reference, PUNICODE_STRING Leaf, BOOLEAN Directory,
                           PNTFS_TUNNEL_NAME Tunnel)
{
    RtlZeroMemory(Tunnel, sizeof(*Tunnel));
    return FALSE;
}

NTSTATUS NtfsGetIdRenamePrefix(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PUNICODE_STRING Prefix)
{
    RtlZeroMemory(Prefix, sizeof(*Prefix));
    return STATUS_SUCCESS;
}

SIZE_T NtfsCollectOpenByIdBelow(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PCUNICODE_STRING Prefix,
                                PFileContextBlock *Files, SIZE_T Capacity)
{
    return 0;
}

NTSTATUS NtfsFindOpenLink(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PNTFS_NATIVE_LCB *Link)
{
    *Link = NULL;
    return STATUS_SUCCESS;
}

BOOLEAN NtfsSplitParentName(PUNICODE_STRING Name, PUSHORT ParentLength, PWCHAR *Leaf, PUSHORT LeafLength)
{
    *ParentLength = 1;
    *Leaf = Name->Buffer + 1;
    *LeafLength = Name->Length / sizeof(WCHAR) - 1;
    return TRUE;
}

NTSTATUS NtfsReferenceNameParent(PVolumeContextBlock VolCB, PUNICODE_STRING Name, PStreamContextBlock *ParentCB, PUNICODE_STRING Leaf)
{
    *ParentCB = &Parent;
    Leaf->Buffer = Name->Buffer + 1;
    Leaf->Length = Leaf->MaximumLength = Name->Length - sizeof(WCHAR);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsMasterFileTableGetFileRecordFromQueryEx(PNtfsMasterFileTable Mft, PWCHAR Name, ULONG Length,
                                                      BOOLEAN OpenReparsePoint, PULONG Remaining, PNtfsFileRecord *Found)
{
    *Remaining = 0;
    *Found = RenamedAt ? &Renamed : NULL;
    return RenamedAt ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NtfsMasterFileTableRenameFileEx(PNtfsMasterFileTable Mft, PWCHAR OldName, ULONG OldLength, PWCHAR NewName,
                                         ULONG NewLength, PCWSTR ShortName, ULONG ShortLength)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    if (NT_SUCCESS(RenameResult))
        RenamedAt = ++Steps;
    return RenameResult;
}

NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == &Storage && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!ReadBooleanAcquire(&Volume.DeviceRemoved));
    MetadataAt = ++Steps;
    if (RemoveInFlush)
        Volume.DeviceRemoved = TRUE;
    return MetadataResult;
}

NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == &Storage);
    MediaAt = ++Steps;
    return MediaResult;
}

static VOID Rename(FILE_INFORMATION_CLASS Class, ULONG Flags, NTSTATUS Expected, BOOLEAN Metadata, BOOLEAN Media)
{
    static WCHAR OldName[] = L"\\save.tmp";
    static const WCHAR NewName[] = L"save.dat";
    ULONGLONG Data[8] = {0};
    PFILE_RENAME_INFORMATION Info = (PFILE_RENAME_INFORMATION)Data;
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    Steps = RenamedAt = MetadataAt = MediaAt = 0;
    Volume.DeviceRemoved = FALSE;
    Object.Flags = FO_SYNCHRONOUS_IO | Flags;
    RtlInitUnicodeString(&File.FileName, OldName);
    RtlCopyMemory(File.InlineFileName, OldName, sizeof(OldName));
    File.FileName.Buffer = File.InlineFileName;
    Info->FileNameLength = sizeof(NewName) - sizeof(WCHAR);
    RtlCopyMemory(Info->FileName, NewName, Info->FileNameLength);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_SET_INFORMATION;
    Stack->DeviceObject = &Device;
    Stack->FileObject = &Object;
    Stack->Parameters.SetFile.Length = sizeof(Data);
    Stack->Parameters.SetFile.FileInformationClass = Class;
    Irp->AssociatedIrp.SystemBuffer = Data;
    Status = NtfsFsdSetInformation(&Device, Irp);

    HOST_CHECK_MSG(Status == Expected && Irp->IoStatus.Status == Expected, "class %u flags %x returned %08x", Class,
                   Flags, (unsigned)Status);
    HOST_CHECK(!!RenamedAt == !!NT_SUCCESS(RenameResult));
    HOST_CHECK_MSG(Metadata ? MetadataAt > RenamedAt : !MetadataAt, "class %u flags %x: renamed at %u, metadata at %u",
                   Class, Flags, RenamedAt, MetadataAt);
    HOST_CHECK_MSG(Media ? MediaAt > MetadataAt : !MediaAt, "class %u flags %x: metadata at %u, media at %u", Class,
                   Flags, MetadataAt, MediaAt);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&File.PagingIoResource));
    if (File.FileName.Buffer != File.InlineFileName)
        ExFreePoolWithTag(File.FileName.Buffer, TAG_NTFS);
    IoFreeIrp(Irp);
}

int main(void)
{
    ULONG Bucket;

    Device.DeviceExtension = &Volume;
    Volume.DiskVolume = (PNtfsVolume)&Volume;
    Volume.StorageDevice = &Storage;
    Volume.BytesPerSector = 512;
    ExInitializeResourceLite(&Volume.MetadataResource);
    for (Bucket = 0; Bucket < NTFS_STREAM_HASH_BUCKETS; Bucket++)
    {
        InitializeListHead(&Volume.StreamHash[Bucket]);
        ExInitializeFastMutex(NtfsStreamBucketLock(&Volume, Bucket));
    }
    ExInitializeResourceLite(&File.MainResource);
    ExInitializeResourceLite(&File.PagingIoResource);
    InitializeListHead(&Stream.NativeScb.CcbList);
    File.FileRec = &Record;
    File.RequestedType = TypeData;
    File.DesiredAccess = DELETE;
    Object.FsContext = &File;
    Object.FsContext2 = &File;

    Rename(FileRenameInformation, FO_WRITE_THROUGH, STATUS_SUCCESS, TRUE, TRUE);
    Rename(FileRenameInformationEx, FO_WRITE_THROUGH, STATUS_SUCCESS, TRUE, TRUE);
    Rename(FileRenameInformation, 0, STATUS_SUCCESS, FALSE, FALSE);
    MetadataResult = STATUS_IO_DEVICE_ERROR;
    Rename(FileRenameInformation, FO_WRITE_THROUGH, STATUS_IO_DEVICE_ERROR, TRUE, FALSE);
    MetadataResult = STATUS_SUCCESS;
    RemoveInFlush = TRUE;
    Rename(FileRenameInformation, FO_WRITE_THROUGH, STATUS_VOLUME_DISMOUNTED, TRUE, FALSE);
    RemoveInFlush = FALSE;
    MediaResult = STATUS_IO_DEVICE_ERROR;
    Rename(FileRenameInformation, FO_WRITE_THROUGH, STATUS_SUCCESS, TRUE, TRUE);
    RenameResult = STATUS_DISK_FULL;
    Rename(FileRenameInformation, FO_WRITE_THROUGH, STATUS_DISK_FULL, FALSE, FALSE);
    return HOST_CHECK_DONE();
}
