/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The information of files and directories and the lists of directories on a mounted NTFS volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mounted_volume.h"

NTSTATUS NtfsReadVolume(ULONGLONG Offset, ULONG Length, PUCHAR Buffer);
NTSTATUS NtfsWriteVolume(ULONGLONG Offset, ULONG Length, PUCHAR Buffer);

static POBJECT_TYPE FileObjectType;
POBJECT_TYPE *const __imp_IoFileObjectType[1] = {&FileObjectType};
static PIRP TopLevel;
static BOOLEAN Caller32;

PIRP NTAPI IoGetTopLevelIrp(VOID) { return TopLevel; }
VOID NTAPI IoSetTopLevelIrp(PIRP Irp) { TopLevel = Irp; }
BOOLEAN NTAPI IoIs32bitProcess(PIRP Irp) { return Caller32; }
VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { *Irql = PASSIVE_LEVEL; }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { }
NTSTATUS NTAPI ExUuidCreate(UUID *Uuid) { static UCHAR Next; memset(Uuid, 0x11 + Next++, sizeof(*Uuid)); return STATUS_SUCCESS; }
BOOLEAN NTAPI FsRtlOplockIsSharedRequest(PIRP Irp) { return FALSE; }
BOOLEAN NTAPI FsRtlCheckLockForOplockRequest(PFILE_LOCK Lock, PLARGE_INTEGER Size) { return TRUE; }
BOOLEAN NTAPI ObReferenceObjectSafeWithTag(PVOID Object, ULONG Tag) { return TRUE; }
VOID NtfsUsnDismountVolume(PVolumeContextBlock VolCB) { Note("journal closed"); }
NTSTATUS NtfsDiskReadKm(PDEVICE_OBJECT Disk, ULONG SectorBytes, ULONGLONG Offset, ULONG Length, PVOID Buffer) { return NtfsReadVolume(Offset, Length, Buffer); }
NTSTATUS NtfsDiskWriteKm(PDEVICE_OBJECT Disk, ULONG SectorBytes, ULONGLONG Offset, ULONG Length, const VOID *Buffer) { return NtfsWriteVolume(Offset, Length, (PUCHAR)Buffer); }
NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT Disk) { Note("media flush"); return STATUS_SUCCESS; }

