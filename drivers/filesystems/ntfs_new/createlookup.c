/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Find the file that a create request names
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

VOID
NtfsDropLookupParent(
    _Inout_ PVolumeContextBlock VolCB)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    if (VolCB->CachedLookupParent)
        NtfsFileRecordDestroy(VolCB->CachedLookupParent);
    VolCB->CachedLookupParent = NULL;
    VolCB->CachedLookupParentPathLength = 0;
}

BOOLEAN
NtfsIsLookupParent(
    _In_ PVolumeContextBlock VolCB,
    _In_reads_(Length) PCWSTR Path,
    _In_ USHORT Length)
{
    return VolCB->CachedLookupParent &&
           VolCB->CachedLookupParentGeneration == VolCB->DirGeneration &&
           VolCB->CachedLookupParentPathLength == Length &&
           RtlEqualMemory(VolCB->CachedLookupParentPath, Path, Length * sizeof(WCHAR));
}

VOID
NtfsRememberLookupParent(
    _Inout_ PVolumeContextBlock VolCB,
    _In_ PNtfsMasterFileTable Mft,
    _In_ PUNICODE_STRING Name)
{
    WCHAR ParentPath[RTL_NUMBER_OF(VolCB->CachedLookupParentPath)];
    PNtfsFileRecord Parent = NULL;
    PWCHAR LeafName;
    USHORT LeafLength;
    USHORT ParentLength;
    ULONG RemainingLength;
    NTSTATUS Status;

    if (!ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource) ||
        !NtfsSplitParentName(Name, &ParentLength, &LeafName, &LeafLength) ||
        ParentLength > RTL_NUMBER_OF(ParentPath) ||
        NtfsIsLookupParent(VolCB, Name->Buffer, ParentLength))
    {
        return;
    }

    /* The lookup writes the path back as it is spelled on the volume */
    RtlCopyMemory(ParentPath, Name->Buffer, ParentLength * sizeof(WCHAR));
    Status = NtfsMasterFileTableGetFileRecordFromQueryCanonical(Mft, ParentPath, ParentLength, FALSE,
                                                                &RemainingLength, &Parent);
    if (!Parent)
        return;
    if (Status != STATUS_SUCCESS || !NtfsIsDirectoryRecord(Parent))
    {
        NtfsFileRecordDestroy(Parent);
        return;
    }
    NtfsDropLookupParent(VolCB);
    VolCB->CachedLookupParent = Parent;
    VolCB->CachedLookupParentGeneration = VolCB->DirGeneration;
    VolCB->CachedLookupParentPathLength = ParentLength;
    RtlCopyMemory(VolCB->CachedLookupParentPath, ParentPath, ParentLength * sizeof(WCHAR));
}

NTSTATUS
NtfsReadRecordAgain(
    _In_ PVolumeContextBlock VolCB,
    _In_ ULONGLONG FileReference,
    _In_ BOOLEAN Directory,
    _Outptr_ PNtfsFileRecord *File)
{
    NTSTATUS Status;

    *File = NULL;
    Status = NtfsMasterFileTableGetFileRecordByReference(NtfsVolumeGetMft(VolCB->DiskVolume), FileReference, File);
    if (NT_SUCCESS(Status) && NtfsIsDirectoryRecord(*File) != Directory)
        Status = STATUS_FILE_CORRUPT_ERROR;
    if (!NT_SUCCESS(Status) && *File)
    {
        NtfsFileRecordDestroy(*File);
        *File = NULL;
    }
    return Status;
}

/* An open of the directory that served as parent last takes its record over */
static
BOOLEAN
NtfsTakeLookupParent(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    USHORT Length = Name->Length / sizeof(WCHAR);

    if (!ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource))
        return FALSE;
    if (VolCB->CachedLookupParentGeneration != VolCB->DirGeneration)
        NtfsDropLookupParent(VolCB);
    if (Length == VolCB->CachedLookupParentPathLength + 1 && NtfsEndsWithSeparator(Name))
        Length--;
    if (!NtfsIsLookupParent(VolCB, Name->Buffer, Length))
        return FALSE;
    Create->File = VolCB->CachedLookupParent;
    VolCB->CachedLookupParent = NULL;
    VolCB->CachedLookupParentPathLength = 0;
    return TRUE;
}

