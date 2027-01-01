/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise file and directory information requests across dismount
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/queryinfo.c"
#include "drivers/filesystems/ntfs_new/setinfo.c"
#include "drivers/filesystems/ntfs_new/directory.c"
#include "drivers/filesystems/ntfs_new/disposition.c"
#include "drivers/filesystems/ntfs_new/ea.c"
#include "drivers/filesystems/ntfs_new/fsctrl.c"
#include <hostrt.h>

static VolumeContextBlock Volume;
static FileContextBlock File;
static FILE_OBJECT Object;
static DEVICE_OBJECT Device;
static BOOLEAN OnEntry, InProgress, ReadOnly, OnHeader;
static ULONG Touches, Acquisitions;
static int Disk, Record, Directory;
static NTSTATUS RefreshResult = STATUS_IO_DEVICE_ERROR;
static FileRecordHeader Header;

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

/* The header stays in memory as long as the handle, so a look at it needs no mounted volume */
PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Rec)
{
    if (OnHeader)
    {
        OnHeader = FALSE;
        ChangeMountState();
    }
    return &Header;
}

NTSTATUS NtfsFileRecordGetCompression(PNtfsFileRecord Rec, PWSTR Stream, PBOOLEAN Compressed)
{
    Touches++;
    return STATUS_IO_DEVICE_ERROR;
}

/* A dismount waits for a file change that began before it */
NTSTATUS NtfsPersistPendingSize(PVolumeContextBlock VolCB, PFileContextBlock FileCB, BOOLEAN Last)
{
    if ((Volume.Dismounting || Volume.Dismounted) && Volume.FileWrites.Count < EX_RUNDOWN_COUNT_INC)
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
    return RefreshResult;
}