NTSTATUS NTAPI FsRtlGetSectorSizeInformation(PDEVICE_OBJECT Disk, PFILE_FS_SECTOR_SIZE_INFORMATION Sizes)
{
    memset(Sizes, 0, sizeof(*Sizes));
    Sizes->LogicalBytesPerSector = Sizes->PhysicalBytesPerSectorForAtomicity = Sizes->PhysicalBytesPerSectorForPerformance = 512;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI FsRtlOplockFsctrl(POPLOCK Oplock, PIRP Irp, ULONG OpenCount)
{
    Note("oplock request %u", OpenCount);
    Irp->IoStatus.Status = STATUS_OPLOCK_NOT_GRANTED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_OPLOCK_NOT_GRANTED;
}

NTSTATUS NtfsUsnFileSystemControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    Note("journal control %x", IoGetCurrentIrpStackLocation(Irp)->Parameters.FileSystemControl.FsControlCode);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoCheckEaBufferValidity(PFILE_FULL_EA_INFORMATION Buffer, ULONG Length, PULONG ErrorOffset) { return STATUS_SUCCESS; }

/* What the rest of the driver answers to the information requests */
static struct
{
    PCSTR HiddenName;
    PCWSTR ExtraName;
    NTSTATUS RenameStatus, NewNameStatus;
    BOOLEAN DispositionHandled;
    ULONG Uncached;
} Rest;

VOID NTAPI SeCaptureSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { Privileges++; }
VOID NTAPI SeReleaseSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { Privileges--; }
BOOLEAN NTAPI FsRtlIsNtstatusExpected(NTSTATUS Status) { return TRUE; }
VOID NtfsPagingFileRefresh(PVolumeContextBlock VolCB, PFileContextBlock File) { Note("paging file sizes"); }
ULONG NtfsUsnSizeReason(PFileContextBlock File, LONGLONG New, LONGLONG Old) { return New > Old ? USN_REASON_DATA_EXTEND : New < Old ? USN_REASON_DATA_TRUNCATION : 0; }
ULONG NtfsCountUncachedBlocksKm(PDEVICE_OBJECT Disk, ULONGLONG Offset, ULONGLONG Length, ULONG Limit) { return min(Rest.Uncached, Limit); }
ULONG NtfsReadAheadBlocksKm(PDEVICE_OBJECT Disk, ULONGLONG Offset, ULONGLONG Length, ULONG Limit) { Note("prefetch %llx %llx %u", Offset, Length, Limit); return Limit; }
NTSTATUS NtfsTxfNormalizedName(PVolumeContextBlock VolCB, PFileContextBlock File, PWCHAR Path, ULONG Capacity, PULONG PathLength) { return STATUS_NOT_FOUND; }
NTSTATUS NtfsTxfCheckNewName(PVolumeContextBlock VolCB, PCUNICODE_STRING Name) { Note("new name %s", Narrow(Name)); return Rest.NewNameStatus; }

BOOLEAN NtfsTxfKeepDirectoryEntry(PVolumeContextBlock VolCB, PFileContextBlock File, PCWSTR Name, USHORT NameLength)
{
    UNICODE_STRING Text = { NameLength, NameLength, (PWSTR)Name };

    return !Rest.HiddenName || strcmp(Narrow(&Text), Rest.HiddenName);
}

NTSTATUS NtfsTxfNextDirectoryEntry(PVolumeContextBlock VolCB, PFileContextBlock File, PUNICODE_STRING Filter, FILE_INFORMATION_CLASS Class,
                                   PVOID Buffer, PULONG Length, PULONG EntrySize)
{
    return STATUS_NO_MORE_FILES;
}

NTSTATUS NtfsTxfRename(PVolumeContextBlock VolCB, PFileContextBlock File, PFileContextBlock Target, PUNICODE_STRING Parent, PCUNICODE_STRING Leaf, ULONG Flags, KPROCESSOR_MODE Mode, BOOLEAN Link)
{
    Note("transacted %s to %s", Link ? "link" : "rename", Narrow(Leaf));
    return Rest.RenameStatus;
}

NTSTATUS NtfsTxfSetDisposition(PVolumeContextBlock VolCB, PFileContextBlock File, ULONG Flags, PBOOLEAN Handled)
{
    *Handled = Rest.DispositionHandled;
    return STATUS_SUCCESS;
}

static NTSTATUS SendControl(HOST_FILE *File, BOOLEAN User, ACCESS_MASK Granted, ULONG Code, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength,
                        ULONG_PTR *Information)
{
    ULONG Completed = HostCompletedIrps, Method = Code & 3, Length = max(InLength, OutLength);
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    if ((((Code >> 14) & FILE_READ_ACCESS) && !(Granted & FILE_READ_DATA)) || (((Code >> 14) & FILE_WRITE_ACCESS) && !(Granted & FILE_WRITE_DATA)))
        return STATUS_ACCESS_DENIED;
    Irp = HostAllocateIrp(1);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Irp->RequestorMode = User ? UserMode : KernelMode;
    Stack->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    Stack->MinorFunction = IRP_MN_USER_FS_REQUEST;
    Stack->DeviceObject = Device;
    Stack->FileObject = &File->Object;
    Stack->Parameters.FileSystemControl.FsControlCode = Code;
    Stack->Parameters.FileSystemControl.InputBufferLength = InLength;
    Stack->Parameters.FileSystemControl.OutputBufferLength = OutLength;
    if (Method == METHOD_NEITHER)
    {
        Stack->Parameters.FileSystemControl.Type3InputBuffer = In;
        Irp->UserBuffer = Out;
    }
    else if (Length)
    {
        Irp->AssociatedIrp.SystemBuffer = malloc(Length);
        memset(Irp->AssociatedIrp.SystemBuffer, 0xCC, Length);
        memcpy(Irp->AssociatedIrp.SystemBuffer, In, InLength);
    }
    Status = NtfsFsdFileSystemControl(Device, Irp);
    if (HostCompletedIrps != Completed + 1 || Irp->IoStatus.Status != Status)
        HostFail("control %x returned %x with %x and %u completions", Code, Status, Irp->IoStatus.Status, HostCompletedIrps - Completed);
    CheckIdle("control");
    if (TopLevel)
        HostFail("control %x left a top level request", Code);
    *Information = Irp->IoStatus.Information;
    if (Irp->AssociatedIrp.SystemBuffer)
    {
        if (!NT_ERROR(Status))
            memcpy(Out, Irp->AssociatedIrp.SystemBuffer, min(*Information, OutLength));
        free(Irp->AssociatedIrp.SystemBuffer);
    }
    free(Irp);
    return Status;
}

/* The checks of the I/O manager before a request reaches the driver */
static const struct
{
    ULONG Query, Set;
    ACCESS_MASK QueryAccess, SetAccess;
} Classes[FileMaximumInformation] =
{
    [FileBasicInformation] = { sizeof(FILE_BASIC_INFORMATION), sizeof(FILE_BASIC_INFORMATION), FILE_READ_ATTRIBUTES, FILE_WRITE_ATTRIBUTES },
    [FileStandardInformation] = { sizeof(FILE_STANDARD_INFORMATION) },
    [FileInternalInformation] = { sizeof(FILE_INTERNAL_INFORMATION) },
    [FileEaInformation] = { sizeof(FILE_EA_INFORMATION) },
    [FileNameInformation] = { sizeof(FILE_NAME_INFORMATION) },
    [FileRenameInformation] = { 0, sizeof(FILE_RENAME_INFORMATION), 0, DELETE },
    [FileLinkInformation] = { 0, sizeof(FILE_LINK_INFORMATION) },
    [FileDispositionInformation] = { 0, sizeof(FILE_DISPOSITION_INFORMATION), 0, DELETE },
    [FilePositionInformation] = { sizeof(FILE_POSITION_INFORMATION), sizeof(FILE_POSITION_INFORMATION) },
    [FileAllInformation] = { FIELD_OFFSET(FILE_ALL_INFORMATION, NameInformation.FileName), 0, FILE_READ_ATTRIBUTES },
    [FileAllocationInformation] = { 0, sizeof(FILE_ALLOCATION_INFORMATION), 0, FILE_WRITE_DATA },
    [FileEndOfFileInformation] = { 0, sizeof(FILE_END_OF_FILE_INFORMATION), 0, FILE_WRITE_DATA },
    [FileAlternateNameInformation] = { sizeof(FILE_NAME_INFORMATION) },
    [FileStreamInformation] = { sizeof(FILE_STREAM_INFORMATION) },
    [FilePipeInformation] = { sizeof(FILE_PIPE_INFORMATION), sizeof(FILE_PIPE_INFORMATION), FILE_READ_ATTRIBUTES, FILE_WRITE_ATTRIBUTES },
    [FileCompressionInformation] = { sizeof(FILE_COMPRESSION_INFORMATION) },
    [FileObjectIdInformation] = { sizeof(FILE_OBJECTID_INFORMATION), sizeof(FILE_OBJECTID_INFORMATION) },
    [FileMoveClusterInformation] = { 0, sizeof(FILE_MOVE_CLUSTER_INFORMATION), 0, FILE_WRITE_DATA },
    [FileQuotaInformation] = { sizeof(FILE_QUOTA_INFORMATION), sizeof(FILE_QUOTA_INFORMATION) },
    [FileReparsePointInformation] = { sizeof(FILE_REPARSE_POINT_INFORMATION) },
    [FileNetworkOpenInformation] = { sizeof(FILE_NETWORK_OPEN_INFORMATION), 0, FILE_READ_ATTRIBUTES },
    [FileAttributeTagInformation] = { sizeof(FILE_ATTRIBUTE_TAG_INFORMATION), 0, FILE_READ_ATTRIBUTES },
    [FileTrackingInformation] = { 0, sizeof(FILE_TRACKING_INFORMATION), 0, FILE_WRITE_DATA },
    [FileValidDataLengthInformation] = { 0, sizeof(FILE_VALID_DATA_LENGTH_INFORMATION), 0, FILE_WRITE_DATA },
    [FileShortNameInformation] = { 0, sizeof(FILE_NAME_INFORMATION), 0, DELETE },
    [FileHardLinkInformation] = { sizeof(FILE_LINKS_INFORMATION) },
    [FileNormalizedNameInformation] = { sizeof(FILE_NAME_INFORMATION) },
    [FileIdInformation] = { sizeof(FILE_ID_INFORMATION) },
    [FileDispositionInformationEx] = { 0, sizeof(FILE_DISPOSITION_INFORMATION_EX), 0, DELETE },
    [FileRenameInformationEx] = { 0, sizeof(FILE_RENAME_INFORMATION), 0, DELETE },
    [FileStatInformation] = { sizeof(FILE_STAT_INFORMATION), 0, FILE_READ_ATTRIBUTES },
    [FileStatLxInformation] = { sizeof(FILE_STAT_LX_INFORMATION), 0, FILE_READ_ATTRIBUTES | FILE_READ_EA },
    [FileCaseSensitiveInformation] = { sizeof(FILE_CASE_SENSITIVE_INFORMATION), sizeof(FILE_CASE_SENSITIVE_INFORMATION), FILE_READ_ATTRIBUTES, FILE_WRITE_ATTRIBUTES },
    [FileLinkInformationEx] = { 0, sizeof(FILE_LINK_INFORMATION) },
};

NTSTATUS NtfsQuerySystemTime(PULONGLONG NtfsTime);

static NTSTATUS SendInformation(HOST_FILE *File, ACCESS_MASK Granted, UCHAR Major, ULONG Class, PVOID Data, ULONG Length, PFILE_OBJECT Target,
                                ULONG_PTR *Information)
{
    ULONG Completed = HostCompletedIrps, Needed;
    BOOLEAN Setting = Major == IRP_MJ_SET_INFORMATION;
    PIO_STACK_LOCATION Stack;
    ULONGLONG Now;
    NTSTATUS Status;
    PIRP Irp;

    *Information = 0;
    if (Class >= FileMaximumInformation || !(Needed = Setting ? Classes[Class].Set : Classes[Class].Query))
        return STATUS_INVALID_INFO_CLASS;
    if (Length < Needed)
        return STATUS_INFO_LENGTH_MISMATCH;
    if ((Setting ? Classes[Class].SetAccess : Classes[Class].QueryAccess) & ~Granted)
        return STATUS_ACCESS_DENIED;
    NtfsQuerySystemTime(&Now);
    HostSetSystemTime(Now);
    Irp = HostAllocateIrp(1);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Irp->RequestorMode = UserMode;
    Irp->AssociatedIrp.SystemBuffer = malloc(Length);
    memset(Irp->AssociatedIrp.SystemBuffer, 0xCC, Length);
    Stack->MajorFunction = Major;
    Stack->DeviceObject = Device;
    Stack->FileObject = &File->Object;
    if (Setting)
    {
        memcpy(Irp->AssociatedIrp.SystemBuffer, Data, Length);
        Stack->Parameters.SetFile.Length = Length;
        Stack->Parameters.SetFile.FileInformationClass = (FILE_INFORMATION_CLASS)Class;
        Stack->Parameters.SetFile.FileObject = Target;
        Status = NtfsFsdSetInformation(Device, Irp);
    }
    else
    {
        Stack->Parameters.QueryFile.Length = Length;
        Stack->Parameters.QueryFile.FileInformationClass = (FILE_INFORMATION_CLASS)Class;
        Status = NtfsFsdQueryInformation(Device, Irp);
    }
    if (HostCompletedIrps != Completed + 1 || Irp->IoStatus.Status != Status)
        HostFail("class %u returned %x with %x and %u completions", Class, Status, Irp->IoStatus.Status, HostCompletedIrps - Completed);
    CheckIdle("information");
    *Information = Irp->IoStatus.Information;
    if (*Information > Length && !NT_ERROR(Status))
        HostFail("class %u reports %u bytes in a buffer of %u", Class, (ULONG)*Information, Length);
    if (!Setting && !NT_ERROR(Status))
        memcpy(Data, Irp->AssociatedIrp.SystemBuffer, *Information);
    free(Irp->AssociatedIrp.SystemBuffer);
    free(Irp);
    return Status;
}

static NTSTATUS SendDirectory(HOST_FILE *File, ACCESS_MASK Granted, UCHAR Minor, ULONG Class, PVOID Data, ULONG Length, PCWSTR Pattern, UCHAR Flags,
                              ULONG_PTR *Information)
{
    ULONG Completed = HostCompletedIrps;
    PIO_STACK_LOCATION Stack;
    UNICODE_STRING Name;
    NTSTATUS Status;
    PIRP Irp;

    *Information = 0;
    if (!(Granted & FILE_LIST_DIRECTORY))
        return STATUS_ACCESS_DENIED;
    Irp = HostAllocateIrp(1);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Irp->RequestorMode = KernelMode;
    Irp->UserBuffer = malloc(Length + 1);
    memset(Irp->UserBuffer, 0xCC, Length);
    Stack->MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
    Stack->MinorFunction = Minor;
    Stack->Flags = Flags;
    Stack->DeviceObject = Device;
    Stack->FileObject = &File->Object;
    if (Minor == IRP_MN_QUERY_DIRECTORY)
    {
        Stack->Parameters.QueryDirectory.Length = Length;
        Stack->Parameters.QueryDirectory.FileInformationClass = (FILE_INFORMATION_CLASS)Class;
        if (Pattern && *Pattern)
        {
            RtlInitUnicodeString(&Name, Pattern);
            Stack->Parameters.QueryDirectory.FileName = &Name;
        }
    }
    else
    {
        Stack->Parameters.NotifyDirectory.Length = Length;
        Stack->Parameters.NotifyDirectory.CompletionFilter = Class;
    }
    Status = NtfsFsdDirectoryControl(Device, Irp);
    if (Status == STATUS_PENDING ? HostCompletedIrps != Completed : HostCompletedIrps != Completed + 1 || Irp->IoStatus.Status != Status)
        HostFail("directory class %u returned %x with %x and %u completions", Class, Status, Irp->IoStatus.Status, HostCompletedIrps - Completed);
    CheckIdle("directory control");
    *Information = Irp->IoStatus.Information;
    if (Status != STATUS_PENDING && !NT_ERROR(Status) && *Information > Length)
        HostFail("directory class %u reports %u bytes in a buffer of %u", Class, (ULONG)*Information, Length);
    if (Status != STATUS_PENDING && !NT_ERROR(Status))
        memcpy(Data, Irp->UserBuffer, *Information);
    free(Irp->UserBuffer);
    free(Irp);
    return Status;
}

VOID RamVolumeSetReadOnly(PNtfsVolume DiskVolume, BOOLEAN ReadOnly);

typedef struct
{
    HOST_FILE File;
    ACCESS_MASK Access;
} HOST_HANDLE;

typedef HOST_HANDLE *OPENED;
#define EXPECT(Condition, ...) HOST_CHECK_MSG(Condition, __VA_ARGS__)

static HOST_HANDLE *OpenHandle(PCWSTR Path, ACCESS_MASK Access, ULONG Disposition, ULONG Options, ULONGLONG Id, UCHAR Flags)
{
    HOST_HANDLE *Handle = calloc(1, sizeof(*Handle));
    HOST_OPEN Open = { .Name = Path && *Path ? Path : NULL, .Disposition = Disposition, .Options = Options, .Access = Access | SYNCHRONIZE,
                       .Share = 7, .User = TRUE, .Id = Id, .Flags = Flags };

    ClearNotes();
    if (Create(&Open, &Handle->File) != STATUS_SUCCESS)
    {
        free(Handle);
        return NULL;
    }
    Handle->Access = Handle->File.Granted | Access | SYNCHRONIZE;
    if (Options & FILE_NO_INTERMEDIATE_BUFFERING)
        Handle->File.Object.Flags |= FO_NO_INTERMEDIATE_BUFFERING;
    ClearNotes();
    return Handle;
}

static HOST_HANDLE *InformationOpen(PCWSTR Path, ACCESS_MASK Access, ULONG Disposition, ULONG Options)
{
    return OpenHandle(Path, Access, Disposition, Options, 0, 0);
}

static HOST_HANDLE *InformationOpenId(ULONGLONG Id, ACCESS_MASK Access)
{
    return OpenHandle(NULL, Access, FILE_OPEN, FILE_OPEN_BY_FILE_ID, Id, 0);
}

static VOID InformationClose(HOST_HANDLE *Handle)
{
    ClearNotes();
    Close(&Handle->File);
    free(Handle);
}

static VOID InformationWrite(HOST_HANDLE *Handle, LONGLONG Offset, ULONG Length)
{
    static UCHAR Data[65536];
    PFileContextBlock File = Context(&Handle->File);
    LARGE_INTEGER Start = { .QuadPart = Offset };
    NTSTATUS Status;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(File), TRUE);
    NtfsAcquireMetadata(Volume);
    Status = NtfsFileRecordWriteFileData(File->FileRec, TypeData, File->RequestedStream, Data, &Length, &Start);
    NtfsReleaseMetadata(Volume);
    NtfsRefreshFileSizes(Volume, File, &Handle->File.Object);
    ExReleaseResourceLite(NtfsGetMainResource(File));
    KeLeaveCriticalRegion();
    if (Status != STATUS_SUCCESS)
        HostFail("write %x", Status);
}

