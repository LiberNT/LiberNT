/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Carries out IRP_MJ_SET_INFORMATION
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/information.h"

#define NTFS_SETTABLE_ATTRIBUTES (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | \
                                  FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_OFFLINE | \
                                  FILE_ATTRIBUTE_NOT_CONTENT_INDEXED | FILE_ATTRIBUTE_NO_SCRUB_DATA | \
                                  FILE_ATTRIBUTE_PINNED | FILE_ATTRIBUTE_UNPINNED)
#define NTFS_SIZE_RESERVE 0x10000

typedef enum _NTFS_CHANGE_KIND
{
    NtfsChangesRecord,
    NtfsChangesName,
    NtfsChangesSize,            /* breaks oplocks first */
    NtfsChangesValidLength
} NTFS_CHANGE_KIND;

/* Members of FILE_BASIC_INFORMATION that are not a time */
#define NTFS_KEEP_TIME 0
#define NTFS_STOP_AUTOMATIC_TIME (-1)
#define NTFS_START_AUTOMATIC_TIME (-2)

static
NTSTATUS
NtfsReadRequestedTimes(_In_ const FILE_BASIC_INFORMATION *Request,
                       _Inout_ PNtfsFileBasicInformation Basic,
                       _Inout_ PULONG AutomaticMask)
{
    const struct
    {
        LONGLONG Value;
        PULONGLONG Target;
        ULONG Field;
    } Times[] =
    {
        { Request->CreationTime.QuadPart, &Basic->CreationTime, NTFS_BASIC_INFO_CREATION_TIME },
        { Request->LastAccessTime.QuadPart, &Basic->LastAccessTime, NTFS_BASIC_INFO_LAST_ACCESS_TIME },
        { Request->LastWriteTime.QuadPart, &Basic->LastWriteTime, NTFS_BASIC_INFO_LAST_WRITE_TIME },
        { Request->ChangeTime.QuadPart, &Basic->ChangeTime, NTFS_BASIC_INFO_CHANGE_TIME },
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Times); Index++)
    {
        /* The driver never sets a creation time by itself */
        ULONG Automatic = Times[Index].Field & ~NTFS_BASIC_INFO_CREATION_TIME;

        if (Times[Index].Value < NTFS_START_AUTOMATIC_TIME)
            return STATUS_INVALID_PARAMETER;
        if (Times[Index].Value == NTFS_START_AUTOMATIC_TIME)
            *AutomaticMask |= Automatic;
        else if (Times[Index].Value != NTFS_KEEP_TIME)
            *AutomaticMask &= ~Automatic;
        if (Times[Index].Value > NTFS_KEEP_TIME)
        {
            *Times[Index].Target = Times[Index].Value;
            Basic->Fields |= Times[Index].Field;
        }
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsReadRequestedAttributes(_In_ PFileContextBlock FileCB,
                            _In_ ULONG Attributes,
                            _In_ const NtfsFileBasicInformation *Stored,
                            _Inout_ PNtfsFileBasicInformation Basic)
{
    if (Attributes == 0)
        return STATUS_SUCCESS;
    if (Attributes & (NtfsHandleIsDirectory(FileCB) ? FILE_ATTRIBUTE_TEMPORARY : FILE_ATTRIBUTE_DIRECTORY))
        return STATUS_INVALID_PARAMETER;

    Attributes &= NTFS_SETTABLE_ATTRIBUTES;
    if (NtfsFileRecordGetNumber(FileCB->FileRec) == _Root)
        Attributes |= FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;
    Attributes |= Stored->FileAttributes & ~(NTFS_SETTABLE_ATTRIBUTES | FILE_ATTRIBUTE_NORMAL);
    if (Attributes == 0)
        Attributes = FILE_ATTRIBUTE_NORMAL;

    /* A write of this handle that has not set the archive attribute yet does not set it after this */
    if (Attributes != Stored->FileAttributes || FileCB->ArchivePending)
    {
        Basic->FileAttributes = Attributes;
        Basic->Fields |= NTFS_BASIC_INFO_FILE_ATTRIBUTES;
    }
    return STATUS_SUCCESS;
}

static
VOID
NtfsCountBasicChange(_In_ PVolumeContextBlock VolCB,
                     _In_ ULONGLONG FileReference)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileReference);

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    NtfsLockStreamBucket(VolCB, FileReference);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (StreamCB->FileReference == FileReference)
            InterlockedIncrement(&StreamCB->BasicChanges);
    }
    NtfsUnlockStreamBucket(VolCB, FileReference);
}

