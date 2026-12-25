/*
 * PROJECT:     LiberNT NTFS library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deletes a named $DATA stream, wherever its attributes are kept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

static const ULONG MinimumEntrySize = 0x1a;

struct NTFS_STREAM_SEGMENT
{
    ULONGLONG Owner;
    USHORT AttributeId;
};

struct NTFS_STREAM_NAME
{
    PWSTR Name;
    ULONG Length;
};

static BOOLEAN
KeepOtherEntries(
    _In_ void* Context,
    _In_ const AttributeListEx* Entry)
{
    const NTFS_STREAM_NAME* Stream = reinterpret_cast<const NTFS_STREAM_NAME*>(Context);
    SIZE_T Bytes = Stream->Length * sizeof(WCHAR);

    return Entry->Type != TypeData || Entry->NameLength != Stream->Length ||
           RtlCompareMemory(reinterpret_cast<const UCHAR*>(Entry) + Entry->NameOffset, Stream->Name, Bytes) != Bytes;
}

static void
DropSparseRuns(
    _Inout_ PDataRun* Runs)
{
    PDataRun* Link = Runs;

    while (*Link)
    {
        PDataRun Run = *Link;

        if (Run->IsSparse)
        {
            *Link = Run->NextRun;
            delete Run;
        }
        else
        {
            Link = &Run->NextRun;
        }
    }
}

/* Lists where the attributes of a stream are, with a copy of the list to go back to. */
NTSTATUS
FileRecord::CollectStreamSegments(
    _In_ PWSTR StreamName,
    _Outptr_ NTFS_STREAM_SEGMENT** Segments,
    _Out_ PULONG SegmentCount,
    _Outptr_ PUCHAR* OldList,
    _Out_ PULONG OldListLength)
{
    NTFS_STREAM_NAME Stream = {StreamName, 0};
    ULONG Count = 0;
    ULONG Offset;
    NTSTATUS Status;

    *Segments = NULL;
    *SegmentCount = 0;
    *OldList = NULL;
    *OldListLength = 0;
    while (StreamName[Stream.Length])
        Stream.Length++;

    Status = LoadAttributeList();
    if (!NT_SUCCESS(Status))
        return Status;
    if (!AttributeListData || AttributeListLength == 0)
        return STATUS_FILE_CORRUPT_ERROR;

    for (Offset = 0; Offset < AttributeListLength;)
    {
        PAttributeListEx Entry = reinterpret_cast<PAttributeListEx>(AttributeListData + Offset);

        if (AttributeListLength - Offset < MinimumEntrySize ||
            Entry->RecordLength < MinimumEntrySize ||
            Entry->RecordLength > AttributeListLength - Offset ||
            Entry->NameOffset + Entry->NameLength * sizeof(WCHAR) > Entry->RecordLength)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        if (!KeepOtherEntries(&Stream, Entry))
            Count++;
        Offset += Entry->RecordLength;
    }
    if (Count == 0)
        return STATUS_FILE_CORRUPT_ERROR;

    *Segments = new(PagedPool, TAG_NTFS) NTFS_STREAM_SEGMENT[Count];
    *OldList = new(PagedPool, TAG_NTFS) UCHAR[AttributeListLength];
    if (!*Segments || !*OldList)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(*OldList, AttributeListData, AttributeListLength);
    *OldListLength = AttributeListLength;

    for (Offset = 0; Offset < AttributeListLength;)
    {
        PAttributeListEx Entry = reinterpret_cast<PAttributeListEx>(AttributeListData + Offset);

        if (!KeepOtherEntries(&Stream, Entry))
        {
            ASSERT(*SegmentCount < Count);
            (*Segments)[*SegmentCount].Owner = Entry->BaseFileRef;
            (*Segments)[*SegmentCount].AttributeId = Entry->AttributeId;
            (*SegmentCount)++;
        }
        Offset += Entry->RecordLength;
    }
    ASSERT(*SegmentCount == Count);
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::RemoveStreamFromBase(
    _In_ PWSTR StreamName,
    _In_reads_(SegmentCount) const NTFS_STREAM_SEGMENT* Segments,
    _In_ ULONG SegmentCount)
{
    NTSTATUS Status = STATUS_SUCCESS;

    for (ULONG Index = 0; NT_SUCCESS(Status) && Index < SegmentCount; Index++)
    {
        USHORT AttributeId = Segments[Index].AttributeId;
        PAttribute Segment;

        if (GetFRNFromFileRef(Segments[Index].Owner) != RecordNumber)
            continue;
        Segment = FindAttributeInRecord(TypeData, StreamName, &AttributeId);
        Status = Segment ? RemoveAttributeRecord(Segment) : STATUS_FILE_CORRUPT_ERROR;
    }
    return Status;
}

/* The list no longer names these attributes, so nothing refers to them. */
NTSTATUS
FileRecord::RemoveStreamFromExtensions(
    _In_ PWSTR StreamName,
    _In_reads_(SegmentCount) const NTFS_STREAM_SEGMENT* Segments,
    _In_ ULONG SegmentCount)
{
    NTSTATUS Result = STATUS_SUCCESS;

    for (ULONG Index = 0; Index < SegmentCount; Index++)
    {
        USHORT AttributeId = Segments[Index].AttributeId;
        FileRecord* Owner;
        PAttribute Segment;
        NTSTATUS Status;

        if (GetFRNFromFileRef(Segments[Index].Owner) == RecordNumber)
            continue;
        Owner = GetExtentRecord(Segments[Index].Owner);
        Segment = Owner ? Owner->FindAttributeInRecord(TypeData, StreamName, &AttributeId) : NULL;
        Status = Segment ? Owner->RemoveAttributeRecord(Segment) : STATUS_FILE_CORRUPT_ERROR;
        if (NT_SUCCESS(Status))
        {
            PAttribute First = reinterpret_cast<PAttribute>(Owner->Data + Owner->Header->AttributeOffset);

            Status = First->AttributeType == TypeAttributeEndMarker
                ? DiskVolume->MFT->DeallocateExtensionFileRecord(Owner)
                : DiskVolume->MFT->WriteFileRecordToMFT(Owner);
        }
        if (!NT_SUCCESS(Status))
            Result = Status;
    }
    ClearExtentCache();
    return Result;
}

NTSTATUS
FileRecord::DeleteNamedDataStream(_In_ PWSTR StreamName)
{
    NTFS_STREAM_NAME Stream = {StreamName, 0};
    NTFS_STREAM_SEGMENT* Segments = NULL;
    PAttribute StandardAttribute;
    PAttribute TargetAttribute;
    PStandardInformationEx Standard;
    PDataRun OldRuns = NULL;
    PUCHAR OldList = NULL;
    PUCHAR RecordBackup;
    ULONG OldListLength = 0;
    ULONG SegmentCount = 0;
    BOOLEAN ListChanged = FALSE;
    BOOLEAN Listed;
    NTSTATUS Status;

    if (!StreamName || StreamName[0] == 0 ||
        !Header || !Data || !DiskVolume)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (Header->BaseFileRecord != 0)
        return STATUS_NOT_IMPLEMENTED;

    TargetAttribute = GetAttribute(TypeData, StreamName);
    if (!TargetAttribute)
        return STATUS_NOT_FOUND;
    while (StreamName[Stream.Length])
        Stream.Length++;
    Listed = FindAttributeInRecord(TypeAttributeList, NULL, NULL) != NULL;
    if (!Listed && GetAttributeOwner(TargetAttribute) != this)
        return STATUS_FILE_CORRUPT_ERROR;
    if (TargetAttribute->IsNonResident)
    {
        if (TargetAttribute->NonResident.FirstVCN != 0)
            return STATUS_FILE_CORRUPT_ERROR;
        if (TargetAttribute->NonResident.AllocatedSize != 0)
        {
            OldRuns = FindNonResidentData(TargetAttribute);
            if (!OldRuns)
                return STATUS_FILE_CORRUPT_ERROR;
            DropSparseRuns(&OldRuns);
        }
    }

    RecordBackup = new(PagedPool, TAG_FILE_RECORD) UCHAR[RecordBufferSize];
    if (!RecordBackup)
    {
        FreeDataRun(OldRuns);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(RecordBackup, Data, RecordBufferSize);

    if (Listed)
    {
        Status = CollectStreamSegments(StreamName, &Segments, &SegmentCount, &OldList, &OldListLength);
        if (NT_SUCCESS(Status))
            Status = RemoveStreamFromBase(StreamName, Segments, SegmentCount);
    }
    else
    {
        Status = RemoveAttributeRecord(TargetAttribute);
    }
    if (NT_SUCCESS(Status))
        Status = GetStandardInformationForUpdate(&StandardAttribute, &Standard);
    if (NT_SUCCESS(Status))
    {
        UNREFERENCED_PARAMETER(StandardAttribute);
        Standard->FilePermissions =
            (Standard->FilePermissions & ~(ULONG)FILE_PERM_NORMAL) | FILE_PERM_ARCHIVE;
        Status = PrepareAutomaticTimestamps(NTFS_BASIC_INFO_CHANGE_TIME, NULL);
    }
    if (NT_SUCCESS(Status))
        (void)SynchronizeFileNameInformation(NTFS_FILE_NAME_UPDATE_BASIC, 0, 0, 0, 0, 0);
    if (NT_SUCCESS(Status) && Listed)
    {
        ULONG Dropped, DroppedNames;
        BOOLEAN DroppedUnnamedData;

        ListChanged = TRUE;
        Status = FilterAttributeList(KeepOtherEntries, &Stream, TRUE, &Dropped, &DroppedNames, &DroppedUnnamedData);
        ASSERT(!NT_SUCCESS(Status) || Dropped == SegmentCount);
        ASSERT(DroppedNames == 0);
        ASSERT(!DroppedUnnamedData);
    }
    else if (NT_SUCCESS(Status))
    {
        Status = DiskVolume->MFT->WriteFileRecordToMFT(this);
    }

    if (!NT_SUCCESS(Status))
    {
        RtlCopyMemory(Data, RecordBackup, RecordBufferSize);
        Header = reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
        if (ListChanged && NT_SUCCESS(ReplaceAttributeList(OldList, OldListLength)))
            (void)DiskVolume->MFT->WriteFileRecordToMFT(this);
    }
    else
    {
        Status = RemoveStreamFromExtensions(StreamName, Segments, SegmentCount);
        if (NT_SUCCESS(Status) && OldRuns)
            Status = DiskVolume->ReleaseClusters(OldRuns);
    }
    delete[] OldList;
    delete[] Segments;
    FreeDataRun(OldRuns);
    delete[] RecordBackup;
    return Status;
}