/* Each request moves the clock on */
static VOID InformationWait(VOID)
{
}

static NTSTATUS InformationQuery(HOST_HANDLE *Handle, ULONG Class, PVOID Buffer, ULONG Length, PULONG_PTR Information)
{
    ClearNotes();
    return SendInformation(&Handle->File, Handle->Access, IRP_MJ_QUERY_INFORMATION, Class, Buffer, Length, NULL, Information);
}

static ULONG Records;

static NTSTATUS InformationSet(HOST_HANDLE *Handle, ULONG Class, PVOID Buffer, ULONG Length)
{
    ULONG_PTR Information;
    NTSTATUS Status;

    ClearNotes();
    Status = SendInformation(&Handle->File, Handle->Access, IRP_MJ_SET_INFORMATION, Class, Buffer, Length, NULL, &Information);
    Records += Noted("journal ");
    return Status;
}

static LONGLONG InformationJournal(HOST_HANDLE *Handle)
{
    return Records;
}

static NTSTATUS InformationList(HOST_HANDLE *Handle, ULONG Class, PVOID Buffer, ULONG Length, BOOLEAN Single, PCWSTR Pattern, BOOLEAN Restart,
                                PULONG_PTR Information)
{
    static const ULONG Least[] =
    {
        [FileDirectoryInformation] = sizeof(FILE_DIRECTORY_INFORMATION), [FileFullDirectoryInformation] = sizeof(FILE_FULL_DIR_INFORMATION),
        [FileBothDirectoryInformation] = sizeof(FILE_BOTH_DIR_INFORMATION), [FileNamesInformation] = sizeof(FILE_NAMES_INFORMATION),
        [FileIdBothDirectoryInformation] = sizeof(FILE_ID_BOTH_DIR_INFORMATION),
        [FileIdFullDirectoryInformation] = sizeof(FILE_ID_FULL_DIR_INFORMATION),
    };

    if (Length < Least[Class])
        return STATUS_INFO_LENGTH_MISMATCH;
    ClearNotes();
    return SendDirectory(&Handle->File, Handle->Access, IRP_MN_QUERY_DIRECTORY, Class, Buffer, Length, Pattern,
                         (Single ? SL_RETURN_SINGLE_ENTRY : 0) | (Restart ? SL_RESTART_SCAN : 0), Information);
}