static
BOOLEAN
NtfsLookupInParent(
    _Inout_ PNTFS_CREATE Create,
    _Out_ PNTSTATUS Status)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    PWCHAR LeafName;
    USHORT LeafLength;
    USHORT ParentLength;

    if (!NtfsSplitParentName(Name, &ParentLength, &LeafName, &LeafLength))
        return FALSE;
    if (VolCB->CachedLookupParentGeneration != VolCB->DirGeneration &&
        ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource))
    {
        NtfsDropLookupParent(VolCB);
    }
    if (!NtfsIsLookupParent(VolCB, Name->Buffer, ParentLength))
        return FALSE;

    *Status = NtfsMasterFileTableGetFileRecordInDirectoryCanonical(Create->Mft, VolCB->CachedLookupParent, LeafName,
                                                                   LeafLength, &Create->File);
    if (NT_SUCCESS(*Status) && NtfsFileRecordGetAttribute(Create->File, TypeReparsePoint, NULL) &&
        !NtfsFileRecordIsWofBacked(Create->File))
    {
        *Status = STATUS_REPARSE;
    }
    return TRUE;
}

/* Reading a path and a file record is most of the cost of an open, so records of earlier opens go first */
static
NTSTATUS
NtfsLookupRecord(
    _Inout_ PNTFS_CREATE Create,
    _Out_ PULONG RemainingLength)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    BOOLEAN OpenReparsePoint = !!(Create->Options & FILE_OPEN_REPARSE_POINT);
    NTSTATUS Status;

    *RemainingLength = 0;
    Create->CachedRecord = NtfsAcquireCachedRecord(VolCB, Name->Buffer, Name->Length / sizeof(WCHAR));
    if (Create->CachedRecord)
    {
        if (OpenReparsePoint || !NtfsFileRecordGetAttribute(Create->CachedRecord->Record, TypeReparsePoint, NULL) ||
            NtfsFileRecordIsWofBacked(Create->CachedRecord->Record))
        {
            Create->File = Create->CachedRecord->Record;
            return STATUS_SUCCESS;
        }
        NtfsReleaseCachedRecord(VolCB, Create->CachedRecord);
        Create->CachedRecord = NULL;
    }
    if (Create->Disposition == FILE_OPEN && NtfsTakeLookupParent(Create))
        return STATUS_SUCCESS;
    if (!OpenReparsePoint && NtfsLookupInParent(Create, &Status))
        return Status;
    return NtfsMasterFileTableGetFileRecordFromQueryCanonical(Create->Mft, Name->Buffer, Name->Length / sizeof(WCHAR),
                                                              OpenReparsePoint, RemainingLength, &Create->File);
}

/*
 * STATUS_REPARSE hands the reparse data to the I/O manager: the tag in Information, a pool block with the data in
 * AuxiliaryBuffer, and in its Reserved field the number of bytes of the name that were not used
 */
static
NTSTATUS
NtfsAnswerReparse(
    _Inout_ PNTFS_CREATE Create,
    _In_opt_ PNtfsFileRecord File,
    _In_ ULONG RemainingLength)
{
    PREPARSE_DATA_BUFFER Data;
    ULONG Length = 0;
    NTSTATUS Status;

    if (!File || RemainingLength > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    Status = NtfsFileRecordReadReparsePoint(File, NULL, &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL)
        return NT_SUCCESS(Status) ? STATUS_IO_REPARSE_DATA_INVALID : Status;
    if (Length < REPARSE_DATA_BUFFER_HEADER_SIZE || Length > NTFS_MAXIMUM_REPARSE_DATA_BUFFER_SIZE)
        return STATUS_IO_REPARSE_DATA_INVALID;

    Data = ExAllocatePoolWithTag(NonPagedPoolNx, Length, TAG_NTFS);
    if (!Data)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = NtfsFileRecordReadReparsePoint(File, (PUCHAR)Data, &Length);
    if (NT_SUCCESS(Status) && (Length < REPARSE_DATA_BUFFER_HEADER_SIZE ||
                               Data->ReparseDataLength > Length - REPARSE_DATA_BUFFER_HEADER_SIZE))
    {
        Status = STATUS_IO_REPARSE_DATA_INVALID;
    }
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Data, TAG_NTFS);
        return Status;
    }
    Data->Reserved = (USHORT)RemainingLength;
    Create->Irp->Tail.Overlay.AuxiliaryBuffer = (PCHAR)Data;
    Create->Information = Data->ReparseTag;
    return STATUS_REPARSE;
}

