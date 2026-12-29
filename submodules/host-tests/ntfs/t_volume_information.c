/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check volume information and label updates across changes of mount state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/vol.c"
#include "drivers/filesystems/ntfs_new/volumelock.c"
#include "drivers/filesystems/ntfs_new/dismount.c"
#include <hostrt.h>

PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;
NTSTATUS NtfsVolumeTrackUse(PNtfsVolume DiskVolume, BOOLEAN Enable) { return STATUS_SUCCESS; }

BOOLEAN gShowVersionInfo;
static VolumeContextBlock Volume;
static DEVICE_OBJECT Device, Storage;
static VPB Vpb;
static FILE_OBJECT Object;
static FileContextBlock File;
static BOOLEAN DismountOnEntry, LockOnEntry;
static PFILE_OBJECT Caller = &Object;
static ULONG Queries, Sets;
static const WCHAR Label[] = L"NTFSTEST";
static NTSTATUS SetStatus;

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfReleasePushLockShared(PEX_PUSH_LOCK Lock) { }

VOID NtfsCancelShrink(PVolumeContextBlock VolCB, PFILE_OBJECT FileObject)
{
    HOST_CHECK(!VolCB->VolumeStateMutex.Owner && VolCB->VolumeLockOwner == FileObject);
}

VOID NtfsUsnCompleteVolumeReads(PVolumeContextBlock VolCB, PFILE_OBJECT FileObject, NTSTATUS Status)
{
    HOST_CHECK(!VolCB->VolumeStateMutex.Owner && VolCB->VolumeLockOwner == FileObject);
    HOST_CHECK(Status == STATUS_VOLUME_DISMOUNTED);
}

VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { KeRaiseIrql(DISPATCH_LEVEL, Irql); }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { KeLowerIrql(Irql); }
NTSTATUS NTAPI FsRtlNotifyVolumeEvent(PFILE_OBJECT FileObject, ULONG Event) { return STATUS_SUCCESS; }

NTSTATUS NtfsFlushVolume(PVolumeContextBlock VolCB, BOOLEAN Purge)
{
    HOST_CHECK(VolCB == &Volume && Purge && !Volume.VolumeStateMutex.Owner);
    return STATUS_SUCCESS;
}

static NTSTATUS LockVolume(BOOLEAN Lock)
{
    IO_STACK_LOCATION Stack = {0};

    Stack.FileObject = Caller;
    return NtfsLockOrUnlockVolume(&Device, &Stack, Lock);
}

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    HOST_CHECK(Lock == &Volume.MetadataGate && !Volume.VolumeStateMutex.Owner);
    if (LockOnEntry)
    {
        LockOnEntry = FALSE;
        HOST_CHECK(LockVolume(TRUE) == STATUS_SUCCESS);
    }
    if (DismountOnEntry)
    {
        DismountOnEntry = FALSE;
        WriteBooleanRelease(&Volume.Dismounted, TRUE);
    }
}

PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume Disk) { return (PNtfsMasterFileTable)Disk; }
PNtfsLogFileService NtfsVolumeGetLFS(PNtfsVolume Disk) { return NULL; }
ULONG NtfsLogFileServiceGetClientMajorVersion(PNtfsLogFileService Lfs) { return 0; }
ULONG NtfsLogFileServiceGetClientMinorVersion(PNtfsLogFileService Lfs) { return 0; }
USHORT NtfsVolumeGetMajorVersion(PNtfsVolume Disk) { return 3; }
USHORT NtfsVolumeGetMinorVersion(PNtfsVolume Disk) { return 1; }
VOID NtfsFileRecordDestroy(PNtfsFileRecord Record) { }
NTSTATUS NtfsFileRecordGetBasicInformation(PNtfsFileRecord Record, PNtfsFileBasicInformation Info)
{
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS NtfsMasterFileTableGetFileRecordFromQueryEx(PNtfsMasterFileTable Mft, PWCHAR Name, ULONG Length,
                                                      BOOLEAN OpenReparsePoint, PULONG Remaining, PNtfsFileRecord *Record)
{
    Queries++;
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NtfsVolumeGetFreeClusters(PNtfsVolume Disk, PLARGE_INTEGER Free)
{
    Queries++;
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    Free->QuadPart = 180;
    return STATUS_SUCCESS;
}

UINT64 NtfsVolumeGetClustersInVolume(PNtfsVolume Disk) { return 256; }
UINT64 NtfsVolumeGetReservedClustersEx(PNtfsVolume Disk, UINT64 *Reserve) { *Reserve = 2; return 5; }
UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume Disk) { return 8; }
ULONG NtfsVolumeGetBytesPerSector(PNtfsVolume Disk) { return 512; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Disk) { Queries++; return FALSE; }

NTSTATUS NTAPI FsRtlGetSectorSizeInformation(PDEVICE_OBJECT DeviceObject, PFILE_FS_SECTOR_SIZE_INFORMATION Output)
{
    Queries++;
    HOST_CHECK(DeviceObject == &Storage);
    HOST_CHECK(!Volume.VolumeStateMutex.Owner && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    Output->LogicalBytesPerSector = 512;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsVolumeSetVolumeLabel(PNtfsVolume Disk, PWSTR Input, ULONG Length)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    HOST_CHECK(!Volume.VolumeStateMutex.Owner);
    Sets++;
    HOST_CHECK(Disk == Volume.DiskVolume);
    HOST_CHECK(Length == sizeof(Label) - sizeof(WCHAR));
    HOST_CHECK(!memcmp(Input, Label, Length));
    return SetStatus;
}

NTSTATUS NtfsVolumeGetVolumeLabel(PNtfsVolume Disk, PWSTR Output, PUSHORT Length)
{
    Queries++;
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    HOST_CHECK(!Volume.VolumeStateMutex.Owner);
    *Length = sizeof(Label) - sizeof(WCHAR);
    RtlCopyMemory(Output, Label, *Length);
    return STATUS_SUCCESS;
}

static VOID CheckInformation(FS_INFORMATION_CLASS Class, NTSTATUS Expected)
{
    union
    {
        FILE_FS_VOLUME_INFORMATION Name;
        FILE_FS_LABEL_INFORMATION Input;
        FILE_FS_SIZE_INFORMATION Size;
        FILE_FS_DEVICE_INFORMATION DeviceInfo;
        FILE_FS_SECTOR_SIZE_INFORMATION Sector;
        UCHAR Bytes[512];
    } Data;
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    BOOLEAN Set = Class == FileFsLabelInformation;
    ULONG Before = HostCompletedIrps;
    ULONG Calls = Queries, Written = Sets;

    RtlFillMemory(&Data, sizeof(Data), 0x5a);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = Caller;
    Stack->MajorFunction = Set ? IRP_MJ_SET_VOLUME_INFORMATION : IRP_MJ_QUERY_VOLUME_INFORMATION;
    if (Set)
    {
        Stack->Parameters.SetVolume.FsInformationClass = Class;
        Stack->Parameters.SetVolume.Length = sizeof(Data);
    }
    else
    {
        Stack->Parameters.QueryVolume.FsInformationClass = Class;
        Stack->Parameters.QueryVolume.Length = sizeof(Data);
    }
    Irp->AssociatedIrp.SystemBuffer = &Data;
    Irp->IoStatus.Information = 17;
    if (Set)
    {
        Data.Input.VolumeLabelLength = sizeof(Label) - sizeof(WCHAR);
        RtlCopyMemory(Data.Input.VolumeLabel, Label, Data.Input.VolumeLabelLength);
    }
    Status = Set ? NtfsFsdSetVolumeInformation(&Device, Irp) : NtfsFsdQueryVolumeInformation(&Device, Irp);
    HOST_CHECK(Status == Expected && Irp->IoStatus.Status == Expected);
    HOST_CHECK(HostCompletedIrps == Before + 1);
    HOST_CHECK(!Volume.VolumeStateMutex.Owner && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!DismountOnEntry && !LockOnEntry);
    if (!NT_SUCCESS(Expected))
    {
        HOST_CHECK(Irp->IoStatus.Information == 0);
        HOST_CHECK(Queries == Calls);
        HOST_CHECK(Sets == Written + (Set && Expected == SetStatus));
        HOST_CHECK(Set || Data.Bytes[0] == 0x5a);
    }
    else if (Set)
    {
        HOST_CHECK(!Irp->IoStatus.Information && Sets == Written + 1 && Queries == Calls + 1);
        HOST_CHECK(Vpb.VolumeLabelLength == sizeof(Label) - sizeof(WCHAR));
        HOST_CHECK(!memcmp(Vpb.VolumeLabel, Label, Vpb.VolumeLabelLength));
    }
    else
    {
        HOST_CHECK(Irp->IoStatus.Information != 0);
        if (Class == FileFsVolumeInformation)
            HOST_CHECK(Data.Name.VolumeSerialNumber == 42 && Data.Name.VolumeLabelLength == Vpb.VolumeLabelLength);
        if (Class == FileFsSizeInformation)
            HOST_CHECK(Data.Size.AvailableAllocationUnits.QuadPart == 175 && Data.Size.TotalAllocationUnits.QuadPart == 256);
        if (Class == FileFsDeviceInformation)
            HOST_CHECK(Data.DeviceInfo.DeviceType == FILE_DEVICE_DISK);
        if (Class == FileFsSectorSizeInformation)
            HOST_CHECK(Data.Sector.LogicalBytesPerSector == 512);
    }
    Irp->AssociatedIrp.SystemBuffer = NULL;
    IoFreeIrp(Irp);
}

static VOID CheckMetadata(NTSTATUS Expected)
{
    CheckInformation(FileFsVolumeInformation, Expected);
    CheckInformation(FileFsSizeInformation, Expected);
    CheckInformation(FileFsFullSizeInformation, Expected);
    CheckInformation(FileFsFullSizeInformationEx, Expected);
    CheckInformation(FileFsAttributeInformation, Expected);
    CheckInformation(FileFsLabelInformation, Expected);
    CheckInformation(FileFsSectorSizeInformation, Expected);
    CheckInformation(FileFsDeviceInformation, STATUS_SUCCESS);
}

static VOID CheckVolumeLock(VOID)
{
    FILE_OBJECT Fresh = {0};
    FileContextBlock FreshFile = {0};

    Volume.OpenHandleCount = Volume.VolumeHandleCount = 1;
    Vpb.RealDevice = &Storage;
    Vpb.Flags = VPB_MOUNTED;
    LockOnEntry = TRUE;
    CheckInformation(FileFsVolumeInformation, STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Volume.VolumeLockOwner == &Object && (Vpb.Flags & VPB_LOCKED));
    CheckMetadata(STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(LockVolume(FALSE) == STATUS_SUCCESS);
    HOST_CHECK(!Volume.VolumeLockOwner && !(Vpb.Flags & VPB_LOCKED));
    CheckMetadata(STATUS_VOLUME_DISMOUNTED);

    FreshFile.IsVolumeOpen = TRUE;
    Fresh.FsContext2 = &FreshFile;
    Volume.OpenHandleCount++;
    Volume.VolumeHandleCount++;
    Caller = &Fresh;
    CheckMetadata(STATUS_SUCCESS);
    Caller = &Object;
    CheckMetadata(STATUS_VOLUME_DISMOUNTED);
}

int main(void)
{
    Device.DeviceExtension = &Volume;
    Device.Vpb = &Vpb;
    Vpb.SerialNumber = 42;
    Volume.DiskVolume = (PNtfsVolume)&Volume;
    Volume.StorageDevice = &Storage;
    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeFastMutex(&Volume.VolumeStateMutex);
    File.IsVolumeOpen = TRUE;
    Object.FsContext2 = &File;

    CheckMetadata(STATUS_SUCCESS);

    SetStatus = STATUS_DISK_FULL;
    Vpb.VolumeLabelLength = sizeof(WCHAR);
    Vpb.VolumeLabel[0] = L'X';
    CheckInformation(FileFsLabelInformation, STATUS_DISK_FULL);
    HOST_CHECK(Vpb.VolumeLabelLength == sizeof(WCHAR) && Vpb.VolumeLabel[0] == L'X');
    SetStatus = STATUS_SUCCESS;

    Volume.Dismounting = TRUE;
    CheckInformation(FileFsLabelInformation, STATUS_VOLUME_DISMOUNTED);
    Volume.Dismounting = FALSE;
    File.CleanupComplete = TRUE;
    CheckInformation(FileFsLabelInformation, STATUS_FILE_CLOSED);
    File.CleanupComplete = FALSE;
    DismountOnEntry = TRUE;
    CheckInformation(FileFsLabelInformation, STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Vpb.VolumeLabelLength == sizeof(WCHAR) && Vpb.VolumeLabel[0] == L'X');
    Volume.Dismounted = FALSE;
    DismountOnEntry = TRUE;
    CheckInformation(FileFsSizeInformation, STATUS_VOLUME_DISMOUNTED);
    CheckMetadata(STATUS_VOLUME_DISMOUNTED);
    Volume.Dismounted = FALSE;
    CheckMetadata(STATUS_SUCCESS);

    CheckVolumeLock();
    ExDeleteResourceLite(&Volume.MetadataResource);
    return HOST_CHECK_DONE();
}