NTSTATUS NtfsFileRecordQueryRetrievalPointers(PNtfsFileRecord Rec, AttributeType Type, PWSTR Name,
                                              ULONGLONG Start, PULONGLONG ReturnedVcn,
                                              PNtfsRetrievalExtent Extents, PULONG Count)
{
    Touches++;
    HOST_CHECK(Type == ((Header.Flags & FR_IS_DIRECTORY) ? TypeIndexAllocation : TypeData));
    HOST_CHECK(!!Name == !!(Header.Flags & FR_IS_DIRECTORY));
    return STATUS_NOT_FOUND;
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

NTSTATUS NTAPI IoCheckEaBufferValidity(PFILE_FULL_EA_INFORMATION Entry, ULONG Length, PULONG ErrorOffset)
{
    HOST_CHECK(Length == FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + 3);
    HOST_CHECK(Entry->EaNameLength == 1 && Entry->EaValueLength == 1 && !Entry->NextEntryOffset);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsVolumeCheckObjectIdSupport(PNtfsVolume Vol)
{
    if (Volume.Dismounting || Volume.Dismounted)
        Touches++;
    HOST_CHECK(Acquisitions);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordSetCompression(PNtfsFileRecord Rec, PWSTR Stream, BOOLEAN Compress)
{
    Touches++;
    return STATUS_IO_DEVICE_ERROR;
}

NTSTATUS NtfsFileRecordSetSparse(PNtfsFileRecord Rec, AttributeType Type, PWSTR Name, BOOLEAN Enable)
{
    Touches++;
    return STATUS_IO_DEVICE_ERROR;
}

NTSTATUS NtfsFileRecordSetZeroData(PNtfsFileRecord Rec, AttributeType Type, PWSTR Name,
                                   ULONGLONG Start, ULONGLONG End)
{
    Touches++;
    return STATUS_IO_DEVICE_ERROR;
}

static ULONG Number, LinkCount;
static UNICODE_STRING Names[] =
{
    RTL_CONSTANT_STRING(L"."),
    RTL_CONSTANT_STRING(L"directory entry.txt")
};

ULONG NtfsFileRecordGetNumber(PNtfsFileRecord Rec) { return Number; }
PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume Vol) { return (PNtfsMasterFileTable)&Disk; }

NTSTATUS NtfsMasterFileTableEnumerateLinks(PNtfsMasterFileTable Mft, PNtfsFileRecord Rec, PULONG Context,
                                           PULONGLONG Parent, PUNICODE_STRING Name)
{
    if (*Context == LinkCount)
        return STATUS_NO_MORE_ENTRIES;
    *Parent = 100 + *Context;
    *Name = Names[(*Context)++];
    return STATUS_SUCCESS;
}

static NTSTATUS AskNames(NTFS_QUERY_ROUTINE *Routine, PVOID Buffer, ULONG Length, PULONG_PTR Information)
{
    NTFS_QUERY Query = { .VolCB = &Volume, .FileObject = &Object, .FileCB = &File, .Buffer = Buffer, .Length = Length };
    NTSTATUS Status;

    RtlZeroMemory(Buffer, sizeof(FILE_LINKS_INFORMATION));
    Status = Routine(&Query);
    *Information = Query.Information;
    return Status;
}

static VOID CheckNames(VOID)
{
    ULONGLONG Data[16];
    PFILE_LINKS_INFORMATION Links = (PFILE_LINKS_INFORMATION)Data;
    PFILE_LINK_ENTRY_INFORMATION Second;
    PFILE_NAME_INFORMATION Alternate = (PFILE_NAME_INFORMATION)Data;
    ULONG_PTR Length;
    NTSTATUS Status;

    Number = _Root;
    Status = AskNames(NtfsQueryAlternateName, Data, sizeof(*Alternate), &Length);
    HOST_CHECK(Status == STATUS_SUCCESS && Length == 6);
    HOST_CHECK(Alternate->FileNameLength == sizeof(WCHAR) && Alternate->FileName[0] == L'\\');
    File.CreateOptions = FILE_OPEN_BY_FILE_ID;
    HOST_CHECK(AskNames(NtfsQueryAlternateName, Data, sizeof(*Alternate), &Length) == STATUS_INVALID_PARAMETER);
    File.CreateOptions = 0;
    Number = 42;
    HOST_CHECK(AskNames(NtfsQueryAlternateName, Data, sizeof(*Alternate), &Length) == STATUS_OBJECT_NAME_NOT_FOUND);

    LinkCount = 1;
    RtlFillMemory(Data, sizeof(Data), 0xcc);
    Status = AskNames(NtfsQueryHardLinks, Links, 32, &Length);
    HOST_CHECK(Status == STATUS_SUCCESS && Length == 32 && Links->BytesNeeded == 32);
    HOST_CHECK(Links->EntriesReturned == 1 && !Links->Entry.NextEntryOffset);
    HOST_CHECK(Links->Entry.ParentFileId == 100 && Links->Entry.FileNameLength == 1 &&
               Links->Entry.FileName[0] == L'.');
    HOST_CHECK(((PUCHAR)Data)[30] == 0 && ((PUCHAR)Data)[31] == 0 && ((PUCHAR)Data)[32] == 0xcc);

    LinkCount = 2;
    RtlFillMemory(Data, sizeof(Data), 0xcc);
    Status = AskNames(NtfsQueryHardLinks, Links, 95, &Length);
    HOST_CHECK(Status == STATUS_BUFFER_OVERFLOW && Length == 32);
    HOST_CHECK(Links->EntriesReturned == 1 && Links->BytesNeeded == 96 && !Links->Entry.NextEntryOffset);
    HOST_CHECK(((PUCHAR)Data)[32] == 0xcc && ((PUCHAR)Data)[95] == 0xcc);

    RtlFillMemory(Data, sizeof(Data), 0xcc);
    Status = AskNames(NtfsQueryHardLinks, Links, 96, &Length);
    HOST_CHECK(Status == STATUS_SUCCESS && Length == 96);
    HOST_CHECK(Links->EntriesReturned == 2 && Links->BytesNeeded == 96 && Links->Entry.NextEntryOffset == 24);
    Second = (PFILE_LINK_ENTRY_INFORMATION)((PUCHAR)Data + 32);
    HOST_CHECK(Second->ParentFileId == 101 && !Second->NextEntryOffset && Second->FileNameLength == 19);
    HOST_CHECK(RtlEqualMemory(Second->FileName, Names[1].Buffer, Names[1].Length));
    HOST_CHECK(((PUCHAR)Data)[95] == 0 && ((PUCHAR)Data)[96] == 0xcc);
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

static VOID CheckControlResult(ULONG Code, BOOLEAN Late, NTSTATUS Expected, ULONG ExpectedTouches)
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
    if (!Late && Expected == STATUS_VOLUME_DISMOUNTED)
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
    HOST_CHECK_MSG(Status == Expected && Irp->IoStatus.Status == Status,
                   "query %x late %u returned %08x", Code, Late, (unsigned)Status);
    HOST_CHECK(!Irp->IoStatus.Information && Output[0] == 123);
    HOST_CHECK(Touches == ExpectedTouches && !OnEntry);
    HOST_CHECK(!Acquisitions && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&File.MainResource));
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    IoFreeIrp(Irp);
}

static VOID CheckControl(ULONG Code, BOOLEAN Late)
{
    CheckControlResult(Code, Late, STATUS_VOLUME_DISMOUNTED, 0);
}

static VOID CheckMissingRecord(VOID)
{
    Header.Flags = FR_IS_DIRECTORY;
    RefreshResult = STATUS_NOT_FOUND;
    CheckControlResult(FSCTL_GET_RETRIEVAL_POINTERS, FALSE, STATUS_NOT_FOUND, 1);
    RefreshResult = STATUS_SUCCESS;
    CheckControlResult(FSCTL_GET_RETRIEVAL_POINTERS, FALSE, STATUS_END_OF_FILE, 2);
    Header.Flags = 0;
    CheckControlResult(FSCTL_GET_RETRIEVAL_POINTERS, FALSE, STATUS_NOT_FOUND, 2);
    RefreshResult = STATUS_IO_DEVICE_ERROR;
}

static VOID CheckChange(ULONG Code, BOOLEAN Late)
{
    union
    {
        FILE_ZERO_DATA_INFORMATION Range;
        FILE_FULL_EA_INFORMATION Ea;
        FILE_SET_SPARSE_BUFFER Sparse;
        USHORT Compression;
        ULONG Reparse[2];
        FILE_OBJECTID_BUFFER Id;
        UCHAR Data[32];
    } Input = {0};
    ULONG_PTR Writes = Volume.FileWrites.Count;
    ULONG Completed = HostCompletedIrps;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    Volume.Dismounted = Volume.Dismounting = FALSE;
    Volume.DirGeneration = 0;
    OnEntry = Late && !OnHeader;
    Touches = 0;
    File.EaIndex = 5;
    File.FileDir = NULL;
    Object.Flags = FO_SYNCHRONOUS_IO;
    if (!Late && !Writes)
        ChangeMountState();
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = &Object;
    Irp->RequestorMode = UserMode;
    Irp->AssociatedIrp.SystemBuffer = &Input;
    Irp->IoStatus.Information = 17;
    if (Code)
    {
        Stack->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
        Stack->MinorFunction = IRP_MN_USER_FS_REQUEST;
        Stack->Parameters.FileSystemControl.FsControlCode = Code;
        if (Code == FSCTL_SET_SPARSE)
        {
            Input.Sparse.SetSparse = TRUE;
            Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Input.Sparse);
        }
        else if (Code == FSCTL_SET_COMPRESSION)
        {
            Input.Compression = COMPRESSION_FORMAT_NONE;
            Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Input.Compression);
        }
        else if (Code == FSCTL_DELETE_REPARSE_POINT)
        {
            Input.Reparse[0] = IO_REPARSE_TAG_MOUNT_POINT;
            Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Input.Reparse);
        }
        else if (Code == FSCTL_SET_OBJECT_ID_EXTENDED)
        {
            Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Input.Id.ExtendedInfo);
        }
        else if (Code == FSCTL_SET_ZERO_DATA)
        {
            Input.Range.BeyondFinalZero.QuadPart = 4096;
            Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Input.Range);
        }
        Status = NtfsFsdFileSystemControl(&Device, Irp);
    }
    else
    {
        Stack->MajorFunction = IRP_MJ_SET_EA;
        Input.Ea.EaNameLength = Input.Ea.EaValueLength = 1;
        RtlCopyMemory(Input.Ea.EaName, "A\0B", 3);
        Stack->Parameters.SetEa.Length = FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + 3;
        Status = NtfsFsdSetEa(&Device, Irp);
    }
    HOST_CHECK_MSG(Status == STATUS_VOLUME_DISMOUNTED && Irp->IoStatus.Status == Status,
                   "change %x late %u returned %08x", Code, Late, (unsigned)Status);
    HOST_CHECK_MSG(!Irp->IoStatus.Information && !Touches && !OnEntry && !OnHeader, "change %x late %u touched the volume", Code, Late);
    HOST_CHECK(Volume.FileWrites.Count == Writes);
    HOST_CHECK(!Volume.DirGeneration && File.EaIndex == 5 && !(Object.Flags & FO_FILE_MODIFIED));
    HOST_CHECK(!Acquisitions && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&File.MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&File.PagingIoResource));
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    IoFreeIrp(Irp);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    File.FileDir = (PNtfsDirectory)&Directory;
}