/* The target of a rename or a link does not have to exist, but its directory does, and that is what gets opened */
static
NTSTATUS
NtfsLookupTarget(
    _Inout_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    PNtfsFileRecord File = NULL;
    ULONG RemainingLength = 0;
    NTSTATUS Status;

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Create->Mft, Name->Buffer, Name->Length / sizeof(WCHAR), TRUE,
                                                         &RemainingLength, &File);
    if (Status == STATUS_REPARSE)
    {
        Status = NtfsAnswerReparse(Create, File, RemainingLength);
    }
    else if (NtfsIsNotFound(Status))
    {
        if (File)
            NtfsFileRecordDestroy(File);
        File = NULL;
        Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Create->Mft, Name->Buffer, Create->TargetParentLength,
                                                             TRUE, &RemainingLength, &File);
        Status = Status == STATUS_SUCCESS && File && NtfsIsDirectoryRecord(File) ? STATUS_SUCCESS
                                                                                 : STATUS_OBJECT_PATH_NOT_FOUND;
    }
    if (File)
        NtfsFileRecordDestroy(File);
    if (Status == STATUS_SUCCESS)
        Name->Length = Create->TargetParentLength * sizeof(WCHAR);
    return Status;
}

static
NTSTATUS
NtfsCheckStreamType(
    _In_ PNTFS_CREATE Create)
{
    AttributeType Type;
    PWSTR Stream = NULL;
    NTSTATUS Status;

    Status = NtfsVolumeGetADSPreference(Create->VolCB->DiskVolume, &Create->FileObject->FileName, &Type, &Stream);
    if (Stream)
        ExFreePool(Stream);
    if (NT_SUCCESS(Status) && Type != TypeData && Type != TypeIndexAllocation && Type != TypeBitmap)
        Status = STATUS_ACCESS_DENIED;
    return Status;
}

BOOLEAN
NtfsIsReservedFile(
    _In_ PNtfsFileRecord File)
{
    ULONGLONG Number = NtfsFileRecordGetNumber(File);

    return NtfsFileRecordGetHeader(File)->BaseFileRecord == 0 &&
           (Number == _LogFile || Number == _Bitmap || Number == _Boot || Number == _BadClus);
}

