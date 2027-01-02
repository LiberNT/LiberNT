/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Answers IRP_MJ_QUERY_INFORMATION
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/information.h"

#define NTFS_COMPRESSION_UNIT_CLUSTERS_SHIFT 4
#define NTFS_COMPRESSION_CHUNK_SHIFT 12

typedef struct _NTFS_QUERY
{
    PVolumeContextBlock VolCB;
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PVOID Buffer;
    ULONG Length;
    ULONG_PTR Information;
} NTFS_QUERY, *PNTFS_QUERY;

typedef NTSTATUS NTFS_QUERY_ROUTINE(_Inout_ PNTFS_QUERY Query);

typedef enum _NTFS_QUERY_LOCK
{
    NtfsQueryUnlocked,
    NtfsQueryLocksName,     /* the metadata, which a rename holds */
    NtfsQueryLocksRecord    /* the main resource too, and a current file record */
} NTFS_QUERY_LOCK;

typedef struct _NTFS_STREAM_SIZES
{
    LARGE_INTEGER Allocation;
    LARGE_INTEGER EndOfFile;
    BOOLEAN Resident;
} NTFS_STREAM_SIZES, *PNTFS_STREAM_SIZES;

static
PAttribute
NtfsGetHandleAttribute(_In_ PFileContextBlock FileCB)
{
    if (NtfsHandleIsDirectory(FileCB))
        return NtfsFileRecordGetAttribute(FileCB->FileRec, TypeIndexAllocation, (PWSTR)L"$I30");
    return NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream);
}