/* The object manager opens the directory of the new name for the driver */
static NTSTATUS InformationLink(HOST_HANDLE *Handle, PCWSTR Path)
{
    struct { FILE_LINK_INFORMATION Link; WCHAR Name[100]; } Data = { 0 };
    HOST_HANDLE *Target = OpenHandle(Path, FILE_WRITE_DATA, FILE_OPEN, FILE_OPEN_FOR_BACKUP_INTENT, 0, SL_OPEN_TARGET_DIRECTORY);
    UNICODE_STRING Name;
    ULONG_PTR Information;
    NTSTATUS Status;
    ULONG Leaf;

    if (!Target)
        HostFail("the directory of the link was not opened");
    RtlInitUnicodeString(&Name, Path);
    for (Leaf = Name.Length / sizeof(WCHAR); Path[Leaf - 1] != L'\\'; Leaf--);
    Data.Link.FileNameLength = Name.Length - Leaf * sizeof(WCHAR);
    memcpy(Data.Link.FileName, Path + Leaf, Data.Link.FileNameLength);
    Status = SendInformation(&Handle->File, Handle->Access, IRP_MJ_SET_INFORMATION, FileLinkInformation, &Data, sizeof(Data),
                             &Target->File.Object, &Information);
    InformationClose(Target);
    return Status;
}