static
ULONG
NtfsBasicNotifyFilter(_In_ ULONG Fields)
{
    ULONG Filter = 0;

    if (Fields & NTFS_BASIC_INFO_FILE_ATTRIBUTES)
        Filter |= FILE_NOTIFY_CHANGE_ATTRIBUTES;
    if (Fields & NTFS_BASIC_INFO_CREATION_TIME)
        Filter |= FILE_NOTIFY_CHANGE_CREATION;
    if (Fields & NTFS_BASIC_INFO_LAST_ACCESS_TIME)
        Filter |= FILE_NOTIFY_CHANGE_LAST_ACCESS;
    if (Fields & NTFS_BASIC_INFO_LAST_WRITE_TIME)
        Filter |= FILE_NOTIFY_CHANGE_LAST_WRITE;
    return Filter;
}

/* The change journal gets a record for a new value only, not for one that the file had before */
static
BOOLEAN
NtfsBasicDiffers(_In_ const NtfsFileBasicInformation *New,
                 _In_ const NtfsFileBasicInformation *Old)
{
    return ((New->Fields & NTFS_BASIC_INFO_CREATION_TIME) && New->CreationTime != Old->CreationTime) ||
           ((New->Fields & NTFS_BASIC_INFO_LAST_ACCESS_TIME) && New->LastAccessTime != Old->LastAccessTime) ||
           ((New->Fields & NTFS_BASIC_INFO_LAST_WRITE_TIME) && New->LastWriteTime != Old->LastWriteTime) ||
           ((New->Fields & NTFS_BASIC_INFO_CHANGE_TIME) && New->ChangeTime != Old->ChangeTime) ||
           ((New->Fields & NTFS_BASIC_INFO_FILE_ATTRIBUTES) && New->FileAttributes != Old->FileAttributes);
}

static
NTSTATUS
NtfsStoreBasic(_Inout_ PNTFS_CHANGE Change,
               _Inout_ PNtfsFileBasicInformation Basic,
               _In_ ULONG AutomaticMask)
{
    PFileContextBlock FileCB = Change->FileCB;
    LARGE_INTEGER Now;
    NTSTATUS Result;

    if (FileCB->StreamCB && Basic->Fields != 0 && !(Basic->Fields & NTFS_BASIC_INFO_FILE_ATTRIBUTES))
    {
        Result = NtfsApplyPendingArchive(Change->VolCB, FileCB);
        if (!NT_SUCCESS(Result))
            return Result;
    }
    if (Basic->Fields != 0 && !(Basic->Fields & NTFS_BASIC_INFO_CHANGE_TIME) &&
        (AutomaticMask & FileCB->AutomaticTimestampMask & NTFS_BASIC_INFO_CHANGE_TIME))
    {
        KeQuerySystemTime(&Now);
        Basic->ChangeTime = Now.QuadPart;
        Basic->Fields |= NTFS_BASIC_INFO_CHANGE_TIME;
    }

    Result = NtfsFileRecordSetAutomaticTimestampMask(FileCB->FileRec, AutomaticMask);
    if (NT_SUCCESS(Result) && Basic->Fields != 0)
        Result = NtfsFileRecordSetBasicInformation(FileCB->FileRec, Basic);
    if (NT_SUCCESS(Result))
        FileCB->AutomaticTimestampMask = AutomaticMask;
    else
        (VOID)NtfsFileRecordSetAutomaticTimestampMask(FileCB->FileRec, FileCB->AutomaticTimestampMask);
    return Result;
}

