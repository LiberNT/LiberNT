/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise file and directory information requests across dismount
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/fileinfo.c"
#include "drivers/filesystems/ntfs_new/ea.c"
#include "drivers/filesystems/ntfs_new/fsctrl.c"
#include <hostrt.h>

static VolumeContextBlock Volume;
static FileContextBlock File;
static FILE_OBJECT Object;
static DEVICE_OBJECT Device;
static BOOLEAN OnEntry, InProgress, ReadOnly;
static ULONG Touches, Acquisitions;
static int Disk, Record, Directory;

static VOID ChangeMountState(VOID)
{
    if (InProgress)
        Volume.Dismounting = TRUE;
    else
        Volume.Dismounted = TRUE;
}

static VOID OnAcquire(PEX_PUSH_LOCK Lock)
{
    HOST_CHECK(Lock == &Volume.MetadataGate);
    Acquisitions++;
    if (OnEntry)
    {
        OnEntry = FALSE;
        ChangeMountState();
    }
}

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { OnAcquire(Lock); }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { Acquisitions--; }
VOID FASTCALL ExfAcquirePushLockShared(PEX_PUSH_LOCK Lock) { OnAcquire(Lock); }
VOID FASTCALL ExfReleasePushLockShared(PEX_PUSH_LOCK Lock) { Acquisitions--; }
PIRP NTAPI IoGetTopLevelIrp(VOID) { return (PIRP)FSRTL_CACHE_TOP_LEVEL_IRP; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Vol) { return ReadOnly; }

PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Rec)
{
    static FileRecordHeader Header;

    if (Volume.Dismounting || Volume.Dismounted)
        Touches++;
    return &Header;
}

NTSTATUS NtfsFileRecordGetCompression(PNtfsFileRecord Rec, PWSTR Stream, PBOOLEAN Compressed)
{
    Touches++;
    return STATUS_IO_DEVICE_ERROR;
}

NTSTATUS NtfsPersistPendingSize(PVolumeContextBlock VolCB, PFileContextBlock FileCB, BOOLEAN Last)
{
    if (Volume.Dismounting || Volume.Dismounted)
        Touches++;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordQueryAllocatedRanges(PNtfsFileRecord Rec, AttributeType Type, PWSTR Name,
                                            ULONGLONG Offset, ULONGLONG Length, PNtfsAllocatedRange Ranges,
                                            PULONG Count)
{
    Touches++;
    return STATUS_IO_DEVICE_ERROR;
}

ULONG NtfsVolumeGetBytesPerSector(PNtfsVolume Vol) { Touches++; return 512; }
ULONGLONG NtfsFileRecordGetReference(PNtfsFileRecord Rec) { Touches++; return 123; }

NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    Touches++;
    return STATUS_IO_DEVICE_ERROR;
}

NTSTATUS NtfsDirectoryLoadForEnumeration(PNtfsDirectory Dir, PNtfsFileRecord Rec)
{
    Touches++;
    return STATUS_IO_DEVICE_ERROR;
}

NTSTATUS NtfsTxfSetDisposition(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONG Flags, PBOOLEAN Handled)
{
    Touches++;
    *Handled = TRUE;
    return STATUS_IO_DEVICE_ERROR;
}

static VOID Check(UCHAR Major, FILE_INFORMATION_CLASS Class, BOOLEAN Late, BOOLEAN Shared)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    ULONG Completed = HostCompletedIrps;
    BOOLEAN Position = Class == FilePositionInformation;
    BOOLEAN Query = Major == IRP_MJ_QUERY_INFORMATION;
    NTSTATUS Status, Expected = Position ? STATUS_SUCCESS : STATUS_VOLUME_DISMOUNTED;
    ULONGLONG Data[64] = {0};

    Volume.Dismounted = Volume.Dismounting = FALSE;
    File.DirRecordCurrent = Shared;
    OnEntry = Late;
    Touches = 0;
    if (!Late)
        ChangeMountState();

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = &Object;
    Stack->MajorFunction = Major;
    Irp->AssociatedIrp.SystemBuffer = Data;
    Irp->IoStatus.Information = 17;
    if (Major == IRP_MJ_SET_INFORMATION)
    {
        Stack->Parameters.SetFile.Length = sizeof(Data);
        Stack->Parameters.SetFile.FileInformationClass = Class;
        if (Position)
            Data[0] = 512;
        Status = NtfsFsdSetInformation(&Device, Irp);
    }
    else if (Query)
    {
        Stack->Parameters.QueryFile.Length = sizeof(Data);
        Stack->Parameters.QueryFile.FileInformationClass = Class;
        Status = NtfsFsdQueryInformation(&Device, Irp);
    }
    else
    {
        Stack->MinorFunction = IRP_MN_QUERY_DIRECTORY;
        Stack->Parameters.QueryDirectory.Length = sizeof(Data);
        Stack->Parameters.QueryDirectory.FileInformationClass = Class;
        Status = NtfsFsdDirectoryControl(&Device, Irp);
    }

    HOST_CHECK_MSG(Status == Expected && Irp->IoStatus.Status == Expected,
                   "major %u class %u late %u shared %u returned %08x", Major, Class, Late, Shared, (unsigned)Status);
    HOST_CHECK(Irp->IoStatus.Information == (Position && Query ? sizeof(FILE_POSITION_INFORMATION) : 0));
    HOST_CHECK(Data[0] == (Position ? 512 : 0));
    HOST_CHECK(!Touches && !OnEntry);
    HOST_CHECK(!Acquisitions && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&File.MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&File.PagingIoResource));
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    IoFreeIrp(Irp);
}