static VOID InformationMakeJunction(PCWSTR Path)
{
    static ULONG Junction[] = { 0xA0000003, 0x1C, 0x100000, 0x12, 0x3F005C, 0x5C003F, 0x3A0043, 0x78005C, 0 };
    HOST_HANDLE *Handle = InformationOpen(Path, FILE_ALL_ACCESS, FILE_OPEN_IF, FILE_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT);
    ULONG_PTR Information;

    if (SendControl(&Handle->File, TRUE, Handle->Access, FSCTL_SET_REPARSE_POINT, Junction, sizeof(Junction), NULL, 0, &Information))
        HostFail("the junction was not made");
    InformationClose(Handle);
}

#include "modules/rostests/apitests/ntfs/informationcases.h"

static VOID NewVolume(VOID)
{
    if (RamVolumeFormat() != STATUS_SUCCESS)
        HostFail("the volume was not formatted");
    LockCount = 0;
    RtlZeroMemory(&Vpb, sizeof(Vpb));
    Storage.Vpb = &Vpb;
    MountVolume();
    Kernel.PartitionBytes = 4 << 20;
}

static NTSTATUS Watch(HOST_HANDLE *Handle)
{
    ULONG_PTR Information;

    ClearNotes();
    return SendDirectory(&Handle->File, Handle->Access, IRP_MN_NOTIFY_CHANGE_DIRECTORY, FILE_NOTIFY_CHANGE_FILE_NAME, InformationBuffer, 100, NULL,
                         0, &Information);
}