static
NTSTATUS
NtfsSetBasic(_Inout_ PNTFS_CHANGE Change)
{
    PFILE_BASIC_INFORMATION Request = Change->Buffer;
    PFileContextBlock FileCB = Change->FileCB;
    NtfsFileBasicInformation Basic = { 0 };
    NtfsFileBasicInformation Stored;
    ULONG AutomaticMask = FileCB->AutomaticTimestampMask;
    ULONG Requested;
    BOOLEAN Differs;
    NTSTATUS Result = NtfsReadRequestedTimes(Request, &Basic, &AutomaticMask);

    if (NT_SUCCESS(Result))
        Result = NtfsRefreshDirectoryRecord(Change->VolCB, FileCB);
    if (NT_SUCCESS(Result))
        Result = NtfsFileRecordGetBasicInformation(FileCB->FileRec, &Stored);
    if (NT_SUCCESS(Result))
        Result = NtfsReadRequestedAttributes(FileCB, Request->FileAttributes, &Stored, &Basic);
    if (!NT_SUCCESS(Result))
        return Result;

    Requested = Basic.Fields;
    Differs = NtfsBasicDiffers(&Basic, &Stored);
    Result = NtfsStoreBasic(Change, &Basic, AutomaticMask);
    if (!NT_SUCCESS(Result) || Requested == 0)
        return Result;

    if (FileCB->StreamCB)
    {
        NtfsCountBasicChange(Change->VolCB, FileCB->StreamCB->FileReference);
        if (Requested & NTFS_BASIC_INFO_FILE_ATTRIBUTES)
            InterlockedExchange(&FileCB->ArchivePending, FALSE);
    }
    FileCB->NotifyFilter |= NtfsBasicNotifyFilter(Requested);
    if (Differs)
        Change->JournalReason = USN_REASON_BASIC_INFO_CHANGE;
    InterlockedOr((volatile LONG *)&Change->FileObject->Flags, FO_FILE_MODIFIED);
    InterlockedIncrement(&Change->VolCB->DirGeneration);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsSetCaseSensitive(_Inout_ PNTFS_CHANGE Change)
{
    PFILE_CASE_SENSITIVE_INFORMATION Request = Change->Buffer;
    PFileContextBlock FileCB = Change->FileCB;
    NTSTATUS Result;

    if (!NtfsHandleIsDirectory(FileCB))
        return STATUS_INVALID_PARAMETER;
    if (!(FileCB->DesiredAccess & FILE_WRITE_ATTRIBUTES))
        return STATUS_ACCESS_DENIED;
    Result = NtfsRefreshDirectoryRecord(Change->VolCB, FileCB);
    if (NT_SUCCESS(Result))
    {
        Result = NtfsFileRecordSetCaseSensitiveDirectory(FileCB->FileRec, BooleanFlagOn(Request->Flags,
                                                                                       FILE_CS_FLAG_CASE_SENSITIVE_DIR));
    }
    if (NT_SUCCESS(Result))
        InterlockedIncrement(&Change->VolCB->DirGeneration);
    return Result;
}

static
NTSTATUS
NtfsBeginSizeChange(_In_ PNTFS_CHANGE Change,
                    _In_ PLARGE_INTEGER Size)
{
    PSECTION_OBJECT_POINTERS Sections = Change->FileObject->SectionObjectPointer;
    NTSTATUS Result;

    if (NtfsHandleIsDirectory(Change->FileCB))
        return STATUS_INVALID_PARAMETER;
    Result = NtfsRefreshDirectoryRecord(Change->VolCB, Change->FileCB);
    if (NT_SUCCESS(Result) && Sections && Size->QuadPart < NtfsGetCommonFcbHeader(Change->FileCB)->FileSize.QuadPart &&
        !MmCanFileBeTruncated(Sections, Size))
    {
        Result = STATUS_USER_MAPPED_FILE;
    }
    return Result;
}

static
VOID
NtfsFinishSizeChange(_Inout_ PNTFS_CHANGE Change)
{
    PFileContextBlock FileCB = Change->FileCB;

    NtfsPurgeStreamCache(FileCB, Change->FileObject, NULL, 0);
    InterlockedOr((volatile LONG *)&Change->FileObject->Flags, FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED);
    FileCB->NotifyFilter |= FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
    Change->PagingMapStale = FileCB->PagingFileOpen;
}

/* The index of the parent directory has a copy of the sizes of the unnamed stream */
static
VOID
NtfsCountSizeChange(_In_ PNTFS_CHANGE Change)
{
    if (!NtfsHandleIsNamedStream(Change->FileCB) ||
        (NtfsFileRecordGetHeader(Change->FileCB->FileRec)->Flags & FR_IS_DIRECTORY))
    {
        InterlockedIncrement(&Change->VolCB->DirGeneration);
    }
}

static
NTSTATUS
NtfsSetEndOfFile(_Inout_ PNTFS_CHANGE Change)
{
    PFileContextBlock FileCB = Change->FileCB;
    LARGE_INTEGER Size = ((PFILE_END_OF_FILE_INFORMATION)Change->Buffer)->EndOfFile;
    LONGLONG OldSize = NtfsGetCommonFcbHeader(FileCB)->FileSize.QuadPart;
    NTSTATUS Result;

    /* TODO: the cache manager's request to write the valid data length after a lazy write */
    if (Change->Stack->Parameters.SetFile.AdvanceOnly)
        return STATUS_NOT_IMPLEMENTED;
    Result = NtfsBeginSizeChange(Change, &Size);
    if (!NT_SUCCESS(Result))
        return Result;

    Result = NtfsFileRecordSetFileDataSize(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream,
                                           Size.QuadPart);
    if (NT_SUCCESS(Result) && Size.QuadPart == OldSize)
        Result = NtfsFileRecordUpdateAutomaticTimestamps(FileCB->FileRec, NTFS_BASIC_INFO_FILE_ATTRIBUTES);
    if (!NT_SUCCESS(Result))
        return Result;

    NtfsCountSizeChange(Change);
    Result = NtfsRefreshFileSizes(Change->VolCB, FileCB, Change->FileObject);
    if (!NT_SUCCESS(Result) &&
        NT_SUCCESS(NtfsFileRecordSetFileDataSize(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream, OldSize)))
    {
        /* Without a cache map of that size the stream keeps the old one */
        (VOID)NtfsRefreshFileSizes(Change->VolCB, FileCB, Change->FileObject);
    }
    NtfsFinishSizeChange(Change);
    Change->JournalReason = NtfsUsnSizeReason(FileCB, Size.QuadPart, OldSize);
    return Result;
}

static
NTSTATUS
NtfsSetAllocation(_Inout_ PNTFS_CHANGE Change)
{
    PFileContextBlock FileCB = Change->FileCB;
    LARGE_INTEGER Size = ((PFILE_ALLOCATION_INFORMATION)Change->Buffer)->AllocationSize;
    NTSTATUS Result = NtfsBeginSizeChange(Change, &Size);

    if (NT_SUCCESS(Result))
    {
        Result = NtfsFileRecordSetFileAllocationSize(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream,
                                                     Size.QuadPart);
    }
    if (!NT_SUCCESS(Result))
        return Result;

    NtfsCountSizeChange(Change);
    (VOID)NtfsRefreshFileSizes(Change->VolCB, FileCB, Change->FileObject);
    if (FileCB->StreamCB && FileCB->RequestedType == TypeData)
    {
        InterlockedExchange(&FileCB->StreamCB->TrimOnClose,
                            Size.QuadPart > NtfsGetCommonFcbHeader(FileCB)->FileSize.QuadPart);
    }
    NtfsFinishSizeChange(Change);
    /* TODO: an allocation size below the end of file truncates the stream without a change journal reason */
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsSetValidDataLength(_Inout_ PNTFS_CHANGE Change)
{
    PFileContextBlock FileCB = Change->FileCB;
    LONGLONG Length = ((PFILE_VALID_DATA_LENGTH_INFORMATION)Change->Buffer)->ValidDataLength.QuadPart;
    NTSTATUS Result;

    if (!FileCB->ManageVolumeAccess)
        return STATUS_PRIVILEGE_NOT_HELD;
    if (Length < 0)
        return STATUS_INVALID_PARAMETER;
    Result = NtfsRefreshDirectoryRecord(Change->VolCB, FileCB);
    if (NT_SUCCESS(Result))
    {
        Result = NtfsFileRecordSetFileValidDataLength(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream,
                                                      Length);
    }
    if (!NT_SUCCESS(Result))
        return Result;

    (VOID)NtfsRefreshFileSizes(Change->VolCB, FileCB, Change->FileObject);
    InterlockedOr((volatile LONG *)&Change->FileObject->Flags, FO_FILE_MODIFIED);
    if (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY)
        InterlockedIncrement(&Change->VolCB->DirGeneration);
    return STATUS_SUCCESS;
}

/* A volume that is gone or write protected says so to these requests too */
static
NTSTATUS
NtfsRefuseChange(_Inout_ PNTFS_CHANGE Change)
{
    UNREFERENCED_PARAMETER(Change);
    return STATUS_INVALID_PARAMETER;
}

/* TODO: FileLinkInformationEx, and the three classes that are refused */
static const struct
{
    FILE_INFORMATION_CLASS Class;
    ULONG Length;
    NTFS_CHANGE_KIND Kind;
    NTFS_CHANGE_ROUTINE *Routine;
} NtfsChanges[] =
{
    { FileBasicInformation, sizeof(FILE_BASIC_INFORMATION), NtfsChangesRecord, NtfsSetBasic },
    { FileRenameInformation, FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName), NtfsChangesName, NtfsSetName },
    { FileLinkInformation, FIELD_OFFSET(FILE_LINK_INFORMATION, FileName), NtfsChangesName, NtfsSetName },
    { FileDispositionInformation, sizeof(FILE_DISPOSITION_INFORMATION), NtfsChangesRecord, NtfsSetDisposition },
    { FileAllocationInformation, sizeof(FILE_ALLOCATION_INFORMATION), NtfsChangesSize, NtfsSetAllocation },
    { FileEndOfFileInformation, sizeof(FILE_END_OF_FILE_INFORMATION), NtfsChangesSize, NtfsSetEndOfFile },
    { FileValidDataLengthInformation, sizeof(FILE_VALID_DATA_LENGTH_INFORMATION), NtfsChangesValidLength, NtfsSetValidDataLength },
    { FileDispositionInformationEx, sizeof(FILE_DISPOSITION_INFORMATION_EX), NtfsChangesRecord, NtfsSetDisposition },
    { FileRenameInformationEx, FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName), NtfsChangesName, NtfsSetName },
    { FileCaseSensitiveInformation, sizeof(FILE_CASE_SENSITIVE_INFORMATION), NtfsChangesRecord, NtfsSetCaseSensitive },
    { FileObjectIdInformation, 0, NtfsChangesRecord, NtfsRefuseChange },
    { FileQuotaInformation, 0, NtfsChangesRecord, NtfsRefuseChange },
    { FileShortNameInformation, 0, NtfsChangesRecord, NtfsRefuseChange },
};

