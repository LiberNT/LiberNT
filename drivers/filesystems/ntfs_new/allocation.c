/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Controls for the clusters of a file: holes, compression, extents and their place on the volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/fsctrl.h"

#define NTFS_SPARSE_CHANGE_ACCESS (FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_ATTRIBUTES)

C_ASSERT(sizeof(NtfsAllocatedRange) == sizeof(FILE_ALLOCATED_RANGE_BUFFER));
C_ASSERT(FIELD_OFFSET(NtfsAllocatedRange, Length) == FIELD_OFFSET(FILE_ALLOCATED_RANGE_BUFFER, Length));
C_ASSERT(sizeof(NtfsRetrievalExtent) == RTL_FIELD_SIZE(RETRIEVAL_POINTERS_BUFFER, Extents));
C_ASSERT(FIELD_OFFSET(NtfsRetrievalExtent, Lcn) == sizeof(LARGE_INTEGER));

static
BOOLEAN
NtfsControlHasFileData(_In_ PNTFS_CONTROL Control)
{
    return NtfsControlHasFile(Control) && Control->FileCB->RequestedType == TypeData &&
           !NtfsControlHasDirectory(Control);
}

/* The clusters of a directory are those of its index */
static
VOID
NtfsGetClusterStream(_In_ PNTFS_CONTROL Control,
                     _Out_ AttributeType *Type,
                     _Out_ PWSTR *Stream)
{
    *Type = Control->FileCB->RequestedType;
    *Stream = Control->FileCB->RequestedStream;
    if (NtfsControlHasDirectory(Control) && !*Stream)
    {
        *Type = TypeIndexAllocation;
        *Stream = L"$I30";
    }
}

/* FIXME: a stream that may have holes but has none yet is known by the mark of its file alone */
static
BOOLEAN
NtfsIsStreamSparse(_In_ PFileContextBlock FileCB)
{
    PAttribute Data = NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream);
    NtfsFileBasicInformation Basic;

    if (Data && (Data->Flags & ATTR_SPARSE))
        return TRUE;
    return NT_SUCCESS(NtfsFileRecordGetBasicInformation(FileCB->FileRec, &Basic)) &&
           (Basic.FileAttributes & FILE_ATTRIBUTE_SPARSE_FILE);
}

