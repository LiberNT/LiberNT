/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lists directories and reports changes in them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/information.h"

#define NTFS_DOT_ENTRIES 2
#define NTFS_DIRECTORY_PREFETCH_BLOCKS 128
#define NTFS_DIRECTORY_PREFETCH_RANGES 16

typedef struct _NTFS_LIST
{
    PVolumeContextBlock VolCB;
    PFileContextBlock FileCB;
    FILE_INFORMATION_CLASS Class;
    ULONG NameOffset;
    PUNICODE_STRING Pattern;
    PUCHAR Buffer;
    ULONG Length;
    ULONG Used;             /* with the padding behind the last entry */
    BOOLEAN Restart;
    BOOLEAN Single;
} NTFS_LIST, *PNTFS_LIST;

typedef struct _NTFS_PREFETCH_RANGE
{
    ULONGLONG Offset;
    ULONGLONG Length;
} NTFS_PREFETCH_RANGE;

/* TODO: FileIdGlobalTxDirectoryInformation, the FileIdExtd classes and the FileId64Extd and FileIdAllExtd classes */
static const struct
{
    FILE_INFORMATION_CLASS Class;
    ULONG NameOffset;
} NtfsListClasses[] =
{
    { FileDirectoryInformation, FIELD_OFFSET(FILE_DIRECTORY_INFORMATION, FileName) },
    { FileFullDirectoryInformation, FIELD_OFFSET(FILE_FULL_DIR_INFORMATION, FileName) },
    { FileBothDirectoryInformation, FIELD_OFFSET(FILE_BOTH_DIR_INFORMATION, FileName) },
    { FileNamesInformation, FIELD_OFFSET(FILE_NAMES_INFORMATION, FileName) },
    { FileIdBothDirectoryInformation, FIELD_OFFSET(FILE_ID_BOTH_DIR_INFORMATION, FileName) },
    { FileIdFullDirectoryInformation, FIELD_OFFSET(FILE_ID_FULL_DIR_INFORMATION, FileName) },
};

static
ULONG
NtfsGetNameOffset(_In_ FILE_INFORMATION_CLASS Class)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(NtfsListClasses); Index++)
    {
        if (NtfsListClasses[Index].Class == Class)
            return NtfsListClasses[Index].NameOffset;
    }
    return 0;
}

static
ULONG
NtfsGetEntryNameLength(_In_ const NTFS_LIST *List,
                       _In_ const VOID *Entry)
{
    if (List->Class == FileNamesInformation)
        return ((const FILE_NAMES_INFORMATION *)Entry)->FileNameLength;
    return ((const FILE_DIRECTORY_INFORMATION *)Entry)->FileNameLength;
}

/* The bytes up to the end of the last name */
static
ULONG
NtfsGetListLength(_In_ const NTFS_LIST *List)
{
    PUCHAR Entry = List->Buffer;
    ULONG Next, Last;

    if (List->Used == 0)
        return 0;
    while ((Next = ((PFILE_NAMES_INFORMATION)Entry)->NextEntryOffset) != 0)
        Entry += Next;
    Last = (ULONG)(Entry - List->Buffer) + List->NameOffset + NtfsGetEntryNameLength(List, Entry);
    ASSERT(Last <= List->Length);
    return Last;
}

static
BOOLEAN
NtfsHasWildcards(_In_ PCUNICODE_STRING Pattern)
{
    ULONG Index;

    for (Index = 0; Index < Pattern->Length / sizeof(WCHAR); Index++)
    {
        if (FsRtlIsUnicodeCharacterWild(Pattern->Buffer[Index]))
            return TRUE;
    }
    return FALSE;
}