static
NTSTATUS
NtfsLookupName(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    BOOLEAN ById = !!(Create->Options & FILE_OPEN_BY_FILE_ID);
    BOOLEAN OpenReparsePoint = !!(Create->Options & FILE_OPEN_REPARSE_POINT);
    BOOLEAN NamesStream = NtfsFindStreamPart(Name) != Name->Length / sizeof(WCHAR);
    ULONG RemainingLength;
    USHORT InvalidParentLength;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!ById)
    {
        Status = NtfsCheckTraverseAccess(Create->Mft, Name, Create->RelatedReference, Create->RelatedLength, FALSE,
                                         Create->Security->AccessState, Create->AccessMode);
    }
    if (NT_SUCCESS(Status) && !Create->TargetDirectory)
        Status = NtfsCheckStreamType(Create);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Create->TargetDirectory)
    {
        Status = NtfsLookupTarget(Create);
        if (Status != STATUS_SUCCESS)
            return Status;
    }
    /* A stream has several spellings, and a new file ends only the entry of its own name */
    else if (Create->Disposition == FILE_OPEN && !OpenReparsePoint && !NamesStream &&
             NtfsIsNameKnownMissing(VolCB, Name->Buffer, Name->Length / sizeof(WCHAR)))
    {
        return NtfsTranslateNotFoundStatus(Create->Mft, Name);
    }

    Status = NtfsLookupRecord(Create, &RemainingLength);
    if (Status == STATUS_REPARSE)
        return NtfsAnswerReparse(Create, Create->File, RemainingLength);
    if (NtfsIsNotFound(Status))
    {
        Status = NtfsTranslateNotFoundStatus(Create->Mft, Name);
        if (!OpenReparsePoint)
        {
            if (Create->Disposition == FILE_OPEN)
                NtfsRememberLookupParent(VolCB, Create->Mft, Name);
            if (!NamesStream)
                NtfsRecordNameMissing(VolCB, Name->Buffer, Name->Length / sizeof(WCHAR));
        }
        return Status;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    /* Another system can have written such a name; it still cannot be opened */
    if (!Create->TargetDirectory && !ById && NtfsFindInvalidComponent(Name, &InvalidParentLength))
        return STATUS_OBJECT_NAME_INVALID;
    if (Create->Disposition == FILE_OPEN && !(Create->Security->DesiredAccess & DELETE) &&
        !(Create->Options & FILE_DELETE_ON_CLOSE) && !NtfsIsDirectoryRecord(Create->File) &&
        (!VolCB->CachedLookupParent || VolCB->CachedLookupParentGeneration != VolCB->DirGeneration))
    {
        NtfsRememberLookupParent(VolCB, Create->Mft, Name);
    }
    return STATUS_SUCCESS;
}

static
BOOLEAN
NtfsIsDirectoryIndexName(
    _In_opt_ PCWSTR Stream)
{
    UNICODE_STRING IndexName = RTL_CONSTANT_STRING(L"$I30");
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Stream);
    return !Stream || RtlEqualUnicodeString(&Name, &IndexName, TRUE);
}