NTSTATUS
NtfsSetSparse(_Inout_ PNTFS_CONTROL Control)
{
    PFileContextBlock FileCB = Control->FileCB;
    BOOLEAN Sparse = !Control->InputLength || *(PBOOLEAN)Control->Input != FALSE;
    NTSTATUS Status;

    if (!NtfsControlHasFileData(Control))
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeIsReadOnly(Control->VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (!(FileCB->DesiredAccess & NTFS_SPARSE_CHANGE_ACCESS))
        return STATUS_ACCESS_DENIED;

    Status = NtfsBeginDataChange(Control, NtfsKeepCache);
    if (!NT_SUCCESS(Status))
        return Status;
    if (NtfsIsStreamSparse(FileCB) != Sparse)
        Control->JournalReason = USN_REASON_BASIC_INFO_CHANGE;
    Status = NtfsFileRecordSetSparse(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream, Sparse);
    NtfsEndDataChange(Control, NT_SUCCESS(Status));
    return Status;
}

NTSTATUS
NtfsSetZeroData(_Inout_ PNTFS_CONTROL Control)
{
    const FILE_ZERO_DATA_INFORMATION *Range = Control->Input;
    PFileContextBlock FileCB = Control->FileCB;
    LONGLONG Start, End;
    NTSTATUS Status;

    if (!NtfsControlHasFile(Control))
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeDismountStarted(Control->VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (!NtfsControlHasFileData(Control) || Control->InputLength < sizeof(*Range))
        return STATUS_INVALID_PARAMETER;
    Start = Range->FileOffset.QuadPart;
    End = Range->BeyondFinalZero.QuadPart;
    if (Start < 0 || End < Start)
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeIsReadOnly(Control->VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;

    Status = NtfsBeginDataChange(Control, NtfsPurgeCache);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Start < End && Start < NtfsGetCommonFcbHeader(FileCB)->FileSize.QuadPart)
        Control->JournalReason = FileCB->RequestedStream ? USN_REASON_NAMED_DATA_OVERWRITE : USN_REASON_DATA_OVERWRITE;
    Status = NtfsFileRecordSetZeroData(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream, Start, End);
    NtfsEndDataChange(Control, NT_SUCCESS(Status));
    return Status;
}

static
NTSTATUS
NtfsIsStreamCompressed(_In_ PNTFS_CONTROL Control,
                       _Out_ PBOOLEAN Compressed)
{
    return NtfsFileRecordGetCompression(Control->FileCB->FileRec, Control->FileCB->RequestedStream, Compressed);
}

NTSTATUS
NtfsGetCompression(_Inout_ PNTFS_CONTROL Control)
{
    BOOLEAN Compressed = FALSE;
    NTSTATUS Status;

    if (!Control->Output)
        return STATUS_INVALID_USER_BUFFER;
    if (!NtfsControlHasFile(Control) || Control->OutputLength < sizeof(USHORT))
        return STATUS_INVALID_PARAMETER;

    Status = NtfsBeginControl(Control, NtfsControlQueries);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsIsStreamCompressed(Control, &Compressed);
    NtfsEndControl(Control, NtfsControlQueries);
    if (NT_SUCCESS(Status))
    {
        *(PUSHORT)Control->Output = Compressed ? COMPRESSION_FORMAT_LZNT1 : COMPRESSION_FORMAT_NONE;
        Control->Information = sizeof(USHORT);
    }
    return Status;
}

NTSTATUS
NtfsSetCompression(_Inout_ PNTFS_CONTROL Control)
{
    BOOLEAN Compress, Compressed = FALSE;
    USHORT Format;
    NTSTATUS Status;

    if (!NtfsControlHasFile(Control) ||
        (Control->FileCB->RequestedType != TypeData && !NtfsControlHasDirectory(Control)))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (NtfsVolumeDismountStarted(Control->VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (Control->InputLength < sizeof(Format))
        return STATUS_INVALID_PARAMETER;
    Format = *(PUSHORT)Control->Input;
    if (Format != COMPRESSION_FORMAT_NONE && Format != COMPRESSION_FORMAT_DEFAULT && Format != COMPRESSION_FORMAT_LZNT1)
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeIsReadOnly(Control->VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;

    Status = NtfsBeginDataChange(Control, NtfsFlushCache);
    if (!NT_SUCCESS(Status))
        return Status;
    Compress = Format != COMPRESSION_FORMAT_NONE;
    if (!NT_SUCCESS(NtfsIsStreamCompressed(Control, &Compressed)) || Compressed != Compress)
        Control->JournalReason = USN_REASON_COMPRESSION_CHANGE;
    Status = NtfsFileRecordSetCompression(Control->FileCB->FileRec, Control->FileCB->RequestedStream, Compress);
    /* A failure after the record was rewritten leaves the new state behind */
    NtfsEndDataChange(Control, NT_SUCCESS(Status) ||
                                   (NT_SUCCESS(NtfsIsStreamCompressed(Control, &Compressed)) && Compressed == Compress));
    return Status;
}

/* Fills Ranges with the parts of the query that have clusters, up to the end of the file */
static
NTSTATUS
NtfsFindAllocatedRanges(_In_ PNTFS_CONTROL Control,
                        _In_ const FILE_ALLOCATED_RANGE_BUFFER *Query,
                        _Out_writes_(*Count) PNtfsAllocatedRange Ranges,
                        _Inout_ PULONG Count)
{
    PFileContextBlock FileCB = Control->FileCB;
    LONGLONG Rest = NtfsGetCommonFcbHeader(FileCB)->FileSize.QuadPart - Query->FileOffset.QuadPart;
    PAttribute Data = NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream);

    Rest = min(Rest, Query->Length.QuadPart);
    if (Rest <= 0)
    {
        *Count = 0;
        return STATUS_SUCCESS;
    }
    /* TODO: report the holes of a stream that is compressed and sparse */
    if (Data && (Data->Flags & (ATTR_COMPRESSED | ATTR_SPARSE)) == ATTR_COMPRESSED)
    {
        ASSERT(*Count != 0);
        Ranges[0].FileOffset = Query->FileOffset.QuadPart;
        Ranges[0].Length = Rest;
        *Count = 1;
        return STATUS_SUCCESS;
    }
    return NtfsFileRecordQueryAllocatedRanges(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream,
                                              Query->FileOffset.QuadPart, Rest, Ranges, Count);
}

NTSTATUS
NtfsQueryAllocatedRanges(_Inout_ PNTFS_CONTROL Control)
{
    BOOLEAN Commit = !NtfsVolumeIsReadOnly(Control->VolCB->DiskVolume);
    ULONG Count = Control->OutputLength / sizeof(FILE_ALLOCATED_RANGE_BUFFER);
    FILE_ALLOCATED_RANGE_BUFFER Query;
    PNtfsAllocatedRange Ranges;
    NTSTATUS Status = STATUS_SUCCESS, Copy;

    if (!NtfsControlHasFileData(Control))
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeDismountStarted(Control->VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (Control->InputLength < sizeof(Query))
        return STATUS_INVALID_PARAMETER;
    Status = NtfsCaptureControlInput(Control, &Query, sizeof(Query), sizeof(ULONG));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Query.FileOffset.QuadPart < 0 || Query.Length.QuadPart < 0 ||
        Query.Length.QuadPart > MAXLONGLONG - Query.FileOffset.QuadPart)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!Query.Length.QuadPart)
        return STATUS_SUCCESS;
    if (!Count)
        return STATUS_BUFFER_TOO_SMALL;
    Ranges = ExAllocatePoolWithTag(PagedPool, Count * sizeof(*Ranges), TAG_NTFS);
    if (!Ranges)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (Commit)
    {
        KeEnterCriticalRegion();
        ExAcquireResourceExclusiveLite(NtfsGetMainResource(Control->FileCB), TRUE);
        Status = NtfsVolumeDismountStarted(Control->VolCB) ? STATUS_VOLUME_DISMOUNTED
                                                           : NtfsCommitCachedData(Control, FALSE);
    }
    if (NT_SUCCESS(Status))
        Status = NtfsBeginControl(Control, NtfsControlQueries);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsFindAllocatedRanges(Control, &Query, Ranges, &Count);
        NtfsEndControl(Control, NtfsControlQueries);
    }
    if (Commit)
    {
        ExReleaseResourceLite(NtfsGetMainResource(Control->FileCB));
        KeLeaveCriticalRegion();
    }

    if (!NT_ERROR(Status))
    {
        Copy = NtfsReturnControlOutput(Control, Ranges, Count * sizeof(*Ranges), NULL, 0);
        Status = NT_SUCCESS(Copy) ? Status : Copy;
    }
    ExFreePoolWithTag(Ranges, TAG_NTFS);
    return Status;
}

NTSTATUS
NtfsGetRetrievalPointers(_Inout_ PNTFS_CONTROL Control)
{
    const ULONG HeaderLength = FIELD_OFFSET(RETRIEVAL_POINTERS_BUFFER, Extents);
    RETRIEVAL_POINTERS_BUFFER Header;
    STARTING_VCN_INPUT_BUFFER Query;
    PNtfsRetrievalExtent Extents;
    AttributeType Type;
    ULONGLONG FirstVcn = 0;
    PWSTR Stream;
    ULONG Count;
    NTSTATUS Status, Copy;

    if (Control->InputLength < sizeof(Query))
        return STATUS_INVALID_PARAMETER;
    if (Control->OutputLength < sizeof(Header))
        return STATUS_BUFFER_TOO_SMALL;
    if (NtfsVolumeDismountStarted(Control->VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    Status = NtfsCaptureControlInput(Control, &Query, sizeof(Query), sizeof(UCHAR));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Query.StartingVcn.QuadPart < 0)
        return STATUS_INVALID_PARAMETER;
    if (!NtfsControlHasFile(Control))
        return STATUS_END_OF_FILE;

    Count = (Control->OutputLength - HeaderLength) / sizeof(*Extents);
    Extents = ExAllocatePoolWithTag(PagedPool, Count * sizeof(*Extents), TAG_NTFS);
    if (!Extents)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = NtfsBeginControl(Control, NtfsControlQueries);
    if (NT_SUCCESS(Status))
    {
        NtfsGetClusterStream(Control, &Type, &Stream);
        Status = NtfsFileRecordQueryRetrievalPointers(Control->FileCB->FileRec, Type, Stream,
                                                      Query.StartingVcn.QuadPart, &FirstVcn, Extents, &Count);
        if (Status == STATUS_NOT_FOUND && Type == TypeIndexAllocation)
            Status = STATUS_END_OF_FILE;
        NtfsEndControl(Control, NtfsControlQueries);
    }

    if (!NT_ERROR(Status))
    {
        RtlZeroMemory(&Header, sizeof(Header));
        Header.ExtentCount = Count;
        Header.StartingVcn.QuadPart = FirstVcn;
        Copy = NtfsReturnControlOutput(Control, &Header, HeaderLength, Extents, Count * sizeof(*Extents));
        Status = NT_SUCCESS(Copy) ? Status : Copy;
    }
    ExFreePoolWithTag(Extents, TAG_NTFS);
    return Status;
}

static
HANDLE
NtfsHandleToMove(_In_ PNTFS_CONTROL Control,
                 _In_ const MOVE_FILE_DATA *Move)
{
#ifdef _WIN64
    if (IoIs32bitProcess(Control->Irp))
        return LongToHandle(HandleToLong(Move->FileHandle));
#else
    UNREFERENCED_PARAMETER(Control);
#endif
    return Move->FileHandle;
}

static
BOOLEAN
NtfsIsFileOfVolume(_In_ PDEVICE_OBJECT VolumeDevice,
                   _In_ PFILE_OBJECT FileObject)
{
    PVPB Vpb = FileObject->Vpb;

    if (!Vpb && FileObject->DeviceObject)
        Vpb = FileObject->DeviceObject->Vpb;
    return Vpb && Vpb == VolumeDevice->Vpb;
}

NTSTATUS
NtfsMoveFile(_Inout_ PNTFS_CONTROL Control)
{
    const MOVE_FILE_DATA *Move = Control->Input;
    PVolumeContextBlock VolCB = Control->VolCB;
    NTFS_CONTROL Target = *Control;
    AttributeType Type;
    PWSTR Stream;
    NTSTATUS Status;

    Status = NtfsRequireVolume(Control, STATUS_ACCESS_DENIED);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Control->InputLength < sizeof(*Move))
        return STATUS_BUFFER_TOO_SMALL;
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;

    Status = ObReferenceObjectByHandle(NtfsHandleToMove(Control, Move), 0, *IoFileObjectType,
                                       Control->Irp->RequestorMode, (PVOID *)&Target.FileObject, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = STATUS_INVALID_PARAMETER;
    if (Move->StartingVcn.QuadPart >= 0 && Move->StartingLcn.QuadPart >= 0 &&
        (ULONGLONG)Move->StartingLcn.QuadPart < NtfsVolumeGetClustersInVolume(VolCB->DiskVolume) &&
        NtfsIsFileOfVolume(Control->VolumeDevice, Target.FileObject))
    {
        Target.FileCB = NtfsGetFileContext(Target.FileObject);
        if (Target.FileCB && NtfsControlHasFile(&Target))
            Status = NtfsBeginControl(&Target, NtfsControlChangesData);
    }
    if (NT_SUCCESS(Status))
    {
        BOOLEAN Directory = NtfsControlHasDirectory(&Target);

        if (Directory || NtfsFileRecordGetNumber(Target.FileCB->FileRec) <= NTFS_LAST_RESERVED_FILE_RECORD)
            ++VolCB->MetadataMoveGeneration;
        NtfsGetClusterStream(&Target, &Type, &Stream);
        Status = NtfsFileRecordMoveClusters(Target.FileCB->FileRec, Type, Stream, Move->StartingVcn.QuadPart,
                                            Move->StartingLcn.QuadPart, Move->ClusterCount);
        if (NT_SUCCESS(Status) && Directory)
            InterlockedIncrement(&VolCB->DirGeneration);
        NtfsEndControl(&Target, NtfsControlChangesData);
    }
    ObDereferenceObject(Target.FileObject);
    return NT_SUCCESS(Status) ? NtfsDiskFlushVolumeKm(VolCB->StorageDevice) : Status;
}