static
NTSTATUS
NtfsCheckPattern(_In_ PCUNICODE_STRING Pattern,
                 _In_ BOOLEAN First)
{
    USHORT Characters = Pattern->Length / sizeof(WCHAR);
    USHORT Index;

    if (Characters > NTFS_MAX_FILE_NAME_LENGTH)
        return STATUS_INVALID_PARAMETER;
    if (First && Characters <= NTFS_DOT_ENTRIES && Pattern->Buffer[0] == L'.' &&
        Pattern->Buffer[Characters - 1] == L'.')
    {
        return STATUS_OBJECT_NAME_INVALID;
    }
    for (Index = 0; Index < Characters; Index++)
    {
        WCHAR Character = Pattern->Buffer[Index];

        if (Character < L' ' || Character == L'\\' || Character == L'/' || Character == L':' || Character == L'|')
            return STATUS_OBJECT_NAME_INVALID;
    }
    return STATUS_SUCCESS;
}

/* The pattern belongs to the scan: a request that goes on with it cannot change it, one that restarts it can */
static
NTSTATUS
NtfsBeginScan(_In_ PNTFS_LIST List)
{
    PFileContextBlock FileCB = List->FileCB;
    BOOLEAN First = !FileCB->DirScanStarted;
    NTSTATUS Result;

    if (!First && !List->Restart)
        return STATUS_SUCCESS;
    if (List->Pattern && List->Pattern->Length >= sizeof(WCHAR))
    {
        PWCHAR Copy;

        Result = NtfsCheckPattern(List->Pattern, First);
        if (!NT_SUCCESS(Result))
            return Result;
        Copy = ExAllocatePoolWithTag(PagedPool, List->Pattern->Length, TAG_NTFS);
        if (!Copy)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(Copy, List->Pattern->Buffer, List->Pattern->Length);
        if (FileCB->DirSearchPattern.Buffer)
            ExFreePoolWithTag(FileCB->DirSearchPattern.Buffer, TAG_NTFS);
        FileCB->DirSearchPattern.Buffer = Copy;
        FileCB->DirSearchPattern.Length = List->Pattern->Length;
        FileCB->DirSearchPattern.MaximumLength = List->Pattern->Length;
    }
    FileCB->DirScanStarted = TRUE;
    FileCB->DirRealScanStarted = FALSE;
    FileCB->DirDotIndex = NtfsFileRecordGetNumber(FileCB->FileRec) == _Root ? NTFS_DOT_ENTRIES : 0;
    return STATUS_SUCCESS;
}