/* An index or its bitmap can only be read, and only by its own name */
static
NTSTATUS
NtfsCheckIndexStream(
    _In_ PNTFS_CREATE Create,
    _In_ AttributeType Type,
    _In_opt_ PWSTR Stream)
{
    const ACCESS_MASK ChangeAccess = FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA |
                                     DELETE | WRITE_DAC | WRITE_OWNER | GENERIC_WRITE | GENERIC_ALL | MAXIMUM_ALLOWED;

    if (!NtfsFileRecordGetAttribute(Create->File, Type, Stream) &&
        (Type != TypeIndexAllocation || !NtfsFileRecordGetAttribute(Create->File, TypeIndexRoot, Stream)))
    {
        return Type == TypeBitmap ? STATUS_ACCESS_DENIED : STATUS_INVALID_PARAMETER;
    }
    if (Create->TargetDirectory || Create->Disposition != FILE_OPEN ||
        (Create->Security->DesiredAccess & ChangeAccess) || (Create->Options & FILE_DELETE_ON_CLOSE))
    {
        return STATUS_ACCESS_DENIED;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsSelectStream(
    _Inout_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    USHORT StreamPart = NtfsFindStreamPart(Name);
    BOOLEAN Directory = NtfsIsDirectoryRecord(Create->File);
    AttributeType Type;
    PWSTR Stream = NULL;
    NTSTATUS Status;

    Status = NtfsVolumeGetADSPreference(Create->VolCB->DiskVolume, Name, &Type, &Stream);
    if (NT_SUCCESS(Status))
    {
        if (Type == TypeIndexAllocation && NtfsIsDirectoryIndexName(Stream))
        {
            if (Directory)
                Name->Length = StreamPart * sizeof(WCHAR);
            else
                Status = STATUS_ACCESS_DENIED;
        }
        else if (Type == TypeIndexAllocation || Type == TypeBitmap)
        {
            Status = NtfsCheckIndexStream(Create, Type, Stream);
        }
        else if (Stream && Stream[0])
        {
            Create->NamedStream = Type == TypeData && !Create->TargetDirectory;
            if (Create->NamedStream)
                Status = NtfsCheckNamedStreamDisposition(Create->File, Stream, Create->Disposition,
                                                         &Create->StreamFound);
        }
        else if (Type == TypeData && Directory && StreamPart < Name->Length / sizeof(WCHAR))
        {
            Status = (Create->Options & FILE_DIRECTORY_FILE) ? STATUS_NOT_A_DIRECTORY : STATUS_FILE_IS_A_DIRECTORY;
        }
    }
    if (Stream)
        ExFreePool(Stream);
    Create->Directory = Directory && !Create->NamedStream;
    return Status;
}

static
NTSTATUS
NtfsNameCollision(
    _In_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileObject->FileName;

    if (Create->Directory && (Name->Length == 0 || (Name->Length == sizeof(WCHAR) && Name->Buffer[0] == L'\\')))
        return STATUS_ACCESS_DENIED;
    return NtfsIsLinkDeletePending(Create->VolCB, Create->File, Name) ? STATUS_DELETE_PENDING
                                                                      : STATUS_OBJECT_NAME_COLLISION;
}

static
NTSTATUS
NtfsCheckFoundFile(
    _Inout_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    BOOLEAN New = Create->Disposition == FILE_CREATE;
    NTSTATUS Status;

    if (NtfsIsReservedFile(Create->File) && !(Create->Options & FILE_DIRECTORY_FILE))
        return STATUS_ACCESS_DENIED;
    Status = NtfsSelectStream(Create);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Create->Directory)
    {
        if (Create->Options & FILE_NON_DIRECTORY_FILE)
            return STATUS_FILE_IS_A_DIRECTORY;
        NtfsTrimSeparators(Name);
    }
    else
    {
        if (Create->Options & FILE_DIRECTORY_FILE)
        {
            return New && NtfsFindStreamPart(Name) == Name->Length / sizeof(WCHAR) ? STATUS_OBJECT_NAME_COLLISION
                                                                                   : STATUS_NOT_A_DIRECTORY;
        }
        if (NtfsEndsWithSeparator(Name))
        {
            return (Create->Options & FILE_NON_DIRECTORY_FILE) ? STATUS_OBJECT_NAME_INVALID
                                                               : STATUS_NOT_A_DIRECTORY;
        }
    }
    if (New && !Create->NamedStream)
        return NtfsNameCollision(Create);
    return Create->Directory && Create->Replaces ? STATUS_OBJECT_NAME_COLLISION : STATUS_SUCCESS;
}

/* The block that will take the new record is read without the volume lock, after which the name can exist */
static
BOOLEAN
NtfsReadAheadNewRecord(
    _In_ PNTFS_CREATE Create)
{
    ULONGLONG Offset;
    ULONG Size;

    ASSERT(!Create->SharedMetadata);
    return NtfsGetAllocationRecordOffset(Create->Mft, &Offset, &Size) &&
           NtfsReadAheadMetadata(Create->VolCB, Offset, Size);
}

NTSTATUS
NtfsLocateFile(
    _Inout_ PNTFS_CREATE Create)
{
    BOOLEAN Creates = !Create->TargetDirectory && Create->Disposition != FILE_OPEN &&
                      Create->Disposition != FILE_OVERWRITE && Create->Disposition <= FILE_MAXIMUM_DISPOSITION;
    NTSTATUS Status;

    Status = NtfsLookupName(Create);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND && Creates && NtfsReadAheadNewRecord(Create))
    {
        Status = NtfsQueryVolumeOpenState(Create->VolCB);
        if (NT_SUCCESS(Status))
            Status = NtfsLookupName(Create);
    }
    if (Status == STATUS_SUCCESS)
    {
        Create->Found = TRUE;
        return NtfsCheckFoundFile(Create);
    }
    if (Status != STATUS_OBJECT_NAME_NOT_FOUND)
        return Status;
    if (Creates)
        return NtfsCreateNewFile(Create);
    Create->Information = FILE_DOES_NOT_EXIST;
    return Status;
}