C_ASSERT(FIELD_OFFSET(FILE_LINK_INFORMATION, FileName) == FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName));
C_ASSERT(FIELD_OFFSET(FILE_LINK_INFORMATION, FileNameLength) == FIELD_OFFSET(FILE_RENAME_INFORMATION, FileNameLength));

static
NTSTATUS
NtfsSetPosition(_In_ PNTFS_CHANGE Change)
{
    PFILE_POSITION_INFORMATION Position = Change->Buffer;
    ULONG SectorMask = Change->VolCB->BytesPerSector - 1;

    if (Change->Length < sizeof(*Position))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Position->CurrentByteOffset.QuadPart < 0 ||
        ((Change->FileObject->Flags & FO_NO_INTERMEDIATE_BUFFERING) &&
         (Position->CurrentByteOffset.LowPart & SectorMask)))
    {
        return STATUS_INVALID_PARAMETER;
    }
    Change->FileObject->CurrentByteOffset = Position->CurrentByteOffset;
    return STATUS_SUCCESS;
}

/* What is wrong with the request itself, in the order in which the answers have precedence */
static
NTSTATUS
NtfsCheckChange(_In_ PNTFS_CHANGE Change,
                _In_ NTFS_CHANGE_KIND Kind)
{
    PFileContextBlock FileCB = Change->FileCB;
    PNtfsVolume Volume = Change->VolCB->DiskVolume;
    LONGLONG Largest;

    if (Kind == NtfsChangesName && ((PFILE_RENAME_INFORMATION)Change->Buffer)->FileNameLength == 0)
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeDismountStarted(Change->VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (FileCB->IsVolumeOpen || !FileCB->FileRec)
        return STATUS_INVALID_PARAMETER;

    if (Kind == NtfsChangesSize)
    {
        /* The end of file and the allocation size are both one LARGE_INTEGER */
        LONGLONG Size = ((PLARGE_INTEGER)Change->Buffer)->QuadPart;

        Largest = ((LONGLONG)Change->VolCB->BytesPerSector * NtfsVolumeGetSectorsPerCluster(Volume) << 32) -
                  NTFS_SIZE_RESERVE;
        if (Size < 0 || Size > Largest)
            return STATUS_INVALID_PARAMETER;
    }
    if (Kind == NtfsChangesValidLength && NtfsHandleIsDirectory(FileCB))
        return STATUS_INVALID_PARAMETER;
    return NtfsVolumeIsReadOnly(Volume) ? STATUS_MEDIA_WRITE_PROTECTED : STATUS_SUCCESS;
}

/* The new name of a stream begins with a colon */
static
BOOLEAN
NtfsChangeRenamesStream(_In_ PNTFS_CHANGE Change)
{
    PFILE_RENAME_INFORMATION Request = Change->Buffer;

    return Change->Stack->Parameters.SetFile.FileInformationClass != FileLinkInformation &&
           !Change->Stack->Parameters.SetFile.FileObject &&
           Change->Length >= FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + sizeof(WCHAR) &&
           Request->FileNameLength >= sizeof(WCHAR) && Request->FileName[0] == L':';
}

/* Writes what the cache still has of the stream and the size that goes with it, with the main resource held */
static
NTSTATUS
NtfsSettleStream(_In_ PNTFS_CHANGE Change,
                 _In_ NTFS_CHANGE_KIND Kind)
{
    PSECTION_OBJECT_POINTERS Sections = Change->FileObject->SectionObjectPointer;
    IO_STATUS_BLOCK Flushed;

    if (Kind == NtfsChangesRecord)
        return STATUS_SUCCESS;
    if (Sections && (Sections->SharedCacheMap || Sections->DataSectionObject) &&
        (Kind != NtfsChangesName || NtfsChangeRenamesStream(Change)))
    {
        CcFlushCache(Sections, NULL, 0, &Flushed);
        if (!NT_SUCCESS(Flushed.Status))
            return Flushed.Status;
    }
    return NtfsPersistPendingSize(Change->VolCB, Change->FileCB, FALSE);
}

static
NTSTATUS
NtfsMakeChange(_Inout_ PNTFS_CHANGE Change,
               _In_ NTFS_CHANGE_KIND Kind,
               _In_ NTFS_CHANGE_ROUTINE *Routine)
{
    PFileContextBlock FileCB = Change->FileCB;
    PERESOURCE Main = NtfsGetMainResource(FileCB);
    PERESOURCE Paging = NtfsGetPagingIoResource(FileCB);
    NTSTATUS Result;

    if (Kind == NtfsChangesSize && FileCB->StreamCB)
    {
        Result = FsRtlCheckOplock(&FileCB->StreamCB->Oplock, Change->Irp, NULL, NULL, NULL);
        ASSERT(Result != STATUS_PENDING);
        if (Result != STATUS_SUCCESS)
            return Result;
    }

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(Main, TRUE);
    Result = NtfsVolumeDismountStarted(Change->VolCB) ? STATUS_VOLUME_DISMOUNTED : NtfsSettleStream(Change, Kind);
    if (NT_SUCCESS(Result))
    {
        ExAcquireResourceExclusiveLite(Paging, TRUE);
        NtfsAcquireMetadata(Change->VolCB);
        Result = NtfsVolumeDismountStarted(Change->VolCB) ? STATUS_VOLUME_DISMOUNTED : Routine(Change);
        NtfsReleaseMetadata(Change->VolCB);
        ExReleaseResourceLite(Paging);
    }
    ExReleaseResourceLite(Main);
    KeLeaveCriticalRegion();

    if (Change->PagingMapStale)
        NtfsPagingFileRefresh(Change->VolCB, FileCB);
    if (NT_SUCCESS(Result) && Change->JournalReason)
        NtfsUsnPostChange(Change->VolCB, FileCB, Change->JournalReason, NULL);
    return Result;
}

_Function_class_(IRP_MJ_SET_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdSetInformation(_In_ PDEVICE_OBJECT VolumeDevice,
                      _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    FILE_INFORMATION_CLASS Class = Stack->Parameters.SetFile.FileInformationClass;
    NTFS_CHANGE Change = { VolumeDevice->DeviceExtension, Stack->FileObject };
    ULONG Index = 0;
    NTSTATUS Result;

    PAGED_CODE();
    Change.FileCB = NtfsGetFileContext(Change.FileObject);
    Change.Irp = Irp;
    Change.Stack = Stack;
    Change.Buffer = Irp->AssociatedIrp.SystemBuffer;
    Change.Length = Stack->Parameters.SetFile.Length;
    while (Index < RTL_NUMBER_OF(NtfsChanges) && NtfsChanges[Index].Class != Class)
        Index++;

    if (!Change.FileCB)
        Result = STATUS_INVALID_DEVICE_REQUEST;
    else if (!Change.Buffer)
        Result = STATUS_INVALID_USER_BUFFER;
    else if (Class == FilePositionInformation)
        Result = NtfsSetPosition(&Change);
    else if (Index == RTL_NUMBER_OF(NtfsChanges))
        Result = STATUS_INVALID_PARAMETER;
    else if (Change.Length < NtfsChanges[Index].Length)
        Result = STATUS_INFO_LENGTH_MISMATCH;
    else
        Result = NtfsCheckChange(&Change, NtfsChanges[Index].Kind);
    if (NT_SUCCESS(Result) && Class != FilePositionInformation)
        Result = NtfsMakeChange(&Change, NtfsChanges[Index].Kind, NtfsChanges[Index].Routine);
    if (NT_SUCCESS(Result) && BooleanFlagOn(Change.FileObject->Flags, FO_WRITE_THROUGH) &&
        (Class == FileRenameInformation || Class == FileRenameInformationEx))
    {
        Result = NtfsFlushRename(Change.VolCB);
    }

    Irp->IoStatus.Status = Result;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Result;
}