/* What a dot entry says of a directory */
static
NTSTATUS
NtfsDescribeDirectory(_In_ PNtfsFileRecord Record,
                      _Out_ PFILE_ID_BOTH_DIR_INFORMATION Info)
{
    NtfsFileBasicInformation Basic;
    EAInformationEx Attributes;
    ULONG Bytes = 0;
    NTSTATUS Result = NtfsFileRecordGetBasicInformation(Record, &Basic);

    RtlZeroMemory(Info, sizeof(*Info));
    if (!NT_SUCCESS(Result))
        return Result;
    Info->CreationTime.QuadPart = Basic.CreationTime;
    Info->LastAccessTime.QuadPart = Basic.LastAccessTime;
    Info->LastWriteTime.QuadPart = Basic.LastWriteTime;
    Info->ChangeTime.QuadPart = Basic.ChangeTime;
    Info->FileAttributes = Basic.FileAttributes | FILE_ATTRIBUTE_DIRECTORY;
    Info->FileId.QuadPart = NtfsFileRecordGetReference(Record);
    if (Basic.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        return NtfsReadReparseTag(Record, Basic.FileAttributes, &Info->EaSize);
    if (NtfsFileRecordReadExtendedAttributes(Record, NULL, &Bytes, &Attributes) == STATUS_BUFFER_TOO_SMALL)
        Info->EaSize = Attributes.UnpackedEASize;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsDescribeParent(_In_ PNTFS_LIST List,
                   _Out_ PFILE_ID_BOTH_DIR_INFORMATION Info)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(List->VolCB->DiskVolume);
    PNtfsFileRecord Parent;
    UNICODE_STRING Name;
    ULONGLONG Reference;
    ULONG Position = 0;
    NTSTATUS Result = NtfsMasterFileTableEnumerateLinks(Mft, List->FileCB->FileRec, &Position, &Reference, &Name);

    if (NT_SUCCESS(Result))
        Result = NtfsMasterFileTableGetFileRecordByReference(Mft, Reference, &Parent);
    if (!NT_SUCCESS(Result))
        return Result;
    Result = NtfsDescribeDirectory(Parent, Info);
    NtfsFileRecordDestroy(Parent);
    return Result;
}

static
NTSTATUS
NtfsListDotEntries(_Inout_ PNTFS_LIST List)
{
    PFileContextBlock FileCB = List->FileCB;
    UNICODE_STRING Dot = RTL_CONSTANT_STRING(L".");
    PFILE_NAMES_INFORMATION Previous = NULL;
    FILE_ID_BOTH_DIR_INFORMATION Info;
    ULONG Room, Bytes;
    NTSTATUS Result = STATUS_SUCCESS;

    /* Both entries come with a pattern that a single dot matches */
    if (FileCB->DirSearchPattern.Buffer && FileCB->DirDotIndex < NTFS_DOT_ENTRIES &&
        !FsRtlIsNameInExpression(&FileCB->DirSearchPattern, &Dot, TRUE, NULL))
    {
        FileCB->DirDotIndex = NTFS_DOT_ENTRIES;
    }

    while (FileCB->DirDotIndex < NTFS_DOT_ENTRIES && !(List->Single && Previous))
    {
        PFILE_NAMES_INFORMATION Entry = (PFILE_NAMES_INFORMATION)(List->Buffer + List->Used);

        Result = FileCB->DirDotIndex == 0 ? NtfsDescribeDirectory(FileCB->FileRec, &Info) : NtfsDescribeParent(List, &Info);
        if (!NT_SUCCESS(Result))
            break;
        Room = List->Length - List->Used;
        Result = NtfsDirectoryStoreInfo(List->Class, &Info, L"..", (FileCB->DirDotIndex + 1) * sizeof(WCHAR), Entry,
                                        &Room, &Bytes);
        if (!NT_SUCCESS(Result))
            break;
        FileCB->DirDotIndex++;
        List->Used = List->Length - Room;
        Entry->NextEntryOffset = 0;
        if (Previous)
            Previous->NextEntryOffset = (ULONG)((PUCHAR)Entry - (PUCHAR)Previous);
        Previous = Entry;
    }
    return Result;
}

/* Takes the entries out that the transaction of the handle deleted, renamed or replaced */
static
VOID
NtfsHideTransactedEntries(_Inout_ PNTFS_LIST List,
                          _In_ ULONG Start)
{
    PUCHAR Source = List->Buffer + Start;
    PUCHAR Target = Source;
    PFILE_NAMES_INFORMATION Previous = NULL;
    ULONG Next, Bytes;

    do
    {
        ULONG NameLength = NtfsGetEntryNameLength(List, Source);

        Next = ((PFILE_NAMES_INFORMATION)Source)->NextEntryOffset;
        Bytes = Next ? Next : (ULONG)(List->Buffer + List->Used - Source);
        if (NtfsTxfKeepDirectoryEntry(List->VolCB, List->FileCB, (PCWSTR)(Source + List->NameOffset),
                                      (USHORT)(NameLength / sizeof(WCHAR))))
        {
            RtlMoveMemory(Target, Source, Bytes);
            if (Previous)
                Previous->NextEntryOffset = (ULONG)(Target - (PUCHAR)Previous);
            Previous = (PFILE_NAMES_INFORMATION)Target;
            Previous->NextEntryOffset = 0;
            Target += Bytes;
        }
        Source += Next;
    } while (Next);
    List->Used = (ULONG)(Target - List->Buffer);
}

/* First what the index has and the transaction left alone, then what the transaction added */
static
NTSTATUS
NtfsListTransactedEntries(_Inout_ PNTFS_LIST List,
                          _In_ BOOLEAN Single,
                          _In_ BOOLEAN Restart,
                          _In_opt_ PUNICODE_STRING Pattern)
{
    PFileContextBlock FileCB = List->FileCB;
    PFILE_NAMES_INFORMATION Previous = NULL;
    ULONG Start = List->Used;
    ULONG Room, Bytes;
    NTSTATUS Result = STATUS_SUCCESS;

    if (Restart)
    {
        FileCB->TxfInjectIndex = 0;
        FileCB->TxfPhysicalDone = FALSE;
    }
    while (!FileCB->TxfPhysicalDone)
    {
        Room = List->Length - Start;
        Result = NtfsDirectoryGetFileBothDirInfo(FileCB->FileDir, Single, Restart, Pattern, List->Class,
                                                 List->Buffer + Start, &Room);
        Restart = FALSE;
        if (Result == STATUS_NO_MORE_FILES || Result == STATUS_NO_SUCH_FILE)
        {
            FileCB->TxfPhysicalDone = TRUE;
            break;
        }
        List->Used = List->Length - Room;
        if (!NT_SUCCESS(Result) || List->Used == Start)
            return Result;
        NtfsHideTransactedEntries(List, Start);
        if (List->Used != Start)
            return STATUS_SUCCESS;
    }

    do
    {
        PFILE_NAMES_INFORMATION Entry = (PFILE_NAMES_INFORMATION)(List->Buffer + List->Used);

        Room = List->Length - List->Used;
        Result = NtfsTxfNextDirectoryEntry(List->VolCB, FileCB, Pattern, List->Class, Entry, &Room, &Bytes);
        if (!NT_SUCCESS(Result))
            break;
        List->Used = List->Length - Room;
        Entry->NextEntryOffset = 0;
        if (Previous)
            Previous->NextEntryOffset = (ULONG)((PUCHAR)Entry - (PUCHAR)Previous);
        Previous = Entry;
    } while (!Single && List->Used < List->Length);
    return Previous ? STATUS_SUCCESS : Result;
}

static
NTSTATUS
NtfsListIndexEntries(_Inout_ PNTFS_LIST List)
{
    PFileContextBlock FileCB = List->FileCB;
    PUNICODE_STRING Pattern = FileCB->DirSearchPattern.Buffer ? &FileCB->DirSearchPattern : NULL;
    BOOLEAN Single = List->Single || (Pattern && !NtfsHasWildcards(Pattern));
    BOOLEAN Restart = !FileCB->DirRealScanStarted;
    ULONG Room = List->Length - List->Used;
    NTSTATUS Result;

    FileCB->DirRealScanStarted = TRUE;
    if (FileCB->Txf)
        return NtfsListTransactedEntries(List, Single, Restart, Pattern);
    Result = NtfsDirectoryGetFileBothDirInfo(FileCB->FileDir, Single, Restart, Pattern, List->Class,
                                             List->Buffer + List->Used, &Room);
    List->Used = List->Length - Room;
    return Result;
}

/* With the main resource exclusive and the metadata held */
static
NTSTATUS
NtfsFillList(_Inout_ PNTFS_LIST List)
{
    PFILE_NAMES_INFORMATION LastDot;
    ULONG Dots;
    BOOLEAN First = !List->FileCB->DirScanStarted;
    NTSTATUS Result = NtfsBeginScan(List);

    if (NT_SUCCESS(Result))
        Result = NtfsListDotEntries(List);
    Dots = List->Used;
    if (!NT_SUCCESS(Result) || (List->Single && Dots != 0))
        return Dots ? STATUS_SUCCESS : Result;

    Result = NtfsListIndexEntries(List);
    if (Dots == 0)
    {
        /* Nothing stored is an entry that is too long, of which the buffer has the beginning */
        if (NT_SUCCESS(Result) && List->Used == 0)
            return STATUS_BUFFER_OVERFLOW;
        return Result == STATUS_NO_MORE_FILES && First ? STATUS_NO_SUCH_FILE : Result;
    }
    if (List->Used == Dots)
        return STATUS_SUCCESS;
    LastDot = (PFILE_NAMES_INFORMATION)List->Buffer;
    if (LastDot->NextEntryOffset != 0)
        LastDot = (PFILE_NAMES_INFORMATION)(List->Buffer + LastDot->NextEntryOffset);
    LastDot->NextEntryOffset = (ULONG)(List->Buffer + Dots - (PUCHAR)LastDot);
    return Result;
}

static
VOID
NtfsCollectPrefetchRanges(_In_ PVolumeContextBlock VolCB,
                          _In_ PFileContextBlock FileCB,
                          _In_ AttributeType Type,
                          _In_ ULONGLONG ClusterSize,
                          _Inout_updates_(NTFS_DIRECTORY_PREFETCH_RANGES) NTFS_PREFETCH_RANGE *Ranges,
                          _Inout_ PULONG RangeCount,
                          _Inout_ PULONG Uncached)
{
    NtfsRetrievalExtent Extents[16];
    ULONGLONG Vcn = 0;
    ULONGLONG ExtentVcn;
    ULONG Count;
    ULONG Extent;
    NTSTATUS Status;

    ASSERT(ClusterSize != 0);
    ASSERT(*RangeCount <= NTFS_DIRECTORY_PREFETCH_RANGES);
    ASSERT(*Uncached <= NTFS_DIRECTORY_PREFETCH_BLOCKS);
    do
    {
        Count = RTL_NUMBER_OF(Extents);
        Status = NtfsFileRecordQueryRetrievalPointers(FileCB->FileRec,
                                                      Type,
                                                      (PWSTR)L"$I30",
                                                      Vcn,
                                                      &ExtentVcn,
                                                      Extents,
                                                      &Count);
        if ((!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW) || !Count)
            return;
        ASSERT(Count <= RTL_NUMBER_OF(Extents));
        ASSERT(ExtentVcn <= Vcn);

        for (Extent = 0;
             Extent < Count && *RangeCount < NTFS_DIRECTORY_PREFETCH_RANGES && *Uncached < NTFS_DIRECTORY_PREFETCH_BLOCKS;
             Extent++)
        {
            ULONGLONG Clusters;
            ULONG Missing;

            if (Extents[Extent].NextVcn <= ExtentVcn)
                return;
            Clusters = Extents[Extent].NextVcn - ExtentVcn;
            if (Extents[Extent].Lcn >= 0 &&
                (ULONGLONG)Extents[Extent].Lcn <= ~(ULONGLONG)0 / ClusterSize &&
                Clusters <= (~(ULONGLONG)0 - (ULONGLONG)Extents[Extent].Lcn * ClusterSize) / ClusterSize)
            {
                Ranges[*RangeCount].Offset = (ULONGLONG)Extents[Extent].Lcn * ClusterSize;
                Ranges[*RangeCount].Length = Clusters * ClusterSize;
                Missing = NtfsCountUncachedBlocksKm(VolCB->StorageDevice,
                                                    Ranges[*RangeCount].Offset,
                                                    Ranges[*RangeCount].Length,
                                                    NTFS_DIRECTORY_PREFETCH_BLOCKS - *Uncached);
                if (Missing)
                {
                    *Uncached += Missing;
                    (*RangeCount)++;
                }
            }
            ExtentVcn = Extents[Extent].NextVcn;
        }
        if (Extent < Count)
            return;
        Vcn = Extents[Count - 1].NextVcn;
    } while (Status == STATUS_BUFFER_OVERFLOW);
}

/* TRUE when the metadata was released to read the uncached index blocks of the directory and is held again */
static
BOOLEAN
NtfsPrefetchDirectoryIndex(_In_ PVolumeContextBlock VolCB,
                           _In_ PFileContextBlock FileCB,
                           _In_ BOOLEAN Shared)
{
    NTFS_PREFETCH_RANGE Ranges[NTFS_DIRECTORY_PREFETCH_RANGES];
    ULONGLONG ClusterSize;
    ULONG RangeCount = 0;
    ULONG Uncached = 0;
    ULONG Budget;
    ULONG Index;

    ASSERT(KeAreApcsDisabled());
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    ASSERT(Shared || ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(!Shared || !ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource) != 0);
    if (ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource) != 1 ||
        !VolCB->DiskVolume ||
        !VolCB->StorageDevice ||
        !FileCB->FileRec)
    {
        return FALSE;
    }

    ClusterSize = (ULONGLONG)VolCB->BytesPerSector * NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
    if (!ClusterSize)
        return FALSE;

    NtfsCollectPrefetchRanges(VolCB, FileCB, TypeBitmap, ClusterSize, Ranges, &RangeCount, &Uncached);
    NtfsCollectPrefetchRanges(VolCB, FileCB, TypeIndexAllocation, ClusterSize, Ranges, &RangeCount, &Uncached);

    ASSERT(Uncached <= NTFS_DIRECTORY_PREFETCH_BLOCKS);
    ASSERT(RangeCount <= NTFS_DIRECTORY_PREFETCH_RANGES);
    if (!Uncached)
        return FALSE;

    if (Shared)
        NtfsReleaseMetadataShared(VolCB);
    else
        NtfsReleaseMetadata(VolCB);
    Budget = NTFS_DIRECTORY_PREFETCH_BLOCKS;
    for (Index = 0; Index < RangeCount && Budget; Index++)
    {
        Budget -= NtfsReadAheadBlocksKm(VolCB->StorageDevice, Ranges[Index].Offset, Ranges[Index].Length, Budget);
        ASSERT(Budget <= NTFS_DIRECTORY_PREFETCH_BLOCKS);
    }
    if (Shared)
        NtfsAcquireMetadataShared(VolCB);
    else
        NtfsAcquireMetadata(VolCB);
    return TRUE;
}