static
NTSTATUS
NtfsReadStreamSizes(_In_ PFileContextBlock FileCB,
                    _Out_ PNTFS_STREAM_SIZES Sizes)
{
    NTSTATUS Status = NtfsFileRecordCheckDurableState(FileCB->FileRec);
    PAttribute Attribute;

    RtlZeroMemory(Sizes, sizeof(*Sizes));
    if (!NT_SUCCESS(Status))
        return Status;
    Attribute = NtfsGetHandleAttribute(FileCB);
    if (!Attribute)
        return STATUS_SUCCESS;

    Sizes->Resident = !Attribute->IsNonResident;
    if (FileCB->StreamCB && FileCB->StreamCB->SizePending)
    {
        Sizes->EndOfFile = NtfsGetCommonFcbHeader(FileCB)->FileSize;
        Sizes->Allocation = NtfsGetCommonFcbHeader(FileCB)->AllocationSize;
    }
    else if (Sizes->Resident)
    {
        Sizes->EndOfFile.QuadPart = Attribute->Resident.DataLength;
        Sizes->Allocation = Sizes->EndOfFile;
    }
    else
    {
        Sizes->EndOfFile.QuadPart = Attribute->NonResident.DataSize;
        Sizes->Allocation.QuadPart = NtfsAttributeGetPhysicalAllocationSize(Attribute);
    }
    if (Sizes->Resident)
        Sizes->Allocation.QuadPart = ALIGN_UP_BY(Sizes->Allocation.QuadPart, sizeof(ULONGLONG));
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsReadBasicInformation(_In_ PFileContextBlock FileCB,
                         _Out_ PFILE_BASIC_INFORMATION Basic)
{
    NtfsFileBasicInformation Stored;
    PAttribute Attribute;
    NTSTATUS Status = NtfsFileRecordGetBasicInformation(FileCB->FileRec, &Stored);

    RtlZeroMemory(Basic, sizeof(*Basic));
    if (!NT_SUCCESS(Status))
        return Status;
    Basic->CreationTime.QuadPart = Stored.CreationTime;
    Basic->LastAccessTime.QuadPart = Stored.LastAccessTime;
    Basic->LastWriteTime.QuadPart = Stored.LastWriteTime;
    Basic->ChangeTime.QuadPart = Stored.ChangeTime;
    Basic->FileAttributes = Stored.FileAttributes;
    if (!NtfsHandleIsNamedStream(FileCB))
        return STATUS_SUCCESS;

    /* FIXME: a plain stream of a sparse file is reported as sparse, the library marks the record and not the stream */
    Basic->FileAttributes &= ~(FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_NORMAL);
    Attribute = NtfsGetHandleAttribute(FileCB);
    if (Attribute && (Attribute->Flags & ATTR_COMPRESSION_MASK))
        Basic->FileAttributes |= FILE_ATTRIBUTE_COMPRESSED;
    if (Basic->FileAttributes == 0)
        Basic->FileAttributes = FILE_ATTRIBUTE_NORMAL;
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsReadReparseTag(_In_ PNtfsFileRecord Record,
                   _In_ ULONG FileAttributes,
                   _Out_ PULONG ReparseTag)
{
    PReparsePointEx Point;
    ULONG Bytes = 0;
    NTSTATUS Status;

    *ReparseTag = 0;
    if (!(FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return STATUS_SUCCESS;

    Status = NtfsFileRecordReadReparsePoint(Record, NULL, &Bytes);
    if (Status != STATUS_BUFFER_TOO_SMALL)
        return NT_SUCCESS(Status) ? STATUS_FILE_CORRUPT_ERROR : Status;
    Point = ExAllocatePoolWithTag(PagedPool, Bytes, TAG_NTFS);
    if (!Point)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = NtfsFileRecordReadReparsePoint(Record, (PUCHAR)Point, &Bytes);
    if (NT_SUCCESS(Status))
        *ReparseTag = Point->ReparseType;
    ExFreePoolWithTag(Point, TAG_NTFS);
    return Status;
}

/* Links whose last open handle deletes them are not counted any more, although the record still has them */
static
ULONG
NtfsCountDeletedLinks(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB)
{
    PLIST_ENTRY Bucket, StreamEntry, OpenEntry;
    ULONGLONG Reference;
    ULONG Count = 0;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    if (!FileCB->StreamCB)
        return 0;

    Reference = FileCB->StreamCB->FileReference;
    Bucket = NtfsStreamHashBucket(VolCB, Reference);
    NtfsLockStreamBucket(VolCB, Reference);
    for (StreamEntry = Bucket->Flink; StreamEntry != Bucket; StreamEntry = StreamEntry->Flink)
    {
        PStreamContextBlock Stream = CONTAINING_RECORD(StreamEntry, StreamContextBlock, HashEntry);
        PLIST_ENTRY Opens = &Stream->NativeScb.CcbList;

        if (Stream->FileReference != Reference)
            continue;
        for (OpenEntry = Opens->Flink; OpenEntry != Opens; OpenEntry = OpenEntry->Flink)
        {
            PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(OpenEntry, NTFS_NATIVE_CCB, StreamEntry);

            /* Every handle of the link carries the state, the first one stands for the link */
            if (Ccb->Lcb && !NtfsIsLinkDetached(Ccb->Lcb) && Ccb->Lcb->CcbList.Flink == &Ccb->LcbEntry &&
                CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb)->DeletePending)
            {
                Count++;
            }
        }
    }
    NtfsUnlockStreamBucket(VolCB, Reference);
    return Count;
}

static
NTSTATUS
NtfsQueryBasic(_Inout_ PNTFS_QUERY Query)
{
    return NtfsReadBasicInformation(Query->FileCB, Query->Buffer);
}

static
NTSTATUS
NtfsQueryStandard(_Inout_ PNTFS_QUERY Query)
{
    PFILE_STANDARD_INFORMATION_EX Standard = Query->Buffer;
    PFileContextBlock FileCB = Query->FileCB;
    NTFS_STREAM_SIZES Sizes;
    ULONG Links, Deleted;
    NTSTATUS Status = NtfsReadStreamSizes(FileCB, &Sizes);

    if (!NT_SUCCESS(Status))
        return Status;
    Links = NtfsFileRecordGetLinkCount(FileCB->FileRec);
    Deleted = NtfsCountDeletedLinks(Query->VolCB, FileCB);
    Standard->AllocationSize = Sizes.Allocation;
    Standard->EndOfFile = Sizes.EndOfFile;
    Standard->NumberOfLinks = Links - min(Links, Deleted);
    Standard->DeletePending = FileCB->DeletePending || (FileCB->StreamCB && FileCB->StreamCB->DeletePending);
    Standard->Directory = NtfsHandleIsDirectory(FileCB);
    Standard->AlternateStream = NtfsHandleIsNamedStream(FileCB);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsQueryInternal(_Inout_ PNTFS_QUERY Query)
{
    PFILE_INTERNAL_INFORMATION Internal = Query->Buffer;

    Internal->IndexNumber.QuadPart = NtfsFileRecordGetReference(Query->FileCB->FileRec);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsQueryEaSize(_Inout_ PNTFS_QUERY Query)
{
    PFILE_EA_INFORMATION Ea = Query->Buffer;
    EAInformationEx Attributes;
    ULONG Bytes = 0;
    NTSTATUS Status = NtfsFileRecordReadExtendedAttributes(Query->FileCB->FileRec, NULL, &Bytes, &Attributes);

    if (Status == STATUS_BUFFER_TOO_SMALL)
        Ea->EaSize = Attributes.UnpackedEASize;
    else if (Status != STATUS_NO_EAS_ON_FILE)
        return Status;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsQueryNetworkOpen(_Inout_ PNTFS_QUERY Query)
{
    PFILE_NETWORK_OPEN_INFORMATION Network = Query->Buffer;
    FILE_BASIC_INFORMATION Basic;
    NTFS_STREAM_SIZES Sizes;
    NTSTATUS Status = NtfsReadStreamSizes(Query->FileCB, &Sizes);

    if (NT_SUCCESS(Status))
        Status = NtfsReadBasicInformation(Query->FileCB, &Basic);
    if (!NT_SUCCESS(Status))
        return Status;
    Network->CreationTime = Basic.CreationTime;
    Network->LastAccessTime = Basic.LastAccessTime;
    Network->LastWriteTime = Basic.LastWriteTime;
    Network->ChangeTime = Basic.ChangeTime;
    Network->AllocationSize = Sizes.Allocation;
    Network->EndOfFile = Sizes.EndOfFile;
    Network->FileAttributes = Basic.FileAttributes;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsQueryAttributeTag(_Inout_ PNTFS_QUERY Query)
{
    PFILE_ATTRIBUTE_TAG_INFORMATION Tag = Query->Buffer;
    FILE_BASIC_INFORMATION Basic;
    NTSTATUS Status = NtfsReadBasicInformation(Query->FileCB, &Basic);

    if (!NT_SUCCESS(Status))
        return Status;
    Tag->FileAttributes = Basic.FileAttributes;
    return NtfsReadReparseTag(Query->FileCB->FileRec, Basic.FileAttributes, &Tag->ReparseTag);
}

static
NTSTATUS
NtfsQueryCompression(_Inout_ PNTFS_QUERY Query)
{
    PFILE_COMPRESSION_INFORMATION Compression = Query->Buffer;
    PFileContextBlock FileCB = Query->FileCB;
    FILE_BASIC_INFORMATION Basic;
    NTFS_STREAM_SIZES Sizes;
    ULONG ClusterShift;
    BOOLEAN Compressed;
    NTSTATUS Status = NtfsReadStreamSizes(FileCB, &Sizes);

    if (NT_SUCCESS(Status))
        Status = NtfsReadBasicInformation(FileCB, &Basic);
    if (!NT_SUCCESS(Status))
        return Status;

    Compressed = BooleanFlagOn(Basic.FileAttributes, FILE_ATTRIBUTE_COMPRESSED);
    if (!NtfsHandleIsDirectory(FileCB))
    {
        BOOLEAN Holes = Compressed || (Basic.FileAttributes & FILE_ATTRIBUTE_SPARSE_FILE);

        Compression->CompressedFileSize = Holes && !Sizes.Resident ? Sizes.Allocation : Sizes.EndOfFile;
    }
    if (Compressed)
    {
        BitScanReverse(&ClusterShift, Query->VolCB->BytesPerSector *
                                          NtfsVolumeGetSectorsPerCluster(Query->VolCB->DiskVolume));
        Compression->CompressionFormat = COMPRESSION_FORMAT_LZNT1;
        Compression->CompressionUnitShift = (UCHAR)(ClusterShift + NTFS_COMPRESSION_UNIT_CLUSTERS_SHIFT);
        Compression->ChunkShift = NTFS_COMPRESSION_CHUNK_SHIFT;
        Compression->ClusterShift = (UCHAR)ClusterShift;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsQueryCaseSensitive(_Inout_ PNTFS_QUERY Query)
{
    PFILE_CASE_SENSITIVE_INFORMATION CaseSensitive = Query->Buffer;

    if (NtfsFileRecordIsCaseSensitiveDirectory(Query->FileCB->FileRec))
        CaseSensitive->Flags = FILE_CS_FLAG_CASE_SENSITIVE_DIR;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsQueryId(_Inout_ PNTFS_QUERY Query)
{
    PFILE_ID_INFORMATION Id = Query->Buffer;
    ULONGLONG Reference = NtfsFileRecordGetReference(Query->FileCB->FileRec);
    NtfsVolumeInformation Volume;
    NTSTATUS Status = NtfsVolumeQueryInformation(Query->VolCB->DiskVolume, &Volume);

    if (!NT_SUCCESS(Status))
        return Status;
    Id->VolumeSerialNumber = Volume.VolumeSerialNumber;
    RtlCopyMemory(&Id->FileId, &Reference, sizeof(Reference));
    return STATUS_SUCCESS;
}

/* FILE_STAT_LX_INFORMATION begins with the members of FILE_STAT_INFORMATION */
static
NTSTATUS
NtfsQueryStat(_Inout_ PNTFS_QUERY Query)
{
    PFILE_STAT_INFORMATION Stat = Query->Buffer;
    FILE_STANDARD_INFORMATION_EX Standard;
    FILE_BASIC_INFORMATION Basic;
    NTFS_QUERY Part = *Query;
    NTSTATUS Status = NtfsReadBasicInformation(Query->FileCB, &Basic);

    Part.Buffer = &Standard;
    if (NT_SUCCESS(Status))
        Status = NtfsQueryStandard(&Part);
    if (!NT_SUCCESS(Status))
        return Status;
    Stat->FileId.QuadPart = NtfsFileRecordGetReference(Query->FileCB->FileRec);
    Stat->CreationTime = Basic.CreationTime;
    Stat->LastAccessTime = Basic.LastAccessTime;
    Stat->LastWriteTime = Basic.LastWriteTime;
    Stat->ChangeTime = Basic.ChangeTime;
    Stat->AllocationSize = Standard.AllocationSize;
    Stat->EndOfFile = Standard.EndOfFile;
    Stat->FileAttributes = Basic.FileAttributes;
    Stat->NumberOfLinks = Standard.NumberOfLinks;
    Stat->EffectiveAccess = Query->FileCB->MaximumAccess;
    return NtfsReadReparseTag(Query->FileCB->FileRec, Basic.FileAttributes, &Stat->ReparseTag);
}

static
NTSTATUS
NtfsQueryStatLx(_Inout_ PNTFS_QUERY Query)
{
    PFILE_STAT_LX_INFORMATION Stat = Query->Buffer;
    NTSTATUS Status = NtfsQueryStat(Query);

    if (NT_SUCCESS(Status))
        Status = NtfsQueryLxMetadata(Query->FileCB, Stat);
    /* The access of a file with a Linux mode follows from that mode */
    if (NT_SUCCESS(Status) && (Stat->LxFlags & LX_FILE_METADATA_HAS_MODE))
        Stat->EffectiveAccess = 0;
    return Status;
}

/* Adds text to the name, whose length counts what did not fit too */
static
VOID
NtfsAppendName(_In_ PNTFS_QUERY Query,
               _Inout_ PFILE_NAME_INFORMATION Name,
               _In_reads_bytes_(Bytes) const WCHAR *Text,
               _In_ ULONG Bytes)
{
    ULONG Room = Query->Length - FIELD_OFFSET(FILE_NAME_INFORMATION, FileName);

    if (Name->FileNameLength < Room)
    {
        Room = (Room - Name->FileNameLength) & ~(ULONG)(sizeof(WCHAR) - 1);
        RtlCopyMemory((PUCHAR)Name->FileName + Name->FileNameLength, Text, min(Room, Bytes));
    }
    Name->FileNameLength += Bytes;
}

static
NTSTATUS
NtfsFinishName(_Inout_ PNTFS_QUERY Query,
               _In_ PFILE_NAME_INFORMATION Name)
{
    ULONG Header = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName);
    ULONG Room = (Query->Length - Header) & ~(ULONG)(sizeof(WCHAR) - 1);

    Query->Information = Header + min(Room, Name->FileNameLength);
    return Name->FileNameLength > Room ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

/* The path of the handle without the stream it was opened with */
static
UNICODE_STRING
NtfsGetHandlePath(_In_ PFileContextBlock FileCB)
{
    UNICODE_STRING Path = *NtfsTxfDisplayName(FileCB);
    USHORT Index = Path.Length / sizeof(WCHAR);

    /* What an open by file id has before its last backslash can be any character */
    while (Index != 0 && Path.Buffer[--Index] != L'\\')
    {
        if (Path.Buffer[Index] == L':')
            Path.Length = Index * sizeof(WCHAR);
    }
    return Path;
}

static
VOID
NtfsAppendStreamName(_In_ PNTFS_QUERY Query,
                     _Inout_ PFILE_NAME_INFORMATION Name)
{
    PFileContextBlock FileCB = Query->FileCB;
    PAttribute Attribute;

    if (!NtfsHandleIsNamedStream(FileCB))
        return;
    NtfsAppendName(Query, Name, L":", sizeof(WCHAR));
    Attribute = NtfsGetHandleAttribute(FileCB);
    if (Attribute)
        NtfsAppendName(Query, Name, (PWSTR)((PUCHAR)Attribute + Attribute->NameOffset),
                       Attribute->NameLength * sizeof(WCHAR));
    else
        NtfsAppendName(Query, Name, FileCB->RequestedStream, (ULONG)(wcslen(FileCB->RequestedStream) * sizeof(WCHAR)));
}

static
NTSTATUS
NtfsQueryName(_Inout_ PNTFS_QUERY Query)
{
    UNICODE_STRING Path = NtfsGetHandlePath(Query->FileCB);

    NtfsAppendName(Query, Query->Buffer, Path.Buffer, Path.Length);
    NtfsAppendStreamName(Query, Query->Buffer);
    return NtfsFinishName(Query, Query->Buffer);
}

/* The path as the directories store it, long names only */
static
NTSTATUS
NtfsQueryNormalizedName(_Inout_ PNTFS_QUERY Query)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(Query->VolCB->DiskVolume);
    PFileContextBlock FileCB = Query->FileCB;
    PNTFS_NATIVE_LCB Lcb = FileCB->NativeCcb.Lcb;
    UNICODE_STRING Path = NtfsGetHandlePath(FileCB);
    UNICODE_STRING Leaf, Link = { 0 };
    PStreamContextBlock Parent;
    ULONG Capacity = MAXUSHORT / sizeof(WCHAR);
    ULONG Length = 0;
    PWCHAR Directory;
    NTSTATUS Status;

    if (Path.Length <= sizeof(WCHAR) || (FileCB->CreateOptions & FILE_OPEN_BY_FILE_ID) ||
        (Lcb && NtfsIsLinkDetached(Lcb)))
    {
        return NtfsQueryName(Query);
    }

    Directory = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(WCHAR), TAG_NTFS);
    if (!Directory)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (FileCB->Txf)
    {
        Status = NtfsTxfNormalizedName(Query->VolCB, FileCB, Directory, Capacity, &Length);
    }
    else
    {
        Status = NtfsReferenceNameParent(Query->VolCB, &Path, &Parent, &Leaf);
        if (NT_SUCCESS(Status))
        {
            Status = NtfsMasterFileTableGetPathFromFileReference(Mft, Parent->FileReference, Directory, Capacity,
                                                                 &Length);
            if (NT_SUCCESS(Status))
                Status = NtfsMasterFileTableGetLinkName(Mft, FileCB->FileRec, Parent->FileReference, &Leaf, &Link);
            NtfsDereferenceStreamContext(Query->VolCB, Parent);
        }
    }
    if (NT_SUCCESS(Status))
    {
        NtfsAppendName(Query, Query->Buffer, Directory, Length * sizeof(WCHAR));
        if (Link.Length != 0 && Length > 1)
            NtfsAppendName(Query, Query->Buffer, L"\\", sizeof(WCHAR));
        NtfsAppendName(Query, Query->Buffer, Link.Buffer, Link.Length);
        NtfsAppendStreamName(Query, Query->Buffer);
        Status = NtfsFinishName(Query, Query->Buffer);
    }
    ExFreePoolWithTag(Directory, TAG_NTFS);
    return Status;
}

static
NTSTATUS
NtfsQueryAlternateName(_Inout_ PNTFS_QUERY Query)
{
    PFILE_NAME_INFORMATION Name = Query->Buffer;
    PFileContextBlock FileCB = Query->FileCB;
    PNTFS_NATIVE_LCB Lcb = FileCB->NativeCcb.Lcb;
    ULONG Room = (Query->Length - FIELD_OFFSET(FILE_NAME_INFORMATION, FileName)) & ~(ULONG)(sizeof(WCHAR) - 1);
    UNICODE_STRING ShortName = RTL_CONSTANT_STRING(L"\\");
    NTSTATUS Status = STATUS_SUCCESS;

    if (FileCB->CreateOptions & FILE_OPEN_BY_FILE_ID)
        return STATUS_INVALID_PARAMETER;
    if (NtfsFileRecordGetNumber(FileCB->FileRec) != _Root)
    {
        if (!Lcb || !Lcb->ParentScb || NtfsIsLinkDetached(Lcb))
            return STATUS_OBJECT_NAME_NOT_FOUND;
        Status = NtfsMasterFileTableGetLinkShortName(NtfsVolumeGetMft(Query->VolCB->DiskVolume), FileCB->FileRec,
                                                     CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock,
                                                                       NativeScb)->FileReference,
                                                     &Lcb->FileName, &ShortName);
        if (NT_SUCCESS(Status) && ShortName.Length == 0)
            Status = STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    /* Unlike the other names this one gives the length of what is returned */
    NtfsAppendName(Query, Name, ShortName.Buffer, min(Room, ShortName.Length));
    Status = NtfsFinishName(Query, Name);
    return ShortName.Length > Room ? STATUS_BUFFER_OVERFLOW : Status;
}

static
NTSTATUS
NtfsQueryHardLinks(_Inout_ PNTFS_QUERY Query)
{
    PFILE_LINKS_INFORMATION Links = Query->Buffer;
    PULONG NextOffset = NULL;
    ULONG Used = FIELD_OFFSET(FILE_LINKS_INFORMATION, Entry);
    ULONG Bytes, Position = 0;
    ULONGLONG Parent;
    UNICODE_STRING Name;
    BOOLEAN Full = FALSE;
    NTSTATUS Status;

    Links->BytesNeeded = Used;
    while (NT_SUCCESS(Status = NtfsMasterFileTableEnumerateLinks(NtfsVolumeGetMft(Query->VolCB->DiskVolume),
                                                                 Query->FileCB->FileRec, &Position, &Parent, &Name)))
    {
        PFILE_LINK_ENTRY_INFORMATION Entry = (PFILE_LINK_ENTRY_INFORMATION)((PUCHAR)Links + Used);

        Bytes = ALIGN_UP_BY(FIELD_OFFSET(FILE_LINK_ENTRY_INFORMATION, FileName) + Name.Length, sizeof(LONGLONG));
        Links->BytesNeeded += Bytes;
        Full = Full || Bytes > Query->Length - Used;
        if (Full)
            continue;

        RtlZeroMemory(Entry, Bytes);
        Entry->ParentFileId = (LONGLONG)Parent;
        Entry->FileNameLength = Name.Length / sizeof(WCHAR);
        RtlCopyMemory(Entry->FileName, Name.Buffer, Name.Length);
        if (NextOffset)
            *NextOffset = (ULONG)((PUCHAR)Entry - (PUCHAR)NextOffset);
        NextOffset = &Entry->NextEntryOffset;
        Links->EntriesReturned++;
        Used += Bytes;
    }
    if (Status != STATUS_NO_MORE_ENTRIES)
        return Status;
    Query->Information = Used;
    return Full ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

static
NTSTATUS
NtfsReadStreamList(_In_ PFileContextBlock FileCB,
                   _Outptr_ PNtfsDataStreamInformation *List,
                   _Out_ PULONG Count)
{
    ULONG Capacity;
    NTSTATUS Status = STATUS_BUFFER_TOO_SMALL;

    for (Capacity = 4; Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_BUFFER_OVERFLOW; Capacity *= 2)
    {
        *List = ExAllocatePoolWithTag(PagedPool, (SIZE_T)Capacity * sizeof(**List), TAG_NTFS);
        if (!*List)
            return STATUS_INSUFFICIENT_RESOURCES;
        *Count = Capacity;
        Status = NtfsFileRecordQueryDataStreams(FileCB->FileRec, *List, Count);
        if (!NT_SUCCESS(Status))
            ExFreePoolWithTag(*List, TAG_NTFS);
    }
    return Status;
}

static
NTSTATUS
NtfsQueryStreams(_Inout_ PNTFS_QUERY Query)
{
    static const WCHAR Type[] = L":$DATA";
    const ULONG TypeBytes = sizeof(Type) - sizeof(WCHAR);
    PFILE_STREAM_INFORMATION Previous = NULL;
    PNtfsDataStreamInformation List;
    ULONG Offset = 0, Count, Index;
    NTSTATUS Status = NtfsReadStreamList(Query->FileCB, &List, &Count);

    if (!NT_SUCCESS(Status))
        return Status;
    Query->Information = 0;
    for (Index = 0; Index < Count && Status == STATUS_SUCCESS; Index++)
    {
        PFILE_STREAM_INFORMATION Entry = (PFILE_STREAM_INFORMATION)((PUCHAR)Query->Buffer + Offset);
        ULONG NameBytes = List[Index].NameLength * sizeof(WCHAR);
        ULONG Bytes = FIELD_OFFSET(FILE_STREAM_INFORMATION, StreamName) + sizeof(WCHAR) + NameBytes + TypeBytes;
        PWCHAR Text = Entry->StreamName;
        PAttribute Attribute;

        if (Offset > Query->Length || Bytes > Query->Length - Offset)
        {
            Status = STATUS_BUFFER_OVERFLOW;
            break;
        }
        if (Previous)
        {
            RtlZeroMemory((PUCHAR)Query->Buffer + Query->Information, Offset - Query->Information);
            Previous->NextEntryOffset = (ULONG)((PUCHAR)Entry - (PUCHAR)Previous);
        }

        List[Index].Name[List[Index].NameLength] = UNICODE_NULL;
        Attribute = NtfsFileRecordGetAttribute(Query->FileCB->FileRec, TypeData, NameBytes ? List[Index].Name : NULL);
        Entry->NextEntryOffset = 0;
        Entry->StreamNameLength = sizeof(WCHAR) + NameBytes + TypeBytes;
        Entry->StreamSize.QuadPart = List[Index].DataSize;
        Entry->StreamAllocationSize.QuadPart = Attribute && !Attribute->IsNonResident
                                                   ? ALIGN_UP_BY(List[Index].DataSize, sizeof(ULONGLONG))
                                                   : List[Index].AllocationSize;
        *Text++ = L':';
        RtlCopyMemory(Text, List[Index].Name, NameBytes);
        RtlCopyMemory((PUCHAR)Text + NameBytes, Type, TypeBytes);

        Previous = Entry;
        Query->Information = Offset + Bytes;
        Offset = ALIGN_UP_BY(Offset + Bytes, sizeof(LONGLONG));
    }
    ExFreePoolWithTag(List, TAG_NTFS);
    return Status;
}

static
NTSTATUS
NtfsQueryPosition(_Inout_ PNTFS_QUERY Query)
{
    PFILE_POSITION_INFORMATION Position = Query->Buffer;

    Position->CurrentByteOffset = Query->FileObject->CurrentByteOffset;
    return STATUS_SUCCESS;
}

/* The I/O manager fills in the access, the mode and the alignment */
static
NTSTATUS
NtfsQueryAll(_Inout_ PNTFS_QUERY Query)
{
    PFILE_ALL_INFORMATION All = Query->Buffer;
    const struct
    {
        NTFS_QUERY_ROUTINE *Routine;
        PVOID Answer;
    } Parts[] =
    {
        { NtfsQueryBasic, &All->BasicInformation },
        { NtfsQueryStandard, &All->StandardInformation },
        { NtfsQueryInternal, &All->InternalInformation },
        { NtfsQueryEaSize, &All->EaInformation },
        { NtfsQueryPosition, &All->PositionInformation },
        { NtfsQueryName, &All->NameInformation },
    };
    NTFS_QUERY Part = *Query;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    Part.Length -= FIELD_OFFSET(FILE_ALL_INFORMATION, NameInformation);
    for (Index = 0; Index < RTL_NUMBER_OF(Parts) && NT_SUCCESS(Status); Index++)
    {
        Part.Buffer = Parts[Index].Answer;
        Status = Parts[Index].Routine(&Part);
    }
    Query->Information = FIELD_OFFSET(FILE_ALL_INFORMATION, NameInformation) + Part.Information;
    return Status;
}

/* The length is what the answer needs at least, and all of it for the classes without a name */
static const struct
{
    FILE_INFORMATION_CLASS Class;
    ULONG Length;
    NTFS_QUERY_LOCK Lock;
    NTFS_QUERY_ROUTINE *Routine;
} NtfsQueries[] =
{
    { FileBasicInformation, sizeof(FILE_BASIC_INFORMATION), NtfsQueryLocksRecord, NtfsQueryBasic },
    { FileStandardInformation, sizeof(FILE_STANDARD_INFORMATION), NtfsQueryLocksRecord, NtfsQueryStandard },
    { FileInternalInformation, sizeof(FILE_INTERNAL_INFORMATION), NtfsQueryUnlocked, NtfsQueryInternal },
    { FileEaInformation, sizeof(FILE_EA_INFORMATION), NtfsQueryLocksRecord, NtfsQueryEaSize },
    { FileNameInformation, sizeof(FILE_NAME_INFORMATION), NtfsQueryLocksName, NtfsQueryName },
    { FilePositionInformation, sizeof(FILE_POSITION_INFORMATION), NtfsQueryUnlocked, NtfsQueryPosition },
    { FileAllInformation, sizeof(FILE_ALL_INFORMATION), NtfsQueryLocksRecord, NtfsQueryAll },
    { FileAlternateNameInformation, sizeof(FILE_NAME_INFORMATION), NtfsQueryLocksRecord, NtfsQueryAlternateName },
    { FileStreamInformation, sizeof(FILE_STREAM_INFORMATION), NtfsQueryLocksRecord, NtfsQueryStreams },
    { FileCompressionInformation, sizeof(FILE_COMPRESSION_INFORMATION), NtfsQueryLocksRecord, NtfsQueryCompression },
    { FileNetworkOpenInformation, sizeof(FILE_NETWORK_OPEN_INFORMATION), NtfsQueryLocksRecord, NtfsQueryNetworkOpen },
    { FileAttributeTagInformation, sizeof(FILE_ATTRIBUTE_TAG_INFORMATION), NtfsQueryLocksRecord, NtfsQueryAttributeTag },
    { FileHardLinkInformation, sizeof(FILE_LINKS_INFORMATION), NtfsQueryLocksRecord, NtfsQueryHardLinks },
    { FileNormalizedNameInformation, sizeof(FILE_NAME_INFORMATION), NtfsQueryLocksRecord, NtfsQueryNormalizedName },
    { FileIdInformation, sizeof(FILE_ID_INFORMATION), NtfsQueryLocksRecord, NtfsQueryId },
    { FileStatInformation, sizeof(FILE_STAT_INFORMATION), NtfsQueryLocksRecord, NtfsQueryStat },
    { FileStatLxInformation, sizeof(FILE_STAT_LX_INFORMATION), NtfsQueryLocksRecord, NtfsQueryStatLx },
    { FileCaseSensitiveInformation, sizeof(FILE_CASE_SENSITIVE_INFORMATION), NtfsQueryLocksRecord, NtfsQueryCaseSensitive },
};

C_ASSERT(sizeof(FILE_STANDARD_INFORMATION_EX) == sizeof(FILE_STANDARD_INFORMATION));

static
NTSTATUS
NtfsAnswerQuery(_Inout_ PNTFS_QUERY Query,
                _In_ NTFS_QUERY_LOCK Lock,
                _In_ NTFS_QUERY_ROUTINE *Routine)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Lock == NtfsQueryUnlocked)
        return Routine(Query);

    KeEnterCriticalRegion();
    if (Lock == NtfsQueryLocksRecord)
        ExAcquireResourceSharedLite(NtfsGetMainResource(Query->FileCB), TRUE);
    NtfsAcquireMetadata(Query->VolCB);
    if (NtfsVolumeDismountStarted(Query->VolCB))
        Status = STATUS_VOLUME_DISMOUNTED;
    else if (Lock == NtfsQueryLocksRecord)
        Status = NtfsRefreshDirectoryRecord(Query->VolCB, Query->FileCB);
    if (NT_SUCCESS(Status))
        Status = Routine(Query);
    NtfsReleaseMetadata(Query->VolCB);
    if (Lock == NtfsQueryLocksRecord)
        ExReleaseResourceLite(NtfsGetMainResource(Query->FileCB));
    KeLeaveCriticalRegion();
    return Status;
}

_Function_class_(IRP_MJ_QUERY_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdQueryInformation(
    _In_ PDEVICE_OBJECT VolumeDevice,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    FILE_INFORMATION_CLASS Class = Stack->Parameters.QueryFile.FileInformationClass;
    NTFS_QUERY Query = { VolumeDevice->DeviceExtension, Stack->FileObject };
    ULONG Index = 0;
    NTSTATUS Status;

    PAGED_CODE();
    Query.FileCB = NtfsGetFileContext(Query.FileObject);
    Query.Buffer = Irp->AssociatedIrp.SystemBuffer;
    Query.Length = Stack->Parameters.QueryFile.Length;
    while (Index < RTL_NUMBER_OF(NtfsQueries) && NtfsQueries[Index].Class != Class)
        Index++;

    if (!Query.FileCB)
        Status = STATUS_INVALID_DEVICE_REQUEST;
    else if (Index < RTL_NUMBER_OF(NtfsQueries) && Query.Length < NtfsQueries[Index].Length)
        Status = STATUS_INFO_LENGTH_MISMATCH;
    else if (Class != FilePositionInformation && NtfsVolumeDismountStarted(Query.VolCB))
        Status = STATUS_VOLUME_DISMOUNTED;
    else if (Index == RTL_NUMBER_OF(NtfsQueries) ||
             (Class != FilePositionInformation && (Query.FileCB->IsVolumeOpen || !Query.FileCB->FileRec)))
        Status = STATUS_INVALID_PARAMETER;
    else if (!Query.Buffer)
        Status = STATUS_INVALID_USER_BUFFER;
    else
    {
        /* The routines set only what is not zero, and an answer never carries what the pool held before */
        RtlZeroMemory(Query.Buffer, NtfsQueries[Index].Length);
        Query.Information = NtfsQueries[Index].Length;
        Status = NtfsAnswerQuery(&Query, NtfsQueries[Index].Lock, NtfsQueries[Index].Routine);
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_ERROR(Status) ? 0 : Query.Information;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}