static VOID TestWatch(VOID)
{
    ULONG Handle;

    InformationOpenAll();
    for (Handle = 0; Handle < INFORMATION_HANDLES; Handle++)
    {
        BOOLEAN Directory = Handle == INFORMATION_DIRECTORY || Handle == INFORMATION_JUNCTION || Handle == INFORMATION_ROOT;
        NTSTATUS Status = Watch(InformationHandles[Handle]);

        HOST_CHECK_MSG(Status == (Directory ? STATUS_PENDING : STATUS_INVALID_PARAMETER), "watching handle %u: %x", Handle, Status);
    }
    InformationCloseAll();
}

/* What the handles say after another handle dismounted the volume: that comes before the class and the values */
static VOID TestDismounted(VOID)
{
    static const INFORMATION_CASE Changes[] =
    {
        { FileBasicInformation, 40, 40, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { FileRenameInformation, 24, 24, "d d d d 22 22 22 d" },
        { FileLinkInformation, 24, 24, "d d d d d d d d" },
        { FileDispositionInformation, 1, 1, "26e 26e 26e 26e 22 22 22 -" },
        { FilePositionInformation, 8, 8, "0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
        { FileValidDataLengthInformation, 8, 8, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { FileAllocationInformation, 8, 8, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { FileEndOfFileInformation, 8, 8, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { FileObjectIdInformation, 72, 72, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { FileQuotaInformation, 56, 56, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { FileCaseSensitiveInformation, 4, 4, "26e 26e 26e 26e 26e 26e 26e 26e" },
    };
    static const INFORMATION_CASE Position = { FilePositionInformation, 8, 8, "0:8 0:8 0:8 0:8 0:8 0:8 0:8 0:8" };
    HOST_HANDLE *Other;
    ULONG_PTR Information;
    ULONG Index;

    InformationOpenAll();
    Other = InformationOpen(L"", FILE_GENERIC_READ | FILE_GENERIC_WRITE, FILE_OPEN, 0);
    HOST_CHECK(SendControl(&Other->File, TRUE, Other->Access, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &Information) == STATUS_SUCCESS);
    for (Index = 0; Index < ARRAYSIZE(InformationQueries); Index++)
    {
        INFORMATION_CASE Query = InformationQueries[Index];

        Query.Answers = "26e 26e 26e 26e 26e 26e 26e 26e";
        InformationCheckAnswers("dismounted, ", Query.Class == FilePositionInformation ? &Position : &Query, FALSE);
    }
    for (Index = 0; Index < ARRAYSIZE(Changes); Index++)
        InformationCheckAnswers("dismounted, ", &Changes[Index], TRUE);
    for (Index = 0; Index < INFORMATION_HANDLES; Index++)
    {
        InformationExpectList(InformationHandles[Index], FileNamesInformation, 1000, FALSE, NULL, TRUE, "dismounted", "26e");
        HOST_CHECK_MSG(Watch(InformationHandles[Index]) == STATUS_INVALID_PARAMETER, "watching handle %u after the dismount", Index);
    }
    NewVolume();
}

/* A value that no volume takes is refused before the protection of this one */
static VOID TestReadOnly(VOID)
{
    static const INFORMATION_CASE Changes[] =
    {
        { FileBasicInformation, 40, 40, "a2 a2 a2 a2 a2 d a2 a2" },
        { FileRenameInformation, 24, 24, "d d d d 22 22 22 d" },
        { FileLinkInformation, 24, 24, "d d d d d d d d" },
        { FileDispositionInformation, 1, 1, "a2 a2 a2 a2 22 22 22 -" },
        { FilePositionInformation, 8, 8, "0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
        { FileValidDataLengthInformation, 8, 8, "a2 a2 d d d d a2 a2" },
        { FileAllocationInformation, 8, 8, "a2 a2 a2 a2 a2 d a2 a2" },
        { FileEndOfFileInformation, 8, 8, "a2 a2 a2 a2 a2 d a2 a2" },
        { FileObjectIdInformation, 72, 72, "a2 a2 a2 a2 a2 d a2 a2" },
        { FileQuotaInformation, 56, 56, "a2 a2 a2 a2 a2 d a2 a2" },
        { FileDispositionInformationEx, 4, 4, "a2 a2 a2 a2 22 22 22 -" },
        { FileCaseSensitiveInformation, 4, 4, "a2 a2 a2 a2 a2 d a2 a2" },
    };
    static const ULONG SizeClasses[] = { FileEndOfFileInformation, FileAllocationInformation };
    LONGLONG Negative = -1;
    ULONGLONG Before;
    ULONG Index;

    Kernel.Privileged = TRUE;
    InformationOpenAll();
    RamVolumeSetReadOnly(Volume->DiskVolume, TRUE);
    Before = RamVolumeHash();
    for (Index = 0; Index < ARRAYSIZE(InformationQueries); Index++)
        InformationCheckAnswers("read only, ", &InformationQueries[Index], FALSE);
    for (Index = 0; Index < ARRAYSIZE(Changes); Index++)
        InformationCheckAnswers("read only, ", &Changes[Index], TRUE);
    for (Index = 0; Index < ARRAYSIZE(SizeClasses); Index++)
    {
        HOST_CHECK_MSG(InformationSet(InformationHandles[INFORMATION_FILE], SizeClasses[Index], &Negative, 8) == STATUS_INVALID_PARAMETER,
                       "a negative size in class %u", SizeClasses[Index]);
    }
    HOST_CHECK_MSG(RamVolumeHash() == Before, "the read-only volume was written");
    RamVolumeSetReadOnly(Volume->DiskVolume, FALSE);
    InformationCloseAll();
    Kernel.Privileged = FALSE;
}

/* The field that was given counts, whether the file had that value already or not */
static VOID TestNotifications(VOID)
{
    static const struct { FILE_BASIC_INFORMATION Basic; ULONG Filter; } Steps[] =
    {
        { { .CreationTime.QuadPart = 5 }, FILE_NOTIFY_CHANGE_CREATION },
        { { .CreationTime.QuadPart = 5 }, FILE_NOTIFY_CHANGE_CREATION },
        { { .LastAccessTime.QuadPart = 5 }, FILE_NOTIFY_CHANGE_LAST_ACCESS },
        { { .LastWriteTime.QuadPart = 5 }, FILE_NOTIFY_CHANGE_LAST_WRITE },
        { { .ChangeTime.QuadPart = 5 }, 0 },
        { { .CreationTime.QuadPart = -1, .LastWriteTime.QuadPart = -1 }, 0 },
        { { .FileAttributes = FILE_ATTRIBUTE_HIDDEN }, FILE_NOTIFY_CHANGE_ATTRIBUTES },
        { { .FileAttributes = FILE_ATTRIBUTE_HIDDEN }, 0 },
        { { .FileAttributes = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_DEVICE }, 0 },
    };
    HOST_HANDLE *File;
    ULONG Index;

    InformationOpenAll();
    File = InformationHandles[INFORMATION_FILE];
    for (Index = 0; Index < ARRAYSIZE(Steps); Index++)
    {
        Context(&File->File)->NotifyFilter = 0;
        HOST_CHECK(InformationSet(File, FileBasicInformation, (PVOID)&Steps[Index].Basic, sizeof(Steps[Index].Basic)) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Context(&File->File)->NotifyFilter == Steps[Index].Filter, "step %u reports %x", Index,
                       Context(&File->File)->NotifyFilter);
    }
    InformationCloseAll();
}

/* A mapped file keeps its size, and a cached one is out of the cache afterwards */
static VOID TestCachedSizes(VOID)
{
    static const ULONG SizeClasses[] = { FileEndOfFileInformation, FileAllocationInformation };
    static UCHAR CacheMap;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(SizeClasses); Index++)
    {
        HOST_HANDLE *File;
        LONGLONG Size = 0x1000;
        ULONGLONG Before;

        InformationOpenAll();
        File = InformationHandles[INFORMATION_STREAM];
        File->File.Object.SectionObjectPointer->SharedCacheMap = &CacheMap;
        File->File.Object.Flags &= ~(FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED);
        Before = RamVolumeHash();
        Kernel.DataMapped = TRUE;
        HOST_CHECK_MSG(InformationSet(File, SizeClasses[Index], &Size, 8) == STATUS_USER_MAPPED_FILE, "class %u of a mapped file",
                       SizeClasses[Index]);
        HOST_CHECK(RamVolumeHash() == Before && !(File->File.Object.Flags & FO_FILE_MODIFIED) && !Noted("journal"));
        Kernel.DataMapped = FALSE;
        HOST_CHECK_MSG(InformationSet(File, SizeClasses[Index], &Size, 8) == STATUS_SUCCESS, "class %u of a cached file", SizeClasses[Index]);
        HOST_CHECK_MSG(Noted("cache sizes") && Noted("cache purge"), "class %u: %s", SizeClasses[Index], Log);
        HOST_CHECK((File->File.Object.Flags & (FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED)) == (FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED));
        HOST_CHECK(Stream(&File->File)->CommonFCBHeader.FileSize.QuadPart == Size);
        File->File.Object.SectionObjectPointer->SharedCacheMap = NULL;
        InformationCloseAll();
    }
}

static VOID TestValidDataLength(VOID)
{
    static const struct { LONGLONG Length; PCSTR Answer; } Lengths[] =
    {
        { -1, "d" }, { 60001, "d" }, { 30000, "0:0" }, { 60000, "0:0" }, { 60000, "0:0" },
    };
    HOST_HANDLE *File;
    LONGLONG Size = 60000;
    ULONG Index;

    Kernel.Privileged = TRUE;
    InformationOpenAll();
    File = InformationHandles[INFORMATION_STREAM];
    HOST_CHECK(InformationSet(File, FileEndOfFileInformation, &Size, 8) == STATUS_SUCCESS);
    for (Index = 0; Index < ARRAYSIZE(Lengths); Index++)
    {
        InformationDescribe(InformationSet(File, FileValidDataLengthInformation, (PVOID)&Lengths[Index].Length, 8), 0);
        InformationExpect("the valid data length", Lengths[Index].Answer);
    }
    InformationCloseAll();
    Kernel.Privileged = FALSE;
}

int main(void)
{
    NewVolume();
    TestInformation();
    TestWatch();
    TestDismounted();
    TestReadOnly();
    TestNotifications();
    TestCachedSizes();
    TestValidDataLength();
    return HOST_CHECK_DONE();
}