static VOID CheckQueries(BOOLEAN Late)
{
    Check(IRP_MJ_QUERY_INFORMATION, FileBasicInformation, Late, FALSE);
    Check(IRP_MJ_QUERY_INFORMATION, FileHardLinkInformation, Late, FALSE);
    Check(IRP_MJ_QUERY_INFORMATION, FileAlternateNameInformation, Late, FALSE);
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
    CheckControl(FSCTL_GET_EXTERNAL_BACKING, Late);
    CheckControl(FSCTL_GET_OBJECT_ID, Late);
    CheckControl(FSCTL_CREATE_OR_GET_OBJECT_ID, Late);
    CheckChange(FSCTL_DELETE_OBJECT_ID, Late);
    CheckChange(FSCTL_SET_OBJECT_ID_EXTENDED, Late);
    CheckChange(FSCTL_DELETE_REPARSE_POINT, Late);
    CheckChange(FSCTL_DELETE_EXTERNAL_BACKING, Late);
    CheckChange(FSCTL_SET_COMPRESSION, Late);
    CheckChange(0, Late);
    CheckChange(FSCTL_SET_SPARSE, Late);
    CheckChange(FSCTL_SET_ZERO_DATA, Late);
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
    File.DesiredAccess = FILE_WRITE_ATTRIBUTES | FILE_READ_DATA | FILE_WRITE_DATA |
                         FILE_READ_EA | FILE_WRITE_EA | DELETE;
    Object.FsContext = &File;
    Object.FsContext2 = &File;
    ExInitializeResourceLite(&File.MainResource);
    ExInitializeResourceLite(&File.PagingIoResource);
    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeFastMutex(&Volume.VolumeStateMutex);

    ExInitializeRundownProtection(&Volume.FileWrites);
    CheckNames();
    CheckMissingRecord();
    CheckQueries(FALSE);
    CheckQueries(TRUE);
    Check(IRP_MJ_QUERY_INFORMATION, FileInternalInformation, FALSE, FALSE);
    Check(IRP_MJ_SET_INFORMATION, FilePositionInformation, FALSE, FALSE);
    Check(IRP_MJ_QUERY_INFORMATION, FilePositionInformation, FALSE, FALSE);
    OnHeader = TRUE;
    CheckChange(FSCTL_SET_SPARSE, TRUE);
    OnHeader = TRUE;
    CheckChange(FSCTL_SET_ZERO_DATA, TRUE);
    OnHeader = TRUE;
    CheckChange(FSCTL_SET_COMPRESSION, TRUE);
    ExWaitForRundownProtectionRelease(&Volume.FileWrites);
    CheckChange(FSCTL_SET_SPARSE, FALSE);
    CheckChange(FSCTL_SET_ZERO_DATA, FALSE);
    CheckChange(FSCTL_SET_COMPRESSION, FALSE);
    ExReInitializeRundownProtection(&Volume.FileWrites);
    InProgress = TRUE;
    CheckQueries(FALSE);
    CheckQueries(TRUE);
    return HOST_CHECK_DONE();
}