static VOID CheckControl(ULONG Code, BOOLEAN Late)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    ULONG Completed = HostCompletedIrps;
    FILE_ALLOCATED_RANGE_BUFFER Query = {0};
    ULONGLONG Output[64] = {123};
    NTSTATUS Status;

    Volume.Dismounted = Volume.Dismounting = FALSE;
    OnEntry = Late;
    Touches = 0;
    if (!Late)
        ChangeMountState();
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = &Object;
    Irp->AssociatedIrp.SystemBuffer = Output;
    Irp->UserBuffer = Output;
    Irp->IoStatus.Information = 17;
    if (Code)
    {
        Stack->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
        Stack->MinorFunction = IRP_MN_USER_FS_REQUEST;
        Stack->Parameters.FileSystemControl.FsControlCode = Code;
        Stack->Parameters.FileSystemControl.OutputBufferLength = sizeof(Output);
        if (Code == FSCTL_QUERY_ALLOCATED_RANGES || Code == FSCTL_GET_RETRIEVAL_POINTERS)
        {
            Query.Length.QuadPart = 1;
            Stack->Parameters.FileSystemControl.InputBufferLength = Code == FSCTL_QUERY_ALLOCATED_RANGES ?
                sizeof(Query) : sizeof(STARTING_VCN_INPUT_BUFFER);
            Stack->Parameters.FileSystemControl.Type3InputBuffer = &Query;
        }
        Status = NtfsFsdFileSystemControl(&Device, Irp);
    }
    else
    {
        Stack->MajorFunction = IRP_MJ_QUERY_EA;
        Stack->Parameters.QueryEa.Length = sizeof(Output);
        Status = NtfsFsdQueryEa(&Device, Irp);
    }
    HOST_CHECK_MSG(Status == STATUS_VOLUME_DISMOUNTED && Irp->IoStatus.Status == Status,
                   "query %x late %u returned %08x", Code, Late, (unsigned)Status);
    HOST_CHECK(!Irp->IoStatus.Information && Output[0] == 123);
    HOST_CHECK(!Touches && !OnEntry);
    HOST_CHECK(!Acquisitions && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&File.MainResource));
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    IoFreeIrp(Irp);
}

static VOID CheckQueries(BOOLEAN Late)
{
    Check(IRP_MJ_QUERY_INFORMATION, FileBasicInformation, Late, FALSE);
    Check(IRP_MJ_SET_INFORMATION, FileBasicInformation, Late, FALSE);
    Check(IRP_MJ_SET_INFORMATION, FileDispositionInformation, Late, FALSE);
    Check(IRP_MJ_DIRECTORY_CONTROL, FileNamesInformation, Late, FALSE);
    Check(IRP_MJ_DIRECTORY_CONTROL, FileNamesInformation, Late, TRUE);
    CheckControl(0, Late);
    CheckControl(FSCTL_GET_COMPRESSION, Late);
    CheckControl(FSCTL_GET_REPARSE_POINT, Late);
    CheckControl(FSCTL_GET_RETRIEVAL_POINTERS, Late);
    CheckControl(FSCTL_QUERY_ALLOCATED_RANGES, Late);
    ReadOnly = TRUE;
    CheckControl(FSCTL_QUERY_ALLOCATED_RANGES, Late);
    ReadOnly = FALSE;
}

int main(void)
{
    Device.DeviceExtension = &Volume;
    Volume.DiskVolume = (PNtfsVolume)&Disk;
    Volume.BytesPerSector = 512;
    File.FileRec = (PNtfsFileRecord)&Record;
    File.FileDir = (PNtfsDirectory)&Directory;
    File.FileDirDirect = TRUE;
    File.RequestedType = TypeData;
    File.DesiredAccess = FILE_WRITE_ATTRIBUTES | FILE_READ_DATA | FILE_READ_EA | DELETE;
    Object.FsContext = &File;
    Object.FsContext2 = &File;
    ExInitializeResourceLite(&File.MainResource);
    ExInitializeResourceLite(&File.PagingIoResource);
    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeFastMutex(&Volume.VolumeStateMutex);

    CheckQueries(FALSE);
    CheckQueries(TRUE);
    Check(IRP_MJ_QUERY_INFORMATION, FileInternalInformation, FALSE, FALSE);
    Check(IRP_MJ_SET_INFORMATION, FilePositionInformation, FALSE, FALSE);
    Check(IRP_MJ_QUERY_INFORMATION, FilePositionInformation, FALSE, FALSE);
    InProgress = TRUE;
    CheckQueries(TRUE);
    return HOST_CHECK_DONE();
}