static
NTSTATUS
NtfsRefreshListedDirectory(_In_ PVolumeContextBlock VolCB,
                           _Inout_ PFileContextBlock FileCB,
                           _In_ BOOLEAN Current)
{
    NTSTATUS Result;

    if (NtfsVolumeDismountStarted(VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (Current)
        return STATUS_SUCCESS;
    Result = NtfsRefreshDirectoryRecord(VolCB, FileCB);
    FileCB->DirRecordCurrent = NT_SUCCESS(Result);
    FileCB->DirRecordGeneration = VolCB->DirGeneration;
    return Result;
}

/* TRUE when the metadata is held shared, which is enough as long as the record of the handle is current */
static
BOOLEAN
NtfsAcquireForList(_In_ PVolumeContextBlock VolCB,
                   _In_ PFileContextBlock FileCB)
{
    if (FileCB->DirRecordCurrent && !FileCB->Txf && !ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource))
    {
        NtfsAcquireMetadataShared(VolCB);
        if (FileCB->DirRecordGeneration == VolCB->DirGeneration)
            return TRUE;
        NtfsReleaseMetadataShared(VolCB);
    }
    NtfsAcquireMetadata(VolCB);
    return FALSE;
}

static
NTSTATUS
NtfsListDirectory(_Inout_ PNTFS_LIST List)
{
    PVolumeContextBlock VolCB = List->VolCB;
    PFileContextBlock FileCB = List->FileCB;
    PERESOURCE Main = NtfsGetMainResource(FileCB);
    BOOLEAN Shared;
    NTSTATUS Result;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(Main, TRUE);
    Shared = NtfsAcquireForList(VolCB, FileCB);
    Result = NtfsRefreshListedDirectory(VolCB, FileCB, Shared);
    if (NT_SUCCESS(Result) && FileCB->FileDirDirect && NtfsPrefetchDirectoryIndex(VolCB, FileCB, Shared))
    {
        if (Shared && FileCB->DirRecordGeneration != VolCB->DirGeneration)
        {
            NtfsReleaseMetadataShared(VolCB);
            NtfsAcquireMetadata(VolCB);
            Shared = FALSE;
        }
        Result = NtfsRefreshListedDirectory(VolCB, FileCB, Shared);
    }
    if (NT_SUCCESS(Result) && FileCB->FileDirDirect)
        Result = NtfsDirectoryLoadForEnumeration(FileCB->FileDir, FileCB->FileRec);
    if (NT_SUCCESS(Result))
        Result = NtfsFillList(List);
    if (Shared)
        NtfsReleaseMetadataShared(VolCB);
    else
        NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(Main);
    KeLeaveCriticalRegion();
    return Result;
}

static
BOOLEAN
NtfsListsReparsePoints(_In_ const NTFS_LIST *List)
{
    PFileContextBlock FileCB = List->FileCB;

    return List->Class == FileReparsePointInformation && FileCB->RequestedType == TypeIndexAllocation &&
           FileCB->RequestedStream && !_wcsicmp(FileCB->RequestedStream, L"$R");
}

/* The pattern of a scan of the reparse index is the tag, and the file with it, to begin at */
static
NTSTATUS
NtfsListReparsePoints(_Inout_ PNTFS_LIST List)
{
    PVolumeContextBlock VolCB = List->VolCB;
    PFileContextBlock FileCB = List->FileCB;
    PFILE_REPARSE_POINT_INFORMATION Entry = (PFILE_REPARSE_POINT_INFORMATION)List->Buffer;
    PUNICODE_STRING Start = List->Pattern;
    BOOLEAN Begin = List->Restart || !FileCB->ReparseScanStarted;
    BOOLEAN Inclusive = Begin;
    ULONGLONG Reference = Begin ? 0 : FileCB->ReparseScanReference;
    ULONG Tag = Begin ? 0 : FileCB->ReparseScanTag;
    NTSTATUS Result = STATUS_SUCCESS;

    if (List->Length < sizeof(*Entry))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Begin && Start && Start->Length >= sizeof(Tag))
    {
        RtlCopyMemory(&Tag, Start->Buffer, sizeof(Tag));
        if (Start->Length >= sizeof(Tag) + sizeof(Reference))
            RtlCopyMemory(&Reference, (PUCHAR)Start->Buffer + sizeof(Tag), sizeof(Reference));
    }

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    if (NtfsVolumeDismountStarted(VolCB))
        Result = STATUS_VOLUME_DISMOUNTED;
    while (NT_SUCCESS(Result) && List->Length - List->Used >= sizeof(*Entry) && !(List->Single && List->Used))
    {
        Result = NtfsVolumeNextReparsePoint(VolCB->DiskVolume, Tag, Reference, Inclusive, &Tag, &Reference);
        if (!NT_SUCCESS(Result))
            break;
        Inclusive = FALSE;
        Entry->FileReference = (LONGLONG)Reference;
        Entry->Tag = Tag;
        Entry++;
        List->Used += sizeof(*Entry);
        FileCB->ReparseScanStarted = TRUE;
        FileCB->ReparseScanTag = Tag;
        FileCB->ReparseScanReference = Reference;
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();

    if (List->Used)
        return STATUS_SUCCESS;
    return Result == STATUS_NO_MORE_FILES && Begin ? STATUS_NO_SUCH_FILE : Result;
}

static
NTSTATUS
NtfsAnswerList(_Inout_ PNTFS_LIST List,
               _Out_ PULONG_PTR Information)
{
    BOOLEAN ReparsePoints = NtfsListsReparsePoints(List);
    NTSTATUS Result = ReparsePoints ? NtfsListReparsePoints(List) : NtfsListDirectory(List);

    if (Result == STATUS_BUFFER_OVERFLOW)
        *Information = List->Length;
    else if (NT_SUCCESS(Result))
        *Information = ReparsePoints ? List->Used : NtfsGetListLength(List);
    return Result;
}

/* The list is made in the pool and copied once, where a fault cannot leave a lock behind */
static
NTSTATUS
NtfsAnswerListForUser(_Inout_ PNTFS_LIST List,
                      _Out_ PULONG_PTR Information)
{
    PUCHAR Target = List->Buffer;
    NTSTATUS Result;

    List->Buffer = ExAllocatePoolWithTag(PagedPool, List->Length, TAG_NTFS);
    if (!List->Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    Result = NtfsAnswerList(List, Information);
    _SEH2_TRY
    {
        RtlCopyMemory(Target, List->Buffer, *Information);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = _SEH2_GetExceptionCode();
        *Information = 0;
    }
    _SEH2_END;
    ExFreePoolWithTag(List->Buffer, TAG_NTFS);
    return Result;
}

static
NTSTATUS
NtfsQueryDirectory(_In_ PVolumeContextBlock VolCB,
                   _Inout_ PIRP Irp,
                   _In_ PIO_STACK_LOCATION Stack)
{
    NTFS_LIST List = { VolCB, NtfsGetFileContext(Stack->FileObject), Stack->Parameters.QueryDirectory.FileInformationClass };
    ULONG_PTR *Information = &Irp->IoStatus.Information;

    List.NameOffset = NtfsGetNameOffset(List.Class);
    List.Pattern = Stack->Parameters.QueryDirectory.FileName;
    List.Buffer = GetBuffer(Irp);
    List.Length = Stack->Parameters.QueryDirectory.Length;
    List.Restart = BooleanFlagOn(Stack->Flags, SL_RESTART_SCAN);
    List.Single = BooleanFlagOn(Stack->Flags, SL_RETURN_SINGLE_ENTRY);

    if (!List.FileCB)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (NtfsVolumeDismountStarted(VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (!NtfsListsReparsePoints(&List))
    {
        if (!List.FileCB->FileDir)
            return STATUS_INVALID_PARAMETER;
        if (List.NameOffset == 0)
            return STATUS_INVALID_INFO_CLASS;
    }
    if (List.Length < max(List.NameOffset, sizeof(ULONG)))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (!List.Buffer)
        return STATUS_INVALID_USER_BUFFER;
    if (!Irp->MdlAddress && !Irp->AssociatedIrp.SystemBuffer && Irp->RequestorMode != KernelMode)
        return NtfsAnswerListForUser(&List, Information);
    return NtfsAnswerList(&List, Information);
}

/* STATUS_PENDING when the package that reports the changes has the request, and completes it */
static
NTSTATUS
NtfsWatchDirectory(_In_ PVolumeContextBlock VolCB,
                   _Inout_ PIRP Irp,
                   _In_ PIO_STACK_LOCATION Stack)
{
    PFileContextBlock FileCB = NtfsGetFileContext(Stack->FileObject);
    NTSTATUS Result = STATUS_SUCCESS;

    if (!FileCB || !FileCB->FileDir || !FileCB->StreamCB || !VolCB->NotifySync)
        return STATUS_INVALID_PARAMETER;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    if (NtfsVolumeDismountStarted(VolCB))
        Result = STATUS_INVALID_PARAMETER;
    else if (!FileCB->NotifyName.Buffer)
        Result = NtfsCaptureNotifyName(VolCB, FileCB);
    if (NT_SUCCESS(Result))
    {
        FsRtlNotifyFullChangeDirectory(VolCB->NotifySync, &VolCB->NotifyList, FileCB, (PSTRING)&FileCB->NotifyName,
                                       BooleanFlagOn(Stack->Flags, SL_WATCH_TREE), FALSE,
                                       Stack->Parameters.NotifyDirectory.CompletionFilter, Irp, NULL, NULL);
        Result = STATUS_PENDING;
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return Result;
}

_Function_class_(IRP_MJ_DIRECTORY_CONTROL)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdDirectoryControl(_In_ PDEVICE_OBJECT VolumeDevice,
                        _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PVolumeContextBlock VolCB = VolumeDevice->DeviceExtension;
    NTSTATUS Result = STATUS_INVALID_DEVICE_REQUEST;

    PAGED_CODE();
    Irp->IoStatus.Information = 0;
    if (Stack->MinorFunction == IRP_MN_QUERY_DIRECTORY)
        Result = NtfsQueryDirectory(VolCB, Irp, Stack);
    else if (Stack->MinorFunction == IRP_MN_NOTIFY_CHANGE_DIRECTORY)
        Result = NtfsWatchDirectory(VolCB, Irp, Stack);

    if (Result != STATUS_PENDING)
    {
        Irp->IoStatus.Status = Result;
        IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    }
    return Result;
}
