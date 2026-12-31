/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

/*
 * Rollback snapshots are record-sized and taken on nearly every metadata
 * update; they draw on the same free list as record buffers so a snapshot
 * does not cost a pool round trip. All records on a volume share one size.
 */
static
PUCHAR
NtfsAcquireRecordScratch(_In_ PVolume DiskVolume, _In_ ULONG Size)
{
    PUCHAR Buffer = NULL;

    if (DiskVolume && Size >= sizeof(PUCHAR))
    {
        NtfsAcquireMutex(&DiskVolume->RecordPoolMutex);
        if (DiskVolume->RecordPoolHead &&
            DiskVolume->RecordPoolBufferSize == Size)
        {
            Buffer = DiskVolume->RecordPoolHead;
            DiskVolume->RecordPoolHead = *(PUCHAR*)Buffer;
            DiskVolume->RecordPoolCount--;
        }
        NtfsReleaseMutex(&DiskVolume->RecordPoolMutex);
    }
    if (!Buffer)
        Buffer = new(PagedPool, TAG_FILE_RECORD) UCHAR[Size];
    return Buffer;
}

static
void
NtfsReleaseRecordScratch(_In_ PVolume DiskVolume, _In_opt_ PUCHAR Buffer, _In_ ULONG Size)
{
    BOOLEAN Pooled = FALSE;

    if (!Buffer)
        return;
    if (DiskVolume && Size >= sizeof(PUCHAR))
    {
        NtfsAcquireMutex(&DiskVolume->RecordPoolMutex);
        if (DiskVolume->RecordPoolCount < 512 &&
            (DiskVolume->RecordPoolCount == 0 ||
             DiskVolume->RecordPoolBufferSize == Size))
        {
            *(PUCHAR*)Buffer = DiskVolume->RecordPoolHead;
            DiskVolume->RecordPoolHead = Buffer;
            DiskVolume->RecordPoolBufferSize = Size;
            DiskVolume->RecordPoolCount++;
            Pooled = TRUE;
        }
        NtfsReleaseMutex(&DiskVolume->RecordPoolMutex);
    }
    if (!Pooled)
        delete[] Buffer;
}

#define IsOffsetEndOfFile(Offset) \
Offset->HighPart == -1 && Offset->LowPart == FILE_WRITE_TO_END_OF_FILE

#define NTFS_ZERO_CHUNK_SIZE 0x10000
#define NTFS_FILE_ALLOCATION_GROWTH 0x100000

static UINT32
AutomaticTimestampFieldsForAttribute(
    _In_ AttributeType Type,
    _In_ BOOLEAN DataChanged)
{
    if (Type == TypeData)
    {
        return DataChanged
            ? (NTFS_BASIC_INFO_LAST_WRITE_TIME |
               NTFS_BASIC_INFO_CHANGE_TIME |
               NTFS_BASIC_INFO_FILE_ATTRIBUTES)
            : NTFS_BASIC_INFO_CHANGE_TIME;
    }
    if (Type == TypeEA ||
        Type == TypeEAInformation ||
        Type == TypeReparsePoint)
    {
        return NTFS_BASIC_INFO_CHANGE_TIME;
    }
    return 0;
}

static NTSTATUS
AppendRunCopy(_Inout_ PDataRun* Head,
              _Inout_ PDataRun* Tail,
              _In_ PDataRun Source)
{
    PDataRun Copy;

    if (!Source ||
        Source->IsSparse ||
        Source->Length == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (*Tail &&
        (*Tail)->LCN <=
            ~(ULONGLONG)0 - (*Tail)->Length &&
        (*Tail)->LCN + (*Tail)->Length ==
            Source->LCN &&
        (*Tail)->Length <=
            ~(ULONGLONG)0 - Source->Length)
    {
        (*Tail)->Length += Source->Length;
        return STATUS_SUCCESS;
    }

    Copy = new(PagedPool, TAG_DATA_RUN) DataRun();
    if (!Copy)
        return STATUS_INSUFFICIENT_RESOURCES;
    Copy->NextRun = NULL;
    Copy->LCN = Source->LCN;
    Copy->Length = Source->Length;
    Copy->IsSparse = FALSE;

    if (*Tail)
        (*Tail)->NextRun = Copy;
    else
        *Head = Copy;
    *Tail = Copy;
    return STATUS_SUCCESS;
}

static NTSTATUS
CloneAllocatedRuns(_In_opt_ PDataRun Source,
                   _Out_ PDataRun* Allocated)
{
    PDataRun Head = NULL;
    PDataRun Tail = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!Allocated)
        return STATUS_INVALID_PARAMETER;
    *Allocated = NULL;

    for (PDataRun Run = Source; Run; Run = Run->NextRun)
    {
        if (Run->Length == 0)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        if (Run->IsSparse)
            continue;
        if (Run->LCN > ~(ULONGLONG)0 - Run->Length)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }

        Status = AppendRunCopy(&Head, &Tail, Run);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    *Allocated = Head;
    Head = NULL;

Done:
    FreeDataRun(Head);
    return Status;
}

static NTSTATUS
AppendLogicalRun(_Inout_ PDataRun* Head,
                 _Inout_ PDataRun* Tail,
                 _In_ BOOLEAN Sparse,
                 _In_ ULONGLONG LCN,
                 _In_ ULONGLONG Length)
{
    PDataRun Run;

    if (!Head || !Tail || Length == 0 ||
        (!Sparse &&
         LCN > ~(ULONGLONG)0 - Length))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (*Tail &&
        (*Tail)->IsSparse == Sparse &&
        ((*Tail)->IsSparse ||
         ((*Tail)->LCN <=
              ~(ULONGLONG)0 - (*Tail)->Length &&
          (*Tail)->LCN + (*Tail)->Length == LCN)) &&
        (*Tail)->Length <=
            ~(ULONGLONG)0 - Length)
    {
        (*Tail)->Length += Length;
        return STATUS_SUCCESS;
    }

    Run = new(PagedPool, TAG_DATA_RUN) DataRun();
    if (!Run)
        return STATUS_INSUFFICIENT_RESOURCES;
    Run->NextRun = NULL;
    Run->LCN = Sparse ? 0 : LCN;
    Run->Length = Length;
    Run->IsSparse = Sparse;

    if (*Tail)
        (*Tail)->NextRun = Run;
    else
        *Head = Run;
    *Tail = Run;
    return STATUS_SUCCESS;
}

static NTSTATUS
InsertSparseGap(_In_ PDataRun Runs, _In_ ULONGLONG ClustersBefore, _In_ ULONGLONG GapClusters, _Out_ PDataRun *Result)
{
    PDataRun Head = NULL;
    PDataRun Tail = NULL;
    ULONGLONG Remaining = ClustersBefore;
    BOOLEAN Inserted = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    *Result = NULL;
    for (PDataRun Run = Runs; Run; Run = Run->NextRun)
    {
        ULONGLONG Before = min(Remaining, Run->Length);

        ASSERT(!Run->IsSparse);
        if (Before != 0)
            Status = AppendLogicalRun(&Head, &Tail, FALSE, Run->LCN, Before);
        Remaining -= Before;
        if (NT_SUCCESS(Status) && Remaining == 0 && !Inserted)
        {
            Status = AppendLogicalRun(&Head, &Tail, TRUE, 0, GapClusters);
            Inserted = TRUE;
        }
        if (NT_SUCCESS(Status) && Before < Run->Length)
            Status = AppendLogicalRun(&Head, &Tail, FALSE, Run->LCN + Before, Run->Length - Before);
        if (!NT_SUCCESS(Status))
        {
            FreeDataRun(Head);
            return Status;
        }
    }
    ASSERT(Inserted);
    *Result = Head;
    return STATUS_SUCCESS;
}

static NTSTATUS
AppendAllocatedClusters(
    _Inout_ PDataRun* AllocatedRun,
    _Inout_ PULONGLONG AllocatedOffset,
    _In_ ULONGLONG ClusterCount,
    _Inout_ PDataRun* Head,
    _Inout_ PDataRun* Tail)
{
    NTSTATUS Status;

    if (!AllocatedRun || !AllocatedOffset ||
        !Head || !Tail)
    {
        return STATUS_INVALID_PARAMETER;
    }

    while (ClusterCount != 0)
    {
        ULONGLONG Available;
        ULONGLONG Take;

        if (!*AllocatedRun ||
            (*AllocatedRun)->IsSparse ||
            (*AllocatedRun)->Length == 0 ||
            *AllocatedOffset >=
                (*AllocatedRun)->Length)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        Available =
            (*AllocatedRun)->Length -
            *AllocatedOffset;
        Take = min(ClusterCount, Available);
        Status = AppendLogicalRun(
            Head,
            Tail,
            FALSE,
            (*AllocatedRun)->LCN +
                *AllocatedOffset,
            Take);
        if (!NT_SUCCESS(Status))
            return Status;

        ClusterCount -= Take;
        *AllocatedOffset += Take;
        if (*AllocatedOffset ==
            (*AllocatedRun)->Length)
        {
            *AllocatedRun =
                (*AllocatedRun)->NextRun;
            *AllocatedOffset = 0;
        }
    }

    return STATUS_SUCCESS;
}

static NTSTATUS
AppendSparseWriteSegment(
    _In_ PDataRun Source,
    _In_ ULONGLONG SegmentStart,
    _In_ ULONGLONG WriteStart,
    _In_ ULONGLONG WriteEnd,
    _Inout_ PDataRun* AllocatedRun,
    _Inout_ PULONGLONG AllocatedOffset,
    _Inout_ PDataRun* Head,
    _Inout_ PDataRun* Tail)
{
    ULONGLONG SegmentEnd;
    ULONGLONG IntersectionStart;
    ULONGLONG IntersectionEnd;
    NTSTATUS Status;

    if (!Source || Source->Length == 0 ||
        SegmentStart >
            ~(ULONGLONG)0 - Source->Length)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    SegmentEnd = SegmentStart + Source->Length;

    if (!Source->IsSparse ||
        SegmentEnd <= WriteStart ||
        SegmentStart >= WriteEnd)
    {
        return AppendLogicalRun(
            Head,
            Tail,
            Source->IsSparse,
            Source->LCN,
            Source->Length);
    }

    IntersectionStart =
        SegmentStart > WriteStart
        ? SegmentStart
        : WriteStart;
    IntersectionEnd =
        SegmentEnd < WriteEnd
        ? SegmentEnd
        : WriteEnd;

    if (IntersectionStart > SegmentStart)
    {
        Status = AppendLogicalRun(
            Head,
            Tail,
            TRUE,
            0,
            IntersectionStart - SegmentStart);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Status = AppendAllocatedClusters(
        AllocatedRun,
        AllocatedOffset,
        IntersectionEnd - IntersectionStart,
        Head,
        Tail);
    if (!NT_SUCCESS(Status))
        return Status;

    if (IntersectionEnd < SegmentEnd)
    {
        Status = AppendLogicalRun(
            Head,
            Tail,
            TRUE,
            0,
            SegmentEnd - IntersectionEnd);
    }
    return Status;
}

/*
 * Copies one logical source segment while replacing the requested VCN
 * intersection with a sparse run. Physical clusters removed from the mapping
 * are copied to ReleasedHead so the bitmap can be updated only after the MFT
 * record is durable.
 */
static NTSTATUS
AppendSparseHoleSegment(
    _In_ PDataRun Source,
    _In_ ULONGLONG SegmentStart,
    _In_ ULONGLONG HoleStart,
    _In_ ULONGLONG HoleEnd,
    _Inout_ PDataRun* Head,
    _Inout_ PDataRun* Tail,
    _Inout_ PDataRun* ReleasedHead,
    _Inout_ PDataRun* ReleasedTail)
{
    DataRun ReleasedPart = {};
    ULONGLONG SegmentEnd;
    ULONGLONG IntersectionStart;
    ULONGLONG IntersectionEnd;
    NTSTATUS Status;

    if (!Source || !Head || !Tail ||
        !ReleasedHead || !ReleasedTail ||
        Source->Length == 0 ||
        SegmentStart >
            ~(ULONGLONG)0 - Source->Length ||
        HoleStart > HoleEnd)
    {
        return STATUS_INVALID_PARAMETER;
    }
    SegmentEnd = SegmentStart + Source->Length;

    if (Source->IsSparse ||
        HoleStart == HoleEnd ||
        SegmentEnd <= HoleStart ||
        SegmentStart >= HoleEnd)
    {
        return AppendLogicalRun(Head,
                                Tail,
                                Source->IsSparse,
                                Source->LCN,
                                Source->Length);
    }

    IntersectionStart =
        SegmentStart > HoleStart
        ? SegmentStart
        : HoleStart;
    IntersectionEnd =
        SegmentEnd < HoleEnd
        ? SegmentEnd
        : HoleEnd;

    if (IntersectionStart > SegmentStart)
    {
        Status = AppendLogicalRun(
            Head,
            Tail,
            FALSE,
            Source->LCN,
            IntersectionStart - SegmentStart);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Status = AppendLogicalRun(
        Head,
        Tail,
        TRUE,
        0,
        IntersectionEnd - IntersectionStart);
    if (!NT_SUCCESS(Status))
        return Status;

    ReleasedPart.LCN =
        Source->LCN +
        (IntersectionStart - SegmentStart);
    ReleasedPart.Length =
        IntersectionEnd - IntersectionStart;
    Status = AppendRunCopy(ReleasedHead,
                           ReleasedTail,
                           &ReleasedPart);
    if (!NT_SUCCESS(Status))
        return Status;

    if (IntersectionEnd < SegmentEnd)
    {
        Status = AppendLogicalRun(
            Head,
            Tail,
            FALSE,
            Source->LCN +
                (IntersectionEnd - SegmentStart),
            SegmentEnd - IntersectionEnd);
    }
    return Status;
}

static NTSTATUS
StoreAllocatedRange(
    _In_opt_ PNtfsAllocatedRange Ranges,
    _In_ ULONG Capacity,
    _Inout_ PULONG Written,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End)
{
    if (!Written || Start >= End)
        return STATUS_INVALID_PARAMETER;
    if (*Written >= Capacity)
    {
        return Capacity == 0
            ? STATUS_BUFFER_TOO_SMALL
            : STATUS_BUFFER_OVERFLOW;
    }
    if (!Ranges)
        return STATUS_INVALID_PARAMETER;

    Ranges[*Written].FileOffset = Start;
    Ranges[*Written].Length = End - Start;
    (*Written)++;
    return STATUS_SUCCESS;
}

static NTSTATUS
RecordContainsSparseData(
    _In_ PUCHAR RecordData,
    _In_ PFileRecordHeader RecordHeader,
    _In_ ULONG RecordBufferSize,
    _Out_ PBOOLEAN ContainsSparse)
{
    ULONG Offset;

    if (!RecordData || !RecordHeader ||
        !ContainsSparse ||
        RecordHeader->ActualSize >
            RecordHeader->AllocatedSize ||
        RecordHeader->AllocatedSize >
            RecordBufferSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    *ContainsSparse = FALSE;
    Offset = RecordHeader->AttributeOffset;

    while (Offset < RecordHeader->ActualSize)
    {
        PAttribute Attribute;
        ULONG Remaining =
            RecordHeader->ActualSize - Offset;
        ULONG MinimumSize;

        if (Remaining < sizeof(ULONG))
            return STATUS_FILE_CORRUPT_ERROR;
        Attribute =
            reinterpret_cast<PAttribute>(
                RecordData + Offset);
        if (Attribute->AttributeType ==
            TypeAttributeEndMarker)
        {
            return STATUS_SUCCESS;
        }

        MinimumSize = Attribute->IsNonResident
            ? ((Attribute->Flags &
                (ATTR_COMPRESSION_MASK |
                 ATTR_SPARSE))
                ? 0x48
                : 0x40)
            : 0x18;
        if (Attribute->Length < MinimumSize ||
            (Attribute->Length &
             (sizeof(ULONGLONG) - 1)) != 0 ||
            Attribute->Length > Remaining)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        if (Attribute->AttributeType == TypeData &&
            (Attribute->Flags & ATTR_SPARSE))
        {
            *ContainsSparse = TRUE;
            return STATUS_SUCCESS;
        }
        Offset += Attribute->Length;
    }

    return STATUS_FILE_CORRUPT_ERROR;
}

static NTSTATUS
WriteLogicalRunBytes(_In_ PVolume DiskVolume,
                     _In_ PDataRun Runs,
                     _In_ ULONGLONG Offset,
                     _In_ PUCHAR Buffer,
                     _In_ ULONG Length)
{
    ULONGLONG ClusterSize;
    ULONGLONG BytesInRun;
    ULONG Written = 0;
    NTSTATUS Status;

    if (!DiskVolume || !Runs ||
        (!Buffer && Length != 0))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Length == 0)
        return STATUS_SUCCESS;
    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0)
        return STATUS_FILE_CORRUPT_ERROR;

    for (PDataRun Run = Runs;
         Run && Written < Length;
         Run = Run->NextRun)
    {
        if (Run->Length == 0 ||
            Run->Length >
                ~(ULONGLONG)0 /
                    ClusterSize)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        BytesInRun =
            Run->Length * ClusterSize;
        if (Offset >= BytesInRun)
        {
            Offset -= BytesInRun;
            continue;
        }
        if (Run->IsSparse)
            return STATUS_FILE_CORRUPT_ERROR;

        ULONG Chunk = (ULONG)min(
            (ULONGLONG)(Length - Written),
            BytesInRun - Offset);
        Status = DiskVolume->WriteVolume(
            GetOffset(Run->LCN) + Offset,
            Chunk,
            Buffer + Written);
        if (!NT_SUCCESS(Status))
            return Status;
        Written += Chunk;
        Offset = 0;
    }

    return Written == Length
        ? STATUS_SUCCESS
        : STATUS_FILE_CORRUPT_ERROR;
}

static NTSTATUS
ZeroLogicalAllocatedBytes(_In_ PVolume DiskVolume,
                          _In_ PDataRun Runs,
                          _In_ ULONGLONG Offset,
                          _In_ ULONGLONG Length)
{
    PUCHAR ZeroBuffer;
    ULONGLONG ClusterSize;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!DiskVolume || !Runs)
        return STATUS_INVALID_PARAMETER;
    if (Length == 0)
        return STATUS_SUCCESS;
    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0)
        return STATUS_FILE_CORRUPT_ERROR;

    ZeroBuffer =
        new(PagedPool, TAG_NTFS)
            UCHAR[NTFS_ZERO_CHUNK_SIZE];
    if (!ZeroBuffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(ZeroBuffer,
                  NTFS_ZERO_CHUNK_SIZE);

    for (PDataRun Run = Runs;
         Run && Length != 0;
         Run = Run->NextRun)
    {
        ULONGLONG BytesInRun;
        ULONGLONG RunBytes;

        if (Run->Length == 0 ||
            Run->Length >
                ~(ULONGLONG)0 / ClusterSize)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            break;
        }
        RunBytes = Run->Length * ClusterSize;
        if (Offset >= RunBytes)
        {
            Offset -= RunBytes;
            continue;
        }

        BytesInRun = min(
            Length,
            RunBytes - Offset);
        if (!Run->IsSparse)
        {
            ULONGLONG RunOffset = Offset;
            ULONGLONG Remaining = BytesInRun;

            while (Remaining != 0)
            {
                ULONG Chunk = (ULONG)min(
                    Remaining,
                    (ULONGLONG)
                        NTFS_ZERO_CHUNK_SIZE);
                Status = DiskVolume->WriteVolume(
                    GetOffset(Run->LCN) +
                        RunOffset,
                    Chunk,
                    ZeroBuffer);
                if (!NT_SUCCESS(Status))
                    goto Done;
                RunOffset += Chunk;
                Remaining -= Chunk;
            }
        }

        Length -= BytesInRun;
        Offset = 0;
    }

    if (Length != 0)
        Status = STATUS_FILE_CORRUPT_ERROR;

Done:
    delete[] ZeroBuffer;
    return Status;
}

static NTSTATUS
GetPackedEaSizeForMaterialization(
    _In_ PFileRecord File,
    _Out_ PULONG EaInformation)
{
    EAInformationEx Information;
    ULONG Length = 0;
    NTSTATUS Status;

    if (!File || !EaInformation)
        return STATUS_INVALID_PARAMETER;
    *EaInformation = 0;

    Status = File->ReadExtendedAttributes(
        NULL,
        &Length,
        &Information);
    if (Status == STATUS_NO_EAS_ON_FILE)
        return STATUS_SUCCESS;
    if (Status != STATUS_BUFFER_TOO_SMALL)
        return Status;

    *EaInformation = NtfsMakeFileNameEaInformation(Information.PackedEASize, Information.UnpackedEASize);
    return STATUS_SUCCESS;
}

static NTSTATUS
CombineRunLists(_In_ PDataRun Existing,
                _In_ PDataRun Added,
                _Out_ PDataRun* Combined)
{
    PDataRun Head = NULL;
    PDataRun Tail = NULL;
    NTSTATUS Status;

    *Combined = NULL;
    for (PDataRun Run = Existing; Run; Run = Run->NextRun)
    {
        Status = AppendRunCopy(&Head, &Tail, Run);
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    for (PDataRun Run = Added; Run; Run = Run->NextRun)
    {
        Status = AppendRunCopy(&Head, &Tail, Run);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    *Combined = Head;
    Head = NULL;
    Status = STATUS_SUCCESS;

Done:
    FreeDataRun(Head);
    return Status;
}

static NTSTATUS
SplitRunList(_In_ PDataRun Existing,
             _In_ ULONGLONG RetainedClusters,
             _Out_ PDataRun* Retained,
             _Out_ PDataRun* Released)
{
    PDataRun RetainedHead = NULL;
    PDataRun RetainedTail = NULL;
    PDataRun ReleasedHead = NULL;
    PDataRun ReleasedTail = NULL;
    ULONGLONG Remaining = RetainedClusters;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!Existing || !Retained || !Released)
        return STATUS_INVALID_PARAMETER;
    *Retained = NULL;
    *Released = NULL;

    for (PDataRun Run = Existing; Run; Run = Run->NextRun)
    {
        DataRun Part = {};
        ULONGLONG Keep;

        if (Run->Length == 0 ||
            (!Run->IsSparse &&
             Run->LCN >
                ~(ULONGLONG)0 - Run->Length))
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }

        Keep = Remaining < Run->Length
            ? Remaining
            : Run->Length;
        if (Keep != 0)
        {
            Status = AppendLogicalRun(
                &RetainedHead,
                &RetainedTail,
                Run->IsSparse,
                Run->LCN,
                Keep);
            if (!NT_SUCCESS(Status))
                goto Done;
            Remaining -= Keep;
        }
        if (Keep != Run->Length &&
            !Run->IsSparse)
        {
            Part.LCN = Run->LCN + Keep;
            Part.Length = Run->Length - Keep;
            Status = AppendRunCopy(&ReleasedHead,
                                   &ReleasedTail,
                                   &Part);
            if (!NT_SUCCESS(Status))
                goto Done;
        }
    }

    if (Remaining != 0)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    *Retained = RetainedHead;
    *Released = ReleasedHead;
    RetainedHead = NULL;
    ReleasedHead = NULL;

Done:
    FreeDataRun(RetainedHead);
    FreeDataRun(ReleasedHead);
    return Status;
}

static NTSTATUS
GetRunBytes(_In_ PVolume DiskVolume,
            _In_ PDataRun Runs,
            _Out_ PULONGLONG ByteCount)
{
    ULONGLONG ClusterSize = DiskVolume ? BytesPerCluster(DiskVolume) : 0;
    ULONGLONG Clusters = 0;

    if (!Runs || !ByteCount ||
        ClusterSize == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    for (PDataRun Run = Runs; Run; Run = Run->NextRun)
    {
        if (Run->IsSparse ||
            Run->Length == 0 ||
            Clusters > ~(ULONGLONG)0 - Run->Length)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        Clusters += Run->Length;
    }
    if (Clusters > ~(ULONGLONG)0 / ClusterSize)
        return STATUS_FILE_TOO_LARGE;

    *ByteCount = Clusters * ClusterSize;
    return STATUS_SUCCESS;
}

static NTSTATUS
WriteRunBytes(_In_ PVolume DiskVolume,
              _In_ PDataRun Runs,
              _In_ ULONGLONG Offset,
              _In_ PUCHAR Buffer,
              _In_ ULONG Length,
              _In_ NTFS_WRITE_VOLUME_ROUTINE *Write = NtfsWriteVolumeContext)
{
    ULONGLONG TotalBytes;
    ULONGLONG BytesInRun;
    ULONG Written = 0;
    NTSTATUS Status;

    if (Length != 0 && !Buffer)
        return STATUS_INVALID_PARAMETER;
    if (Length == 0)
        return STATUS_SUCCESS;

    Status = GetRunBytes(DiskVolume, Runs, &TotalBytes);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Offset > TotalBytes ||
        Length > TotalBytes - Offset)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    for (PDataRun Run = Runs;
         Run && Written < Length;
         Run = Run->NextRun)
    {
        BytesInRun =
            Run->Length * BytesPerCluster(DiskVolume);
        if (Offset >= BytesInRun)
        {
            Offset -= BytesInRun;
            continue;
        }

        ULONG Chunk = (ULONG)min(
            (ULONGLONG)(Length - Written),
            BytesInRun - Offset);
        if (Run->LCN > (~(ULONGLONG)0 - Offset) / BytesPerCluster(DiskVolume))
            return STATUS_FILE_CORRUPT_ERROR;
        Status = DiskVolume->WriteVolume(GetOffset(Run->LCN) + Offset, Chunk, Buffer + Written, Write);
        if (!NT_SUCCESS(Status))
            return Status;
        Written += Chunk;
        Offset = 0;
    }

    return Written == Length
        ? STATUS_SUCCESS
        : STATUS_FILE_CORRUPT_ERROR;
}

static NTSTATUS
ZeroRunBytes(_In_ PVolume DiskVolume,
             _In_ PDataRun Runs,
             _In_ ULONGLONG Offset,
             _In_ ULONGLONG Length,
             _In_ NTFS_WRITE_VOLUME_ROUTINE *Write = NtfsWriteVolumeContext)
{
    PUCHAR ZeroBuffer;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Length == 0)
        return STATUS_SUCCESS;

    ZeroBuffer =
        new(PagedPool, TAG_NTFS) UCHAR[NTFS_ZERO_CHUNK_SIZE];
    if (!ZeroBuffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(ZeroBuffer, NTFS_ZERO_CHUNK_SIZE);

    while (Length != 0)
    {
        ULONG Chunk = (ULONG)min(
            Length,
            (ULONGLONG)NTFS_ZERO_CHUNK_SIZE);

        ULONG Misalignment = (ULONG)(Offset % DiskVolume->BytesPerSector);
        if (Misalignment)
            Chunk = min(Chunk, DiskVolume->BytesPerSector - Misalignment);
        Status = WriteRunBytes(DiskVolume,
                               Runs,
                               Offset,
                               ZeroBuffer,
                               Chunk, Write);
        if (!NT_SUCCESS(Status))
            break;
        Offset += Chunk;
        Length -= Chunk;
    }

    delete[] ZeroBuffer;
    return Status;
}

PDataRun
NtfsFileRecordSnapshotRuns(_In_ NtfsFileRecord *Record, _In_ PAttribute Attribute)
{
    ASSERT(Attribute->IsNonResident);
    ASSERT(Attribute->Flags == 0);
    return reinterpret_cast<PFileRecord>(Record)->FindNonResidentData(Attribute);
}

NTSTATUS
NtfsWriteAndFreeRunSnapshot(_In_ NtfsVolume *Volume, _In_ PDataRun Runs, _In_ ULONGLONG Valid,
                            _In_ ULONGLONG Offset, _In_reads_bytes_(Length) PUCHAR Data, _In_ ULONG Length,
                            _In_opt_ NTFS_WRITE_VOLUME_ROUTINE *Write)
{
    PVolume DiskVolume = reinterpret_cast<PVolume>(Volume);
    ASSERT(Runs != NULL);
    ASSERT(Valid <= Offset);
    ASSERT(Length != 0);
    NTSTATUS Status = ZeroRunBytes(DiskVolume, Runs, Valid, Offset - Valid);
    if (NT_SUCCESS(Status))
        Status = WriteRunBytes(DiskVolume, Runs, Offset, Data, Length, Write ? Write : NtfsWriteVolumeContext);
    FreeDataRun(Runs);
    return Status;
}

NTSTATUS
FileRecord::NormalizeSecurityAttributeList()
{
    PAttribute Attribute = FindAttributeInRecord(TypeAttributeList, NULL, NULL);
    PDataRun Runs = NULL;
    PUCHAR RecordBackup = NULL;
    PUCHAR ListData = NULL;
    ULONGLONG ClusterSize;
    ULONGLONG ClusterCount;
    ULONG Length;
    BOOLEAN WriteAttempted = FALSE;
    BOOLEAN Restored = TRUE;
    NTSTATUS Status;

    if (!Attribute || Attribute->IsNonResident)
        return STATUS_SUCCESS;
    Status = ValidateResidentAttributeForUpdate(Attribute, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Attribute->Flags != 0 || Length == 0)
        return STATUS_FILE_CORRUPT_ERROR;
    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0)
        return STATUS_FILE_CORRUPT_ERROR;
    ClusterCount = Length / ClusterSize + (Length % ClusterSize != 0);
    if (ClusterCount > MAXULONG)
        return STATUS_FILE_TOO_LARGE;
    RecordBackup = new(PagedPool, TAG_FILE_RECORD) UCHAR[RecordBufferSize];
    ListData = new(PagedPool, TAG_NTFS) UCHAR[Length];
    if (!RecordBackup || !ListData)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(RecordBackup, Data, RecordBufferSize);
    RtlCopyMemory(ListData,
                  reinterpret_cast<PUCHAR>(Attribute) + Attribute->Resident.DataOffset,
                  Length);
    Status = DiskVolume->AllocateClusters(0, (ULONG)ClusterCount,
                                          RecordBufferSize / 3 ? RecordBufferSize / 3 : 1, &Runs);
    if (!NT_SUCCESS(Status))
        goto Done;
    Status = WriteRunBytes(DiskVolume, Runs, 0, ListData, Length);
    if (!NT_SUCCESS(Status))
        goto Restore;
    Status = BuildNonResidentMappingSegment(Attribute, Runs, 0, 0, 0,
                                            ClusterCount * ClusterSize,
                                            Length, Length, 0);
    if (!NT_SUCCESS(Status))
        goto Restore;
    WriteAttempted = TRUE;
    Status = DiskVolume->MFT->WriteFileRecordToMFT(this);
    if (NT_SUCCESS(Status))
    {
        delete[] AttributeListData;
        AttributeListData = NULL;
        AttributeListLength = 0;
        goto Done;
    }

Restore:
    RtlCopyMemory(Data, RecordBackup, RecordBufferSize);
    Header = reinterpret_cast<PFileRecordHeader>(Data);
    ClearDataRunCache();
    if (WriteAttempted)
    {
        NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(this);
        if (!NT_SUCCESS(RestoreStatus))
        {
            Restored = FALSE;
            Status = RestoreStatus;
        }
    }
    if (Restored)
        (void)DiskVolume->ReleaseClusters(Runs);

Done:
    FreeDataRun(Runs);
    delete[] ListData;
    delete[] RecordBackup;
    return Status;
}

static BOOLEAN
RunListsOverlap(_In_opt_ PDataRun First, _In_opt_ PDataRun Second)
{
    for (PDataRun Left = First; Left; Left = Left->NextRun)
    {
        for (PDataRun Right = Second; Right; Right = Right->NextRun)
        {
            if (Left->LCN < Right->LCN + Right->Length && Right->LCN < Left->LCN + Left->Length)
                return TRUE;
        }
    }
    return FALSE;
}

void
FileRecord::ForgetAttributeListRuns()
{
    FreeDataRun(DurableListRuns);
    FreeDataRun(StagedListRuns);
    DurableListRuns = NULL;
    StagedListRuns = NULL;
}

/* The new list goes to clusters of its own, and the next write of the base record switches to it. */
NTSTATUS
FileRecord::StageAttributeList(
    _In_reads_bytes_(Length) PUCHAR List,
    _In_ ULONG Length)
{
    PAttribute ListAttribute = FindAttributeInRecord(TypeAttributeList, NULL, NULL);
    ULONGLONG ClusterSize = BytesPerCluster(DiskVolume);
    ULONG ClusterCount;
    PDataRun Runs = NULL;
    PDataRun *Tail = &StagedListRuns;
    NTSTATUS Status;

    ASSERT(Header->BaseFileRecord == 0);
    if (!List || Length == 0 || ClusterSize == 0 || !ListAttribute || ListAttribute->Flags != 0 ||
        (ListAttribute->IsNonResident && ListAttribute->NonResident.FirstVCN != 0))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    if (!ListAttribute->IsNonResident)
    {
        Status = ReplaceResidentData(ListAttribute, List, Length);
        if (Status != STATUS_BUFFER_TOO_SMALL)
            return Status;
        ListAttribute = FindAttributeInRecord(TypeAttributeList, NULL, NULL);
        if (!ListAttribute)
            return STATUS_FILE_CORRUPT_ERROR;
    }
    else if (!DurableListRuns)
    {
        ASSERT(!StagedListRuns);
        DurableListRuns = FindNonResidentData(ListAttribute);
        if (!DurableListRuns)
            return STATUS_FILE_CORRUPT_ERROR;
    }

    ClusterCount = (ULONG)(Length / ClusterSize + (Length % ClusterSize != 0));
    Status = DiskVolume->AllocateClusters(0, ClusterCount, 1, &Runs);
    if (Status == STATUS_DISK_FULL || Status == STATUS_BUFFER_TOO_SMALL)
        Status = DiskVolume->AllocateClusters(0, ClusterCount, RecordBufferSize / 3, &Runs);
    if (NT_SUCCESS(Status))
    {
        ASSERT(!RunListsOverlap(Runs, DurableListRuns));
        Status = WriteRunBytes(DiskVolume, Runs, 0, List, Length);
        if (NT_SUCCESS(Status))
        {
            Status = BuildNonResidentMappingSegment(ListAttribute, Runs, 0, 0, 0,
                                                    ClusterCount * ClusterSize, Length, Length, 0);
        }
        if (NT_SUCCESS(Status))
        {
            while (*Tail)
                Tail = &(*Tail)->NextRun;
            *Tail = Runs;
            ClearDataRunCache();
            return STATUS_SUCCESS;
        }
        (void)DiskVolume->ReleaseClusters(Runs);
        FreeDataRun(Runs);
    }

    /* Without a free cluster, a list that is short enough moves into the record. */
    if ((Status == STATUS_DISK_FULL || Status == STATUS_BUFFER_TOO_SMALL) && ListAttribute->IsNonResident &&
        ALIGN_UP_BY(0x18 + Length, sizeof(ULONGLONG)) <=
            ListAttribute->Length + Header->AllocatedSize - Header->ActualSize)
    {
        Status = ConvertNonResidentToResidentEmpty(ListAttribute);
        ListAttribute = FindAttributeInRecord(TypeAttributeList, NULL, NULL);
        if (NT_SUCCESS(Status))
            Status = ListAttribute ? ReplaceResidentData(ListAttribute, List, Length) : STATUS_FILE_CORRUPT_ERROR;
        ClearDataRunCache();
    }
    return Status;
}

/* Gives back the runs that Kept does not use, and leaves the others in the list. */
static void
ReleaseUnusedRuns(_In_ PVolume DiskVolume, _Inout_ PDataRun *Runs, _In_opt_ PDataRun Kept)
{
    PDataRun Unused = NULL;

    while (*Runs)
    {
        PDataRun Run = *Runs;
        PDataRun Next = Run->NextRun;

        Run->NextRun = NULL;
        if (RunListsOverlap(Run, Kept))
        {
            Run->NextRun = Next;
            Runs = &Run->NextRun;
            continue;
        }
        *Runs = Next;
        Run->NextRun = Unused;
        Unused = Run;
    }
    if (Unused)
        (void)DiskVolume->ReleaseClusters(Unused);
    FreeDataRun(Unused);
}

/*
 * Written: the disk holds this record as it is in memory, and only the list that it names is still in use.
 * Otherwise the record on the disk still names the old list, and only new ones that this record does not name go.
 */
void
FileRecord::SettleAttributeList(
    _In_ BOOLEAN Written)
{
    PAttribute ListAttribute;
    PDataRun Current = NULL;

    if (!StagedListRuns && (!Written || !DurableListRuns))
        return;
    ListAttribute = FindAttributeInRecord(TypeAttributeList, NULL, NULL);
    if (ListAttribute && ListAttribute->IsNonResident)
    {
        if (!StagedListRuns)
            return;
        Current = FindNonResidentData(ListAttribute);
        if (!Current)
            return;
    }
    ASSERT(!Current || RunListsOverlap(Current, DurableListRuns) || RunListsOverlap(Current, StagedListRuns));
    ReleaseUnusedRuns(DiskVolume, &StagedListRuns, Current);
    if (Written)
    {
        ReleaseUnusedRuns(DiskVolume, &DurableListRuns, Current);
        ForgetAttributeListRuns();
        DurableListRuns = Current;
    }
    else
    {
        FreeDataRun(Current);
    }
}

NTSTATUS
FileRecord::ReplaceSecurityDescriptorData(
    _In_reads_bytes_(BufferLength) const UCHAR* Buffer,
    _In_ ULONG BufferLength)
{
    /* A descriptor kept out of line changes without the record being
     * rewritten, so drop any copy of it before the clusters move. */
    if (DiskVolume)
        DiskVolume->InvalidateRecordDescriptor(RecordNumber);

    PAttribute Attribute;
    PAttribute StandardAttribute;
    PStandardInformationEx Standard;
    PFileRecord AttributeOwner = NULL;
    PFileRecord OriginalOwner = NULL;
    PFileRecord StagedOwner = NULL;
    PDataRun OldRuns = NULL;
    PDataRun NewRuns = NULL;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PUCHAR BaseBackup = NULL;
    PUCHAR OwnerBackup = NULL;
    ULONGLONG ClusterSize;
    ULONGLONG ClusterCount;
    ULONGLONG OldAllocatedSize;
    BOOLEAN BaseWriteAttempted = FALSE;
    BOOLEAN OwnerWriteAttempted = FALSE;
    BOOLEAN Restored = TRUE;
    BOOLEAN Committed = FALSE;
    NTSTATUS RecoveryStatus = STATUS_SUCCESS;
    NTSTATUS Status;

    if (!Buffer || !BufferLength || !Header || Header->BaseFileRecord != 0 ||
        Header->SequenceNumber == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = NormalizeSecurityAttributeList();
    if (!NT_SUCCESS(Status))
        return Status;
    if (FindAttributeInRecord(TypeAttributeList, NULL, NULL))
    {
        Status = LoadAttributeList();
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Attribute = GetAttribute(TypeSecurityDescriptor, NULL);
    if (Attribute)
    {
        OriginalOwner = GetAttributeOwner(Attribute);
        if (!OriginalOwner)
            return STATUS_FILE_CORRUPT_ERROR;
        Status = OriginalOwner->ValidateAttributeForUpdate(
            Attribute, !!Attribute->IsNonResident, NULL);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Attribute->NameLength != 0 || Attribute->Flags != 0 ||
            (Attribute->IsNonResident && Attribute->NonResident.FirstVCN != 0))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        if (Attribute->IsNonResident)
        {
            OldRuns = FindNonResidentData(Attribute);
            if (!OldRuns)
                return STATUS_FILE_CORRUPT_ERROR;
            Status = GetRunBytes(DiskVolume, OldRuns, &OldAllocatedSize);
            if (!NT_SUCCESS(Status) ||
                OldAllocatedSize != Attribute->NonResident.AllocatedSize)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
        }
    }
    BaseBackup = new(PagedPool, TAG_FILE_RECORD) UCHAR[RecordBufferSize];
    if (OriginalOwner && OriginalOwner != this)
        OwnerBackup = new(PagedPool, TAG_FILE_RECORD) UCHAR[OriginalOwner->RecordBufferSize];
    if (!BaseBackup || (OriginalOwner && OriginalOwner != this && !OwnerBackup))
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(BaseBackup, Data, RecordBufferSize);
    if (OwnerBackup)
        RtlCopyMemory(OwnerBackup, OriginalOwner->Data, OriginalOwner->RecordBufferSize);

    AttributeOwner = OriginalOwner ? OriginalOwner : this;
    if ((!Attribute || !Attribute->IsNonResident) &&
        (Attribute || !FindAttributeInRecord(TypeAttributeList, NULL, NULL)))
    {
        if (!Attribute)
        {
            Status = InsertResidentAttribute(TypeSecurityDescriptor, NULL, &Attribute);
            if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_TOO_SMALL)
                goto Restore;
        }
        else
        {
            Status = STATUS_SUCCESS;
        }
        if (NT_SUCCESS(Status))
            Status = AttributeOwner->ReplaceResidentData(Attribute, Buffer, BufferLength);
        if (NT_SUCCESS(Status))
            goto Publish;
        if (Status != STATUS_BUFFER_TOO_SMALL)
            goto Restore;
        RtlCopyMemory(Data, BaseBackup, RecordBufferSize);
        Header = reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
        if (OwnerBackup)
        {
            RtlCopyMemory(OriginalOwner->Data, OwnerBackup, OriginalOwner->RecordBufferSize);
            OriginalOwner->Header = reinterpret_cast<PFileRecordHeader>(OriginalOwner->Data);
            OriginalOwner->ClearDataRunCache();
        }
    }

    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Restore;
    }
    ClusterCount = BufferLength / ClusterSize + (BufferLength % ClusterSize != 0);
    if (ClusterCount == 0 || ClusterCount > MAXULONG)
    {
        Status = STATUS_FILE_TOO_LARGE;
        goto Restore;
    }
    Status = DiskVolume->AllocateClusters(0, (ULONG)ClusterCount,
                                          RecordBufferSize / 3 ? RecordBufferSize / 3 : 1, &NewRuns);
    if (!NT_SUCCESS(Status))
        goto Restore;
    Status = WriteRunBytes(DiskVolume, NewRuns, 0, const_cast<PUCHAR>(Buffer), BufferLength);
    if (!NT_SUCCESS(Status))
        goto Restore;

    for (ULONG Attempt = 0; Attempt < 2; Attempt++)
    {
        Attribute = GetAttribute(TypeSecurityDescriptor, NULL);
        if (!Attribute && FindAttributeInRecord(TypeAttributeList, NULL, NULL))
        {
            Status = DiskVolume->MFT->AllocateExtensionFileRecord(
                ((ULONGLONG)Header->SequenceNumber << 48) | RecordNumber,
                &StagedOwner);
            if (!NT_SUCCESS(Status))
                goto Restore;
            StagedOwner->BaseRecordOwner = this;
            Status = StagedOwner->SetAutomaticTimestampMask(0);
            if (NT_SUCCESS(Status))
                Status = StagedOwner->InsertResidentAttribute(TypeSecurityDescriptor, NULL, &Attribute);
            if (!NT_SUCCESS(Status))
                goto Restore;
            AttributeOwner = StagedOwner;
        }
        else if (!Attribute)
        {
            AttributeOwner = this;
            Status = InsertResidentAttribute(TypeSecurityDescriptor, NULL, &Attribute);
        }
        else
        {
            AttributeOwner = GetAttributeOwner(Attribute);
            Status = AttributeOwner ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR;
        }
        if (NT_SUCCESS(Status))
            Status = ReplaceNonResidentMappingPairs(
                &Attribute, NewRuns, ClusterCount * ClusterSize,
                BufferLength, BufferLength, &MappingUpdate,
                &AttributeOwner, StagedOwner, &RecoveryStatus);
        if (NT_SUCCESS(Status))
            break;
        if (!NT_SUCCESS(RecoveryStatus))
            goto Restore;
        if (Status != STATUS_BUFFER_TOO_SMALL || Attempt != 0 ||
            FindAttributeInRecord(TypeAttributeList, NULL, NULL))
        {
            goto Restore;
        }
        RtlCopyMemory(Data, BaseBackup, RecordBufferSize);
        Header = reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
        Status = CreateInitialAttributeList();
        if (!NT_SUCCESS(Status))
        {
            BaseWriteAttempted = TRUE;
            goto Restore;
        }
        RtlCopyMemory(BaseBackup, Data, RecordBufferSize);
        Status = NormalizeSecurityAttributeList();
        if (!NT_SUCCESS(Status))
        {
            BaseWriteAttempted = TRUE;
            goto Restore;
        }
        RtlCopyMemory(BaseBackup, Data, RecordBufferSize);
        delete[] OwnerBackup;
        OwnerBackup = NULL;
        Attribute = GetAttribute(TypeSecurityDescriptor, NULL);
        OriginalOwner = Attribute ? GetAttributeOwner(Attribute) : NULL;
        if (Attribute && !OriginalOwner)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Restore;
        }
        if (OriginalOwner && OriginalOwner != this)
        {
            OwnerBackup = new(PagedPool, TAG_FILE_RECORD) UCHAR[OriginalOwner->RecordBufferSize];
            if (!OwnerBackup)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Restore;
            }
            RtlCopyMemory(OwnerBackup, OriginalOwner->Data, OriginalOwner->RecordBufferSize);
        }
    }

Publish:
    Status = GetStandardInformationForUpdate(&StandardAttribute, &Standard);
    if (!NT_SUCCESS(Status))
        goto Restore;
    if (StandardAttribute->Resident.DataLength >=
        FIELD_OFFSET(StandardInformationEx, SecurityId) + sizeof(UINT32))
    {
        Standard->SecurityId = 0;
    }
    Status = PrepareAutomaticTimestamps(SecurityChangeFields(), NULL);
    if (!NT_SUCCESS(Status))
        goto Restore;
    if (MappingUpdate)
    {
        Status = CommitNonResidentMappingUpdate(&MappingUpdate);
    }
    else
    {
        if (AttributeOwner != this)
        {
            OwnerWriteAttempted = TRUE;
            Status = DiskVolume->MFT->WriteFileRecordToMFT(AttributeOwner);
            if (!NT_SUCCESS(Status))
                goto Restore;
        }
        BaseWriteAttempted = TRUE;
        Status = DiskVolume->MFT->WriteFileRecordToMFT(this);
    }
    if (!NT_SUCCESS(Status))
        goto Restore;
    Committed = TRUE;
    if (OldRuns)
        (void)DiskVolume->ReleaseClusters(OldRuns);
    ClearDataRunCache();
    ClearExtentCache();
    delete[] AttributeListData;
    AttributeListData = NULL;
    AttributeListLength = 0;
    Status = STATUS_SUCCESS;
    goto Done;

Restore:
    if (MappingUpdate)
    {
        NTSTATUS MappingRecovery;
        AbortNonResidentMappingUpdate(&MappingUpdate, &MappingRecovery);
        if (!NT_SUCCESS(MappingRecovery))
            RecoveryStatus = MappingRecovery;
    }
    if (BaseBackup)
    {
        RtlCopyMemory(Data, BaseBackup, RecordBufferSize);
        Header = reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
    }
    if (OwnerBackup)
    {
        RtlCopyMemory(OriginalOwner->Data, OwnerBackup, OriginalOwner->RecordBufferSize);
        OriginalOwner->Header = reinterpret_cast<PFileRecordHeader>(OriginalOwner->Data);
        OriginalOwner->ClearDataRunCache();
        if (OwnerWriteAttempted)
        {
            NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(OriginalOwner);
            if (!NT_SUCCESS(RestoreStatus))
                RecoveryStatus = RestoreStatus;
        }
    }
    if (BaseWriteAttempted)
    {
        NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(this);
        if (!NT_SUCCESS(RestoreStatus))
            RecoveryStatus = RestoreStatus;
    }
    Restored = NT_SUCCESS(RecoveryStatus);
    if (StagedOwner && Restored)
    {
        NTSTATUS CleanupStatus = DiskVolume->MFT->DeallocateExtensionFileRecord(StagedOwner);
        if (!NT_SUCCESS(CleanupStatus))
        {
            Restored = FALSE;
            RecoveryStatus = CleanupStatus;
        }
    }
    if (NewRuns && Restored)
        (void)DiskVolume->ReleaseClusters(NewRuns);
    if (!NT_SUCCESS(RecoveryStatus))
        Status = RecoveryStatus;
    ClearExtentCache();
    delete[] AttributeListData;
    AttributeListData = NULL;
    AttributeListLength = 0;

Done:
    if (!Committed && !BaseBackup && NewRuns)
        (void)DiskVolume->ReleaseClusters(NewRuns);
    delete StagedOwner;
    FreeDataRun(NewRuns);
    FreeDataRun(OldRuns);
    delete[] OwnerBackup;
    delete[] BaseBackup;
    return Status;
}

static ULONGLONG
PreferredLCNAfterRuns(_In_ PDataRun Runs,
                      _In_ ULONGLONG ClustersInVolume)
{
    PDataRun Tail = Runs;

    while (Tail && Tail->NextRun)
        Tail = Tail->NextRun;
    if (!Tail ||
        Tail->IsSparse ||
        Tail->LCN >
            ~(ULONGLONG)0 - Tail->Length ||
        Tail->LCN + Tail->Length >= ClustersInVolume)
    {
        return 0;
    }
    return Tail->LCN + Tail->Length;
}

NTSTATUS
FileRecord::CreateNamedDataStream(_In_ PWSTR StreamName)
{
    ULONG Length = 0;
    LARGE_INTEGER Offset = {};

    if (!StreamName || StreamName[0] == 0 ||
        !Header || !Data || !DiskVolume)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (Header->BaseFileRecord != 0)
        return STATUS_NOT_IMPLEMENTED;
    if (GetAttribute(TypeData, StreamName))
        return STATUS_OBJECT_NAME_COLLISION;

    return CreateNamedDataStream(StreamName,
                                 NULL,
                                 &Length,
                                 &Offset);
}

NTSTATUS
FileRecord::CreateNamedDataStream(
    _In_ PWSTR StreamName,
    _In_opt_ PUCHAR Buffer,
    _Inout_ PULONG Length,
    _Inout_ PLARGE_INTEGER Offset)
{
    PAttribute TargetAttribute = NULL;
    PUCHAR RecordBackup;
    ULONGLONG EndOffset;
    ULONG RequestedLength;
    ULONG WorkingLength;
    BOOLEAN Inserted = FALSE;
    NTSTATUS Status;

    if (!StreamName || StreamName[0] == 0 ||
        !Length || !Offset ||
        (!Buffer && *Length != 0) || !Header)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Header->BaseFileRecord != 0)
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    if (FindAttributeInRecord(TypeAttributeList,
                              NULL,
                              NULL))
    {
        return CreateNamedDataStreamInExtension(
            StreamName,
            Buffer,
            Length,
            Offset);
    }

    if (IsOffsetEndOfFile(Offset))
        Offset->QuadPart = 0;
    else if (Offset->QuadPart < 0)
        return STATUS_INVALID_PARAMETER;

    RequestedLength = *Length;
    if ((ULONGLONG)Offset->QuadPart >
        ~(ULONGLONG)0 - RequestedLength)
    {
        return STATUS_FILE_TOO_LARGE;
    }
    EndOffset =
        (ULONGLONG)Offset->QuadPart +
        RequestedLength;

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);

    Status = InsertResidentAttribute(TypeData,
                                     StreamName,
                                     &TargetAttribute);
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        RtlCopyMemory(Data,
                      RecordBackup,
                      RecordBufferSize);
        Header =
            reinterpret_cast<PFileRecordHeader>(
                Data);
        ClearDataRunCache();
        NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
        RecordBackup = NULL;

        Status = CreateInitialAttributeList();
        if (NT_SUCCESS(Status))
        {
            return CreateNamedDataStreamInExtension(
                StreamName,
                Buffer,
                Length,
                Offset);
        }
        return Status;
    }
    if (!NT_SUCCESS(Status))
        goto Done;
    Inserted = TRUE;

    WorkingLength = RequestedLength;
    Status = UpdateResidentData(
        TargetAttribute,
        Buffer,
        &WorkingLength,
        (ULONGLONG)Offset->QuadPart);
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        Status = PromoteResidentData(
            TargetAttribute,
            Buffer,
            RequestedLength,
            (ULONGLONG)Offset->QuadPart,
            EndOffset,
            EndOffset);
        if (Status == STATUS_BUFFER_TOO_SMALL)
        {
            RtlCopyMemory(Data,
                          RecordBackup,
                          RecordBufferSize);
            Header =
                reinterpret_cast<PFileRecordHeader>(
                    Data);
            ClearDataRunCache();
            NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
            RecordBackup = NULL;
            Inserted = FALSE;

            Status = CreateInitialAttributeList();
            if (NT_SUCCESS(Status))
            {
                return CreateNamedDataStreamInExtension(
                    StreamName,
                    Buffer,
                    Length,
                    Offset);
            }
            return Status;
        }
    }
    else if (NT_SUCCESS(Status))
    {
        if (RequestedLength == 0)
        {
            PAttribute StandardAttribute;
            PStandardInformationEx Standard;

            Status = GetStandardInformationForUpdate(
                &StandardAttribute,
                &Standard);
            if (!NT_SUCCESS(Status))
                goto Done;
            Standard->FilePermissions =
                (Standard->FilePermissions & ~(ULONG)FILE_PERM_NORMAL) | FILE_PERM_ARCHIVE;
        }
        Status = PrepareAutomaticTimestamps(
            NTFS_BASIC_INFO_CHANGE_TIME |
                (RequestedLength != 0
                 ? (NTFS_BASIC_INFO_LAST_WRITE_TIME | NTFS_BASIC_INFO_FILE_ATTRIBUTES)
                 : 0),
            NULL);
        if (NT_SUCCESS(Status))
        {
            Status =
                DiskVolume->MFT->WriteFileRecordToMFT(
                    this);
        }
    }

    if (NT_SUCCESS(Status))
        *Length = RequestedLength;

Done:
    if (!NT_SUCCESS(Status) && Inserted)
    {
        RtlCopyMemory(Data,
                      RecordBackup,
                      RecordBufferSize);
        Header =
            reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
    }
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    return Status;
}

NTSTATUS
FileRecord::CreateNamedDataStreamInExtension(
    _In_ PWSTR StreamName,
    _In_opt_ PUCHAR Buffer,
    _Inout_ PULONG Length,
    _Inout_ PLARGE_INTEGER Offset)
{
    PFileRecord Extension = NULL;
    PAttribute TargetAttribute = NULL;
    PDataRun AllocatedRuns = NULL;
    ULONGLONG BaseFileReference;
    ULONGLONG EndOffset;
    ULONG RequestedLength;
    ULONG WorkingLength;
    BOOLEAN OwnerReferenced = FALSE;
    NTSTATUS CleanupStatus = STATUS_SUCCESS;
    NTSTATUS Status;

    if (!StreamName || StreamName[0] == 0 ||
        !Length || !Offset ||
        (!Buffer && *Length != 0) || !Header ||
        Header->BaseFileRecord != 0 ||
        !FindAttributeInRecord(
            TypeAttributeList,
            NULL,
            NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (IsOffsetEndOfFile(Offset))
        Offset->QuadPart = 0;
    else if (Offset->QuadPart < 0)
        return STATUS_INVALID_PARAMETER;

    RequestedLength = *Length;
    if ((ULONGLONG)Offset->QuadPart >
        ~(ULONGLONG)0 - RequestedLength)
    {
        return STATUS_FILE_TOO_LARGE;
    }
    EndOffset =
        (ULONGLONG)Offset->QuadPart +
        RequestedLength;
    BaseFileReference =
        ((ULONGLONG)Header->SequenceNumber << 48) |
        RecordNumber;

    Status = DiskVolume->MFT->
        AllocateExtensionFileRecord(
            BaseFileReference,
            &Extension);
    if (!NT_SUCCESS(Status))
        return Status;

    /*
     * Extension records have no $STANDARD_INFORMATION of their own. File-wide
     * timestamps are committed with the base record when its attribute-list
     * entry becomes visible.
     */
    Status = Extension->
        SetAutomaticTimestampMask(0);
    if (!NT_SUCCESS(Status))
        goto Rollback;
    Status = Extension->InsertResidentAttribute(
        TypeData,
        StreamName,
        &TargetAttribute);
    if (!NT_SUCCESS(Status))
        goto Rollback;

    WorkingLength = RequestedLength;
    Status = Extension->UpdateResidentData(
        TargetAttribute,
        Buffer,
        &WorkingLength,
        (ULONGLONG)Offset->QuadPart);
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        Status = Extension->PromoteResidentData(
            TargetAttribute,
            Buffer,
            RequestedLength,
            (ULONGLONG)Offset->QuadPart,
            EndOffset,
            EndOffset);
        if (!NT_SUCCESS(Status))
            goto Rollback;
        TargetAttribute =
            Extension->FindAttributeInRecord(
                TypeData,
                StreamName,
                NULL);
        if (!TargetAttribute ||
            !TargetAttribute->IsNonResident)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Rollback;
        }
        AllocatedRuns =
            Extension->FindNonResidentData(
                TargetAttribute);
        if (!AllocatedRuns)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Rollback;
        }
    }
    else if (NT_SUCCESS(Status))
    {
        Status = DiskVolume->MFT->
            WriteFileRecordToMFT(Extension);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }
    else
    {
        goto Rollback;
    }

    Status = InsertAttributeListEntry(
        TargetAttribute,
        Extension,
        NTFS_BASIC_INFO_CHANGE_TIME |
            (RequestedLength != 0
             ? (NTFS_BASIC_INFO_LAST_WRITE_TIME | NTFS_BASIC_INFO_FILE_ATTRIBUTES)
             : 0),
        RequestedLength == 0,
        &OwnerReferenced);
    if (!NT_SUCCESS(Status))
        goto Rollback;

    *Length = RequestedLength;
    FreeDataRun(AllocatedRuns);
    delete Extension;
    return STATUS_SUCCESS;

Rollback:
    if (!OwnerReferenced)
    {
        CleanupStatus =
            DiskVolume->MFT->
                DeallocateExtensionFileRecord(
                    Extension);
        if (AllocatedRuns &&
            NT_SUCCESS(CleanupStatus))
        {
            NTSTATUS ReleaseStatus =
                DiskVolume->ReleaseClusters(
                    AllocatedRuns);
            if (!NT_SUCCESS(ReleaseStatus))
                CleanupStatus = ReleaseStatus;
        }
    }
    FreeDataRun(AllocatedRuns);
    delete Extension;
    if (NT_SUCCESS(Status))
        Status = CleanupStatus;
    return Status;
}

NTSTATUS
FileRecord::MaterializeWofCompressedData(
    _Out_ PBOOLEAN Materialized)
{
    static WCHAR WofCompressedDataName[] =
        L"WofCompressedData";
    PAttribute LogicalAttribute;
    PAttribute BackingAttribute;
    PAttribute ReparseAttribute;
    PAttribute StandardAttribute;
    PStandardInformationEx Standard;
    PDataRun DecodedRuns = NULL;
    PDataRun OldLogicalRuns = NULL;
    PDataRun OldBackingRuns = NULL;
    PDataRun OldReparseRuns = NULL;
    PDataRun NewRuns = NULL;
    PDataRun MaterializedRuns = NULL;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PUCHAR Buffer = NULL;
    PUCHAR ResidentData = NULL;
    PUCHAR RecordBackup = NULL;
    ULONGLONG LogicalSize;
    ULONGLONG ClusterSize;
    ULONGLONG RequiredClusters;
    ULONGLONG AllocatedSize = 0;
    ULONGLONG OldRunBytes;
    ULONGLONG Position;
    ULONG MaxRuns;
    ULONG ProbeLength = 0;
    ULONG Remaining;
    ULONG Chunk;
    ULONG FileNameFields;
    ULONG EaInformation;
    UCHAR ProbeByte = 0;
    BOOLEAN Handled = FALSE;
    BOOLEAN Committed = FALSE;
    BOOLEAN LogicalHadSparse = FALSE;
    BOOLEAN ReuseLogicalRuns = FALSE;
    BOOLEAN WimBacked;
    NTSTATUS ReleaseStatus;
    NTSTATUS Status;

    if (!Materialized)
        return STATUS_INVALID_PARAMETER;
    *Materialized = FALSE;
    if (!DiskVolume)
        return STATUS_INVALID_DEVICE_STATE;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;

    LogicalAttribute = GetAttribute(TypeData, NULL);
    if (!LogicalAttribute)
        return STATUS_FILE_CORRUPT_ERROR;

    Status = TryCopyWofCompressedData(
        LogicalAttribute,
        &ProbeByte,
        &ProbeLength,
        0,
        &Handled);
    if (!NT_SUCCESS(Status) || !Handled)
        return Status;

    if ((Header->Flags & FR_IS_DIRECTORY) ||
        FindAttributeInRecord(TypeAttributeList,
                              NULL,
                              NULL))
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    WimBacked = WofProbeState == 3;
    BackingAttribute = WimBacked
        ? NULL
        : GetAttribute(
            TypeData,
            WofCompressedDataName);
    ReparseAttribute = GetAttribute(
        TypeReparsePoint,
        NULL);
    if ((!BackingAttribute && !WimBacked) ||
        !ReparseAttribute ||
        GetAttributeOwner(LogicalAttribute) != this ||
        (BackingAttribute &&
         GetAttributeOwner(BackingAttribute) != this) ||
        GetAttributeOwner(ReparseAttribute) != this)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    if ((LogicalAttribute->Flags &
            (ATTR_COMPRESSION_MASK |
             ATTR_ENCRYPTED)) ||
        (!LogicalAttribute->IsNonResident &&
         LogicalAttribute->Flags != 0) ||
        (BackingAttribute &&
         (BackingAttribute->Flags &
            (ATTR_COMPRESSION_MASK |
             ATTR_ENCRYPTED))) ||
        ReparseAttribute->Flags != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Status = GetStandardInformationForUpdate(
        &StandardAttribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    UNREFERENCED_PARAMETER(StandardAttribute);
    if (!(Standard->FilePermissions &
          FILE_PERM_REPARSE_PT))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Status = GetPackedEaSizeForMaterialization(
        this,
        &EaInformation);
    if (!NT_SUCCESS(Status))
        return Status;

    LogicalSize = GetAttributeDataSize(
        LogicalAttribute);
    if (!LogicalAttribute->IsNonResident &&
        LogicalSize > MAXULONG)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    if (LogicalAttribute->IsNonResident)
    {
        DecodedRuns = FindNonResidentData(
            LogicalAttribute);
        if (!DecodedRuns)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        for (PDataRun Run = DecodedRuns;
             Run;
             Run = Run->NextRun)
        {
            if (Run->IsSparse)
                LogicalHadSparse = TRUE;
        }
        Status = CloneAllocatedRuns(
            DecodedRuns,
            &OldLogicalRuns);
        FreeDataRun(DecodedRuns);
        DecodedRuns = NULL;
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    if (BackingAttribute && BackingAttribute->IsNonResident)
    {
        DecodedRuns = FindNonResidentData(
            BackingAttribute);
        if (!DecodedRuns)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        Status = CloneAllocatedRuns(
            DecodedRuns,
            &OldBackingRuns);
        FreeDataRun(DecodedRuns);
        DecodedRuns = NULL;
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    if (ReparseAttribute->IsNonResident)
    {
        DecodedRuns = FindNonResidentData(
            ReparseAttribute);
        if (!DecodedRuns)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        Status = CloneAllocatedRuns(
            DecodedRuns,
            &OldReparseRuns);
        FreeDataRun(DecodedRuns);
        DecodedRuns = NULL;
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    if (LogicalAttribute->IsNonResident &&
        LogicalSize != 0)
    {
        ClusterSize = BytesPerCluster(DiskVolume);
        if (ClusterSize == 0 ||
            LogicalSize >
                ~(ULONGLONG)0 - (ClusterSize - 1))
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }
        RequiredClusters =
            (LogicalSize + ClusterSize - 1) /
            ClusterSize;
        if (RequiredClusters == 0 ||
            RequiredClusters > MAXULONG)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }

        if (!LogicalHadSparse && OldLogicalRuns)
        {
            Status = GetRunBytes(
                DiskVolume,
                OldLogicalRuns,
                &OldRunBytes);
            if (!NT_SUCCESS(Status) ||
                OldRunBytes !=
                    LogicalAttribute->
                        NonResident.AllocatedSize ||
                OldRunBytes <
                    RequiredClusters * ClusterSize)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            ReuseLogicalRuns = TRUE;
            MaterializedRuns = OldLogicalRuns;
            AllocatedSize = OldRunBytes;
        }
        else
        {
            /*
             * A run covers at least one cluster, so the cluster count is
             * the largest run count the gather can ever need. Capping it
             * lower only makes fragmented volumes fail allocations that
             * would otherwise succeed.
             */
            MaxRuns = (ULONG)RequiredClusters;
            Status = DiskVolume->AllocateClusters(
                0,
                (ULONG)RequiredClusters,
                MaxRuns,
                &NewRuns);
            if (!NT_SUCCESS(Status))
                goto Done;
            MaterializedRuns = NewRuns;
            AllocatedSize =
                RequiredClusters * ClusterSize;
        }

        Buffer =
            new(PagedPool, TAG_NTFS)
                UCHAR[NTFS_ZERO_CHUNK_SIZE];
        if (!Buffer)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }

        Position = 0;
        while (Position < LogicalSize)
        {
            Chunk = (ULONG)min(
                LogicalSize - Position,
                (ULONGLONG)NTFS_ZERO_CHUNK_SIZE);
            Remaining = Chunk;
            Status = CopyData(
                TypeData,
                NULL,
                Buffer,
                &Remaining,
                Position);
            if (!NT_SUCCESS(Status) ||
                Remaining != 0)
            {
                if (NT_SUCCESS(Status))
                    Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            Status = WriteRunBytes(
                DiskVolume,
                MaterializedRuns,
                Position,
                Buffer,
                Chunk);
            if (!NT_SUCCESS(Status))
                goto Done;
            Position += Chunk;
        }
    }
    else if (LogicalSize != 0)
    {
        AllocatedSize = NtfsResidentAllocatedSize(LogicalSize);
        ResidentData =
            new(PagedPool, TAG_NTFS)
                UCHAR[(ULONG)LogicalSize];
        if (!ResidentData)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }
        Remaining = (ULONG)LogicalSize;
        Status = CopyData(
            TypeData,
            NULL,
            ResidentData,
            &Remaining,
            0);
        if (!NT_SUCCESS(Status) ||
            Remaining != 0)
        {
            if (NT_SUCCESS(Status))
                Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
    }

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);

    ReparseAttribute = FindAttributeInRecord(
        TypeReparsePoint,
        NULL,
        NULL);
    if (!ReparseAttribute)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Restore;
    }
    Status = RemoveAttributeRecord(
        ReparseAttribute);
    if (!NT_SUCCESS(Status))
        goto Restore;

    if (!WimBacked)
    {
        BackingAttribute = FindAttributeInRecord(
            TypeData,
            WofCompressedDataName,
            NULL);
        if (!BackingAttribute)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Restore;
        }
        Status = RemoveAttributeRecord(
            BackingAttribute);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }

    LogicalAttribute = FindAttributeInRecord(
        TypeData,
        NULL,
        NULL);
    if (!LogicalAttribute)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Restore;
    }

    LogicalAttribute->Flags = 0;
    if (LogicalAttribute->IsNonResident)
    {
        LogicalAttribute->NonResident.CompressionUnitSize = 0;
        LogicalAttribute->NonResident.Reserved = 0;
        LogicalAttribute->NonResident.CompressedDataSize = 0;
        Status = LogicalSize == 0
            ? ConvertNonResidentToResidentEmpty(
                LogicalAttribute)
            : ReplaceNonResidentMappingPairs(
                &LogicalAttribute,
                MaterializedRuns,
                AllocatedSize,
                LogicalSize,
                LogicalSize,
                &MappingUpdate);
    }
    else
    {
        Status = ReplaceResidentData(
            LogicalAttribute,
            ResidentData,
            (ULONG)LogicalSize);
    }
    if (!NT_SUCCESS(Status))
        goto Restore;

    Status = GetStandardInformationForUpdate(
        &StandardAttribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        goto Restore;
    UNREFERENCED_PARAMETER(StandardAttribute);
    Standard->FilePermissions &=
        ~(FILE_PERM_REPARSE_PT |
          FILE_PERM_SPARSE |
          FILE_PERM_COMPRESSED);
    Standard->FilePermissions |=
        FILE_PERM_ARCHIVE;

    FileNameFields =
        NTFS_FILE_NAME_UPDATE_SIZES |
        NTFS_FILE_NAME_UPDATE_EA_SIZE |
        NTFS_FILE_NAME_UPDATE_ARCHIVE |
        NTFS_FILE_NAME_UPDATE_REPARSE_TAG |
        NTFS_FILE_NAME_UPDATE_STORAGE_FLAGS;
    Status = SynchronizeFileNameInformation(
        FileNameFields,
        AllocatedSize,
        LogicalSize,
        EaInformation,
        0,
        0);
    if (!NT_SUCCESS(Status))
        goto Restore;

    Status = PrepareAutomaticTimestamps(
        NTFS_BASIC_INFO_CHANGE_TIME,
        NULL);
    if (!NT_SUCCESS(Status))
        goto Restore;

    Status = MappingUpdate
        ? CommitNonResidentMappingUpdate(
            &MappingUpdate)
        : DiskVolume->MFT->
            WriteFileRecordToMFT(this);
    if (!NT_SUCCESS(Status))
        goto Restore;

    Committed = TRUE;
    *Materialized = TRUE;
    InvalidateWofCompression();

    ReleaseStatus = STATUS_SUCCESS;
    if (OldLogicalRuns &&
        !ReuseLogicalRuns)
    {
        Status = DiskVolume->ReleaseClusters(
            OldLogicalRuns);
        if (!NT_SUCCESS(Status))
            ReleaseStatus = Status;
    }
    if (OldBackingRuns)
    {
        Status = DiskVolume->ReleaseClusters(
            OldBackingRuns);
        if (!NT_SUCCESS(Status) &&
            NT_SUCCESS(ReleaseStatus))
        {
            ReleaseStatus = Status;
        }
    }
    if (OldReparseRuns)
    {
        Status = DiskVolume->ReleaseClusters(
            OldReparseRuns);
        if (!NT_SUCCESS(Status) &&
            NT_SUCCESS(ReleaseStatus))
        {
            ReleaseStatus = Status;
        }
    }
    Status = ReleaseStatus;
    goto Done;

Restore:
    if (!Committed)
    {
        AbortNonResidentMappingUpdate(
            &MappingUpdate);
        RtlCopyMemory(Data,
                      RecordBackup,
                      RecordBufferSize);
        Header =
            reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
    }

Done:
    if (!Committed && NewRuns)
        (void)DiskVolume->ReleaseClusters(NewRuns);
    FreeDataRun(DecodedRuns);
    FreeDataRun(OldLogicalRuns);
    FreeDataRun(OldBackingRuns);
    FreeDataRun(OldReparseRuns);
    FreeDataRun(NewRuns);
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    delete[] ResidentData;
    delete[] Buffer;
    return Status;
}

NTSTATUS
FileRecord::DeleteExternalBacking()
{
    BOOLEAN Materialized;
    NTSTATUS Status =
        MaterializeWofCompressedData(
            &Materialized);

    if (NT_SUCCESS(Status) && !Materialized)
        return STATUS_OBJECT_NOT_EXTERNALLY_BACKED;
    return Status;
}

NTSTATUS
FileRecord::EnsureAttributeListForMappingGrowth(
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _Inout_ PAttribute* TargetAttribute,
    _Inout_ FileRecord** AttributeOwner,
    _Out_ PBOOLEAN Created)
{
    PAttribute ListAttribute;
    ULONG ListLength;
    NTSTATUS Status;

    *Created = FALSE;
    if (AttrType == TypeAttributeList || RecordNumber == _MFT)
        return STATUS_SUCCESS;
    if (Header->BaseFileRecord != 0)
    {
        if (!BaseRecordOwner)
            return STATUS_SUCCESS;
        return BaseRecordOwner->EnsureAttributeListForMappingGrowth(
            AttrType, StreamName, TargetAttribute, AttributeOwner, Created);
    }

    ListAttribute = GetAttribute(TypeAttributeList, NULL);
    if (!ListAttribute)
    {
        if (*AttributeOwner != this)
            return STATUS_SUCCESS;
        Status = CreateInitialAttributeList(
            AttrType == TypeData &&
            ((*TargetAttribute)->Flags == 0 ||
             ((*TargetAttribute)->IsNonResident && (*TargetAttribute)->Flags == ATTR_SPARSE)) &&
            (!(*TargetAttribute)->IsNonResident ||
             (*TargetAttribute)->NonResident.FirstVCN == 0)
            ? *TargetAttribute
            : NULL);
        if (Status == STATUS_BUFFER_TOO_SMALL)
            return STATUS_SUCCESS;
        if (!NT_SUCCESS(Status))
            return Status;

        ListAttribute = GetAttribute(TypeAttributeList, NULL);
        if (!ListAttribute)
            return STATUS_FILE_CORRUPT_ERROR;
    }
    else if (ListAttribute->IsNonResident)
    {
        return STATUS_SUCCESS;
    }
    if (!ListAttribute->IsNonResident)
    {
        Status = ValidateResidentAttributeForUpdate(
            ListAttribute,
            &ListLength);
        if (!NT_SUCCESS(Status))
            return Status;
        if (ListLength == 0)
            return STATUS_FILE_CORRUPT_ERROR;
        Status = PromoteResidentData(
            ListAttribute,
            NULL,
            0,
            0,
            ListLength,
            ListLength);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    *TargetAttribute = GetAttribute(AttrType, StreamName);
    if (!*TargetAttribute)
        return STATUS_NOT_FOUND;
    *AttributeOwner = GetAttributeOwner(*TargetAttribute);
    if (!*AttributeOwner)
        return STATUS_FILE_CORRUPT_ERROR;
    *Created = TRUE;
    return STATUS_SUCCESS;
}

static const ULONG ResidentPromotionGrowth = 0x40 - 0x18 + 0x10;

NTSTATUS
FileRecord::ReleaseBaseRecordSpace(
    _In_ ULONG Required)
{
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PAttribute Candidate = NULL;
    PAttribute Current;
    PDataRun Runs;
    PUCHAR RecordBackup;
    ULONG DataPtr;
    ULONG Free;
    NTSTATUS Status;

    if (!Header || !Data || !DiskVolume ||
        Required == 0 ||
        Header->BaseFileRecord != 0 ||
        RecordNumber == _MFT ||
        Header->ActualSize > Header->AllocatedSize ||
        !FindAttributeInRecord(TypeAttributeList,
                               NULL,
                               NULL))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }
    Free = Header->AllocatedSize - Header->ActualSize;
    if (Free >= Required)
        return STATUS_SUCCESS;

    DataPtr = Header->AttributeOffset;
    while (DataPtr + 0x10 <= Header->ActualSize)
    {
        Current = reinterpret_cast<PAttribute>(
            &Data[DataPtr]);
        if (Current->AttributeType ==
                TypeAttributeEndMarker ||
            Current->Length < 0x18 ||
            (Current->Length & 7) != 0 ||
            DataPtr + Current->Length >
                Header->ActualSize)
        {
            break;
        }
        if (Current->IsNonResident &&
            Current->AttributeType != TypeAttributeList &&
            Current->NonResident.FirstVCN == 0 &&
            Current->NonResident.AllocatedSize != 0 &&
            (!Candidate ||
             Current->Length > Candidate->Length))
        {
            Candidate = Current;
        }
        DataPtr += Current->Length;
    }
    if (!Candidate)
        return STATUS_BUFFER_TOO_SMALL;

    Runs = FindNonResidentData(Candidate);
    if (!Runs)
        return STATUS_FILE_CORRUPT_ERROR;
    RecordBackup =
        NtfsAcquireRecordScratch(DiskVolume, RecordBufferSize);
    if (!RecordBackup)
    {
        FreeDataRun(Runs);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);

    MappingReserve = Required;
    Status = ReplaceNonResidentMappingPairs(
        &Candidate,
        Runs,
        Candidate->NonResident.AllocatedSize,
        Candidate->NonResident.DataSize,
        Candidate->NonResident.InitalizedDataSize,
        &MappingUpdate);
    MappingReserve = 0;
    if (NT_SUCCESS(Status))
    {
        Status = MappingUpdate
            ? CommitNonResidentMappingUpdate(
                &MappingUpdate)
            : DiskVolume->MFT->
                WriteFileRecordToMFT(this);
        if (!NT_SUCCESS(Status))
        {
            if (MappingUpdate)
            {
                AbortNonResidentMappingUpdate(
                    &MappingUpdate);
            }
            RtlCopyMemory(Data,
                          RecordBackup,
                          RecordBufferSize);
            Header =
                reinterpret_cast<PFileRecordHeader>(Data);
        }
    }
    ClearDataRunCache();
    FreeDataRun(Runs);
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Header->ActualSize > Header->AllocatedSize ||
        Header->AllocatedSize - Header->ActualSize <
            Required)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }
    return STATUS_SUCCESS;
}

BOOLEAN
FileRecord::IsSparseFile()
{
    PAttribute StandardAttribute;
    PStandardInformationEx Standard;

    return NT_SUCCESS(GetStandardInformationForUpdate(&StandardAttribute, &Standard)) &&
           (Standard->FilePermissions & FILE_PERM_SPARSE);
}

BOOLEAN
FileRecord::WriteLeavesSparseGap(_In_ PAttribute TargetAttribute, _In_ ULONGLONG Offset)
{
    ASSERT(!TargetAttribute->IsNonResident);
    return TargetAttribute->AttributeType == TypeData && TargetAttribute->Flags == 0 &&
           Offset > TargetAttribute->Resident.DataLength && Offset > RecordBufferSize &&
           Offset >= BytesPerCluster(DiskVolume) && IsSparseFile();
}

NTSTATUS
FileRecord::WriteBehindSparseGap(_In_ PAttribute TargetAttribute, _In_ PUCHAR Buffer, _In_ ULONG Length,
                                 _In_ ULONGLONG Offset)
{
    const ULONGLONG ClusterSize = BytesPerCluster(DiskVolume);
    const ULONGLONG OldClusters = (TargetAttribute->Resident.DataLength + ClusterSize - 1) / ClusterSize;
    ULONGLONG GapClusters;
    ULONGLONG AllocatedEnd;

    ASSERT(Offset / ClusterSize >= OldClusters);
    GapClusters = Offset / ClusterSize - OldClusters;
    Offset -= GapClusters * ClusterSize;
    AllocatedEnd = Offset + Length;
    return PromoteResidentData(TargetAttribute, Buffer, Length, Offset, AllocatedEnd, AllocatedEnd, NULL, NULL, NULL,
                               GapClusters);
}

NTSTATUS
FileRecord::WriteFileData(_In_     AttributeType AttrType,
                          _In_opt_ PWSTR StreamName,
                          _In_     PUCHAR Buffer,
                          _Inout_  PULONG Length,
                          _In_     PLARGE_INTEGER Offset)
{
    NTSTATUS Status;
    PAttribute TargetAttribute;
    PFileRecord AttributeOwner;
    PUCHAR RecordBackup = NULL;
    ULONGLONG EndOffset;
    ULONGLONG OldDataSize;
    ULONGLONG OldInitializedSize;
    BOOLEAN MetadataChanged;
    BOOLEAN TimestampUpdate;
    UINT32 TimestampFields;
    ULONG OldResidentDataLength;
    ULONG RequestedLength;
    BOOLEAN SpaceReleased = FALSE;
    BOOLEAN Unnamed;

    if (!Length || !Offset ||
        (!Buffer && *Length != 0))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!DiskVolume || DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;

    // If we aren't writing anything, don't write anything.
    if (*Length == 0)
        return STATUS_SUCCESS;
    RequestedLength = *Length;

    if (AttrType == TypeData &&
        (!StreamName || StreamName[0] == 0))
    {
        BOOLEAN Materialized;

        Status = MaterializeWofCompressedData(
            &Materialized);
        if (!NT_SUCCESS(Status))
            return Status;
    }

Retry:
    // Get the target attribute
    TargetAttribute = GetAttribute(AttrType, StreamName);
    if (!TargetAttribute)
    {
        /*
         * A named $DATA attribute can be created in this base record or, when
         * an $ATTRIBUTE_LIST already exists, in a newly allocated extension
         * record. Creating the initial list for an already-full base record
         * remains a separate multi-record transformation.
         */
        if (AttrType == TypeData &&
            StreamName &&
            StreamName[0] != 0)
        {
            return CreateNamedDataStream(StreamName,
                                         Buffer,
                                         Length,
                                         Offset);
        }
        return STATUS_NOT_FOUND;
    }
    AttributeOwner = GetAttributeOwner(TargetAttribute);
    if (!AttributeOwner)
        return STATUS_FILE_CORRUPT_ERROR;
    TimestampFields =
        AutomaticTimestampFieldsForAttribute(
            AttrType,
            TRUE);

    // Update the offset, if needed.
    if (IsOffsetEndOfFile(Offset))
        Offset->QuadPart = GetAttributeDataSize(TargetAttribute);
    else if (Offset->QuadPart < 0)
        return STATUS_INVALID_PARAMETER;
    if ((ULONGLONG)Offset->QuadPart >
        ~(ULONGLONG)0 - RequestedLength)
    {
        return STATUS_FILE_TOO_LARGE;
    }
    EndOffset =
        (ULONGLONG)Offset->QuadPart +
        RequestedLength;

    if (!(TargetAttribute->IsNonResident))
    {
        RecordBackup =
            NtfsAcquireRecordScratch(DiskVolume, AttributeOwner->RecordBufferSize);
        if (!RecordBackup)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(RecordBackup,
                      AttributeOwner->Data,
                      AttributeOwner->RecordBufferSize);
        OldResidentDataLength =
            TargetAttribute->Resident.DataLength;

        Status = AttributeOwner->UpdateResidentData(
            TargetAttribute,
            Buffer,
            Length,
            Offset->QuadPart);

        if (Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_FILE_TOO_LARGE)
        {
            RtlCopyMemory(AttributeOwner->Data,
                          RecordBackup,
                          AttributeOwner->RecordBufferSize);
            AttributeOwner->Header =
                reinterpret_cast<PFileRecordHeader>(
                    AttributeOwner->Data);
            NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
            RecordBackup = NULL;

            if ((AttrType != TypeData &&
                 AttrType != TypeEA &&
                 AttrType != TypeBitmap &&
                 AttrType != TypeAttributeList) ||
                (AttributeOwner != this &&
                 AttrType != TypeData))
            {
                return STATUS_BUFFER_TOO_SMALL;
            }
            Unnamed = TargetAttribute->NameLength == 0;

            if (WriteLeavesSparseGap(TargetAttribute, (ULONGLONG)Offset->QuadPart))
            {
                Status = AttributeOwner->WriteBehindSparseGap(TargetAttribute, Buffer, RequestedLength,
                                                              (ULONGLONG)Offset->QuadPart);
            }
            else
            {
                Status = AttributeOwner->PromoteResidentData(
                    TargetAttribute,
                    Buffer,
                    RequestedLength,
                    (ULONGLONG)Offset->QuadPart,
                    EndOffset > OldResidentDataLength
                        ? EndOffset
                        : OldResidentDataLength,
                    EndOffset > OldResidentDataLength
                        ? EndOffset
                        : OldResidentDataLength);
            }
            if (Status == STATUS_BUFFER_TOO_SMALL &&
                AttributeOwner == this &&
                !SpaceReleased &&
                !FindAttributeInRecord(TypeAttributeList, NULL, NULL))
            {
                /* A full base without a list first moves attributes into an extension. */
                Status = CreateInitialAttributeList();
                if (NT_SUCCESS(Status))
                {
                    *Length = RequestedLength;
                    goto Retry;
                }
            }
            else if (Status == STATUS_BUFFER_TOO_SMALL &&
                AttributeOwner == this &&
                !SpaceReleased)
            {
                SpaceReleased = TRUE;
                Status = ReleaseBaseRecordSpace(
                    EndOffset - OldResidentDataLength <
                        ResidentPromotionGrowth
                    ? ALIGN_UP_BY(
                        (ULONG)(EndOffset -
                                OldResidentDataLength),
                        sizeof(ULONGLONG))
                    : ResidentPromotionGrowth);
                if (NT_SUCCESS(Status))
                {
                    *Length = RequestedLength;
                    goto Retry;
                }
            }
            if (NT_SUCCESS(Status))
            {
                *Length = RequestedLength;
                if (AttributeOwner != this &&
                    AttrType == TypeData &&
                    Unnamed)
                {
                    Status = SynchronizeExtensionDataSizes();
                }
                if (NT_SUCCESS(Status) &&
                    AttributeOwner != this &&
                    TimestampFields != 0)
                {
                    Status = UpdateAutomaticTimestamps(
                        TimestampFields);
                }
            }
            return Status;
        }

        else if (!NT_SUCCESS(Status))
        {
            DPRINT1("Unable to write file data!\n");
            goto RestoreResident;
        }

        if (AttrType == TypeData &&
            TargetAttribute->NameLength == 0 &&
            TargetAttribute->Resident.DataLength !=
                OldResidentDataLength)
        {
            Status = AttributeOwner->SynchronizeFileNameSizes(
                NtfsResidentAllocatedSize(TargetAttribute->Resident.DataLength),
                TargetAttribute->Resident.DataLength);
            if (!NT_SUCCESS(Status))
                goto RestoreResident;
        }

        if (TimestampFields != 0 &&
            AttributeOwner == this)
        {
            Status =
                PrepareAutomaticTimestamps(
                    TimestampFields,
                    NULL);
            if (!NT_SUCCESS(Status))
                goto RestoreResident;
        }

        // Write the file record to disk
        Status = DiskVolume->MFT->WriteFileRecordToMFT(
            AttributeOwner);
        if (!NT_SUCCESS(Status))
        {
RestoreResident:
            RtlCopyMemory(AttributeOwner->Data,
                          RecordBackup,
                          AttributeOwner->RecordBufferSize);
            AttributeOwner->Header =
                reinterpret_cast<PFileRecordHeader>(
                    AttributeOwner->Data);
            AttributeOwner->ClearDataRunCache();
        }
        NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
        if (NT_SUCCESS(Status) &&
            AttributeOwner != this &&
            TimestampFields != 0)
        {
            /*
             * An $ATTRIBUTE_LIST extension owns the stream value, but the
             * file-wide $STANDARD_INFORMATION timestamps remain in the base
             * record. Commit the owner first, then maintain the base record
             * through the same automatic-timestamp primitive used by normal
             * writes.
             */
            Status = UpdateAutomaticTimestamps(
                TimestampFields);
        }
    }

    else
    {
        // Attribute data is nonresident.

        /*
         * Sparse streams have virtual allocation and physical allocation
         * sizes with different meanings. Allocate only the sparse clusters
         * intersected by this write and preserve all untouched holes.
         */
        BOOLEAN SparseFile =
            !!(TargetAttribute->Flags & ATTR_SPARSE);

        if (AttrType == TypeData &&
            (TargetAttribute->Flags &
             ATTR_COMPRESSION_MASK) != 0)
        {
            Status = WriteCompressedData(
                TargetAttribute,
                Buffer,
                Length,
                (ULONGLONG)Offset->QuadPart);
            if (NT_SUCCESS(Status))
                *Length = RequestedLength;
            return Status;
        }

        if (!SparseFile &&
            AttrType == TypeData &&
            RecordNumber > _MFTMirr &&
            (TargetAttribute->Flags &
             (ATTR_COMPRESSION_MASK |
              ATTR_ENCRYPTED)) == 0)
        {
            PAttribute StandardAttribute;
            PStandardInformationEx Standard;

            Status = GetStandardInformationForUpdate(
                &StandardAttribute,
                &Standard);
            if (!NT_SUCCESS(Status))
                return Status;
            UNREFERENCED_PARAMETER(StandardAttribute);
            SparseFile =
                !!(Standard->FilePermissions &
                   FILE_PERM_SPARSE);
        }
        if (SparseFile)
        {
            BOOLEAN ListCreated;

            Status = WriteSparseData(
                TargetAttribute,
                Buffer,
                Length,
                (ULONGLONG)Offset->QuadPart);
            if (Status == STATUS_BUFFER_TOO_SMALL)
            {
                Status = EnsureAttributeListForMappingGrowth(
                    AttrType,
                    StreamName,
                    &TargetAttribute,
                    &AttributeOwner,
                    &ListCreated);
                if (NT_SUCCESS(Status) && ListCreated)
                {
                    *Length = RequestedLength;
                    Status = WriteSparseData(
                        TargetAttribute,
                        Buffer,
                        Length,
                        (ULONGLONG)Offset->QuadPart);
                }
                else if (NT_SUCCESS(Status))
                {
                    Status = STATUS_BUFFER_TOO_SMALL;
                }
            }
            if (NT_SUCCESS(Status))
                *Length = RequestedLength;
            return Status;
        }

        /*
         * Nonzero shrinking retains the nonresident form, matching normal
         * NTFS behavior. Explicit truncation to zero removes the empty run
         * list and returns the attribute to resident form.
         */

        if (EndOffset >
            TargetAttribute->NonResident.AllocatedSize)
        {
            /*
             * Mapping-pair growth can outgrow the base record. Once an
             * $ATTRIBUTE_LIST exists the update path relocates crowded
             * segments into extension records, but the list itself needs
             * about 0x50 free bytes here, so it is created proactively
             * while the record still has headroom. A reactive retry backs
             * up a first failure inside the remaining window.
             */
            BOOLEAN ListCreated;

            if (AttributeOwner == this &&
                Header->AllocatedSize >=
                    Header->ActualSize &&
                Header->AllocatedSize -
                    Header->ActualSize < 0x100)
            {
                Status =
                    EnsureAttributeListForMappingGrowth(
                        AttrType,
                        StreamName,
                        &TargetAttribute,
                        &AttributeOwner,
                        &ListCreated);
                if (!NT_SUCCESS(Status))
                    return Status;
            }

            Status = AttributeOwner->
                ExtendNonResidentData(
                TargetAttribute,
                Buffer,
                RequestedLength,
                (ULONGLONG)Offset->QuadPart);
            if (Status == STATUS_BUFFER_TOO_SMALL)
            {
                Status =
                    EnsureAttributeListForMappingGrowth(
                        AttrType,
                        StreamName,
                        &TargetAttribute,
                        &AttributeOwner,
                        &ListCreated);
                if (NT_SUCCESS(Status) && ListCreated)
                {
                    Status = AttributeOwner->
                        ExtendNonResidentData(
                        TargetAttribute,
                        Buffer,
                        RequestedLength,
                        (ULONGLONG)
                            Offset->QuadPart);
                }
                else if (NT_SUCCESS(Status))
                {
                    Status =
                        STATUS_BUFFER_TOO_SMALL;
                }
            }
            if (AttributeOwner != this)
                ClearDataRunCache();
            if (NT_SUCCESS(Status))
            {
                *Length = RequestedLength;
                if (AttributeOwner != this &&
                    TimestampFields != 0)
                {
                    Status = UpdateAutomaticTimestamps(
                        TimestampFields);
                }
            }
            return Status;
        }

        OldDataSize =
            TargetAttribute->NonResident.DataSize;
        OldInitializedSize =
            TargetAttribute->NonResident.InitalizedDataSize;
        MetadataChanged =
            EndOffset > OldDataSize ||
            EndOffset > OldInitializedSize;
        TimestampUpdate =
            TimestampFields != 0 &&
            AttributeOwner == this &&
            HasAutomaticTimestampUpdate(
                TimestampFields);
        if (MetadataChanged || TimestampUpdate)
        {
            RecordBackup =
                NtfsAcquireRecordScratch(DiskVolume, AttributeOwner->RecordBufferSize);
            if (!RecordBackup)
                return STATUS_INSUFFICIENT_RESOURCES;
            RtlCopyMemory(RecordBackup,
                          AttributeOwner->Data,
                          AttributeOwner->RecordBufferSize);
        }

        Status = UpdateNonResidentData(TargetAttribute,
                                       Buffer,
                                       Length,
                                       Offset->QuadPart);

        if (!NT_SUCCESS(Status))
        {
            NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
            return Status;
        }

        if (!MetadataChanged &&
            (TargetAttribute->NonResident.DataSize !=
                 OldDataSize ||
             TargetAttribute->NonResident.InitalizedDataSize !=
                 OldInitializedSize))
        {
            /*
             * UpdateNonResidentData must not change sizes unless the
             * precomputed end offset said metadata would change.
             */
            TargetAttribute->NonResident.DataSize = OldDataSize;
            TargetAttribute->NonResident.InitalizedDataSize =
                OldInitializedSize;
            NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
            return STATUS_FILE_CORRUPT_ERROR;
        }

        if (EndOffset > OldDataSize &&
            AttrType == TypeData &&
            TargetAttribute->NameLength == 0)
        {
            Status =
                AttributeOwner->SynchronizeFileNameSizes(
                    TargetAttribute->NonResident.AllocatedSize,
                    TargetAttribute->NonResident.DataSize);
        }

        if (NT_SUCCESS(Status) && TimestampUpdate)
        {
            Status =
                PrepareAutomaticTimestamps(
                    TimestampFields,
                    NULL);
        }
        if (NT_SUCCESS(Status) &&
            (MetadataChanged || TimestampUpdate))
        {
            Status =
                DiskVolume->MFT->WriteFileRecordToMFT(
                    AttributeOwner);
        }

        if (MetadataChanged || TimestampUpdate)
        {
            if (!NT_SUCCESS(Status))
            {
                RtlCopyMemory(
                    AttributeOwner->Data,
                    RecordBackup,
                    AttributeOwner->RecordBufferSize);
                AttributeOwner->Header =
                    reinterpret_cast<PFileRecordHeader>(
                        AttributeOwner->Data);
                AttributeOwner->ClearDataRunCache();
            }
            NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        if (AttributeOwner != this &&
            TimestampFields != 0)
        {
            Status = UpdateAutomaticTimestamps(
                TimestampFields);
            if (!NT_SUCCESS(Status))
                return Status;
        }
    }

    *Length = RequestedLength;
    return Status;
}

NTSTATUS
FileRecord::SetFileDataSize(_In_ AttributeType AttrType,
                            _In_opt_ PWSTR StreamName,
                            _In_ ULONGLONG NewSize,
                            _In_ ULONGLONG AllocationFloor)
{
    PAttribute StandardAttribute;
    PAttribute TargetAttribute;
    PFileRecord AttributeOwner;
    PStandardInformationEx Standard;
    PUCHAR RecordBackup;
    UINT32 TimestampFields;
    ULONG OldDataLength;
    BOOLEAN HasAttributeList;
    BOOLEAN SparseFile;
    BOOLEAN UnnamedData;
    NTSTATUS Status;

    if (!DiskVolume)
        return STATUS_INVALID_DEVICE_STATE;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (AttrType != TypeData &&
        AttrType != TypeEA)
        return STATUS_INVALID_PARAMETER;

    if (AttrType == TypeData &&
        (!StreamName || StreamName[0] == 0))
    {
        BOOLEAN Materialized;

        Status = MaterializeWofCompressedData(
            &Materialized);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    TimestampFields =
        AutomaticTimestampFieldsForAttribute(
            AttrType,
            TRUE);

    TargetAttribute = GetAttribute(AttrType, StreamName);
    if (!TargetAttribute)
        return STATUS_NOT_FOUND;
    AttributeOwner = GetAttributeOwner(TargetAttribute);
    if (!AttributeOwner)
        return STATUS_FILE_CORRUPT_ERROR;
    HasAttributeList =
        FindAttributeInRecord(TypeAttributeList,
                              NULL,
                              NULL) != NULL;
    if (TargetAttribute->AttributeType != AttrType ||
        ((TargetAttribute->Flags & ~ATTR_SPARSE) != 0 &&
         TargetAttribute->Flags != ATTR_COMPRESSED) ||
        (TargetAttribute->Flags != 0 &&
         AttrType != TypeData))
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    if (TargetAttribute->IsNonResident &&
        TargetAttribute->Flags == ATTR_COMPRESSED)
    {
        return ResizeCompressedData(StreamName, NewSize);
    }

    if (TargetAttribute->IsNonResident)
    {
        BOOLEAN Unnamed;

        if (AttributeOwner != this &&
            AttrType != TypeData)
        {
            return STATUS_NOT_IMPLEMENTED;
        }
        Unnamed = TargetAttribute->NameLength == 0;
        SparseFile =
            TargetAttribute->Flags == ATTR_SPARSE;
        if (!SparseFile && AttrType == TypeData)
        {
            Status = GetStandardInformationForUpdate(
                &StandardAttribute,
                &Standard);
            if (!NT_SUCCESS(Status))
                return Status;
            UNREFERENCED_PARAMETER(StandardAttribute);
            SparseFile =
                !!(Standard->FilePermissions &
                   FILE_PERM_SPARSE);
        }
        if (TargetAttribute->NonResident.DataSize ==
            NewSize)
        {
            return STATUS_SUCCESS;
        }
        if (SparseFile)
        {
            return ResizeSparseData(TargetAttribute,
                                    NewSize);
        }
        ULONGLONG Allocation = NewSize < AllocationFloor ? AllocationFloor : NewSize;
        Status = AttributeOwner->ResizeNonResidentStream(TargetAttribute, NewSize, Allocation);
        if (AttributeOwner != this)
            ClearDataRunCache();
        if (NT_SUCCESS(Status) &&
            AttributeOwner != this &&
            Unnamed)
        {
            Status = SynchronizeExtensionDataSizes();
        }
        if (NT_SUCCESS(Status) &&
            AttributeOwner != this)
        {
            Status = UpdateAutomaticTimestamps(
                TimestampFields);
        }
        return Status;
    }

    /*
     * A named resident stream may live in an extension record. Its value can
     * be resized or promoted there without changing the attribute-list entry;
     * the list identifies the owning attribute but does not duplicate its
     * resident form or logical size.
     */
    if (HasAttributeList &&
        AttrType != TypeData)
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    UnnamedData =
        AttrType == TypeData &&
        TargetAttribute->NameLength == 0;

    Status = AttributeOwner->
        ValidateResidentAttributeForUpdate(
        TargetAttribute,
        &OldDataLength);
    if (!NT_SUCCESS(Status))
        return Status;
    if (NewSize == OldDataLength)
        return STATUS_SUCCESS;

    SparseFile = FALSE;
    if (AttrType == TypeData &&
        NewSize > OldDataLength)
    {
        Status = GetStandardInformationForUpdate(
            &StandardAttribute,
            &Standard);
        if (!NT_SUCCESS(Status))
            return Status;
        SparseFile =
            !!(Standard->FilePermissions &
               FILE_PERM_SPARSE);
    }

    RecordBackup =
        NtfsAcquireRecordScratch(DiskVolume, AttributeOwner->RecordBufferSize);
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup,
                  AttributeOwner->Data,
                  AttributeOwner->RecordBufferSize);

    Status = NewSize <= MAXULONG
        ? AttributeOwner->ResizeResidentData(
              TargetAttribute,
              (ULONG)NewSize)
        : STATUS_BUFFER_TOO_SMALL;
    if (Status == STATUS_BUFFER_TOO_SMALL &&
        NewSize > OldDataLength)
    {
        RtlCopyMemory(AttributeOwner->Data,
                      RecordBackup,
                      AttributeOwner->RecordBufferSize);
        AttributeOwner->Header =
            reinterpret_cast<PFileRecordHeader>(
                AttributeOwner->Data);
        AttributeOwner->ClearDataRunCache();
        NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
        if (SparseFile)
        {
            Status = AttributeOwner->PromoteResidentData(
                TargetAttribute,
                NULL,
                0,
                0,
                OldDataLength,
                BytesPerCluster(DiskVolume));
            if (NT_SUCCESS(Status))
            {
                TargetAttribute = GetAttribute(AttrType, StreamName);
                Status = TargetAttribute
                    ? ResizeSparseData(TargetAttribute,
                                       NewSize)
                    : STATUS_FILE_CORRUPT_ERROR;
            }
            /* FIXME: an empty sparse stream of a directory, of a reserved record or in an extension record keeps the cluster the promotion gave it */
            if (NT_SUCCESS(Status) &&
                OldDataLength == 0 &&
                AttributeOwner == this &&
                !(Header->Flags & FR_IS_DIRECTORY) &&
                RecordNumber > NTFS_LAST_RESERVED_FILE_RECORD)
            {
                Status = SetZeroData(AttrType,
                                     StreamName,
                                     0,
                                     NewSize);
            }
            return Status;
        }
        Status = AttributeOwner->PromoteResidentData(
            TargetAttribute,
            NULL,
            0,
            0,
            NewSize,
            NewSize);
        if (NT_SUCCESS(Status) &&
            AttributeOwner != this &&
            UnnamedData)
        {
            Status = SynchronizeExtensionDataSizes();
        }
        if (NT_SUCCESS(Status) &&
            AttributeOwner != this)
        {
            Status = UpdateAutomaticTimestamps(
                TimestampFields);
        }
        return Status;
    }
    if (!NT_SUCCESS(Status))
        goto RestoreResident;

    if (UnnamedData &&
        AttributeOwner == this)
    {
        Status = SynchronizeFileNameSizes(
            NtfsResidentAllocatedSize(NewSize),
            NewSize);
        if (!NT_SUCCESS(Status))
            goto RestoreResident;
    }

    if (AttributeOwner == this)
    {
        Status = PrepareAutomaticTimestamps(
            TimestampFields,
            NULL);
        if (!NT_SUCCESS(Status))
            goto RestoreResident;
    }

    Status = DiskVolume->MFT->WriteFileRecordToMFT(
        AttributeOwner);
    if (NT_SUCCESS(Status))
    {
        NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
        if (AttributeOwner != this && UnnamedData)
            Status = SynchronizeExtensionDataSizes();
        if (NT_SUCCESS(Status) && AttributeOwner != this)
        {
            Status = UpdateAutomaticTimestamps(
                TimestampFields);
        }
        if (!NT_SUCCESS(Status))
            return Status;
        return STATUS_SUCCESS;
    }

RestoreResident:
    RtlCopyMemory(AttributeOwner->Data,
                  RecordBackup,
                  AttributeOwner->RecordBufferSize);
    AttributeOwner->Header =
        reinterpret_cast<PFileRecordHeader>(
            AttributeOwner->Data);
    AttributeOwner->ClearDataRunCache();
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    return Status;
}

NTSTATUS FileRecord::SetFileValidDataLength(_In_ AttributeType AttrType, _In_opt_ PWSTR StreamName, _In_ ULONGLONG NewValidDataLength)
{
    PAttribute TargetAttribute;
    PFileRecord AttributeOwner;
    PUCHAR RecordBackup;
    NTSTATUS Status;

    if (!DiskVolume)
        return STATUS_INVALID_DEVICE_STATE;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (AttrType != TypeData)
        return STATUS_INVALID_PARAMETER;

    TargetAttribute = GetAttribute(AttrType, StreamName);
    if (!TargetAttribute)
        return STATUS_NOT_FOUND;
    AttributeOwner = GetAttributeOwner(TargetAttribute);
    if (!AttributeOwner)
        return STATUS_FILE_CORRUPT_ERROR;
    if (!TargetAttribute->IsNonResident)
    {
        return NewValidDataLength == TargetAttribute->Resident.DataLength
            ? STATUS_SUCCESS
            : STATUS_INVALID_PARAMETER;
    }
    if (TargetAttribute->Flags != 0 || NewValidDataLength > TargetAttribute->NonResident.DataSize)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (NewValidDataLength < TargetAttribute->NonResident.InitalizedDataSize)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (NewValidDataLength == TargetAttribute->NonResident.InitalizedDataSize)
    {
        return STATUS_SUCCESS;
    }

    RecordBackup = NtfsAcquireRecordScratch(DiskVolume, AttributeOwner->RecordBufferSize);
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup, AttributeOwner->Data, AttributeOwner->RecordBufferSize);

    TargetAttribute->NonResident.InitalizedDataSize = NewValidDataLength;
    Status = DiskVolume->MFT->WriteFileRecordToMFT(AttributeOwner);
    if (!NT_SUCCESS(Status))
    {
        RtlCopyMemory(AttributeOwner->Data, RecordBackup, AttributeOwner->RecordBufferSize);
        AttributeOwner->Header = reinterpret_cast<PFileRecordHeader>(AttributeOwner->Data);
        AttributeOwner->ClearDataRunCache();
    }

    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    return Status;
}

static
ULONGLONG
NtfsRoundUp64(_In_ ULONGLONG Size, _In_ ULONGLONG Unit)
{
    ASSERT(Unit != 0 && Size <= ~(ULONGLONG)0 - (Unit - 1));
    return (Size + Unit - 1) / Unit * Unit;
}

NTSTATUS
FileRecord::SetFileAllocationSize(
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ ULONGLONG NewAllocationSize)
{
    PAttribute StandardAttribute;
    PAttribute TargetAttribute;
    PFileRecord AttributeOwner;
    PStandardInformationEx Standard;
    ULONG ResidentDataLength;
    ULONGLONG RecordSize;
    BOOLEAN Unnamed;
    NTSTATUS Status;

    if (!DiskVolume)
        return STATUS_INVALID_DEVICE_STATE;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (AttrType != TypeData)
        return STATUS_INVALID_PARAMETER;
    if (NewAllocationSize > ~(ULONGLONG)0 - BytesPerCluster(DiskVolume))
        return STATUS_DISK_FULL;

    if (!StreamName || StreamName[0] == 0)
    {
        BOOLEAN Materialized;

        Status = MaterializeWofCompressedData(
            &Materialized);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    TargetAttribute = GetAttribute(AttrType, StreamName);
    if (!TargetAttribute)
        return STATUS_NOT_FOUND;
    AttributeOwner = GetAttributeOwner(TargetAttribute);
    if (!AttributeOwner)
        return STATUS_FILE_CORRUPT_ERROR;
    if (!TargetAttribute->IsNonResident)
    {
        /* data in the file record counts in units of the record and stays there */
        RecordSize = NtfsRoundUp64(NewAllocationSize, sizeof(ULONGLONG));
        if (RecordSize < TargetAttribute->Resident.DataLength)
            return SetFileDataSize(AttrType, StreamName, RecordSize);
        if (NewAllocationSize <= TargetAttribute->Resident.DataLength)
            return STATUS_SUCCESS;
    }
    NewAllocationSize = NtfsRoundUp64(NewAllocationSize, BytesPerCluster(DiskVolume));
    if (TargetAttribute->AttributeType == TypeData &&
        TargetAttribute->Flags == ATTR_COMPRESSED)
    {
        ULONGLONG DataSize = TargetAttribute->IsNonResident
            ? TargetAttribute->NonResident.DataSize
            : TargetAttribute->Resident.DataLength;

        return NewAllocationSize < DataSize
            ? SetFileDataSize(AttrType, StreamName, NewAllocationSize)
            : ReserveCompressedData(StreamName, NewAllocationSize);
    }
    if (TargetAttribute->AttributeType != TypeData ||
        (TargetAttribute->Flags & ~ATTR_SPARSE) != 0)
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    Unnamed = TargetAttribute->NameLength == 0;
    if (TargetAttribute->IsNonResident)
    {
        ULONGLONG NewDataSize =
            TargetAttribute->NonResident.DataSize <
                NewAllocationSize
            ? TargetAttribute->NonResident.DataSize
            : NewAllocationSize;

        Status = GetStandardInformationForUpdate(
            &StandardAttribute,
            &Standard);
        if (!NT_SUCCESS(Status))
            return Status;
        UNREFERENCED_PARAMETER(StandardAttribute);
        if ((Standard->FilePermissions & FILE_PERM_SPARSE) ||
            (TargetAttribute->Flags & ATTR_SPARSE))
        {
            if (NewAllocationSize < TargetAttribute->NonResident.DataSize)
                return SetFileDataSize(AttrType, StreamName, NewAllocationSize);
            return STATUS_SUCCESS;
        }

        ULONGLONG OldDataSize =
            TargetAttribute->NonResident.DataSize;
        ULONGLONG OldAllocatedSize =
            TargetAttribute->NonResident.AllocatedSize;

        Status = AttributeOwner->
            ResizeNonResidentStream(
                TargetAttribute,
                NewDataSize,
                NewAllocationSize);
        if (AttributeOwner != this)
            ClearDataRunCache();
        if (NT_SUCCESS(Status) &&
            AttributeOwner != this &&
            (NewDataSize != OldDataSize ||
             (TargetAttribute->IsNonResident
                 ? TargetAttribute->
                       NonResident.AllocatedSize
                 : 0) != OldAllocatedSize))
        {
            if (Unnamed)
                Status = SynchronizeExtensionDataSizes();
            if (NT_SUCCESS(Status))
            {
                Status = UpdateAutomaticTimestamps(
                    AutomaticTimestampFieldsForAttribute(
                        TypeData,
                        NewDataSize != OldDataSize));
            }
        }
        return Status;
    }

    Status = AttributeOwner->
        ValidateResidentAttributeForUpdate(
            TargetAttribute,
            &ResidentDataLength);
    if (!NT_SUCCESS(Status))
        return Status;
    if (NewAllocationSize < ResidentDataLength)
    {
        return SetFileDataSize(AttrType,
                               StreamName,
                               NewAllocationSize);
    }
    if (NewAllocationSize == 0 || IsSparseFile())
        return STATUS_SUCCESS;

    Status = AttributeOwner->PromoteResidentData(
        TargetAttribute,
        NULL,
        0,
        0,
        ResidentDataLength,
        NewAllocationSize);
    if (NT_SUCCESS(Status) &&
        AttributeOwner != this &&
        Unnamed)
    {
        Status = SynchronizeExtensionDataSizes();
    }
    if (NT_SUCCESS(Status) &&
        AttributeOwner != this)
    {
        Status = UpdateAutomaticTimestamps(
            AutomaticTimestampFieldsForAttribute(
                TypeData,
                FALSE));
    }
    return Status;
}

NTSTATUS
FileRecord::SetSparse(_In_ AttributeType AttrType,
                      _In_opt_ PWSTR StreamName,
                      _In_ BOOLEAN SetSparse)
{
    PAttribute StandardAttribute;
    PAttribute TargetAttribute;
    PFileRecord AttributeOwner;
    PStandardInformationEx Standard;
    PDataRun ExistingRuns = NULL;
    PDataRun AllocatedRuns = NULL;
    PDataRun CombinedRuns = NULL;
    PDataRun CombinedTail = NULL;
    PDataRun AllocatedCursor = NULL;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PUCHAR RecordBackup = NULL;
    ULONGLONG ClusterSize = 0;
    ULONGLONG LogicalClusters = 0;
    ULONGLONG PhysicalClusters = 0;
    ULONGLONG SparseClusters = 0;
    ULONGLONG LogicalCluster = 0;
    ULONGLONG AllocatedOffset = 0;
    ULONG MaxRuns;
    ULONG FileNameFields;
    ULONG StorageFlags;
    BOOLEAN AttributeSparse;
    BOOLEAN ContainsSparse = FALSE;
    BOOLEAN Committed = FALSE;
    BOOLEAN Unnamed;
    NTSTATUS Status;

    if (!DiskVolume || AttrType != TypeData)
        return STATUS_INVALID_PARAMETER;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (!Header ||
        (Header->Flags & FR_IS_DIRECTORY) ||
        RecordNumber <=
            NTFS_LAST_RESERVED_FILE_RECORD)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!StreamName || StreamName[0] == 0)
    {
        BOOLEAN Materialized;

        Status = MaterializeWofCompressedData(
            &Materialized);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    TargetAttribute = GetAttribute(AttrType,
                                   StreamName);
    if (!TargetAttribute)
        return STATUS_NOT_FOUND;
    AttributeOwner =
        GetAttributeOwner(TargetAttribute);
    if (!AttributeOwner ||
        TargetAttribute->AttributeType != TypeData ||
        (AttributeOwner != this &&
         TargetAttribute->NameLength == 0) ||
        (TargetAttribute->Flags & ~ATTR_SPARSE) != 0)
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    Unnamed = TargetAttribute->NameLength == 0;
    AttributeSparse =
        !!(TargetAttribute->Flags & ATTR_SPARSE);

    if (TargetAttribute->IsNonResident)
    {
        if (TargetAttribute->NonResident.FirstVCN != 0 ||
            TargetAttribute->
                NonResident.InitalizedDataSize >
                TargetAttribute->NonResident.DataSize ||
            TargetAttribute->NonResident.DataSize >
                TargetAttribute->
                    NonResident.AllocatedSize ||
            (AttributeSparse &&
             (TargetAttribute->
                  NonResident.CompressionUnitSize != 4 ||
              TargetAttribute->Length < 0x48 ||
              TargetAttribute->
                  NonResident.DataRunsOffset < 0x48)) ||
            (!AttributeSparse &&
             TargetAttribute->
                 NonResident.CompressionUnitSize != 0))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
    }
    else
    {
        Status = AttributeOwner->
            ValidateResidentAttributeForUpdate(
            TargetAttribute,
            NULL);
        if (!NT_SUCCESS(Status))
            return Status;
        if (AttributeSparse)
            return STATUS_FILE_CORRUPT_ERROR;
    }

    Status = GetStandardInformationForUpdate(
        &StandardAttribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    UNREFERENCED_PARAMETER(StandardAttribute);
    if (AttributeSparse &&
        !(Standard->FilePermissions &
          FILE_PERM_SPARSE))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    /*
     * Marking sparse is deliberately metadata-only: Windows does not punch
     * existing allocation until FSCTL_SET_ZERO_DATA is issued.
     */
    if (SetSparse)
    {
        RecordBackup =
            new(PagedPool, TAG_FILE_RECORD)
                UCHAR[RecordBufferSize];
        if (!RecordBackup)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(RecordBackup,
                      Data,
                      RecordBufferSize);

        Standard->FilePermissions |=
            FILE_PERM_SPARSE;
        Status = SynchronizeFileNameInformation(
            NTFS_FILE_NAME_UPDATE_STORAGE_FLAGS,
            0,
            0,
            0,
            0,
            Standard->FilePermissions &
                (FILE_PERM_SPARSE |
                 FILE_PERM_COMPRESSED));
        if (!NT_SUCCESS(Status))
            goto Restore;

        Status = PrepareAutomaticTimestamps(
            NTFS_BASIC_INFO_CHANGE_TIME,
            NULL);
        if (!NT_SUCCESS(Status))
            goto Restore;
        Status = DiskVolume->MFT->
            WriteFileRecordToMFT(this);
        if (NT_SUCCESS(Status))
            Committed = TRUE;
        goto Restore;
    }
    if (AttributeOwner != this)
        return STATUS_NOT_IMPLEMENTED;

    if (TargetAttribute->IsNonResident &&
        AttributeSparse)
    {
        ClusterSize = BytesPerCluster(DiskVolume);
        if (ClusterSize == 0 ||
            TargetAttribute->
                NonResident.AllocatedSize == 0 ||
            TargetAttribute->
                NonResident.AllocatedSize %
                ClusterSize != 0)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        LogicalClusters =
            TargetAttribute->
                NonResident.AllocatedSize /
            ClusterSize;
        ExistingRuns = FindNonResidentData(
            TargetAttribute);
        if (!ExistingRuns)
            return STATUS_FILE_CORRUPT_ERROR;

        for (PDataRun Run = ExistingRuns;
             Run;
             Run = Run->NextRun)
        {
            if (Run->Length == 0 ||
                LogicalCluster >
                    ~(ULONGLONG)0 - Run->Length)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            LogicalCluster += Run->Length;
            if (Run->IsSparse)
            {
                if (SparseClusters >
                    ~(ULONGLONG)0 - Run->Length)
                {
                    Status = STATUS_FILE_TOO_LARGE;
                    goto Done;
                }
                SparseClusters += Run->Length;
            }
            else
            {
                if (Run->LCN >
                        ~(ULONGLONG)0 - Run->Length ||
                    PhysicalClusters >
                        ~(ULONGLONG)0 - Run->Length)
                {
                    Status = STATUS_FILE_CORRUPT_ERROR;
                    goto Done;
                }
                PhysicalClusters += Run->Length;
            }
        }
        if (LogicalCluster != LogicalClusters ||
            PhysicalClusters >
                ~(ULONGLONG)0 / ClusterSize ||
            PhysicalClusters * ClusterSize !=
                TargetAttribute->
                    NonResident.CompressedDataSize)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        if (SparseClusters > MAXULONG)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }

        if (SparseClusters != 0)
        {
            MaxRuns = (ULONG)SparseClusters;
            Status = DiskVolume->AllocateClusters(
                0,
                (ULONG)SparseClusters,
                MaxRuns,
                &AllocatedRuns);
            if (!NT_SUCCESS(Status))
                goto Done;
            Status = ZeroRunBytes(
                DiskVolume,
                AllocatedRuns,
                0,
                SparseClusters * ClusterSize);
            if (!NT_SUCCESS(Status))
                goto Done;
        }

        AllocatedCursor = AllocatedRuns;
        LogicalCluster = 0;
        for (PDataRun Run = ExistingRuns;
             Run;
             Run = Run->NextRun)
        {
            Status = AppendSparseWriteSegment(
                Run,
                LogicalCluster,
                0,
                LogicalClusters,
                &AllocatedCursor,
                &AllocatedOffset,
                &CombinedRuns,
                &CombinedTail);
            if (!NT_SUCCESS(Status))
                goto Done;
            LogicalCluster += Run->Length;
        }
        if (AllocatedCursor || AllocatedOffset != 0)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
    }

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);

    if (TargetAttribute->IsNonResident &&
        AttributeSparse)
    {
        Status = ReplaceNonResidentMappingPairs(
            &TargetAttribute,
            CombinedRuns,
            TargetAttribute->
                NonResident.AllocatedSize,
            TargetAttribute->
                NonResident.DataSize,
            TargetAttribute->
                NonResident.InitalizedDataSize,
            &MappingUpdate);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }

    Status = RecordContainsSparseData(
        Data,
        Header,
        RecordBufferSize,
        &ContainsSparse);
    if (!NT_SUCCESS(Status))
        goto Restore;

    Status = GetStandardInformationForUpdate(
        &StandardAttribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        goto Restore;
    if (ContainsSparse)
        Standard->FilePermissions |=
            FILE_PERM_SPARSE;
    else
        Standard->FilePermissions &=
            ~FILE_PERM_SPARSE;

    FileNameFields =
        NTFS_FILE_NAME_UPDATE_STORAGE_FLAGS;
    if (Unnamed &&
        TargetAttribute->IsNonResident)
    {
        FileNameFields |=
            NTFS_FILE_NAME_UPDATE_SIZES;
    }
    StorageFlags =
        Standard->FilePermissions &
        (FILE_PERM_SPARSE |
         FILE_PERM_COMPRESSED);
    Status = SynchronizeFileNameInformation(
        FileNameFields,
        TargetAttribute->IsNonResident
            ? TargetAttribute->
                NonResident.AllocatedSize
            : 0,
        TargetAttribute->IsNonResident
            ? TargetAttribute->
                NonResident.DataSize
            : TargetAttribute->
                Resident.DataLength,
        0,
        0,
        StorageFlags);
    if (!NT_SUCCESS(Status))
        goto Restore;

    Status = PrepareAutomaticTimestamps(
        NTFS_BASIC_INFO_CHANGE_TIME,
        NULL);
    if (!NT_SUCCESS(Status))
        goto Restore;
    Status = MappingUpdate
        ? CommitNonResidentMappingUpdate(
            &MappingUpdate)
        : DiskVolume->MFT->
            WriteFileRecordToMFT(this);
    if (NT_SUCCESS(Status))
        Committed = TRUE;

Restore:
    if (!Committed && RecordBackup)
    {
        AbortNonResidentMappingUpdate(
            &MappingUpdate);
        RtlCopyMemory(Data,
                      RecordBackup,
                      RecordBufferSize);
        Header =
            reinterpret_cast<PFileRecordHeader>(
                Data);
        ClearDataRunCache();
    }

Done:
    if (!Committed && AllocatedRuns)
        (void)DiskVolume->ReleaseClusters(
            AllocatedRuns);
    FreeDataRun(CombinedRuns);
    FreeDataRun(AllocatedRuns);
    FreeDataRun(ExistingRuns);
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    return Status;
}

NTSTATUS
FileRecord::SetZeroData(
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ ULONGLONG FileOffset,
    _In_ ULONGLONG BeyondFinalZero)
{
    PAttribute StandardAttribute;
    PAttribute TargetAttribute;
    PStandardInformationEx Standard;
    PDataRun ExistingRuns = NULL;
    PDataRun ResultRuns = NULL;
    PDataRun ResultTail = NULL;
    PDataRun ReleasedRuns = NULL;
    PDataRun ReleasedTail = NULL;
    PDataRun EffectiveRuns;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PUCHAR RecordBackup = NULL;
    ULONGLONG ClusterSize;
    ULONGLONG UnitBytes;
    ULONGLONG LogicalClusters;
    ULONGLONG LogicalCluster = 0;
    ULONGLONG PhysicalClusters = 0;
    ULONGLONG ResultPhysicalClusters = 0;
    ULONGLONG DataSize;
    ULONGLONG InitializedSize;
    ULONGLONG NewInitializedSize;
    ULONGLONG EffectiveEnd;
    ULONGLONG ZeroStart;
    ULONGLONG HoleStartCluster = 0;
    ULONGLONG HoleEndCluster = 0;
    ULONGLONG PhysicalBytes;
    ULONG ResidentLength;
    ULONG FileNameFields;
    ULONG StorageFlags;
    BOOLEAN AttributeSparse;
    BOOLEAN StreamSparse;
    BOOLEAN MappingChanged = FALSE;
    BOOLEAN Committed = FALSE;
    BOOLEAN Unnamed;
    NTSTATUS Status;

    if (!DiskVolume || AttrType != TypeData ||
        FileOffset > BeyondFinalZero)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (!Header ||
        (Header->Flags & FR_IS_DIRECTORY) ||
        RecordNumber <=
            NTFS_LAST_RESERVED_FILE_RECORD)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!StreamName || StreamName[0] == 0)
    {
        BOOLEAN Materialized;

        Status = MaterializeWofCompressedData(
            &Materialized);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    TargetAttribute = GetAttribute(AttrType,
                                   StreamName);
    if (!TargetAttribute)
        return STATUS_NOT_FOUND;
    if (GetAttributeOwner(TargetAttribute) != this ||
        TargetAttribute->AttributeType != TypeData ||
        (TargetAttribute->Flags & ~ATTR_SPARSE) != 0)
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    Unnamed = TargetAttribute->NameLength == 0;
    AttributeSparse =
        !!(TargetAttribute->Flags & ATTR_SPARSE);

    Status = GetStandardInformationForUpdate(
        &StandardAttribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    UNREFERENCED_PARAMETER(StandardAttribute);
    StreamSparse =
        !!(AttributeSparse ||
           (Standard->FilePermissions &
            FILE_PERM_SPARSE));
    if (AttributeSparse &&
        !(Standard->FilePermissions &
          FILE_PERM_SPARSE))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    if (FileOffset == BeyondFinalZero)
        return STATUS_SUCCESS;

    if (!TargetAttribute->IsNonResident)
    {
        Status = ValidateResidentAttributeForUpdate(
            TargetAttribute,
            &ResidentLength);
        if (!NT_SUCCESS(Status))
            return Status;
        if (FileOffset >= ResidentLength)
            return STATUS_SUCCESS;
        EffectiveEnd = BeyondFinalZero <
                ResidentLength
            ? BeyondFinalZero
            : ResidentLength;

        RecordBackup =
            new(PagedPool, TAG_FILE_RECORD)
                UCHAR[RecordBufferSize];
        if (!RecordBackup)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(RecordBackup,
                      Data,
                      RecordBufferSize);
        RtlZeroMemory(
            GetResidentDataPointer(TargetAttribute) +
                (ULONG)FileOffset,
            (ULONG)(EffectiveEnd - FileOffset));

        Status = PrepareAutomaticTimestamps(
            NTFS_BASIC_INFO_LAST_WRITE_TIME |
            NTFS_BASIC_INFO_CHANGE_TIME |
            NTFS_BASIC_INFO_FILE_ATTRIBUTES,
            NULL);
        if (NT_SUCCESS(Status))
        {
            Status = DiskVolume->MFT->
                WriteFileRecordToMFT(this);
        }
        if (!NT_SUCCESS(Status))
        {
            RtlCopyMemory(Data,
                          RecordBackup,
                          RecordBufferSize);
            Header =
                reinterpret_cast<PFileRecordHeader>(
                    Data);
            ClearDataRunCache();
        }
        NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
        return Status;
    }

    if (TargetAttribute->NonResident.FirstVCN != 0 ||
        TargetAttribute->NonResident.InitalizedDataSize >
            TargetAttribute->NonResident.DataSize ||
        TargetAttribute->NonResident.DataSize >
            TargetAttribute->NonResident.AllocatedSize ||
        (AttributeSparse &&
         (TargetAttribute->
              NonResident.CompressionUnitSize != 4 ||
          TargetAttribute->Length < 0x48 ||
          TargetAttribute->
              NonResident.DataRunsOffset < 0x48)) ||
        (!AttributeSparse &&
         TargetAttribute->
             NonResident.CompressionUnitSize != 0))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0 ||
        ClusterSize >
            ~(ULONGLONG)0 / (1ULL << 4) ||
        TargetAttribute->NonResident.AllocatedSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize %
            ClusterSize != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    UnitBytes = ClusterSize * (1ULL << 4);
    LogicalClusters =
        TargetAttribute->NonResident.AllocatedSize /
        ClusterSize;
    DataSize =
        TargetAttribute->NonResident.DataSize;
    InitializedSize =
        TargetAttribute->
            NonResident.InitalizedDataSize;
    if (FileOffset >= DataSize)
        return STATUS_SUCCESS;
    EffectiveEnd = BeyondFinalZero < DataSize
        ? BeyondFinalZero
        : DataSize;
    NewInitializedSize =
        InitializedSize > EffectiveEnd
        ? InitializedSize
        : EffectiveEnd;
    ZeroStart = FileOffset;
    if (EffectiveEnd > InitializedSize &&
        InitializedSize < ZeroStart)
    {
        ZeroStart = InitializedSize;
    }

    ExistingRuns = FindNonResidentData(
        TargetAttribute);
    if (!ExistingRuns)
        return STATUS_FILE_CORRUPT_ERROR;

    for (PDataRun Run = ExistingRuns;
         Run;
         Run = Run->NextRun)
    {
        if (Run->Length == 0 ||
            LogicalCluster >
                ~(ULONGLONG)0 - Run->Length)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        LogicalCluster += Run->Length;
        if (!Run->IsSparse)
        {
            if (Run->LCN >
                    ~(ULONGLONG)0 - Run->Length ||
                PhysicalClusters >
                    ~(ULONGLONG)0 - Run->Length)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            PhysicalClusters += Run->Length;
        }
        else if (!AttributeSparse)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
    }
    if (LogicalCluster != LogicalClusters ||
        PhysicalClusters >
            ~(ULONGLONG)0 / ClusterSize ||
        (AttributeSparse &&
         PhysicalClusters * ClusterSize !=
             TargetAttribute->
                 NonResident.CompressedDataSize) ||
        (!AttributeSparse &&
         PhysicalClusters != LogicalClusters))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    /*
     * NTFS sparse streams use a 2^4-cluster sparse unit. Fully covered units
     * become holes; partial leading/trailing units retain allocation and are
     * physically zeroed. A request reaching EOF may release its short final
     * unit because bytes beyond EOF are not part of the stream.
     */
    if (StreamSparse)
    {
        ULONGLONG Remainder =
            FileOffset % UnitBytes;
        ULONGLONG HoleStartBytes =
            FileOffset;

        if (Remainder != 0)
        {
            ULONGLONG Advance =
                UnitBytes - Remainder;
            if (HoleStartBytes >
                ~(ULONGLONG)0 - Advance)
            {
                Status = STATUS_FILE_TOO_LARGE;
                goto Done;
            }
            HoleStartBytes += Advance;
        }
        HoleStartCluster =
            HoleStartBytes / ClusterSize;
        HoleEndCluster =
            BeyondFinalZero >= DataSize
            ? LogicalClusters
            : (BeyondFinalZero / UnitBytes) *
                (1ULL << 4);
        if (HoleStartCluster > LogicalClusters)
            HoleStartCluster = LogicalClusters;
        if (HoleEndCluster > LogicalClusters)
            HoleEndCluster = LogicalClusters;
        if (HoleEndCluster < HoleStartCluster)
            HoleEndCluster = HoleStartCluster;
    }

    if (HoleStartCluster < HoleEndCluster)
    {
        LogicalCluster = 0;
        for (PDataRun Run = ExistingRuns;
             Run;
             Run = Run->NextRun)
        {
            Status = AppendSparseHoleSegment(
                Run,
                LogicalCluster,
                HoleStartCluster,
                HoleEndCluster,
                &ResultRuns,
                &ResultTail,
                &ReleasedRuns,
                &ReleasedTail);
            if (!NT_SUCCESS(Status))
                goto Done;
            LogicalCluster += Run->Length;
        }
        MappingChanged = ReleasedRuns != NULL;
    }

    EffectiveRuns = MappingChanged
        ? ResultRuns
        : ExistingRuns;
    for (PDataRun Run = EffectiveRuns;
         Run;
         Run = Run->NextRun)
    {
        if (!Run->IsSparse)
        {
            if (ResultPhysicalClusters >
                ~(ULONGLONG)0 - Run->Length)
            {
                Status = STATUS_FILE_TOO_LARGE;
                goto Done;
            }
            ResultPhysicalClusters += Run->Length;
        }
    }
    if (ResultPhysicalClusters >
        ~(ULONGLONG)0 / ClusterSize)
    {
        Status = STATUS_FILE_TOO_LARGE;
        goto Done;
    }
    PhysicalBytes =
        ResultPhysicalClusters * ClusterSize;

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);

    Status = ZeroLogicalAllocatedBytes(
        DiskVolume,
        EffectiveRuns,
        ZeroStart,
        EffectiveEnd - ZeroStart);
    if (!NT_SUCCESS(Status))
        goto Restore;

    if (MappingChanged)
    {
        Status = ReplaceNonResidentMappingPairs(
            &TargetAttribute,
            ResultRuns,
            TargetAttribute->
                NonResident.AllocatedSize,
            DataSize,
            NewInitializedSize,
            &MappingUpdate);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }
    else
    {
        TargetAttribute->
            NonResident.InitalizedDataSize =
            NewInitializedSize;
    }

    Status = GetStandardInformationForUpdate(
        &StandardAttribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        goto Restore;
    StorageFlags =
        Standard->FilePermissions &
        (FILE_PERM_SPARSE |
         FILE_PERM_COMPRESSED);
    FileNameFields =
        NTFS_FILE_NAME_UPDATE_STORAGE_FLAGS;
    if (Unnamed)
    {
        FileNameFields |=
            NTFS_FILE_NAME_UPDATE_SIZES;
    }
    Status = SynchronizeFileNameInformation(
        FileNameFields,
        PhysicalBytes,
        DataSize,
        0,
        0,
        StorageFlags);
    if (!NT_SUCCESS(Status))
        goto Restore;

    Status = PrepareAutomaticTimestamps(
        NTFS_BASIC_INFO_LAST_WRITE_TIME |
        NTFS_BASIC_INFO_CHANGE_TIME |
        NTFS_BASIC_INFO_FILE_ATTRIBUTES,
        NULL);
    if (!NT_SUCCESS(Status))
        goto Restore;
    Status = MappingUpdate
        ? CommitNonResidentMappingUpdate(
            &MappingUpdate)
        : DiskVolume->MFT->
            WriteFileRecordToMFT(this);
    if (!NT_SUCCESS(Status))
        goto Restore;

    Committed = TRUE;
    if (ReleasedRuns)
    {
        Status = DiskVolume->ReleaseClusters(
            ReleasedRuns);
    }
    goto Done;

Restore:
    if (!Committed)
    {
        AbortNonResidentMappingUpdate(
            &MappingUpdate);
        RtlCopyMemory(Data,
                      RecordBackup,
                      RecordBufferSize);
        Header =
            reinterpret_cast<PFileRecordHeader>(
                Data);
        ClearDataRunCache();
    }

Done:
    FreeDataRun(ReleasedRuns);
    FreeDataRun(ResultRuns);
    FreeDataRun(ExistingRuns);
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    return Status;
}

NTSTATUS
FileRecord::QueryAllocatedRanges(
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ ULONGLONG FileOffset,
    _In_ ULONGLONG Length,
    _Out_opt_ PNtfsAllocatedRange Ranges,
    _Inout_ PULONG RangeCount)
{
    PAttribute StandardAttribute;
    PAttribute TargetAttribute;
    PStandardInformationEx Standard;
    PDataRun Runs = NULL;
    ULONGLONG ClusterSize;
    ULONGLONG QueryEnd;
    ULONGLONG LogicalCluster = 0;
    ULONGLONG LogicalClusters;
    ULONGLONG PhysicalClusters = 0;
    ULONGLONG ActiveStart = 0;
    ULONGLONG ActiveEnd = 0;
    ULONG Capacity;
    ULONG Written = 0;
    ULONG ResidentLength;
    BOOLEAN Active = FALSE;
    BOOLEAN StreamSparse;
    NTSTATUS Status;

    if (!RangeCount || !DiskVolume ||
        AttrType != TypeData ||
        FileOffset > ~(ULONGLONG)0 - Length)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Capacity = *RangeCount;
    *RangeCount = 0;
    if (Capacity != 0 && !Ranges)
        return STATUS_INVALID_PARAMETER;
    if (!Header || (Header->Flags & FR_IS_DIRECTORY))
        return STATUS_INVALID_PARAMETER;
    QueryEnd = FileOffset + Length;

    TargetAttribute = GetAttribute(AttrType,
                                   StreamName);
    if (!TargetAttribute)
        return STATUS_NOT_FOUND;
    if (TargetAttribute->AttributeType != TypeData ||
        (TargetAttribute->Flags &
         ~(ATTR_SPARSE)) != 0)
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    if (Length == 0)
        return STATUS_SUCCESS;

    Status = GetStandardInformationForUpdate(
        &StandardAttribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    UNREFERENCED_PARAMETER(StandardAttribute);
    StreamSparse =
        !!((TargetAttribute->Flags & ATTR_SPARSE) ||
           (Standard->FilePermissions &
            FILE_PERM_SPARSE));
    if ((TargetAttribute->Flags & ATTR_SPARSE) &&
        !(Standard->FilePermissions &
          FILE_PERM_SPARSE))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    /*
     * MS-FSA requires a non-sparse stream to echo the complete requested
     * range, even if it extends past EOF.
     */
    if (!StreamSparse)
    {
        Status = StoreAllocatedRange(Ranges,
                                     Capacity,
                                     &Written,
                                     FileOffset,
                                     QueryEnd);
        *RangeCount = Written;
        return Status;
    }

    if (!TargetAttribute->IsNonResident)
    {
        Status = ValidateResidentAttributeForUpdate(
            TargetAttribute,
            &ResidentLength);
        if (!NT_SUCCESS(Status))
            return Status;
        if (FileOffset >= ResidentLength)
            return STATUS_SUCCESS;

        Status = StoreAllocatedRange(
            Ranges,
            Capacity,
            &Written,
            FileOffset,
            QueryEnd < ResidentLength
                ? QueryEnd
                : ResidentLength);
        *RangeCount = Written;
        return Status;
    }

    if (TargetAttribute->NonResident.FirstVCN != 0 ||
        TargetAttribute->NonResident.InitalizedDataSize >
            TargetAttribute->NonResident.DataSize ||
        TargetAttribute->NonResident.DataSize >
            TargetAttribute->NonResident.AllocatedSize ||
        ((TargetAttribute->Flags & ATTR_SPARSE) &&
         (TargetAttribute->
              NonResident.CompressionUnitSize != 4 ||
          TargetAttribute->Length < 0x48 ||
          TargetAttribute->
              NonResident.DataRunsOffset < 0x48)) ||
        (!(TargetAttribute->Flags & ATTR_SPARSE) &&
         TargetAttribute->
             NonResident.CompressionUnitSize != 0))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize %
            ClusterSize != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    LogicalClusters =
        TargetAttribute->NonResident.AllocatedSize /
        ClusterSize;
    Runs = FindNonResidentData(TargetAttribute);
    if (!Runs)
        return STATUS_FILE_CORRUPT_ERROR;

    Status = STATUS_SUCCESS;
    for (PDataRun Run = Runs; Run; Run = Run->NextRun)
    {
        ULONGLONG RunEnd;

        if (Run->Length == 0 ||
            LogicalCluster >
                ~(ULONGLONG)0 - Run->Length)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        RunEnd = LogicalCluster + Run->Length;
        if (RunEnd > LogicalClusters)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }

        if (!Run->IsSparse)
        {
            if (Run->LCN >
                    ~(ULONGLONG)0 - Run->Length ||
                PhysicalClusters >
                    ~(ULONGLONG)0 - Run->Length)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            PhysicalClusters += Run->Length;
            if (!Active)
            {
                ActiveStart = LogicalCluster;
                Active = TRUE;
            }
            ActiveEnd = RunEnd;
        }
        else if (Active)
        {
            ULONGLONG Start = ActiveStart * ClusterSize;
            ULONGLONG End = ActiveEnd * ClusterSize;

            Start = Start > FileOffset
                ? Start
                : FileOffset;
            End = End < QueryEnd ? End : QueryEnd;
            if (Start < End)
            {
                Status = StoreAllocatedRange(
                    Ranges,
                    Capacity,
                    &Written,
                    Start,
                    End);
                if (!NT_SUCCESS(Status))
                    goto Done;
            }
            Active = FALSE;
        }
        LogicalCluster = RunEnd;
    }

    if (LogicalCluster != LogicalClusters ||
        PhysicalClusters >
            ~(ULONGLONG)0 / ClusterSize ||
        ((TargetAttribute->Flags & ATTR_SPARSE) &&
         PhysicalClusters * ClusterSize !=
             TargetAttribute->
                 NonResident.CompressedDataSize) ||
        (!(TargetAttribute->Flags & ATTR_SPARSE) &&
         PhysicalClusters != LogicalClusters))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    if (Active)
    {
        ULONGLONG Start = ActiveStart * ClusterSize;
        ULONGLONG End = ActiveEnd * ClusterSize;

        Start = Start > FileOffset
            ? Start
            : FileOffset;
        End = End < QueryEnd ? End : QueryEnd;
        if (Start < End)
        {
            Status = StoreAllocatedRange(
                Ranges,
                Capacity,
                &Written,
                Start,
                End);
        }
    }

Done:
    *RangeCount = Written;
    FreeDataRun(Runs);
    return Status;
}

NTSTATUS
NtfsWriteReservedRuns(_In_ NtfsVolume *Volume, _In_ PDataRun Runs,
                      _In_opt_ PUCHAR Prefix, _In_ ULONG PrefixLength, _In_ ULONGLONG Offset,
                      _In_reads_bytes_(Length) PUCHAR Buffer, _In_ ULONG Length, _In_ NTFS_WRITE_VOLUME_ROUTINE *Write)
{
    PVolume Disk = reinterpret_cast<PVolume>(Volume);
    ASSERT(Runs && Write && Length);
    ASSERT(PrefixLength <= Offset);
    NTSTATUS Status = WriteRunBytes(Disk, Runs, 0, Prefix, PrefixLength, Write);
    if (NT_SUCCESS(Status))
        Status = ZeroRunBytes(Disk, Runs, PrefixLength, Offset - PrefixLength, Write);
    if (NT_SUCCESS(Status))
        Status = WriteRunBytes(Disk, Runs, Offset, Buffer, Length, Write);
    return Status;
}

NTSTATUS
NtfsFileRecordWriteResident(_In_ NtfsFileRecord *File, _In_ PUCHAR Buffer, _In_ ULONG Length, _In_ ULONGLONG Offset,
                            _In_ NTFS_TRANSFER_RESIDENT_WRITE *Transfer, _In_ void *Context, _Out_ PBOOLEAN Handled)
{
    return reinterpret_cast<PFileRecord>(File)->WriteResident(Buffer, Length, Offset, Transfer, Context, Handled);
}

NTSTATUS
FileRecord::WriteResident(_In_ PUCHAR Buffer, _In_ ULONG Length, _In_ ULONGLONG Offset,
                          _In_ NTFS_TRANSFER_RESIDENT_WRITE *Transfer, _In_ void *Context, _Out_ PBOOLEAN Handled)
{
    *Handled = FALSE;
    ASSERT(Length && Buffer && Transfer);
    if (Offset > ((~(ULONGLONG)0) >> 1) - Length || Offset + Length <= RecordBufferSize ||
        (Header->Flags & FR_IS_DIRECTORY) || Header->BaseFileRecord != 0)
        return STATUS_SUCCESS;
    PAttribute Attribute = FindAttributeInRecord(TypeData, NULL, NULL);
    if (!Attribute || Attribute->Flags || Attribute->IsNonResident || GetAttribute(TypeReparsePoint, NULL) ||
        WriteLeavesSparseGap(Attribute, Offset))
        return STATUS_SUCCESS;
    *Handled = TRUE;
    NTSTATUS Status = PromoteResidentData(Attribute, Buffer, Length, Offset, Offset + Length, Offset + Length, Transfer, Context);
    if (Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_RETRY)
    {
        *Handled = FALSE;
        return STATUS_SUCCESS;
    }
    return Status;
}

NTSTATUS
FileRecord::PromoteResidentData(
    _In_ PAttribute TargetAttribute,
    _In_opt_ PUCHAR Buffer,
    _In_ ULONG Length,
    _In_ ULONGLONG Offset,
    _In_ ULONGLONG NewDataSize,
    _In_ ULONGLONG RequestedAllocationSize,
    _In_opt_ NTFS_TRANSFER_RESIDENT_WRITE *Transfer, _In_opt_ void *Context,
    _Out_opt_ PDataRun *IndexRuns,
    _In_ ULONGLONG GapClusters)
{
    PDataRun AllocatedRuns = NULL;
    PDataRun GapRuns = NULL;
    PDataRun MappedRuns;
    PAttribute ResidentAttribute;
    ULONGLONG GapBytes;
    PUCHAR InitialData = NULL;
    ULONG InitialLength;
    BOOLEAN WholePrefix;
    PUCHAR RecordBackup = NULL;
    ULONGLONG ClusterSize;
    ULONGLONG AllocatedSize;
    ULONGLONG EndOffset;
    ULONGLONG NewInitializedSize;
    ULONGLONG AllocationTarget;
    ULONGLONG RequiredClusters;
    ULONG ClusterCount;
    ULONG MaxRuns;
    ULONG OldDataLength;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PFileRecord SpillOwner = NULL;
    PUCHAR OwnerBackup = NULL;
    PWSTR StreamNameCopy = NULL;
    BOOLEAN NameSizesAttempted = FALSE;
    BOOLEAN WriteAttempted = FALSE;
    NTSTATUS RecoveryStatus = STATUS_SUCCESS;
    NTSTATUS Status;

    if (IndexRuns)
        *IndexRuns = NULL;
    if (!TargetAttribute ||
        (!Buffer && Length != 0) ||
        Offset > ~(ULONGLONG)0 - Length)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = ValidateResidentAttributeForUpdate(
        TargetAttribute,
        &OldDataLength);
    if (!NT_SUCCESS(Status))
        return Status;
    if (IndexRuns && TargetAttribute->AttributeType != TypeIndexAllocation)
        return STATUS_INVALID_PARAMETER;
    if ((TargetAttribute->AttributeType != TypeData &&
         TargetAttribute->AttributeType != TypeEA &&
         TargetAttribute->AttributeType !=
            TypeReparsePoint &&
         TargetAttribute->AttributeType !=
            TypeBitmap &&
         TargetAttribute->AttributeType !=
            TypeIndexAllocation &&
         TargetAttribute->AttributeType !=
            TypeAttributeList) ||
        (TargetAttribute->Flags != 0 &&
         (TargetAttribute->Flags != ATTR_COMPRESSED ||
          TargetAttribute->AttributeType != TypeData)))
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    if (TargetAttribute->Flags == ATTR_COMPRESSED)
    {
        return PromoteResidentCompressedData(TargetAttribute,
                                             Buffer,
                                             Length,
                                             Offset,
                                             NewDataSize);
    }

    EndOffset = Offset + Length;
    if (NewDataSize < OldDataLength ||
        NewDataSize < EndOffset)
    {
        return STATUS_INVALID_PARAMETER;
    }
    NewInitializedSize = Length != 0
        ? (EndOffset > OldDataLength
            ? EndOffset
            : OldDataLength)
        : OldDataLength;
    AllocationTarget =
        RequestedAllocationSize > NewDataSize
        ? RequestedAllocationSize
        : NewDataSize;
    if (AllocationTarget == 0)
        return STATUS_INVALID_PARAMETER;
    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0)
        return STATUS_FILE_CORRUPT_ERROR;
    if (AllocationTarget >
        ~(ULONGLONG)0 - (ClusterSize - 1))
    {
        return STATUS_FILE_TOO_LARGE;
    }
    RequiredClusters =
        (AllocationTarget + ClusterSize - 1) /
        ClusterSize;
    if (RequiredClusters == 0 ||
        RequiredClusters > MAXULONG)
    {
        return STATUS_FILE_TOO_LARGE;
    }
    ClusterCount = (ULONG)RequiredClusters;
    AllocatedSize =
        (ULONGLONG)ClusterCount * ClusterSize;
    MaxRuns = ClusterCount;
    ASSERT(GapClusters == 0 || (!Transfer && !IndexRuns && TargetAttribute->AttributeType == TypeData));
    if (GapClusters > (~(ULONGLONG)0 - AllocatedSize) / ClusterSize)
        return STATUS_FILE_TOO_LARGE;
    GapBytes = GapClusters * ClusterSize;

    InitialLength = (ULONG)min(ClusterSize, (ULONGLONG)NTFS_METADATA_BLOCK_SIZE);
    WholePrefix = NewInitializedSize != 0 && NewInitializedSize <= InitialLength;
    if (!WholePrefix)
        InitialLength = OldDataLength;
    if (Transfer)
    {
        ASSERT(NewDataSize == EndOffset && OldDataLength < EndOffset);
        InitialLength = (ULONG)min(Offset, (ULONGLONG)OldDataLength);
    }
    if (InitialLength)
    {
        InitialData = new(PagedPool, TAG_NTFS) UCHAR[InitialLength];
        if (!InitialData)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(InitialData, reinterpret_cast<PUCHAR>(TargetAttribute) + TargetAttribute->Resident.DataOffset, min(InitialLength, OldDataLength));
        if (!Transfer && WholePrefix)
        {
            ASSERT(InitialLength <= AllocatedSize);
            ASSERT(OldDataLength <= InitialLength);
            RtlZeroMemory(InitialData + OldDataLength, InitialLength - OldDataLength);
            if (Length)
                RtlCopyMemory(InitialData + (ULONG)Offset, Buffer, Length);
        }
    }

    RecordBackup =
        NtfsAcquireRecordScratch(DiskVolume,
                                 RecordBufferSize);
    if (!RecordBackup)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    Status = DiskVolume->AllocateClusters(0,
                                          ClusterCount,
                                          MaxRuns,
                                          &AllocatedRuns);
    if (!NT_SUCCESS(Status))
        goto Done;

    if (Transfer)
    {
        Status = Transfer(Context, AllocatedRuns, InitialData, InitialLength);
        if (!NT_SUCCESS(Status))
            goto ReleaseAllocation;
        TargetAttribute = FindAttributeInRecord(TypeData, NULL, NULL);
        ULONG CurrentLength;
        if (!TargetAttribute || TargetAttribute->Flags || TargetAttribute->IsNonResident || GetAttribute(TypeReparsePoint, NULL))
        {
            Status = STATUS_RETRY;
            goto ReleaseAllocation;
        }
        Status = ValidateResidentAttributeForUpdate(TargetAttribute, &CurrentLength);
        if (!NT_SUCCESS(Status))
            goto ReleaseAllocation;
        if (CurrentLength != OldDataLength ||
            (InitialLength && RtlCompareMemory(reinterpret_cast<PUCHAR>(TargetAttribute) + TargetAttribute->Resident.DataOffset,
                                               InitialData, InitialLength) != InitialLength))
        {
            Status = STATUS_RETRY;
            goto ReleaseAllocation;
        }
    }

    RtlCopyMemory(RecordBackup, Data, RecordBufferSize);
    MappedRuns = AllocatedRuns;
    ResidentAttribute = TargetAttribute;
    if (GapClusters != 0)
    {
        Status = InsertSparseGap(AllocatedRuns, (OldDataLength + ClusterSize - 1) / ClusterSize, GapClusters, &GapRuns);
        if (!NT_SUCCESS(Status))
            goto ReleaseAllocation;
        MappedRuns = GapRuns;
        Status = ReplaceNonResidentMappingPairs(&TargetAttribute, MappedRuns, GapBytes + AllocatedSize,
                                                GapBytes + NewDataSize, GapBytes + NewInitializedSize, &MappingUpdate,
                                                NULL, NULL, &RecoveryStatus);
    }
    else
    {
        Status = ConvertResidentToNonResident(
            TargetAttribute,
            AllocatedRuns,
            AllocatedSize,
            NewDataSize,
            NewInitializedSize);
    }
    if (Status == STATUS_BUFFER_TOO_SMALL &&
        NT_SUCCESS(RecoveryStatus) &&
        TargetAttribute->AttributeType == TypeData)
    {
        AttributeType SpillType;
        PFileRecord ListBase;
        ULONG SpillNameLength;
        PAttribute ListAttribute;
        BOOLEAN ListCreated = FALSE;

        RtlCopyMemory(Data, RecordBackup, RecordBufferSize);
        Header = reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
        TargetAttribute = ResidentAttribute;

        SpillType = (AttributeType)TargetAttribute->AttributeType;
        SpillNameLength = TargetAttribute->NameLength;
        if (SpillNameLength != 0)
        {
            StreamNameCopy =
                new(PagedPool, TAG_NTFS)
                    WCHAR[SpillNameLength + 1];
            if (!StreamNameCopy)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Rollback;
            }
            RtlCopyMemory(
                StreamNameCopy,
                reinterpret_cast<PUCHAR>(TargetAttribute) +
                    TargetAttribute->NameOffset,
                SpillNameLength * sizeof(WCHAR));
            StreamNameCopy[SpillNameLength] = 0;
        }

        ListBase = Header->BaseFileRecord != 0 && BaseRecordOwner
            ? BaseRecordOwner
            : this;
        ListAttribute = ListBase->GetAttribute(TypeAttributeList, NULL);
        SpillOwner = this;
        if (!ListAttribute || !ListAttribute->IsNonResident)
        {
            Status = EnsureAttributeListForMappingGrowth(
                SpillType,
                StreamNameCopy,
                &TargetAttribute,
                &SpillOwner,
                &ListCreated);
            if (NT_SUCCESS(Status) && !ListCreated)
                Status = STATUS_BUFFER_TOO_SMALL;
            if (!NT_SUCCESS(Status))
                goto ReleaseAllocation;

            /* The published list layout is the best rollback point now. */
            RtlCopyMemory(RecordBackup, Data, RecordBufferSize);
        }

        if (SpillOwner != this)
        {
            OwnerBackup =
                new(PagedPool, TAG_FILE_RECORD)
                    UCHAR[SpillOwner->RecordBufferSize];
            if (!OwnerBackup)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Rollback;
            }
            RtlCopyMemory(OwnerBackup,
                          SpillOwner->Data,
                          SpillOwner->RecordBufferSize);
        }

        Status = SpillOwner->
            ReplaceNonResidentMappingPairs(
                &TargetAttribute,
                MappedRuns,
                GapBytes + AllocatedSize,
                GapBytes + NewDataSize,
                GapBytes + NewInitializedSize,
                &MappingUpdate,
                NULL, NULL, &RecoveryStatus);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }
    else if (!NT_SUCCESS(Status))
    {
        goto Rollback;
    }

    if (!Transfer && InitialLength != 0)
    {
        Status = WriteRunBytes(DiskVolume,
                               AllocatedRuns,
                               0,
                               InitialData,
                               InitialLength);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }
    if (!Transfer && !WholePrefix && Length != 0 &&
        Offset > OldDataLength)
    {
        Status = ZeroRunBytes(
            DiskVolume,
            AllocatedRuns,
            OldDataLength,
            Offset - OldDataLength);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }
    if (!Transfer && !WholePrefix && Length != 0)
    {
        Status = WriteRunBytes(DiskVolume,
                               AllocatedRuns,
                               Offset,
                               Buffer,
                               Length);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }

    if (TargetAttribute->AttributeType == TypeData &&
        TargetAttribute->NameLength == 0)
    {
        NameSizesAttempted = TRUE;
        Status = SynchronizeFileNameSizes(AllocatedSize,
                                          GapBytes + NewDataSize);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }

    Status = PrepareAutomaticTimestamps(
        AutomaticTimestampFieldsForAttribute(
            (AttributeType)
                TargetAttribute->AttributeType,
            Length != 0 ||
            NewDataSize != OldDataLength),
        NULL);
    if (!NT_SUCCESS(Status))
        goto Rollback;

    if (IndexRuns)
    {
        /* The caller has more to change in this record and writes it once. */
        ASSERT(!MappingUpdate && !SpillOwner);
        goto Done;
    }
    WriteAttempted = TRUE;
    if (MappingUpdate)
    {
        Status = CommitNonResidentMappingUpdate(&MappingUpdate);
    }
    else
    {
        if (SpillOwner && SpillOwner != this)
        {
            Status = DiskVolume->MFT->
                WriteFileRecordToMFT(SpillOwner);
            if (!NT_SUCCESS(Status))
                goto Rollback;
        }
        Status = DiskVolume->MFT->WriteFileRecordToMFT(this);
    }
    if (NT_SUCCESS(Status))
        goto Done;

Rollback:
    if (MappingUpdate)
        AbortNonResidentMappingUpdate(&MappingUpdate, &RecoveryStatus);
    if (OwnerBackup && SpillOwner && SpillOwner != this)
    {
        RtlCopyMemory(SpillOwner->Data,
                      OwnerBackup,
                      SpillOwner->RecordBufferSize);
        SpillOwner->Header =
            reinterpret_cast<PFileRecordHeader>(SpillOwner->Data);
        SpillOwner->ClearDataRunCache();
        if (WriteAttempted)
        {
            NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(SpillOwner);
            if (!NT_SUCCESS(RestoreStatus))
                RecoveryStatus = RestoreStatus;
        }
    }
    RtlCopyMemory(Data, RecordBackup, RecordBufferSize);
    Header = reinterpret_cast<PFileRecordHeader>(Data);
    ClearDataRunCache();
    if (NameSizesAttempted)
    {
        NTSTATUS RestoreStatus = SynchronizeFileNameSizes(NtfsResidentAllocatedSize(OldDataLength), OldDataLength);
        if (!NT_SUCCESS(RestoreStatus))
            Status = RestoreStatus;
    }
    if (WriteAttempted)
    {
        NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(this);
        if (!NT_SUCCESS(RestoreStatus))
        {
            RecoveryStatus = RestoreStatus;
        }
    }
ReleaseAllocation:
    if (!NT_SUCCESS(RecoveryStatus))
        Status = RecoveryStatus;
    else
    {
        NTSTATUS ReleaseStatus = DiskVolume->ReleaseClusters(AllocatedRuns);
        if (!NT_SUCCESS(ReleaseStatus))
            Status = ReleaseStatus;
    }

Done:
    delete[] StreamNameCopy;
    delete[] OwnerBackup;
    if (IndexRuns && NT_SUCCESS(Status))
    {
        ASSERT(AllocatedRuns != NULL);
        *IndexRuns = AllocatedRuns;
        AllocatedRuns = NULL;
    }
    FreeDataRun(GapRuns);
    FreeDataRun(AllocatedRuns);
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    delete[] InitialData;
    return Status;
}

NTSTATUS
FileRecord::SynchronizeExtensionDataSizes()
{
    PAttribute DataAttribute;
    NTSTATUS Status;

    ASSERT(Header->BaseFileRecord == 0);
    DataAttribute = GetAttribute(TypeData, NULL);
    if (!DataAttribute)
        return STATUS_FILE_CORRUPT_ERROR;
    ASSERT(DataAttribute->NameLength == 0);
    ASSERT(GetAttributeOwner(DataAttribute) != this);

    Status = DataAttribute->IsNonResident
        ? SynchronizeFileNameSizes(
              (DataAttribute->Flags & ATTR_SPARSE) ? DataAttribute->NonResident.CompressedDataSize :
                                                     DataAttribute->NonResident.AllocatedSize,
              DataAttribute->NonResident.DataSize)
        : SynchronizeFileNameSizes(
              NtfsResidentAllocatedSize(DataAttribute->Resident.DataLength),
              DataAttribute->Resident.DataLength);
    if (!NT_SUCCESS(Status))
        return Status;
    return DiskVolume->MFT->WriteFileRecordToMFT(this);
}

NTSTATUS
FileRecord::ResizeSparseData(
    _In_ PAttribute TargetAttribute,
    _In_ ULONGLONG NewDataSize)
{
    PAttribute StandardAttribute;
    PFileRecord AttributeOwner;
    PFileRecord ReplacementOwner = NULL;
    PStandardInformationEx Standard;
    PDataRun ExistingRuns = NULL;
    PDataRun ExpandedRuns = NULL;
    PDataRun ExpandedTail = NULL;
    PDataRun RetainedRuns = NULL;
    PDataRun ReleasedRuns = NULL;
    PDataRun CollapseRuns = NULL;
    PDataRun CollapseTail = NULL;
    PDataRun ResultRuns = NULL;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PUCHAR RecordBackup = NULL;
    PUCHAR OwnerRecordBackup = NULL;
    ULONGLONG ClusterSize;
    ULONGLONG LogicalClusters = 0;
    ULONGLONG PhysicalClusters = 0;
    ULONGLONG ResultPhysicalClusters = 0;
    ULONGLONG OldLogicalClusters;
    ULONGLONG RequiredClusters;
    ULONGLONG NewAllocatedSize;
    ULONGLONG NewInitializedSize;
    ULONGLONG PhysicalBytes = 0;
    ULONGLONG OldDataSize;
    UINT32 FileNameFields;
    BOOLEAN AttributeSparse;
    BOOLEAN HasSparseRun = FALSE;
    BOOLEAN Unnamed;
    BOOLEAN Committed = FALSE;
    BOOLEAN OwnerWriteAttempted = FALSE;
    NTSTATUS Status;

    AttributeOwner =
        GetAttributeOwner(TargetAttribute);
    if (!TargetAttribute ||
        !TargetAttribute->IsNonResident ||
        !AttributeOwner ||
        (AttributeOwner != this &&
         TargetAttribute->AttributeType != TypeData))
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    Status = AttributeOwner->
        ValidateAttributeForUpdate(
        TargetAttribute,
        TRUE,
        NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    AttributeSparse =
        !!(TargetAttribute->Flags & ATTR_SPARSE);
    Unnamed =
        TargetAttribute->AttributeType == TypeData &&
        TargetAttribute->NameLength == 0;
    if (TargetAttribute->AttributeType != TypeData ||
        (TargetAttribute->Flags & ~ATTR_SPARSE) != 0 ||
        TargetAttribute->NonResident.FirstVCN != 0 ||
        (AttributeSparse &&
         (TargetAttribute->
              NonResident.CompressionUnitSize != 4 ||
          TargetAttribute->Length < 0x48 ||
          TargetAttribute->
              NonResident.DataRunsOffset < 0x48)) ||
        (!AttributeSparse &&
         TargetAttribute->
             NonResident.CompressionUnitSize != 0) ||
        TargetAttribute->NonResident.InitalizedDataSize >
            TargetAttribute->NonResident.DataSize ||
        TargetAttribute->NonResident.DataSize >
            TargetAttribute->NonResident.AllocatedSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize %
            ClusterSize != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    if (NewDataSize >
        ~(ULONGLONG)0 - (ClusterSize - 1))
    {
        return STATUS_FILE_TOO_LARGE;
    }

    Status = GetStandardInformationForUpdate(
        &StandardAttribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    UNREFERENCED_PARAMETER(StandardAttribute);
    if (!(Standard->FilePermissions &
          FILE_PERM_SPARSE))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    ExistingRuns = FindNonResidentData(
        TargetAttribute);
    if (!ExistingRuns)
        return STATUS_FILE_CORRUPT_ERROR;

    OldLogicalClusters =
        TargetAttribute->NonResident.AllocatedSize /
        ClusterSize;
    for (PDataRun Run = ExistingRuns;
         Run;
         Run = Run->NextRun)
    {
        if (Run->Length == 0 ||
            LogicalClusters >
                ~(ULONGLONG)0 - Run->Length)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        LogicalClusters += Run->Length;
        if (Run->IsSparse)
        {
            HasSparseRun = TRUE;
        }
        else
        {
            if (Run->LCN >
                    ~(ULONGLONG)0 - Run->Length ||
                PhysicalClusters >
                    ~(ULONGLONG)0 - Run->Length)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            PhysicalClusters += Run->Length;
        }
    }
    if (LogicalClusters != OldLogicalClusters ||
        (HasSparseRun && !AttributeSparse) ||
        (!AttributeSparse &&
         PhysicalClusters != OldLogicalClusters) ||
        PhysicalClusters >
            ~(ULONGLONG)0 / ClusterSize ||
        (AttributeSparse &&
         PhysicalClusters * ClusterSize !=
             TargetAttribute->
                 NonResident.CompressedDataSize))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    RequiredClusters = NewDataSize == 0
        ? 0
        : (NewDataSize + ClusterSize - 1) /
            ClusterSize;
    NewAllocatedSize =
        RequiredClusters * ClusterSize;
    OldDataSize =
        TargetAttribute->NonResident.DataSize;
    NewInitializedSize =
        TargetAttribute->
            NonResident.InitalizedDataSize <
                NewDataSize
        ? TargetAttribute->
              NonResident.InitalizedDataSize
        : NewDataSize;

    if (NewDataSize == OldDataSize &&
        RequiredClusters == OldLogicalClusters)
    {
        Status = STATUS_SUCCESS;
        goto Done;
    }

    if (RequiredClusters > OldLogicalClusters)
    {
        for (PDataRun Run = ExistingRuns;
             Run;
             Run = Run->NextRun)
        {
            Status = AppendLogicalRun(
                &ExpandedRuns,
                &ExpandedTail,
                Run->IsSparse,
                Run->LCN,
                Run->Length);
            if (!NT_SUCCESS(Status))
                goto Done;
        }
        Status = AppendLogicalRun(
            &ExpandedRuns,
            &ExpandedTail,
            TRUE,
            0,
            RequiredClusters -
                OldLogicalClusters);
        if (!NT_SUCCESS(Status))
            goto Done;
        ResultRuns = ExpandedRuns;
    }
    else if (RequiredClusters < OldLogicalClusters)
    {
        Status = SplitRunList(
            ExistingRuns,
            RequiredClusters,
            &RetainedRuns,
            &ReleasedRuns);
        if (!NT_SUCCESS(Status))
            goto Done;
        ResultRuns = RetainedRuns;
    }
    else
    {
        ResultRuns = ExistingRuns;
    }

    if (RequiredClusters != 0)
    {
        for (PDataRun Run = ResultRuns;
             Run;
             Run = Run->NextRun)
        {
            if (!Run->IsSparse)
            {
                if (ResultPhysicalClusters >
                    ~(ULONGLONG)0 - Run->Length)
                {
                    Status = STATUS_FILE_TOO_LARGE;
                    goto Done;
                }
                ResultPhysicalClusters +=
                    Run->Length;
            }
        }
        if (ResultPhysicalClusters >
            ~(ULONGLONG)0 / ClusterSize)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }
        PhysicalBytes =
            ResultPhysicalClusters * ClusterSize;
    }

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);
    if (AttributeOwner != this)
    {
        OwnerRecordBackup =
            new(PagedPool, TAG_FILE_RECORD)
                UCHAR[AttributeOwner->
                    RecordBufferSize];
        if (!OwnerRecordBackup)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }
        RtlCopyMemory(
            OwnerRecordBackup,
            AttributeOwner->Data,
            AttributeOwner->RecordBufferSize);
    }

    if (RequiredClusters == 0)
    {
        if (TargetAttribute->
                NonResident.LastVCN + 1 <
            OldLogicalClusters)
        {
            Status = SplitRunList(
                ExistingRuns,
                1,
                &CollapseRuns,
                &CollapseTail);
            if (!NT_SUCCESS(Status))
                goto Restore;
            Status = ReplaceNonResidentMappingPairs(
                &TargetAttribute,
                CollapseRuns,
                ClusterSize,
                0,
                0,
                &MappingUpdate,
                &ReplacementOwner);
            if (!NT_SUCCESS(Status))
                goto Restore;
        }
        Status = (ReplacementOwner
                      ? ReplacementOwner
                      : AttributeOwner)->
            ConvertNonResidentToResidentEmpty(
            TargetAttribute);
        if (!NT_SUCCESS(Status))
            goto Restore;

        if (Unnamed)
        {
            Standard->FilePermissions &=
                ~FILE_PERM_SPARSE;
        }
    }
    else
    {
        Status = ReplaceNonResidentMappingPairs(
            &TargetAttribute,
            ResultRuns,
            NewAllocatedSize,
            NewDataSize,
            NewInitializedSize,
            &MappingUpdate);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }

    if (Unnamed)
    {
        FileNameFields =
            NTFS_FILE_NAME_UPDATE_SIZES;
        if (RequiredClusters == 0)
        {
            FileNameFields |=
                NTFS_FILE_NAME_UPDATE_STORAGE_FLAGS;
        }
        Status = SynchronizeFileNameInformation(
            FileNameFields,
            PhysicalBytes,
            NewDataSize,
            0,
            0,
            0);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }

    Status = PrepareAutomaticTimestamps(
        AutomaticTimestampFieldsForAttribute(
            TypeData,
            NewDataSize != OldDataSize),
        NULL);
    if (!NT_SUCCESS(Status))
        goto Restore;

    if (MappingUpdate)
    {
        Status = CommitNonResidentMappingUpdate(
            &MappingUpdate);
    }
    else
    {
        if (AttributeOwner != this)
        {
            OwnerWriteAttempted = TRUE;
            Status = DiskVolume->MFT->
                WriteFileRecordToMFT(
                    AttributeOwner);
        }
        else
        {
            Status = STATUS_SUCCESS;
        }
        if (NT_SUCCESS(Status))
        {
            Status = DiskVolume->MFT->
                WriteFileRecordToMFT(this);
        }
    }
    if (!NT_SUCCESS(Status))
        goto Restore;

    ClearDataRunCache();
    AttributeOwner->ClearDataRunCache();
    Committed = TRUE;
    if (ReleasedRuns)
    {
        Status = DiskVolume->ReleaseClusters(
            ReleasedRuns);
    }
    goto Done;

Restore:
    if (!Committed)
    {
        AbortNonResidentMappingUpdate(
            &MappingUpdate);
        if (OwnerRecordBackup)
        {
            RtlCopyMemory(
                AttributeOwner->Data,
                OwnerRecordBackup,
                AttributeOwner->RecordBufferSize);
            AttributeOwner->Header =
                reinterpret_cast<PFileRecordHeader>(
                    AttributeOwner->Data);
            AttributeOwner->ClearDataRunCache();
            if (OwnerWriteAttempted)
            {
                (void)DiskVolume->MFT->
                    WriteFileRecordToMFT(
                        AttributeOwner);
            }
        }
        RtlCopyMemory(Data,
                      RecordBackup,
                      RecordBufferSize);
        Header =
            reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
    }

Done:
    FreeDataRun(CollapseTail);
    FreeDataRun(CollapseRuns);
    FreeDataRun(ReleasedRuns);
    FreeDataRun(RetainedRuns);
    FreeDataRun(ExpandedRuns);
    FreeDataRun(ExistingRuns);
    delete[] OwnerRecordBackup;
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    return Status;
}

NTSTATUS
FileRecord::ResizeNonResidentStream(
    _In_ PAttribute TargetAttribute,
    _In_ ULONGLONG NewDataSize,
    _In_ ULONGLONG RequestedAllocationSize)
{
    PDataRun ExistingRuns;
    PDataRun AddedRuns = NULL;
    PDataRun CombinedRuns = NULL;
    PDataRun RetainedRuns = NULL;
    PDataRun ReleasedRuns = NULL;
    PDataRun CollapseRuns = NULL;
    PDataRun CollapseTail = NULL;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PFileRecord ReplacementOwner = NULL;
    PFileRecord SpillOwner = NULL;
    PUCHAR OwnerBackup = NULL;
    PUCHAR RecordBackup = NULL;
    ULONGLONG ClusterSize;
    ULONGLONG AllocationTarget;
    ULONGLONG ExistingRunBytes;
    ULONGLONG ExistingClusters;
    ULONGLONG RequiredClusters;
    ULONGLONG NewAllocatedSize;
    ULONGLONG NewInitializedSize;
    ULONGLONG OldDataSize;
    ULONGLONG PreferredLCN;
    BOOLEAN NameSizesAttempted = FALSE;
    BOOLEAN DirectWriteAttempted = FALSE;
    NTSTATUS RecoveryStatus = STATUS_SUCCESS;
    ULONG ChangedClusters;
    ULONG MaxRuns;
    NTSTATUS Status;

    Status = ValidateAttributeForUpdate(TargetAttribute,
                                        TRUE,
                                        NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if ((TargetAttribute->AttributeType != TypeData &&
         TargetAttribute->AttributeType != TypeEA) ||
        TargetAttribute->Flags != 0 ||
        TargetAttribute->NonResident.FirstVCN != 0 ||
        TargetAttribute->NonResident.InitalizedDataSize >
            TargetAttribute->NonResident.DataSize ||
        TargetAttribute->NonResident.DataSize >
            TargetAttribute->NonResident.AllocatedSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize %
            ClusterSize != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    AllocationTarget =
        RequestedAllocationSize > NewDataSize
        ? RequestedAllocationSize
        : NewDataSize;
    if (AllocationTarget >
        ~(ULONGLONG)0 - (ClusterSize - 1))
    {
        return STATUS_FILE_TOO_LARGE;
    }

    ExistingRuns = GetCachedDataRuns(TargetAttribute);
    if (!ExistingRuns)
        return STATUS_FILE_CORRUPT_ERROR;
    Status = GetRunBytes(DiskVolume,
                         ExistingRuns,
                         &ExistingRunBytes);
    if (!NT_SUCCESS(Status) ||
        ExistingRunBytes !=
            TargetAttribute->NonResident.AllocatedSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    ExistingClusters = ExistingRunBytes / ClusterSize;
    OldDataSize =
        TargetAttribute->NonResident.DataSize;
    RequiredClusters = AllocationTarget == 0
        ? 0
        : (AllocationTarget + ClusterSize - 1) /
            ClusterSize;
    if (RequiredClusters >
            DiskVolume->ClustersInVolume ||
        RequiredClusters > MAXULONG)
    {
        return STATUS_DISK_FULL;
    }
    NewAllocatedSize = RequiredClusters * ClusterSize;
    if (NewDataSize ==
            TargetAttribute->NonResident.DataSize &&
        NewAllocatedSize ==
            TargetAttribute->NonResident.AllocatedSize)
    {
        return STATUS_SUCCESS;
    }
    NewInitializedSize =
        TargetAttribute->NonResident.InitalizedDataSize <
            NewDataSize
        ? TargetAttribute->NonResident.InitalizedDataSize
        : NewDataSize;
    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup, Data, RecordBufferSize);

    if (RequiredClusters > ExistingClusters)
    {
        if (RequiredClusters - ExistingClusters >
            MAXULONG)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }
        ChangedClusters =
            (ULONG)(RequiredClusters -
                    ExistingClusters);
        MaxRuns = ChangedClusters;
        PreferredLCN = PreferredLCNAfterRuns(
            ExistingRuns,
            DiskVolume->ClustersInVolume);
        Status = DiskVolume->AllocateClusters(
            PreferredLCN,
            ChangedClusters,
            MaxRuns,
            &AddedRuns,
            RecordNumber == _MFT &&
                TargetAttribute->AttributeType == TypeData);
        if (!NT_SUCCESS(Status))
            goto Done;

        Status = CombineRunLists(ExistingRuns,
                                 AddedRuns,
                                 &CombinedRuns);
        if (!NT_SUCCESS(Status))
            goto Rollback;
        Status = ReplaceNonResidentMappingPairs(
            &TargetAttribute,
            CombinedRuns,
            NewAllocatedSize,
            NewDataSize,
            NewInitializedSize,
            &MappingUpdate,
            NULL, NULL, &RecoveryStatus);
        if (Status == STATUS_BUFFER_TOO_SMALL &&
            NT_SUCCESS(RecoveryStatus) && !MappingUpdate)
        {
            AttributeType SpillType =
                (AttributeType)TargetAttribute->AttributeType;
            ULONG SpillNameLength = TargetAttribute->NameLength;
            PWSTR SpillName = NULL;
            BOOLEAN ListCreated = FALSE;

            if (SpillNameLength != 0)
            {
                SpillName =
                    new(PagedPool, TAG_NTFS)
                        WCHAR[SpillNameLength + 1];
                if (!SpillName)
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                    goto Rollback;
                }
                RtlCopyMemory(
                    SpillName,
                    reinterpret_cast<PUCHAR>(TargetAttribute) +
                        TargetAttribute->NameOffset,
                    SpillNameLength * sizeof(WCHAR));
                SpillName[SpillNameLength] = 0;
            }

            SpillOwner = this;
            Status = EnsureAttributeListForMappingGrowth(
                SpillType,
                SpillName,
                &TargetAttribute,
                &SpillOwner,
                &ListCreated);
            delete[] SpillName;
            if (NT_SUCCESS(Status) && !ListCreated)
                Status = STATUS_BUFFER_TOO_SMALL;
            RtlCopyMemory(RecordBackup, Data, RecordBufferSize);
            if (!NT_SUCCESS(Status))
                goto Rollback;

            if (SpillOwner != this)
            {
                OwnerBackup =
                    new(PagedPool, TAG_FILE_RECORD)
                        UCHAR[SpillOwner->RecordBufferSize];
                if (!OwnerBackup)
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                    goto Rollback;
                }
                RtlCopyMemory(OwnerBackup,
                              SpillOwner->Data,
                              SpillOwner->RecordBufferSize);
            }

            Status = SpillOwner->
                ReplaceNonResidentMappingPairs(
                    &TargetAttribute,
                    CombinedRuns,
                    NewAllocatedSize,
                    NewDataSize,
                    NewInitializedSize,
                    &MappingUpdate,
                    NULL, NULL, &RecoveryStatus);
        }
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }
    else if (RequiredClusters < ExistingClusters)
    {
        Status = SplitRunList(ExistingRuns,
                              RequiredClusters,
                              &RetainedRuns,
                              &ReleasedRuns);
        if (!NT_SUCCESS(Status))
            goto Rollback;

        if (RequiredClusters == 0)
        {
            if (TargetAttribute->
                    NonResident.LastVCN + 1 <
                ExistingClusters)
            {
                Status = SplitRunList(
                    ExistingRuns,
                    1,
                    &CollapseRuns,
                    &CollapseTail);
                if (NT_SUCCESS(Status))
                {
                    Status =
                        ReplaceNonResidentMappingPairs(
                            &TargetAttribute,
                            CollapseRuns,
                            ClusterSize,
                            0,
                            0,
                            &MappingUpdate,
                            &ReplacementOwner);
                }
            }
            if (NT_SUCCESS(Status))
                Status =
                    (ReplacementOwner
                         ? ReplacementOwner
                         : this)->
                        ConvertNonResidentToResidentEmpty(
                            TargetAttribute);
        }
        else
        {
            Status = ReplaceNonResidentMappingPairs(
                &TargetAttribute,
                RetainedRuns,
                NewAllocatedSize,
                NewDataSize,
                NewInitializedSize,
                &MappingUpdate);
        }
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }
    else
    {
        TargetAttribute->NonResident.DataSize =
            NewDataSize;
        TargetAttribute->NonResident.InitalizedDataSize =
            NewInitializedSize;
    }

    if (TargetAttribute->AttributeType == TypeData &&
        TargetAttribute->NameLength == 0)
    {
        NameSizesAttempted = TRUE;
        Status = SynchronizeFileNameSizes(
            NewAllocatedSize,
            NewDataSize);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }

    Status = PrepareAutomaticTimestamps(
        AutomaticTimestampFieldsForAttribute(
            (AttributeType)
                TargetAttribute->AttributeType,
            NewDataSize != OldDataSize),
        NULL);
    if (!NT_SUCCESS(Status))
        goto Rollback;

    if (MappingUpdate)
    {
        Status = CommitNonResidentMappingUpdate(
            &MappingUpdate);
    }
    else
    {
        DirectWriteAttempted = TRUE;
        if (SpillOwner && SpillOwner != this)
        {
            Status = DiskVolume->MFT->
                WriteFileRecordToMFT(SpillOwner);
            if (!NT_SUCCESS(Status))
                goto Rollback;
        }
        Status = DiskVolume->MFT->WriteFileRecordToMFT(
            this);
    }
    if (!NT_SUCCESS(Status))
        goto Rollback;

    if (ReleasedRuns)
        Status = DiskVolume->ReleaseClusters(
            ReleasedRuns);
    goto Done;

Rollback:
    if (MappingUpdate)
        AbortNonResidentMappingUpdate(&MappingUpdate, &RecoveryStatus);
    if (OwnerBackup && SpillOwner && SpillOwner != this)
    {
        RtlCopyMemory(SpillOwner->Data,
                      OwnerBackup,
                      SpillOwner->RecordBufferSize);
        SpillOwner->Header =
            reinterpret_cast<PFileRecordHeader>(SpillOwner->Data);
        SpillOwner->ClearDataRunCache();
        if (DirectWriteAttempted)
        {
            NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(SpillOwner);
            if (!NT_SUCCESS(RestoreStatus))
                RecoveryStatus = RestoreStatus;
        }
    }
    RtlCopyMemory(Data, RecordBackup, RecordBufferSize);
    Header = reinterpret_cast<PFileRecordHeader>(Data);
    ClearDataRunCache();
    if (NameSizesAttempted)
    {
        NTSTATUS RestoreStatus = SynchronizeFileNameSizes(ExistingRunBytes, OldDataSize);
        if (!NT_SUCCESS(RestoreStatus))
            RecoveryStatus = RestoreStatus;
    }
    if (DirectWriteAttempted)
    {
        NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(this);
        if (!NT_SUCCESS(RestoreStatus))
            RecoveryStatus = RestoreStatus;
    }
    if (!NT_SUCCESS(RecoveryStatus))
        Status = RecoveryStatus;
    else if (AddedRuns)
    {
        NTSTATUS ReleaseStatus = DiskVolume->ReleaseClusters(AddedRuns);
        if (!NT_SUCCESS(ReleaseStatus))
            Status = ReleaseStatus;
    }

Done:
    delete[] OwnerBackup;
    FreeDataRun(CollapseTail);
    FreeDataRun(CollapseRuns);
    FreeDataRun(ReleasedRuns);
    FreeDataRun(RetainedRuns);
    FreeDataRun(CombinedRuns);
    FreeDataRun(AddedRuns);
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    return Status;
}

NTSTATUS
FileRecord::ExtendNonResidentData(
    _In_ PAttribute TargetAttribute,
    _In_ PUCHAR Buffer,
    _In_ ULONG Length,
    _In_ ULONGLONG Offset)
{
    PDataRun ExistingRuns;
    PDataRun AddedRuns = NULL;
    PDataRun CombinedRuns = NULL;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PUCHAR RecordBackup = NULL;
    ULONGLONG ExistingRunBytes;
    ULONGLONG ClusterSize;
    ULONGLONG EndOffset;
    ULONGLONG NewAllocatedSize;
    ULONGLONG NewDataSize;
    ULONGLONG NewInitializedSize;
    ULONGLONG OldInitializedSize;
    ULONGLONG PreferredLCN;
    ULONGLONG RequiredClusters;
    ULONGLONG MinimumRequiredClusters;
    ULONGLONG ExistingClusters;
    ULONGLONG GrowthClusters;
    ULONG AddedClusterCount;
    ULONG MaxRuns;
    NTSTATUS Status;

    if (!TargetAttribute ||
        !TargetAttribute->IsNonResident ||
        (!Buffer && Length != 0) ||
        Length == 0 ||
        Offset > ~(ULONGLONG)0 - Length)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = ValidateAttributeForUpdate(TargetAttribute,
                                        TRUE,
                                        NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (TargetAttribute->Flags != 0 ||
        TargetAttribute->NonResident.FirstVCN != 0 ||
        TargetAttribute->NonResident.InitalizedDataSize >
            TargetAttribute->NonResident.DataSize ||
        TargetAttribute->NonResident.DataSize >
            TargetAttribute->NonResident.AllocatedSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    OldInitializedSize =
        TargetAttribute->
            NonResident.InitalizedDataSize;

    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize %
            ClusterSize != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    EndOffset = Offset + Length;
    if (EndOffset <=
        TargetAttribute->NonResident.AllocatedSize)
    {
        return STATUS_INVALID_PARAMETER;
    }

    ExistingRuns = GetCachedDataRuns(TargetAttribute);
    if (!ExistingRuns)
        return STATUS_FILE_CORRUPT_ERROR;
    Status = GetRunBytes(DiskVolume,
                         ExistingRuns,
                         &ExistingRunBytes);
    if (!NT_SUCCESS(Status) ||
        ExistingRunBytes !=
            TargetAttribute->NonResident.AllocatedSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    ExistingClusters = ExistingRunBytes / ClusterSize;
    RequiredClusters =
        EndOffset / ClusterSize +
        (EndOffset % ClusterSize != 0);
    if (RequiredClusters <= ExistingClusters ||
        RequiredClusters - ExistingClusters > MAXULONG)
    {
        return STATUS_FILE_TOO_LARGE;
    }
    MinimumRequiredClusters = RequiredClusters;
    if (TargetAttribute->AttributeType == TypeData &&
        TargetAttribute->NameLength == 0 &&
        RecordNumber > NTFS_LAST_RESERVED_FILE_RECORD &&
        Offset == TargetAttribute->NonResident.DataSize)
    {
        GrowthClusters =
            NTFS_FILE_ALLOCATION_GROWTH / ClusterSize +
            (NTFS_FILE_ALLOCATION_GROWTH % ClusterSize != 0);
        if (GrowthClusters != 0 &&
            ExistingClusters <=
                ~(ULONGLONG)0 - GrowthClusters &&
            ExistingClusters + GrowthClusters >
                RequiredClusters &&
            ExistingClusters + GrowthClusters <=
                DiskVolume->ClustersInVolume &&
            ExistingClusters + GrowthClusters <= MAXULONG)
        {
            RequiredClusters =
                ExistingClusters + GrowthClusters;
        }
    }
    AddedClusterCount =
        (ULONG)(RequiredClusters - ExistingClusters);
    NewAllocatedSize = RequiredClusters * ClusterSize;
    NewDataSize =
        EndOffset >
            TargetAttribute->NonResident.DataSize
        ? EndOffset
        : TargetAttribute->NonResident.DataSize;
    NewInitializedSize =
        EndOffset >
            TargetAttribute->NonResident.InitalizedDataSize
        ? EndOffset
        : TargetAttribute->NonResident.InitalizedDataSize;
    PreferredLCN = PreferredLCNAfterRuns(
        ExistingRuns,
        DiskVolume->ClustersInVolume);
    MaxRuns = AddedClusterCount;

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup, Data, RecordBufferSize);

    Status = DiskVolume->AllocateClusters(
        PreferredLCN,
        AddedClusterCount,
        MaxRuns,
        &AddedRuns,
        RecordNumber == _MFT &&
            TargetAttribute->AttributeType == TypeData);
    if (Status == STATUS_DISK_FULL &&
        RequiredClusters != MinimumRequiredClusters)
    {
        RequiredClusters = MinimumRequiredClusters;
        AddedClusterCount =
            (ULONG)(RequiredClusters - ExistingClusters);
        MaxRuns = AddedClusterCount;
        NewAllocatedSize = RequiredClusters * ClusterSize;
        Status = DiskVolume->AllocateClusters(
            PreferredLCN,
            AddedClusterCount,
            MaxRuns,
            &AddedRuns,
            RecordNumber == _MFT &&
                TargetAttribute->AttributeType == TypeData);
    }
    if (!NT_SUCCESS(Status))
        goto Done;

    Status = CombineRunLists(ExistingRuns,
                             AddedRuns,
                             &CombinedRuns);
    if (!NT_SUCCESS(Status))
        goto Rollback;

    Status = ReplaceNonResidentMappingPairs(
        &TargetAttribute,
        CombinedRuns,
        NewAllocatedSize,
        NewDataSize,
        NewInitializedSize,
        &MappingUpdate);
    if (!NT_SUCCESS(Status))
        goto Rollback;

    if (Offset > OldInitializedSize)
    {
        Status = ZeroRunBytes(
            DiskVolume,
            CombinedRuns,
            OldInitializedSize,
            Offset - OldInitializedSize);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }

    Status = WriteRunBytes(DiskVolume,
                           CombinedRuns,
                           Offset,
                           Buffer,
                           Length);
    if (!NT_SUCCESS(Status))
        goto Rollback;

    if (TargetAttribute->AttributeType == TypeData &&
        TargetAttribute->NameLength == 0)
    {
        Status = SynchronizeFileNameSizes(NewAllocatedSize,
                                          NewDataSize);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }

    Status = PrepareAutomaticTimestamps(
        AutomaticTimestampFieldsForAttribute(
            (AttributeType)
                TargetAttribute->AttributeType,
            TRUE),
        NULL);
    if (!NT_SUCCESS(Status))
        goto Rollback;

    Status = MappingUpdate
        ? CommitNonResidentMappingUpdate(
            &MappingUpdate)
        : DiskVolume->MFT->
            WriteFileRecordToMFT(this);
    if (NT_SUCCESS(Status))
        goto Done;

Rollback:
    AbortNonResidentMappingUpdate(
        &MappingUpdate);
    RtlCopyMemory(Data, RecordBackup, RecordBufferSize);
    Header = reinterpret_cast<PFileRecordHeader>(Data);
    ClearDataRunCache();
    if (AddedRuns)
        (void)DiskVolume->ReleaseClusters(AddedRuns);

Done:
    FreeDataRun(CombinedRuns);
    FreeDataRun(AddedRuns);
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    return Status;
}

NTSTATUS
FileRecord::WriteSparseData(
    _In_ PAttribute TargetAttribute,
    _In_ PUCHAR Buffer,
    _In_ PULONG Length,
    _In_ ULONGLONG Offset)
{
    PAttribute StandardAttribute;
    PFileRecord AttributeOwner;
    PStandardInformationEx Standard;
    PDataRun ExistingRuns = NULL;
    PDataRun AllocatedRuns = NULL;
    PDataRun CombinedRuns = NULL;
    PDataRun CombinedTail = NULL;
    PDataRun AllocatedCursor = NULL;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PUCHAR RecordBackup = NULL;
    PUCHAR OwnerRecordBackup = NULL;
    ULONGLONG ClusterSize;
    ULONGLONG EndOffset;
    ULONGLONG WriteStartCluster;
    ULONGLONG WriteEndCluster;
    ULONGLONG OldLogicalClusters;
    ULONGLONG NewLogicalClusters;
    ULONGLONG PhysicalClusters = 0;
    ULONGLONG SparseClusters = 0;
    ULONGLONG LogicalCluster = 0;
    ULONGLONG AllocatedOffset = 0;
    ULONGLONG NewAllocatedSize;
    ULONGLONG NewDataSize;
    ULONGLONG NewInitializedSize;
    ULONGLONG OldInitializedSize;
    ULONGLONG PhysicalBytes;
    ULONG MaxRuns;
    BOOLEAN AttributeSparse;
    BOOLEAN Committed = FALSE;
    BOOLEAN OwnerWriteAttempted = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!TargetAttribute || !Length ||
        (!Buffer && *Length != 0) ||
        *Length == 0 ||
        !TargetAttribute->IsNonResident ||
        Offset > ~(ULONGLONG)0 - *Length)
    {
        return STATUS_INVALID_PARAMETER;
    }
    AttributeOwner =
        GetAttributeOwner(TargetAttribute);
    if (!AttributeOwner ||
        (AttributeOwner != this &&
         TargetAttribute->AttributeType != TypeData))
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    Status = AttributeOwner->
        ValidateAttributeForUpdate(
        TargetAttribute,
        TRUE,
        NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    AttributeSparse =
        !!(TargetAttribute->Flags & ATTR_SPARSE);
    OldInitializedSize =
        TargetAttribute->
            NonResident.InitalizedDataSize;
    if ((TargetAttribute->Flags & ~ATTR_SPARSE) != 0 ||
        TargetAttribute->NonResident.FirstVCN != 0 ||
        (AttributeSparse &&
         (TargetAttribute->
              NonResident.CompressionUnitSize != 4 ||
          TargetAttribute->Length < 0x48 ||
          TargetAttribute->
              NonResident.DataRunsOffset < 0x48)) ||
        (!AttributeSparse &&
         TargetAttribute->
             NonResident.CompressionUnitSize != 0) ||
        TargetAttribute->NonResident.InitalizedDataSize >
            TargetAttribute->NonResident.DataSize ||
        TargetAttribute->NonResident.DataSize >
            TargetAttribute->NonResident.AllocatedSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    ClusterSize = BytesPerCluster(DiskVolume);
    if (ClusterSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize %
            ClusterSize != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    EndOffset = Offset + *Length;
    if (EndOffset >
        ~(ULONGLONG)0 - (ClusterSize - 1))
    {
        return STATUS_FILE_TOO_LARGE;
    }
    WriteStartCluster = Offset / ClusterSize;
    WriteEndCluster =
        (EndOffset + ClusterSize - 1) /
        ClusterSize;
    OldLogicalClusters =
        TargetAttribute->NonResident.AllocatedSize /
        ClusterSize;
    NewLogicalClusters =
        WriteEndCluster > OldLogicalClusters
        ? WriteEndCluster
        : OldLogicalClusters;
    if (NewLogicalClusters == 0 ||
        NewLogicalClusters >
            ~(ULONGLONG)0 / ClusterSize)
    {
        return STATUS_FILE_TOO_LARGE;
    }
    NewAllocatedSize =
        NewLogicalClusters * ClusterSize;
    NewDataSize =
        EndOffset >
            TargetAttribute->NonResident.DataSize
        ? EndOffset
        : TargetAttribute->NonResident.DataSize;
    NewInitializedSize =
        EndOffset >
            TargetAttribute->
                NonResident.InitalizedDataSize
        ? EndOffset
        : TargetAttribute->
            NonResident.InitalizedDataSize;

    ExistingRuns = FindNonResidentData(
        TargetAttribute);
    if (!ExistingRuns)
        return STATUS_FILE_CORRUPT_ERROR;

    for (PDataRun Run = ExistingRuns;
         Run;
         Run = Run->NextRun)
    {
        ULONGLONG RunEnd;
        ULONGLONG IntersectionStart;
        ULONGLONG IntersectionEnd;

        if (Run->Length == 0 ||
            LogicalCluster >
                ~(ULONGLONG)0 - Run->Length)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        RunEnd = LogicalCluster + Run->Length;
        if (RunEnd > OldLogicalClusters)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }

        if (Run->IsSparse)
        {
            if (!AttributeSparse)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            IntersectionStart =
                LogicalCluster > WriteStartCluster
                ? LogicalCluster
                : WriteStartCluster;
            IntersectionEnd =
                RunEnd < WriteEndCluster
                ? RunEnd
                : WriteEndCluster;
            if (IntersectionEnd >
                IntersectionStart)
            {
                if (SparseClusters >
                    ~(ULONGLONG)0 -
                        (IntersectionEnd -
                         IntersectionStart))
                {
                    Status = STATUS_FILE_TOO_LARGE;
                    goto Done;
                }
                SparseClusters +=
                    IntersectionEnd -
                    IntersectionStart;
            }
        }
        else
        {
            if (PhysicalClusters >
                ~(ULONGLONG)0 - Run->Length)
            {
                Status = STATUS_FILE_TOO_LARGE;
                goto Done;
            }
            PhysicalClusters += Run->Length;
        }
        LogicalCluster = RunEnd;
    }
    if (LogicalCluster != OldLogicalClusters)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    if (WriteEndCluster > OldLogicalClusters)
    {
        ULONGLONG TailStart =
            WriteStartCluster > OldLogicalClusters
            ? WriteStartCluster
            : OldLogicalClusters;

        if (WriteEndCluster > TailStart)
        {
            if (SparseClusters >
                ~(ULONGLONG)0 -
                    (WriteEndCluster - TailStart))
            {
                Status = STATUS_FILE_TOO_LARGE;
                goto Done;
            }
            SparseClusters +=
                WriteEndCluster - TailStart;
        }
    }

    if (PhysicalClusters >
        ~(ULONGLONG)0 / ClusterSize)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    if ((AttributeSparse &&
         PhysicalClusters * ClusterSize !=
             TargetAttribute->
                 NonResident.CompressedDataSize) ||
        (!AttributeSparse &&
         PhysicalClusters != OldLogicalClusters))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    if (SparseClusters > MAXULONG)
    {
        Status = STATUS_FILE_TOO_LARGE;
        goto Done;
    }
    if (PhysicalClusters >
            ~(ULONGLONG)0 - SparseClusters ||
        PhysicalClusters + SparseClusters >
            ~(ULONGLONG)0 / ClusterSize)
    {
        Status = STATUS_FILE_TOO_LARGE;
        goto Done;
    }
    PhysicalBytes =
        (PhysicalClusters + SparseClusters) *
        ClusterSize;

    if (TargetAttribute->AttributeType == TypeData &&
        TargetAttribute->NameLength == 0)
    {
        Status = GetStandardInformationForUpdate(
            &StandardAttribute,
            &Standard);
        if (!NT_SUCCESS(Status))
            goto Done;
        UNREFERENCED_PARAMETER(StandardAttribute);
        if (!(Standard->FilePermissions &
              FILE_PERM_SPARSE))
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
    }

    if (SparseClusters != 0)
    {
        MaxRuns = (ULONG)SparseClusters;
        Status = DiskVolume->AllocateClusters(
            0,
            (ULONG)SparseClusters,
            MaxRuns,
            &AllocatedRuns);
        if (!NT_SUCCESS(Status))
            goto Done;

        Status = ZeroRunBytes(
            DiskVolume,
            AllocatedRuns,
            0,
            SparseClusters * ClusterSize);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    AllocatedCursor = AllocatedRuns;
    LogicalCluster = 0;
    for (PDataRun Run = ExistingRuns;
         Run;
         Run = Run->NextRun)
    {
        Status = AppendSparseWriteSegment(
            Run,
            LogicalCluster,
            WriteStartCluster,
            WriteEndCluster,
            &AllocatedCursor,
            &AllocatedOffset,
            &CombinedRuns,
            &CombinedTail);
        if (!NT_SUCCESS(Status))
            goto Done;
        LogicalCluster += Run->Length;
    }
    if (NewLogicalClusters > OldLogicalClusters)
    {
        DataRun SparseTail = {};

        SparseTail.IsSparse = TRUE;
        SparseTail.Length =
            NewLogicalClusters -
            OldLogicalClusters;
        Status = AppendSparseWriteSegment(
            &SparseTail,
            OldLogicalClusters,
            WriteStartCluster,
            WriteEndCluster,
            &AllocatedCursor,
            &AllocatedOffset,
            &CombinedRuns,
            &CombinedTail);
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    if (AllocatedCursor ||
        AllocatedOffset != 0)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);
    if (AttributeOwner != this)
    {
        OwnerRecordBackup =
            new(PagedPool, TAG_FILE_RECORD)
                UCHAR[AttributeOwner->
                    RecordBufferSize];
        if (!OwnerRecordBackup)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }
        RtlCopyMemory(
            OwnerRecordBackup,
            AttributeOwner->Data,
            AttributeOwner->RecordBufferSize);
    }

    Status = ReplaceNonResidentMappingPairs(
        &TargetAttribute,
        CombinedRuns,
        NewAllocatedSize,
        NewDataSize,
        NewInitializedSize,
        &MappingUpdate);
    if (!NT_SUCCESS(Status))
        goto Restore;

    if (Offset > OldInitializedSize)
    {
        Status = ZeroLogicalAllocatedBytes(
            DiskVolume,
            CombinedRuns,
            OldInitializedSize,
            Offset - OldInitializedSize);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }

    Status = WriteLogicalRunBytes(
        DiskVolume,
        CombinedRuns,
        Offset,
        Buffer,
        *Length);
    if (!NT_SUCCESS(Status))
        goto Restore;

    if (((TargetAttribute->Flags & ATTR_SPARSE) &&
         TargetAttribute->
             NonResident.CompressedDataSize !=
                 PhysicalBytes) ||
        (!(TargetAttribute->Flags & ATTR_SPARSE) &&
         TargetAttribute->
             NonResident.AllocatedSize !=
                 PhysicalBytes))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Restore;
    }

    if (TargetAttribute->AttributeType == TypeData &&
        TargetAttribute->NameLength == 0)
    {
        Status = SynchronizeFileNameSizes(
            PhysicalBytes,
            NewDataSize);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }

    Status = PrepareAutomaticTimestamps(
        AutomaticTimestampFieldsForAttribute(
            (AttributeType)
                TargetAttribute->AttributeType,
            TRUE),
        NULL);
    if (!NT_SUCCESS(Status))
        goto Restore;

    if (MappingUpdate)
    {
        Status = CommitNonResidentMappingUpdate(
            &MappingUpdate);
    }
    else
    {
        if (AttributeOwner != this)
        {
            OwnerWriteAttempted = TRUE;
            Status = DiskVolume->MFT->
                WriteFileRecordToMFT(
                    AttributeOwner);
        }
        else
        {
            Status = STATUS_SUCCESS;
        }
        if (NT_SUCCESS(Status))
        {
            Status = DiskVolume->MFT->
                WriteFileRecordToMFT(this);
        }
    }
    if (!NT_SUCCESS(Status))
        goto Restore;

    ClearDataRunCache();
    AttributeOwner->ClearDataRunCache();
    Committed = TRUE;
    goto Done;

Restore:
    if (!Committed)
    {
        AbortNonResidentMappingUpdate(
            &MappingUpdate);
        if (OwnerRecordBackup)
        {
            RtlCopyMemory(
                AttributeOwner->Data,
                OwnerRecordBackup,
                AttributeOwner->RecordBufferSize);
            AttributeOwner->Header =
                reinterpret_cast<PFileRecordHeader>(
                    AttributeOwner->Data);
            AttributeOwner->ClearDataRunCache();
            if (OwnerWriteAttempted)
            {
                (void)DiskVolume->MFT->
                    WriteFileRecordToMFT(
                        AttributeOwner);
            }
        }
        RtlCopyMemory(Data,
                      RecordBackup,
                      RecordBufferSize);
        Header =
            reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
    }

Done:
    if (!Committed && AllocatedRuns)
        (void)DiskVolume->ReleaseClusters(
            AllocatedRuns);
    FreeDataRun(CombinedRuns);
    FreeDataRun(AllocatedRuns);
    FreeDataRun(ExistingRuns);
    delete[] OwnerRecordBackup;
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    return Status;
}

/*
 * Write into an LZNT1-compressed stream by rebuilding the complete unit
 * grid: the current plaintext is materialized, patched, and recompressed
 * unit by unit. A unit that saves at least one cluster stores its
 * compressed form followed by a sparse tail; a unit that does not shrink
 * stores all sixteen clusters raw, which is how readers distinguish the
 * two. New clusters and their data become durable before the one-record
 * mapping swap commits, and the old clusters are released only
 * afterwards, so every intermediate state stays readable. The supported
 * shape is deliberately narrow: a base-record attribute flagged exactly
 * ATTR_COMPRESSED with a 16-cluster unit and a bounded stream size;
 * everything else keeps the previous unsupported result.
 */
#define NTFS_COMPRESSED_WRITE_UNITS 64

static NTSTATUS
AppendLogicalRange(_In_opt_ PDataRun Source,
                   _In_ ULONGLONG RangeStart,
                   _In_ ULONGLONG RangeEnd,
                   _In_opt_ PDataRun* Head,
                   _In_opt_ PDataRun* Tail,
                   _In_opt_ PDataRun* AllocatedHead,
                   _In_opt_ PDataRun* AllocatedTail,
                   _In_opt_ PULONGLONG PhysicalClusters)
{
    ULONGLONG Logical = 0;
    NTSTATUS Status;

    for (PDataRun Run = Source;
         Run && Logical < RangeEnd;
         Run = Run->NextRun)
    {
        ULONGLONG RunEnd;
        ULONGLONG Start;
        ULONGLONG End;

        if (Run->Length == 0 ||
            Logical > ~(ULONGLONG)0 - Run->Length)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        RunEnd = Logical + Run->Length;
        Start = Logical > RangeStart ? Logical : RangeStart;
        End = RunEnd < RangeEnd ? RunEnd : RangeEnd;
        if (End > Start)
        {
            if (Head)
            {
                Status = AppendLogicalRun(Head,
                                          Tail,
                                          Run->IsSparse,
                                          Run->LCN + (Start - Logical),
                                          End - Start);
                if (!NT_SUCCESS(Status))
                    return Status;
            }
            if (!Run->IsSparse)
            {
                if (AllocatedHead)
                {
                    Status = AppendLogicalRun(AllocatedHead,
                                              AllocatedTail,
                                              FALSE,
                                              Run->LCN + (Start - Logical),
                                              End - Start);
                    if (!NT_SUCCESS(Status))
                        return Status;
                }
                if (PhysicalClusters)
                    *PhysicalClusters += End - Start;
            }
        }
        Logical = RunEnd;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::WriteCompressedUnits(_Inout_ PAttribute* Attribute,
                                 _In_opt_ PUCHAR Buffer,
                                 _In_ ULONG Length,
                                 _In_ ULONGLONG Offset)
{
    PAttribute TargetAttribute = *Attribute;
    PDataRun OldPhysicalRuns = NULL;
    PDataRun OldPhysicalTail = NULL;
    PDataRun NewPhysicalRuns = NULL;
    PDataRun CompositeRuns = NULL;
    PDataRun CompositeTail = NULL;
    PDataRun ExistingRuns;
    PDataRun Cursor;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PUCHAR Plain = NULL;
    PUCHAR Stored = NULL;
    PUCHAR UnitStored = NULL;
    PUCHAR RecordBackup = NULL;
    ULONGLONG ClusterSize;
    ULONGLONG UnitBytes;
    ULONGLONG OldDataSize;
    ULONGLONG OldPhysicalSize;
    ULONGLONG NewDataSize;
    ULONGLONG EndOffset;
    ULONGLONG FirstUnit;
    ULONGLONG EndUnit;
    ULONGLONG OldUnits;
    ULONGLONG NewUnits;
    ULONGLONG KeptUnits;
    ULONGLONG ReplacedEnd;
    ULONGLONG RangeStart;
    ULONGLONG RangeDataEnd;
    ULONGLONG PhysicalClusters = 0;
    ULONGLONG CursorUsed = 0;
    ULONG RangeUnits;
    ULONG PlainBytes;
    ULONG PackedBytes = 0;
    ULONG TotalClusters = 0;
    ULONG Remaining;
    BOOLEAN Committed = FALSE;
    BOOLEAN RecordWriteAttempted = FALSE;
    BOOLEAN NameSizesUpdated = FALSE;
    NTSTATUS RecoveryStatus = STATUS_SUCCESS;
    NTSTATUS Status;

    ClusterSize = BytesPerCluster(DiskVolume);
    UnitBytes = ClusterSize << 4;
    OldDataSize = TargetAttribute->NonResident.DataSize;
    OldPhysicalSize = TargetAttribute->NonResident.CompressedDataSize;
    EndOffset = Offset + Length;
    NewDataSize = EndOffset > OldDataSize ? EndOffset : OldDataSize;

    if (TargetAttribute->NonResident.AllocatedSize % UnitBytes != 0 ||
        (Offset > ((OldDataSize + UnitBytes - 1) / UnitBytes) * UnitBytes &&
         OldDataSize % UnitBytes != 0))
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    FirstUnit = Offset / UnitBytes;
    EndUnit = (EndOffset + UnitBytes - 1) / UnitBytes;
    OldUnits = TargetAttribute->NonResident.AllocatedSize / UnitBytes;
    /* Units past the end of the data are only reserved. A write keeps the ones behind it, a new end of file keeps none,
     * and those in front of either become holes, because their clusters were never written. */
    NewUnits = EndUnit > OldUnits || Length == 0 ? EndUnit : OldUnits;
    KeptUnits = (OldDataSize + UnitBytes - 1) / UnitBytes;
    if (KeptUnits > OldUnits)
        return STATUS_FILE_CORRUPT_ERROR;
    if (KeptUnits > FirstUnit)
        KeptUnits = FirstUnit;
    ReplacedEnd = Length != 0 && EndUnit < OldUnits ? EndUnit : OldUnits;
    if (EndUnit - FirstUnit > NTFS_COMPRESSED_WRITE_UNITS + 1)
        return STATUS_INVALID_PARAMETER;
    RangeUnits = (ULONG)(EndUnit - FirstUnit);
    PlainBytes = (ULONG)(RangeUnits * UnitBytes);
    RangeStart = FirstUnit * UnitBytes;
    RangeDataEnd = RangeStart + PlainBytes < NewDataSize
        ? RangeStart + PlainBytes
        : NewDataSize;

    ExistingRuns = GetCachedDataRuns(TargetAttribute);
    if (!ExistingRuns && OldUnits != 0)
        return STATUS_FILE_CORRUPT_ERROR;

    Plain = new(PagedPool, TAG_NTFS) UCHAR[PlainBytes + 1];
    Stored = new(PagedPool, TAG_NTFS) UCHAR[PlainBytes + 1];
    UnitStored = new(PagedPool, TAG_NTFS) UCHAR[RangeUnits + 1];
    if (!Plain || !Stored || !UnitStored)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlZeroMemory(Plain, PlainBytes);

    if (OldDataSize > RangeStart)
    {
        ULONG OldBytes = (ULONG)((OldDataSize < RangeStart + PlainBytes
            ? OldDataSize
            : RangeStart + PlainBytes) - RangeStart);

        Remaining = OldBytes;
        Status = CopyData(TargetAttribute,
                          Plain,
                          &Remaining,
                          RangeStart);
        if (!NT_SUCCESS(Status) || Remaining != 0)
        {
            if (NT_SUCCESS(Status))
                Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
    }
    if (Length != 0)
        RtlCopyMemory(Plain + (Offset - RangeStart), Buffer, Length);

    for (ULONG Unit = 0; Unit < RangeUnits; Unit++)
    {
        ULONGLONG UnitStart = RangeStart + Unit * UnitBytes;
        ULONG UnitPlain = (ULONG)(RangeDataEnd - UnitStart < UnitBytes
            ? RangeDataEnd - UnitStart
            : UnitBytes);
        PUCHAR Source = Plain + Unit * UnitBytes;
        PUCHAR Target = Stored + PackedBytes;
        ULONG StoredSize = 0;
        ULONG StoredClusters;

        Status = NtfsLznt1Compress(Source,
                                   UnitPlain,
                                   Target,
                                   (ULONG)(UnitBytes - ClusterSize),
                                   &StoredSize);
        if (Status == STATUS_BUFFER_TOO_SMALL)
        {
            StoredClusters = 16;
            RtlCopyMemory(Target, Source, (ULONG)UnitBytes);
        }
        else if (!NT_SUCCESS(Status))
        {
            goto Done;
        }
        else
        {
            StoredClusters = (ULONG)
                ((StoredSize + ClusterSize - 1) / ClusterSize);
            RtlZeroMemory(Target + StoredSize,
                          (ULONG)(StoredClusters * ClusterSize -
                                  StoredSize));
        }
        UnitStored[Unit] = (UCHAR)StoredClusters;
        PackedBytes += (ULONG)(StoredClusters * ClusterSize);
        TotalClusters += StoredClusters;
    }

    if (TotalClusters != 0)
    {
        Status = DiskVolume->AllocateClusters(0,
                                              TotalClusters,
                                              RecordBufferSize / 3,
                                              &NewPhysicalRuns);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = WriteRunBytes(DiskVolume,
                               NewPhysicalRuns,
                               0,
                               Stored,
                               PackedBytes);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    Status = AppendLogicalRange(ExistingRuns,
                                0,
                                KeptUnits << 4,
                                &CompositeRuns,
                                &CompositeTail,
                                NULL,
                                NULL,
                                &PhysicalClusters);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (FirstUnit > KeptUnits)
    {
        Status = AppendLogicalRun(&CompositeRuns,
                                  &CompositeTail,
                                  TRUE,
                                  0,
                                  (FirstUnit - KeptUnits) << 4);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    Cursor = NewPhysicalRuns;
    for (ULONG Unit = 0; Unit < RangeUnits; Unit++)
    {
        ULONG Needed = UnitStored[Unit];

        while (Needed != 0)
        {
            ULONGLONG Take;

            if (!Cursor)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            Take = Cursor->Length - CursorUsed;
            if (Take > Needed)
                Take = Needed;
            Status = AppendLogicalRun(&CompositeRuns,
                                      &CompositeTail,
                                      FALSE,
                                      Cursor->LCN + CursorUsed,
                                      Take);
            if (!NT_SUCCESS(Status))
                goto Done;
            Needed -= (ULONG)Take;
            CursorUsed += Take;
            if (CursorUsed == Cursor->Length)
            {
                Cursor = Cursor->NextRun;
                CursorUsed = 0;
            }
        }
        if (UnitStored[Unit] < 16)
        {
            Status = AppendLogicalRun(&CompositeRuns,
                                      &CompositeTail,
                                      TRUE,
                                      0,
                                      16 - UnitStored[Unit]);
            if (!NT_SUCCESS(Status))
                goto Done;
        }
    }
    PhysicalClusters += TotalClusters;

    if (ReplacedEnd < OldUnits)
    {
        Status = AppendLogicalRange(ExistingRuns,
                                    ReplacedEnd << 4,
                                    OldUnits << 4,
                                    &CompositeRuns,
                                    &CompositeTail,
                                    NULL,
                                    NULL,
                                    &PhysicalClusters);
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    if (KeptUnits < ReplacedEnd)
    {
        Status = AppendLogicalRange(ExistingRuns,
                                    KeptUnits << 4,
                                    ReplacedEnd << 4,
                                    NULL,
                                    NULL,
                                    &OldPhysicalRuns,
                                    &OldPhysicalTail,
                                    NULL);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD) UCHAR[RecordBufferSize];
    if (!RecordBackup)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(RecordBackup, Data, RecordBufferSize);

    Status = ReplaceNonResidentMappingPairs(
        &TargetAttribute,
        CompositeRuns,
        NewUnits * UnitBytes,
        NewDataSize,
        NewDataSize,
        &MappingUpdate,
        NULL,
        NULL,
        &RecoveryStatus);
    if (!NT_SUCCESS(Status))
        goto Restore;
    if (TargetAttribute->NonResident.CompressedDataSize !=
        PhysicalClusters * ClusterSize)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Restore;
    }

    if (TargetAttribute->NameLength == 0)
    {
        NameSizesUpdated = TRUE;
        Status = SynchronizeFileNameSizes(PhysicalClusters * ClusterSize,
                                          NewDataSize);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }

    Status = PrepareAutomaticTimestamps(
        AutomaticTimestampFieldsForAttribute(TypeData, TRUE),
        NULL);
    if (!NT_SUCCESS(Status))
        goto Restore;

    if (MappingUpdate)
    {
        Status = CommitNonResidentMappingUpdate(&MappingUpdate);
    }
    else
    {
        RecordWriteAttempted = TRUE;
        Status = DiskVolume->MFT->WriteFileRecordToMFT(this);
    }
    if (!NT_SUCCESS(Status))
        goto Restore;

    ClearDataRunCache();
    Committed = TRUE;
    *Attribute = TargetAttribute;

    if (OldPhysicalRuns)
        Status = DiskVolume->ReleaseClusters(OldPhysicalRuns);
    goto Done;

Restore:
    if (MappingUpdate)
    {
        NTSTATUS MappingRecovery;
        AbortNonResidentMappingUpdate(&MappingUpdate, &MappingRecovery);
        if (!NT_SUCCESS(MappingRecovery))
            RecoveryStatus = MappingRecovery;
    }
    RtlCopyMemory(Data, RecordBackup, RecordBufferSize);
    Header = reinterpret_cast<PFileRecordHeader>(Data);
    ClearDataRunCache();
    if (RecordWriteAttempted)
    {
        NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(this);
        if (!NT_SUCCESS(RestoreStatus))
            RecoveryStatus = RestoreStatus;
    }
    if (NameSizesUpdated && NT_SUCCESS(RecoveryStatus))
        RecoveryStatus = SynchronizeFileNameSizes(OldPhysicalSize, OldDataSize);

Done:
    if (!NT_SUCCESS(RecoveryStatus))
        Status = RecoveryStatus;
    else if (!Committed && NewPhysicalRuns)
        (void)DiskVolume->ReleaseClusters(NewPhysicalRuns);
    FreeDataRun(OldPhysicalRuns);
    FreeDataRun(NewPhysicalRuns);
    FreeDataRun(CompositeRuns);
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    delete[] Plain;
    delete[] Stored;
    delete[] UnitStored;
    return Status;
}

NTSTATUS
FileRecord::UndoCompressedGrowth(_In_opt_ PWSTR StreamName,
                                 _In_ ULONGLONG OldDataSize,
                                 _In_ ULONGLONG OldClusters)
{
    PAttribute TargetAttribute = GetAttribute(TypeData, StreamName);
    PFileRecord AttributeOwner;

    if (!TargetAttribute || !TargetAttribute->IsNonResident ||
        TargetAttribute->Flags != ATTR_COMPRESSED)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    if (TargetAttribute->NonResident.DataSize <= OldDataSize)
        return STATUS_SUCCESS;
    AttributeOwner = GetAttributeOwner(TargetAttribute);
    if (!AttributeOwner)
        return STATUS_FILE_CORRUPT_ERROR;
    return AttributeOwner->SetCompressedUnits(&TargetAttribute,
                                              OldDataSize,
                                              OldClusters);
}

NTSTATUS
FileRecord::WriteCompressedData(_In_ PAttribute TargetAttribute,
                                _In_ PUCHAR Buffer,
                                _In_ PULONG Length,
                                _In_ ULONGLONG Offset)
{
    WCHAR StreamNameBuffer[NTFS_MAX_FILE_NAME_LENGTH + 1];
    PWSTR StreamName = NULL;
    PFileRecord AttributeOwner;
    PUCHAR Zeroes = NULL;
    PUCHAR Source;
    ULONGLONG ClusterSize;
    ULONGLONG UnitBytes;
    ULONGLONG OldDataSize;
    ULONGLONG OldClusters;
    ULONGLONG Position;
    ULONG Remaining;
    ULONG Chunk;
    ULONG Fill = 0;
    ULONG ChunkUnits = NTFS_COMPRESSED_WRITE_UNITS;
    BOOLEAN ListCreated;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!TargetAttribute || !Buffer || !Length || *Length == 0)
        return STATUS_INVALID_PARAMETER;
    ClusterSize = BytesPerCluster(DiskVolume);
    UnitBytes = ClusterSize << 4;
    if (Offset > ~(ULONGLONG)0 - *Length)
        return STATUS_FILE_TOO_LARGE;

    if (TargetAttribute->AttributeType != TypeData ||
        !TargetAttribute->IsNonResident ||
        TargetAttribute->NameLength > NTFS_MAX_FILE_NAME_LENGTH ||
        ClusterSize == 0)
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    if (TargetAttribute->NameLength != 0)
    {
        RtlCopyMemory(StreamNameBuffer,
                      reinterpret_cast<PUCHAR>(TargetAttribute) +
                          TargetAttribute->NameOffset,
                      TargetAttribute->NameLength * sizeof(WCHAR));
        StreamNameBuffer[TargetAttribute->NameLength] = L'\0';
        StreamName = StreamNameBuffer;
    }

    OldDataSize = TargetAttribute->NonResident.DataSize;
    OldClusters = TargetAttribute->NonResident.CompressedDataSize != 0
        ? TargetAttribute->NonResident.AllocatedSize / ClusterSize
        : 0;
    if (Offset > OldDataSize && OldDataSize % UnitBytes != 0)
    {
        Fill = (ULONG)(UnitBytes - OldDataSize % UnitBytes);
        if (Fill > Offset - OldDataSize)
            Fill = (ULONG)(Offset - OldDataSize);
        Zeroes = new(PagedPool, TAG_NTFS) UCHAR[Fill];
        if (!Zeroes)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Zeroes, Fill);
    }

    Source = Fill ? Zeroes : Buffer;
    Position = Fill ? OldDataSize : Offset;
    Remaining = Fill ? Fill : *Length;
    while (Remaining != 0)
    {
        ULONGLONG Room;

        TargetAttribute = GetAttribute(TypeData, StreamName);
        AttributeOwner = TargetAttribute
            ? GetAttributeOwner(TargetAttribute)
            : NULL;
        if (!TargetAttribute || !AttributeOwner)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            break;
        }
        if (!TargetAttribute->IsNonResident ||
            TargetAttribute->Flags != ATTR_COMPRESSED ||
            TargetAttribute->NonResident.CompressionUnitSize != 4 ||
            TargetAttribute->NonResident.FirstVCN != 0)
        {
            Status = STATUS_NOT_IMPLEMENTED;
            break;
        }

        ListCreated = FALSE;
        if (AttributeOwner == this &&
            !GetAttribute(TypeAttributeList, NULL) &&
            Header->AllocatedSize >= Header->ActualSize)
        {
            ULONG Free = Header->AllocatedSize - Header->ActualSize;

            if (Free < 0x110)
            {
                Status = EnsureAttributeListForMappingGrowth(TypeData,
                                                             StreamName,
                                                             &TargetAttribute,
                                                             &AttributeOwner,
                                                             &ListCreated);
                if (!NT_SUCCESS(Status))
                    break;
                if (ListCreated)
                    ChunkUnits = NTFS_COMPRESSED_WRITE_UNITS;
            }
            else if (ChunkUnits > (Free - 0x100) / 16)
            {
                ChunkUnits = (Free - 0x100) / 16;
            }
        }
        Room = ChunkUnits * UnitBytes - Position % UnitBytes;
        Chunk = Remaining > Room ? (ULONG)Room : Remaining;

        Status = AttributeOwner->WriteCompressedUnits(&TargetAttribute,
                                                      Source,
                                                      Chunk,
                                                      Position);
        if (Status == STATUS_BUFFER_TOO_SMALL)
        {
            TargetAttribute = GetAttribute(TypeData, StreamName);
            AttributeOwner = TargetAttribute
                ? GetAttributeOwner(TargetAttribute)
                : NULL;
            if (!TargetAttribute || !AttributeOwner)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                break;
            }
            Status = EnsureAttributeListForMappingGrowth(TypeData,
                                                         StreamName,
                                                         &TargetAttribute,
                                                         &AttributeOwner,
                                                         &ListCreated);
            if (NT_SUCCESS(Status) && ListCreated)
            {
                Status = AttributeOwner->WriteCompressedUnits(&TargetAttribute,
                                                              Source,
                                                              Chunk,
                                                              Position);
            }
            else if (NT_SUCCESS(Status))
            {
                if (ChunkUnits > 1)
                {
                    ChunkUnits /= 2;
                    continue;
                }
                Status = STATUS_BUFFER_TOO_SMALL;
            }
        }
        if (!NT_SUCCESS(Status))
            break;
        if (AttributeOwner != this || ListCreated)
            ChunkUnits = NTFS_COMPRESSED_WRITE_UNITS;

        Source += Chunk;
        Position += Chunk;
        Remaining -= Chunk;
        if (Remaining == 0 && Fill)
        {
            Fill = 0;
            Source = Buffer;
            Position = Offset;
            Remaining = *Length;
        }
    }
    if (!NT_SUCCESS(Status))
        (void)UndoCompressedGrowth(StreamName, OldDataSize, OldClusters);

    delete[] Zeroes;
    return Status;
}

NTSTATUS
FileRecord::SetCompressedUnits(_Inout_ PAttribute* Attribute,
                               _In_ ULONGLONG NewSize,
                               _In_ ULONGLONG ReservedClusters)
{
    PAttribute TargetAttribute = *Attribute;
    PDataRun ReleasedRuns = NULL;
    PDataRun ReleasedTail = NULL;
    PDataRun CompositeRuns = NULL;
    PDataRun CompositeTail = NULL;
    PDataRun AllocatedRuns = NULL;
    PDataRun ExistingRuns;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PUCHAR RecordBackup = NULL;
    ULONGLONG ClusterSize = BytesPerCluster(DiskVolume);
    ULONGLONG UnitBytes = ClusterSize << 4;
    ULONGLONG OldDataSize = TargetAttribute->NonResident.DataSize;
    ULONGLONG OldPhysicalSize = TargetAttribute->NonResident.CompressedDataSize;
    ULONGLONG OldUnits;
    ULONGLONG NewUnits;
    ULONGLONG KeptUnits;
    ULONGLONG PhysicalClusters = 0;
    BOOLEAN Committed = FALSE;
    BOOLEAN RecordWriteAttempted = FALSE;
    BOOLEAN NameSizesUpdated = FALSE;
    NTSTATUS RecoveryStatus = STATUS_SUCCESS;
    NTSTATUS Status;

    if (ClusterSize == 0 ||
        TargetAttribute->NonResident.AllocatedSize % UnitBytes != 0 ||
        NewSize > OldDataSize)
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    OldUnits = TargetAttribute->NonResident.AllocatedSize / UnitBytes;
    NewUnits = (NewSize + UnitBytes - 1) / UnitBytes;
    if (NewUnits > OldUnits)
        return STATUS_FILE_CORRUPT_ERROR;
    if (NewUnits < ReservedClusters / 16 + (ReservedClusters % 16 != 0))
        NewUnits = ReservedClusters / 16 + (ReservedClusters % 16 != 0);
    KeptUnits = NewUnits < OldUnits ? NewUnits : OldUnits;
    if (NewSize == 0 && (ReservedClusters == 0 || OldPhysicalSize == 0))
        KeptUnits = 0;
    ExistingRuns = GetCachedDataRuns(TargetAttribute);
    if (!ExistingRuns)
        return STATUS_FILE_CORRUPT_ERROR;

    Status = AppendLogicalRange(ExistingRuns,
                                0,
                                KeptUnits << 4,
                                &CompositeRuns,
                                &CompositeTail,
                                NULL,
                                NULL,
                                &PhysicalClusters);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (NewUnits == 0)
    {
        NewUnits = 1;
        Status = AppendLogicalRun(&CompositeRuns,
                                  &CompositeTail,
                                  TRUE,
                                  0,
                                  16);
    }
    else if (KeptUnits < NewUnits)
    {
        ULONGLONG AddedClusters = ReservedClusters - (KeptUnits << 4);

        if (AddedClusters > MAXULONG)
        {
            Status = STATUS_DISK_FULL;
            goto Done;
        }
        Status = DiskVolume->AllocateClusters(0,
                                              (ULONG)AddedClusters,
                                              RecordBufferSize / 3,
                                              &AllocatedRuns);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = AppendLogicalRange(AllocatedRuns,
                                    0,
                                    AddedClusters,
                                    &CompositeRuns,
                                    &CompositeTail,
                                    NULL,
                                    NULL,
                                    &PhysicalClusters);
        /* the last unit holds only as many clusters as were asked for */
        if (NT_SUCCESS(Status) && AddedClusters % 16 != 0)
        {
            Status = AppendLogicalRun(&CompositeRuns,
                                      &CompositeTail,
                                      TRUE,
                                      0,
                                      16 - AddedClusters % 16);
        }
    }
    if (!NT_SUCCESS(Status))
        goto Done;
    Status = AppendLogicalRange(ExistingRuns,
                                KeptUnits << 4,
                                OldUnits << 4,
                                NULL,
                                NULL,
                                &ReleasedRuns,
                                &ReleasedTail,
                                NULL);
    if (!NT_SUCCESS(Status))
        goto Done;

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD) UCHAR[RecordBufferSize];
    if (!RecordBackup)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(RecordBackup, Data, RecordBufferSize);

    Status = ReplaceNonResidentMappingPairs(
        &TargetAttribute,
        CompositeRuns,
        NewUnits * UnitBytes,
        NewSize,
        NewSize,
        &MappingUpdate,
        NULL,
        NULL,
        &RecoveryStatus);
    if (!NT_SUCCESS(Status))
        goto Restore;
    if (TargetAttribute->NonResident.CompressedDataSize !=
        PhysicalClusters * ClusterSize)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Restore;
    }
    if (TargetAttribute->NameLength == 0)
    {
        NameSizesUpdated = TRUE;
        Status = SynchronizeFileNameSizes(PhysicalClusters * ClusterSize,
                                          NewSize);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }
    Status = PrepareAutomaticTimestamps(
        AutomaticTimestampFieldsForAttribute(TypeData,
                                             NewSize != OldDataSize),
        NULL);
    if (!NT_SUCCESS(Status))
        goto Restore;
    if (MappingUpdate)
    {
        Status = CommitNonResidentMappingUpdate(&MappingUpdate);
    }
    else
    {
        RecordWriteAttempted = TRUE;
        Status = DiskVolume->MFT->WriteFileRecordToMFT(this);
    }
    if (!NT_SUCCESS(Status))
        goto Restore;

    ClearDataRunCache();
    Committed = TRUE;
    *Attribute = TargetAttribute;
    if (ReleasedRuns)
        Status = DiskVolume->ReleaseClusters(ReleasedRuns);
    goto Done;

Restore:
    if (MappingUpdate)
    {
        NTSTATUS MappingRecovery;
        AbortNonResidentMappingUpdate(&MappingUpdate, &MappingRecovery);
        if (!NT_SUCCESS(MappingRecovery))
            RecoveryStatus = MappingRecovery;
    }
    RtlCopyMemory(Data, RecordBackup, RecordBufferSize);
    Header = reinterpret_cast<PFileRecordHeader>(Data);
    ClearDataRunCache();
    if (RecordWriteAttempted)
    {
        NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(this);
        if (!NT_SUCCESS(RestoreStatus))
            RecoveryStatus = RestoreStatus;
    }
    if (NameSizesUpdated && NT_SUCCESS(RecoveryStatus))
        RecoveryStatus = SynchronizeFileNameSizes(OldPhysicalSize, OldDataSize);

Done:
    if (!NT_SUCCESS(RecoveryStatus))
        Status = RecoveryStatus;
    else if (!Committed && AllocatedRuns)
        (void)DiskVolume->ReleaseClusters(AllocatedRuns);
    FreeDataRun(AllocatedRuns);
    FreeDataRun(ReleasedRuns);
    FreeDataRun(CompositeRuns);
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    return Status;
}

NTSTATUS
FileRecord::ReserveCompressedData(_In_opt_ PWSTR StreamName,
                                  _In_ ULONGLONG NewAllocationSize)
{
    PAttribute TargetAttribute = GetAttribute(TypeData, StreamName);
    PFileRecord AttributeOwner;
    ULONGLONG ClusterSize = BytesPerCluster(DiskVolume);
    ULONGLONG UnitBytes = ClusterSize << 4;
    ULONGLONG DataSize;
    ULONGLONG OldPhysicalSize;
    ULONGLONG Clusters;
    BOOLEAN Unnamed;
    NTSTATUS Status;

    if (!TargetAttribute || ClusterSize == 0 ||
        TargetAttribute->Flags != ATTR_COMPRESSED)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Unnamed = TargetAttribute->NameLength == 0;
    Clusters = NewAllocationSize / ClusterSize + (NewAllocationSize % ClusterSize != 0);
    if (!TargetAttribute->IsNonResident)
    {
        if (Clusters == 0)
            return STATUS_SUCCESS;
        AttributeOwner = GetAttributeOwner(TargetAttribute);
        if (!AttributeOwner)
            return STATUS_FILE_CORRUPT_ERROR;
        DataSize = TargetAttribute->Resident.DataLength;
        ASSERT(NewAllocationSize >= DataSize);
        Status = AttributeOwner->PromoteResidentCompressedData(TargetAttribute,
                                                               NULL,
                                                               0,
                                                               0,
                                                               DataSize,
                                                               Clusters);
        if (Status == STATUS_BUFFER_TOO_SMALL && Clusters > 16)
        {
            /* too many runs for this record: an attribute list takes them once the data has left it */
            TargetAttribute = GetAttribute(TypeData, StreamName);
            if (!TargetAttribute || TargetAttribute->IsNonResident)
                return STATUS_FILE_CORRUPT_ERROR;
            Status = AttributeOwner->PromoteResidentCompressedData(TargetAttribute,
                                                                   NULL,
                                                                   0,
                                                                   0,
                                                                   DataSize,
                                                                   1);
            if (NT_SUCCESS(Status))
                Status = ResizeCompressedData(StreamName, DataSize, Clusters);
        }
    }
    else
    {
        DataSize = TargetAttribute->NonResident.DataSize;
        OldPhysicalSize = TargetAttribute->NonResident.CompressedDataSize;
        ASSERT(NewAllocationSize >= DataSize);
        if (Clusters == 0
                ? OldPhysicalSize == 0
                : (Clusters + 15) / 16 == TargetAttribute->NonResident.AllocatedSize / UnitBytes &&
                  (DataSize != 0 || OldPhysicalSize != 0))
        {
            return STATUS_SUCCESS;
        }
        Status = ResizeCompressedData(StreamName, DataSize, Clusters);
    }
    if (!NT_SUCCESS(Status))
        return Status;

    TargetAttribute = GetAttribute(TypeData, StreamName);
    AttributeOwner = TargetAttribute ? GetAttributeOwner(TargetAttribute) : NULL;
    if (!AttributeOwner)
        return STATUS_FILE_CORRUPT_ERROR;
    if (AttributeOwner != this)
    {
        if (Unnamed)
            Status = SynchronizeExtensionDataSizes();
        if (NT_SUCCESS(Status))
        {
            Status = UpdateAutomaticTimestamps(
                AutomaticTimestampFieldsForAttribute(TypeData, FALSE));
        }
    }
    return Status;
}

NTSTATUS
FileRecord::ResizeCompressedData(_In_opt_ PWSTR StreamName,
                                 _In_ ULONGLONG NewSize,
                                 _In_ ULONGLONG ReservedClusters)
{
    PAttribute TargetAttribute;
    PFileRecord AttributeOwner;
    PUCHAR Zeroes;
    ULONGLONG ClusterSize = BytesPerCluster(DiskVolume);
    ULONGLONG UnitBytes = ClusterSize << 4;
    ULONGLONG OldSize;
    ULONGLONG OldClusters;
    ULONG Fill;
    BOOLEAN ListCreated;
    NTSTATUS Status;

    TargetAttribute = GetAttribute(TypeData, StreamName);
    if (!TargetAttribute ||
        !TargetAttribute->IsNonResident ||
        TargetAttribute->Flags != ATTR_COMPRESSED ||
        TargetAttribute->NonResident.CompressionUnitSize != 4 ||
        TargetAttribute->NonResident.FirstVCN != 0 ||
        ClusterSize == 0)
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    OldSize = TargetAttribute->NonResident.DataSize;
    OldClusters = TargetAttribute->NonResident.CompressedDataSize != 0
        ? TargetAttribute->NonResident.AllocatedSize / ClusterSize
        : 0;
    if (NewSize == OldSize && ReservedClusters == 0 &&
        (NewSize == 0
             ? TargetAttribute->NonResident.CompressedDataSize == 0
             : TargetAttribute->NonResident.AllocatedSize - NewSize < UnitBytes))
    {
        return STATUS_SUCCESS;
    }

    if (NewSize <= OldSize && ReservedClusters == 0)
    {
        AttributeOwner = GetAttributeOwner(TargetAttribute);
        if (!AttributeOwner)
            return STATUS_FILE_CORRUPT_ERROR;
        return AttributeOwner->SetCompressedUnits(&TargetAttribute,
                                                  NewSize,
                                                  0);
    }

    if (NewSize > OldSize && OldSize % UnitBytes != 0)
    {
        Fill = (ULONG)(UnitBytes - OldSize % UnitBytes);
        if (Fill > NewSize - OldSize)
            Fill = (ULONG)(NewSize - OldSize);
        Zeroes = new(PagedPool, TAG_NTFS) UCHAR[Fill];
        if (!Zeroes)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Zeroes, Fill);
        Status = WriteCompressedData(TargetAttribute,
                                     Zeroes,
                                     &Fill,
                                     OldSize);
        delete[] Zeroes;
        if (!NT_SUCCESS(Status))
            return Status;
        TargetAttribute = GetAttribute(TypeData, StreamName);
        if (!TargetAttribute || !TargetAttribute->IsNonResident)
            return STATUS_FILE_CORRUPT_ERROR;
        if (TargetAttribute->NonResident.DataSize == NewSize)
            return STATUS_SUCCESS;
    }

    AttributeOwner = GetAttributeOwner(TargetAttribute);
    if (!AttributeOwner)
        return STATUS_FILE_CORRUPT_ERROR;
    if (AttributeOwner == this &&
        !GetAttribute(TypeAttributeList, NULL) &&
        Header->AllocatedSize >= Header->ActualSize &&
        Header->AllocatedSize - Header->ActualSize < 0x110)
    {
        Status = EnsureAttributeListForMappingGrowth(TypeData,
                                                     StreamName,
                                                     &TargetAttribute,
                                                     &AttributeOwner,
                                                     &ListCreated);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Status = ReservedClusters != 0
        ? AttributeOwner->SetCompressedUnits(&TargetAttribute,
                                             NewSize,
                                             ReservedClusters)
        : AttributeOwner->WriteCompressedUnits(&TargetAttribute,
                                               NULL,
                                               0,
                                               NewSize);
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        TargetAttribute = GetAttribute(TypeData, StreamName);
        AttributeOwner = TargetAttribute
            ? GetAttributeOwner(TargetAttribute)
            : NULL;
        if (!TargetAttribute || !AttributeOwner)
            return STATUS_FILE_CORRUPT_ERROR;
        Status = EnsureAttributeListForMappingGrowth(TypeData,
                                                     StreamName,
                                                     &TargetAttribute,
                                                     &AttributeOwner,
                                                     &ListCreated);
        if (NT_SUCCESS(Status) && ListCreated)
        {
            Status = ReservedClusters != 0
                ? AttributeOwner->SetCompressedUnits(&TargetAttribute,
                                                     NewSize,
                                                     ReservedClusters)
                : AttributeOwner->WriteCompressedUnits(&TargetAttribute,
                                                       NULL,
                                                       0,
                                                       NewSize);
        }
        else if (NT_SUCCESS(Status))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
    }
    if (!NT_SUCCESS(Status))
        (void)UndoCompressedGrowth(StreamName, OldSize, OldClusters);
    return Status;
}

NTSTATUS
FileRecord::PromoteResidentCompressedData(
    _In_ PAttribute TargetAttribute,
    _In_opt_ PUCHAR Buffer,
    _In_ ULONG Length,
    _In_ ULONGLONG Offset,
    _In_ ULONGLONG NewDataSize,
    _In_ ULONGLONG ReservedClusters)
{
    WCHAR StreamNameBuffer[NTFS_MAX_FILE_NAME_LENGTH + 1];
    PWSTR StreamName = NULL;
    PDataRun AllocatedRuns = NULL;
    PDataRun Runs = NULL;
    PDataRun RunsTail = NULL;
    PUCHAR Plain = NULL;
    PUCHAR Stored = NULL;
    PUCHAR RecordBackup = NULL;
    ULONGLONG ClusterSize = BytesPerCluster(DiskVolume);
    ULONGLONG UnitBytes = ClusterSize << 4;
    ULONG OldDataLength;
    ULONG FirstBytes;
    ULONG Consumed = 0;
    ULONG StoredSize = 0;
    ULONG StoredClusters;
    ULONGLONG AddedClusters = ReservedClusters > 16 ? ReservedClusters - 16 : 0;
    ULONG Rest;
    BOOLEAN WriteAttempted = FALSE;
    BOOLEAN Restored = TRUE;
    NTSTATUS Status;

    Status = ValidateResidentAttributeForUpdate(TargetAttribute,
                                                &OldDataLength);
    if (!NT_SUCCESS(Status))
        return Status;
    if (ClusterSize == 0 ||
        TargetAttribute->NameLength > NTFS_MAX_FILE_NAME_LENGTH ||
        OldDataLength > UnitBytes ||
        NewDataSize < OldDataLength ||
        NewDataSize < Offset + Length)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (AddedClusters > MAXULONG - 16)
        return STATUS_DISK_FULL;
    if (NewDataSize == 0 && ReservedClusters == 0)
        return STATUS_SUCCESS;

    if (TargetAttribute->NameLength != 0)
    {
        RtlCopyMemory(StreamNameBuffer,
                      reinterpret_cast<PUCHAR>(TargetAttribute) +
                          TargetAttribute->NameOffset,
                      TargetAttribute->NameLength * sizeof(WCHAR));
        StreamNameBuffer[TargetAttribute->NameLength] = L'\0';
        StreamName = StreamNameBuffer;
    }

    FirstBytes = (ULONG)(NewDataSize < UnitBytes ? NewDataSize : UnitBytes);
    Plain = new(PagedPool, TAG_NTFS) UCHAR[(ULONG)UnitBytes];
    Stored = new(PagedPool, TAG_NTFS) UCHAR[(ULONG)UnitBytes];
    if (!Plain || !Stored)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlZeroMemory(Plain, (ULONG)UnitBytes);
    if (OldDataLength != 0)
    {
        RtlCopyMemory(Plain,
                      reinterpret_cast<PUCHAR>(TargetAttribute) +
                          TargetAttribute->Resident.DataOffset,
                      OldDataLength);
    }
    if (Length != 0 && Offset < FirstBytes)
    {
        Consumed = (ULONG)(FirstBytes - Offset);
        if (Consumed > Length)
            Consumed = Length;
        RtlCopyMemory(Plain + Offset, Buffer, Consumed);
    }

    /* an empty stream has nothing to store, its first unit is part of the reservation */
    Status = FirstBytes != 0
        ? NtfsLznt1Compress(Plain,
                            FirstBytes,
                            Stored,
                            (ULONG)(UnitBytes - ClusterSize),
                            &StoredSize)
        : STATUS_SUCCESS;
    if (NT_SUCCESS(Status) && FirstBytes == 0)
    {
        StoredClusters = ReservedClusters < 16 ? (ULONG)ReservedClusters : 16;
    }
    else if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        StoredClusters = 16;
        RtlCopyMemory(Stored, Plain, (ULONG)UnitBytes);
    }
    else if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    else
    {
        StoredClusters = (ULONG)((StoredSize + ClusterSize - 1) / ClusterSize);
        RtlZeroMemory(Stored + StoredSize,
                      (ULONG)(StoredClusters * ClusterSize - StoredSize));
    }

    RecordBackup = NtfsAcquireRecordScratch(DiskVolume, RecordBufferSize);
    if (!RecordBackup)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(RecordBackup, Data, RecordBufferSize);

    Status = DiskVolume->AllocateClusters(0,
                                          StoredClusters + (ULONG)AddedClusters,
                                          RecordBufferSize / 3,
                                          &AllocatedRuns);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (FirstBytes != 0)
    {
        Status = WriteRunBytes(DiskVolume,
                               AllocatedRuns,
                               0,
                               Stored,
                               (ULONG)(StoredClusters * ClusterSize));
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }
    Status = AppendLogicalRange(AllocatedRuns,
                                0,
                                StoredClusters,
                                &Runs,
                                &RunsTail,
                                NULL,
                                NULL,
                                NULL);
    if (NT_SUCCESS(Status) && StoredClusters < 16)
    {
        Status = AppendLogicalRun(&Runs,
                                  &RunsTail,
                                  TRUE,
                                  0,
                                  16 - StoredClusters);
    }
    if (NT_SUCCESS(Status) && AddedClusters != 0)
    {
        Status = AppendLogicalRange(AllocatedRuns,
                                    StoredClusters,
                                    StoredClusters + AddedClusters,
                                    &Runs,
                                    &RunsTail,
                                    NULL,
                                    NULL,
                                    NULL);
        if (NT_SUCCESS(Status) && AddedClusters % 16 != 0)
        {
            Status = AppendLogicalRun(&Runs,
                                      &RunsTail,
                                      TRUE,
                                      0,
                                      16 - AddedClusters % 16);
        }
    }
    if (!NT_SUCCESS(Status))
        goto Rollback;

    Status = BuildNonResidentMappingSegment(TargetAttribute,
                                            Runs,
                                            0,
                                            ATTR_COMPRESSED,
                                            4,
                                            UnitBytes + (AddedClusters + 15) / 16 * UnitBytes,
                                            FirstBytes,
                                            FirstBytes,
                                            (StoredClusters + AddedClusters) * ClusterSize);
    if (!NT_SUCCESS(Status))
        goto Rollback;
    if (!StreamName)
    {
        Status = SynchronizeFileNameSizes((StoredClusters + AddedClusters) * ClusterSize,
                                          FirstBytes);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }
    Status = PrepareAutomaticTimestamps(
        AutomaticTimestampFieldsForAttribute(TypeData, TRUE),
        NULL);
    if (!NT_SUCCESS(Status))
        goto Rollback;
    WriteAttempted = TRUE;
    Status = DiskVolume->MFT->WriteFileRecordToMFT(this);
    if (!NT_SUCCESS(Status))
        goto Rollback;
    ClearDataRunCache();

    if (Length > Consumed)
    {
        TargetAttribute = GetAttribute(TypeData, StreamName);
        if (!TargetAttribute)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        Rest = Length - Consumed;
        Status = WriteCompressedData(TargetAttribute,
                                     Buffer + Consumed,
                                     &Rest,
                                     Offset + Consumed);
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    if (ReservedClusters == 0)
        Status = ResizeCompressedData(StreamName, NewDataSize);
    goto Done;

Rollback:
    RtlCopyMemory(Data, RecordBackup, RecordBufferSize);
    Header = reinterpret_cast<PFileRecordHeader>(Data);
    ClearDataRunCache();
    if (WriteAttempted)
    {
        NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(this);

        if (!NT_SUCCESS(RestoreStatus))
        {
            Restored = FALSE;
            Status = RestoreStatus;
        }
    }
    if (AllocatedRuns && Restored)
        (void)DiskVolume->ReleaseClusters(AllocatedRuns);

Done:
    FreeDataRun(AllocatedRuns);
    FreeDataRun(Runs);
    NtfsReleaseRecordScratch(DiskVolume, RecordBackup, RecordBufferSize);
    delete[] Plain;
    delete[] Stored;
    return Status;
}

NTSTATUS
FileRecord::SetCompression(_In_opt_ PWSTR StreamName,
                           _In_ BOOLEAN Compress)
{
    PAttribute StandardAttribute;
    PStandardInformationEx Standard;
    PAttribute TargetAttribute;
    PFileRecord AttributeOwner;
    PDataRun ExistingRuns;
    PDataRun OldPhysicalRuns = NULL;
    PDataRun NewPhysicalRuns = NULL;
    PDataRun NewPhysicalTail = NULL;
    PDataRun CompositeRuns = NULL;
    PDataRun CompositeTail = NULL;
    PDataRun InterimRuns = NULL;
    PDataRun InterimTail = NULL;
    PNonResidentMappingUpdate MappingUpdate = NULL;
    PUCHAR Plain = NULL;
    PUCHAR Stored = NULL;
    PUCHAR RecordBackup = NULL;
    PUCHAR OwnerBackup = NULL;
    PUCHAR NewRecordImage = NULL;
    PUCHAR NewOwnerImage = NULL;
    ULONGLONG ClusterSize = DiskVolume ? BytesPerCluster(DiskVolume) : 0;
    ULONGLONG UnitBytes = ClusterSize << 4;
    ULONGLONG DataSize = 0;
    ULONGLONG Position = 0;
    ULONGLONG PhysicalClusters = 0;
    ULONGLONG InterimPhysical = 0;
    ULONGLONG OldClusters;
    ULONGLONG NewAllocatedSize;
    ULONGLONG WriteOffset = 0;
    ULONGLONG ReservedSize = 0;
    ULONG ChunkBytes = (ULONG)(NTFS_COMPRESSED_WRITE_UNITS * UnitBytes);
    ULONG StorageFlags;
    BOOLEAN IsDirectory;
    BOOLEAN Unnamed = !StreamName || StreamName[0] == L'\0';
    BOOLEAN Committed = FALSE;
    BOOLEAN Retried = FALSE;
    BOOLEAN ListCreated;
    BOOLEAN BaseWriteAttempted = FALSE;
    BOOLEAN OwnerWriteAttempted = FALSE;
    ULONG NameFields = 0;
    ULONG OriginalStorageFlags = 0;
    ULONGLONG OriginalPhysicalSize = 0;
    USHORT TargetAttributeId = 0;
    BOOLEAN FinalStateKnown = TRUE;
    BOOLEAN FinalCompressedState = !Compress;
    NTSTATUS RecoveryStatus = STATUS_SUCCESS;
    NTSTATUS Status;

    auto ApplyRecoveryImage = [](FileRecord* Record, PUCHAR Image) -> void
    {
        RtlCopyMemory(Record->Data, Image, Record->RecordBufferSize);
        Record->Header = reinterpret_cast<PFileRecordHeader>(Record->Data);
        Record->ClearDataRunCache();
    };
    auto WriteRecoveryImage = [&](FileRecord* Record, PUCHAR Image) -> NTSTATUS
    {
        ApplyRecoveryImage(Record, Image);
        return DiskVolume->MFT->WriteFileRecordToMFT(Record);
    };
    auto NoteRecoveryFailure = [&](NTSTATUS Failure) -> void
    {
        if (!NT_SUCCESS(Failure) && NT_SUCCESS(RecoveryStatus))
            RecoveryStatus = Failure;
    };
    auto RecoveryImageMatches = [](FileRecord* DiskRecord,
                                   PUCHAR Image,
                                   ULONG Length) -> BOOLEAN
    {
        ULONG SequenceOffset;
        ULONG SequenceBytes;

        if (!DiskRecord->Header || DiskRecord->RecordBufferSize != Length)
            return FALSE;
        SequenceOffset = DiskRecord->Header->Header.UpdateSequenceOffset;
        SequenceBytes = DiskRecord->Header->Header.SizeOfUpdateSequence *
                        sizeof(USHORT);
        if (SequenceOffset > Length || SequenceBytes > Length - SequenceOffset)
            return FALSE;
        if (RtlCompareMemory(DiskRecord->Data, Image, SequenceOffset) != SequenceOffset)
            return FALSE;
        SequenceOffset += SequenceBytes;
        return RtlCompareMemory(DiskRecord->Data + SequenceOffset,
                                Image + SequenceOffset,
                                Length - SequenceOffset) == Length - SequenceOffset;
    };
    auto ReadBaseCompressionState = [&](BOOLEAN* Compressed) -> NTSTATUS
    {
        PFileRecord DiskRecord = NULL;
        PAttribute StandardAttribute;
        PStandardInformationEx Standard;
        NTSTATUS ReadStatus = DiskVolume->MFT->GetFileRecord(RecordNumber, &DiskRecord);

        if (!NT_SUCCESS(ReadStatus))
            return ReadStatus;
        ReadStatus = DiskRecord->GetStandardInformationForUpdate(&StandardAttribute,
                                                                 &Standard);
        if (NT_SUCCESS(ReadStatus))
        {
            BOOLEAN MatchesNew = RecoveryImageMatches(DiskRecord,
                                                      NewRecordImage,
                                                      RecordBufferSize);
            BOOLEAN MatchesOld = RecoveryImageMatches(DiskRecord,
                                                      RecordBackup,
                                                      RecordBufferSize);

            UNREFERENCED_PARAMETER(StandardAttribute);
            if (MatchesNew == MatchesOld ||
                !!(Standard->FilePermissions & FILE_PERM_COMPRESSED) !=
                    (MatchesNew ? !!Compress : !Compress))
            {
                ReadStatus = STATUS_FILE_CORRUPT_ERROR;
            }
            else
            {
                *Compressed = MatchesNew ? !!Compress : !Compress;
            }
        }
        delete DiskRecord;
        return ReadStatus;
    };
    auto ReadOwnerCompressionState = [&](ULONG OwnerRecordNumber,
                                         BOOLEAN* Compressed) -> NTSTATUS
    {
        PFileRecord DiskRecord = NULL;
        PAttribute DiskAttribute;
        NTSTATUS ReadStatus = DiskVolume->MFT->GetFileRecord(OwnerRecordNumber,
                                                             &DiskRecord);

        if (!NT_SUCCESS(ReadStatus))
            return ReadStatus;
        if (!DiskRecord->Header ||
            GetFRNFromFileRef(DiskRecord->Header->BaseFileRecord) != RecordNumber)
        {
            delete DiskRecord;
            return STATUS_FILE_CORRUPT_ERROR;
        }
        DiskAttribute = DiskRecord->FindAttributeInRecord(
            TypeData,
            Unnamed ? NULL : StreamName,
            &TargetAttributeId);
        if (!DiskAttribute || !DiskAttribute->IsNonResident)
        {
            delete DiskRecord;
            return STATUS_FILE_CORRUPT_ERROR;
        }
        {
            BOOLEAN MatchesNew = RecoveryImageMatches(
                DiskRecord,
                NewOwnerImage,
                AttributeOwner->RecordBufferSize);
            BOOLEAN MatchesOld = RecoveryImageMatches(
                DiskRecord,
                OwnerBackup,
                AttributeOwner->RecordBufferSize);

            if (MatchesNew == MatchesOld ||
                ((DiskAttribute->Flags & ATTR_COMPRESSION_MASK) != 0) !=
                    (MatchesNew ? !!Compress : !Compress))
            {
                delete DiskRecord;
                return STATUS_FILE_CORRUPT_ERROR;
            }
            *Compressed = MatchesNew ? !!Compress : !Compress;
        }
        delete DiskRecord;
        return STATUS_SUCCESS;
    };

    if (!Header || !Data || ClusterSize == 0)
        return STATUS_INVALID_PARAMETER;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    IsDirectory = !!(Header->Flags & FR_IS_DIRECTORY);
    if (IsDirectory && !Unnamed)
        return STATUS_INVALID_PARAMETER;

    TargetAttribute = IsDirectory
        ? GetAttribute(TypeIndexRoot, const_cast<PWSTR>(NtfsI30Name))
        : GetAttribute(TypeData, Unnamed ? NULL : StreamName);
    if (!TargetAttribute)
        return STATUS_NOT_FOUND;
    AttributeOwner = GetAttributeOwner(TargetAttribute);
    if (!AttributeOwner)
        return STATUS_FILE_CORRUPT_ERROR;
    TargetAttributeId = TargetAttribute->AttributeID;
    if (TargetAttribute->Flags != 0 &&
        TargetAttribute->Flags != ATTR_COMPRESSED)
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    if ((TargetAttribute->Flags == ATTR_COMPRESSED) == !!Compress)
        return STATUS_SUCCESS;

    RecordBackup = new(PagedPool, TAG_FILE_RECORD) UCHAR[RecordBufferSize];
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup, Data, RecordBufferSize);

    if (IsDirectory || !TargetAttribute->IsNonResident)
    {
        if (AttributeOwner != this)
        {
            Status = STATUS_NOT_IMPLEMENTED;
            goto Done;
        }
        TargetAttribute->Flags = Compress ? ATTR_COMPRESSED : 0;
        goto UpdateRecord;
    }

    if (TargetAttribute->NonResident.FirstVCN != 0 ||
        TargetAttribute->NonResident.AllocatedSize % ClusterSize != 0 ||
        (Compress &&
         TargetAttribute->NonResident.LastVCN + 1 !=
            TargetAttribute->NonResident.AllocatedSize / ClusterSize))
    {
        Status = STATUS_NOT_IMPLEMENTED;
        goto Done;
    }
    DataSize = TargetAttribute->NonResident.DataSize;
    OriginalPhysicalSize = Compress ? TargetAttribute->NonResident.AllocatedSize
                                    : TargetAttribute->NonResident.CompressedDataSize;
    OldClusters = TargetAttribute->NonResident.AllocatedSize / ClusterSize;
    ExistingRuns = GetCachedDataRuns(TargetAttribute);
    if (!ExistingRuns)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    Status = CloneAllocatedRuns(ExistingRuns, &OldPhysicalRuns);
    if (!NT_SUCCESS(Status))
        goto Done;

    Plain = new(PagedPool, TAG_NTFS) UCHAR[ChunkBytes];
    Stored = new(PagedPool, TAG_NTFS) UCHAR[ChunkBytes];
    if (!Plain || !Stored)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    if (!Compress && DataSize != 0)
    {
        ULONGLONG Needed = (DataSize + ClusterSize - 1) / ClusterSize;

        if (Needed > MAXULONG)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }
        Status = DiskVolume->AllocateClusters(0,
                                              (ULONG)Needed,
                                              RecordBufferSize / 3,
                                              &NewPhysicalRuns);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    while (Position < DataSize)
    {
        ULONG Bytes = (ULONG)(DataSize - Position < ChunkBytes
            ? DataSize - Position
            : ChunkBytes);
        ULONG Remaining = Bytes;

        RtlZeroMemory(Plain, ChunkBytes);
        Status = CopyData(TargetAttribute, Plain, &Remaining, Position);
        if (!NT_SUCCESS(Status) || Remaining != 0)
        {
            if (NT_SUCCESS(Status))
                Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }

        if (!Compress)
        {
            ULONG Rounded = (ULONG)(((Bytes + ClusterSize - 1) / ClusterSize) *
                                    ClusterSize);

            Status = WriteRunBytes(DiskVolume,
                                   NewPhysicalRuns,
                                   WriteOffset,
                                   Plain,
                                   Rounded);
            if (!NT_SUCCESS(Status))
                goto Done;
            WriteOffset += Rounded;
            Position += Bytes;
            continue;
        }

        for (ULONG UnitStart = 0; UnitStart < Bytes; UnitStart += (ULONG)UnitBytes)
        {
            PDataRun UnitRuns = NULL;
            ULONG UnitPlain = (ULONG)(Bytes - UnitStart < UnitBytes
                ? Bytes - UnitStart
                : UnitBytes);
            ULONG StoredSize = 0;
            ULONG StoredClusters;

            Status = NtfsLznt1Compress(Plain + UnitStart,
                                       UnitPlain,
                                       Stored,
                                       (ULONG)(UnitBytes - ClusterSize),
                                       &StoredSize);
            if (Status == STATUS_BUFFER_TOO_SMALL)
            {
                StoredClusters = 16;
                RtlCopyMemory(Stored, Plain + UnitStart, (ULONG)UnitBytes);
            }
            else if (!NT_SUCCESS(Status))
            {
                goto Done;
            }
            else
            {
                StoredClusters = (ULONG)
                    ((StoredSize + ClusterSize - 1) / ClusterSize);
                RtlZeroMemory(Stored + StoredSize,
                              (ULONG)(StoredClusters * ClusterSize -
                                      StoredSize));
            }

            Status = DiskVolume->AllocateClusters(
                NewPhysicalTail
                    ? NewPhysicalTail->LCN + NewPhysicalTail->Length
                    : 0,
                StoredClusters,
                8,
                &UnitRuns);
            if (!NT_SUCCESS(Status))
                goto Done;
            if (NewPhysicalTail)
                NewPhysicalTail->NextRun = UnitRuns;
            else
                NewPhysicalRuns = UnitRuns;
            NewPhysicalTail = UnitRuns;
            while (NewPhysicalTail->NextRun)
                NewPhysicalTail = NewPhysicalTail->NextRun;

            Status = WriteRunBytes(DiskVolume,
                                   UnitRuns,
                                   0,
                                   Stored,
                                   (ULONG)(StoredClusters * ClusterSize));
            for (PDataRun Run = UnitRuns;
                 Run && NT_SUCCESS(Status);
                 Run = Run->NextRun)
            {
                Status = AppendLogicalRun(&CompositeRuns,
                                          &CompositeTail,
                                          FALSE,
                                          Run->LCN,
                                          Run->Length);
            }
            if (NT_SUCCESS(Status) && StoredClusters < 16)
            {
                Status = AppendLogicalRun(&CompositeRuns,
                                          &CompositeTail,
                                          TRUE,
                                          0,
                                          16 - StoredClusters);
            }
            if (!NT_SUCCESS(Status))
                goto Done;
            PhysicalClusters += StoredClusters;
        }
        Position += Bytes;
    }

    if (Compress)
    {
        if (!CompositeRuns)
        {
            Status = AppendLogicalRun(&CompositeRuns,
                                      &CompositeTail,
                                      TRUE,
                                      0,
                                      16);
            if (!NT_SUCCESS(Status))
                goto Done;
        }
        NewAllocatedSize = DataSize == 0
            ? UnitBytes
            : ((DataSize + UnitBytes - 1) / UnitBytes) * UnitBytes;
        if (OldClusters * ClusterSize > NewAllocatedSize)
            ReservedSize = (OldClusters + 15) / 16 * UnitBytes;
    }
    else
    {
        if (!NewPhysicalRuns)
        {
            Status = DiskVolume->AllocateClusters(0,
                                                  1,
                                                  1,
                                                  &NewPhysicalRuns);
            if (!NT_SUCCESS(Status))
                goto Done;
        }
        for (PDataRun Run = NewPhysicalRuns;
             Run && NT_SUCCESS(Status);
             Run = Run->NextRun)
        {
            Status = AppendLogicalRun(&CompositeRuns,
                                      &CompositeTail,
                                      FALSE,
                                      Run->LCN,
                                      Run->Length);
            PhysicalClusters += Run->Length;
        }
        if (!NT_SUCCESS(Status))
            goto Done;
        NewAllocatedSize = PhysicalClusters * ClusterSize;
    }

    if (AttributeOwner != this)
    {
        OwnerBackup = new(PagedPool, TAG_FILE_RECORD)
            UCHAR[AttributeOwner->RecordBufferSize];
        if (!OwnerBackup)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }
        RtlCopyMemory(OwnerBackup,
                      AttributeOwner->Data,
                      AttributeOwner->RecordBufferSize);
    }

Replace:
    if (Compress)
    {
        ULONGLONG PaddedClusters = (OldClusters + 15) & ~15ULL;

        FreeDataRun(InterimRuns);
        InterimRuns = NULL;
        InterimTail = NULL;
        InterimPhysical = 0;
        ExistingRuns = AttributeOwner->GetCachedDataRuns(TargetAttribute);
        Status = AppendLogicalRange(ExistingRuns,
                                    0,
                                    OldClusters,
                                    &InterimRuns,
                                    &InterimTail,
                                    NULL,
                                    NULL,
                                    &InterimPhysical);
        if (NT_SUCCESS(Status) && PaddedClusters > OldClusters)
        {
            Status = AppendLogicalRun(&InterimRuns,
                                      &InterimTail,
                                      TRUE,
                                      0,
                                      PaddedClusters - OldClusters);
        }
        if (NT_SUCCESS(Status))
        {
            Status = AttributeOwner->BuildNonResidentMappingSegment(
                TargetAttribute,
                InterimRuns,
                0,
                ATTR_COMPRESSED,
                4,
                PaddedClusters * ClusterSize,
                DataSize,
                TargetAttribute->NonResident.InitalizedDataSize,
                InterimPhysical * ClusterSize);
        }
    }
    else
    {
        TargetAttribute->Flags = 0;
        TargetAttribute->NonResident.CompressionUnitSize = 0;
        TargetAttribute->NonResident.Reserved = 0;
        TargetAttribute->NonResident.CompressedDataSize = 0;
        AttributeOwner->ClearDataRunCache();
        Status = STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status))
    {
        Status = AttributeOwner->ReplaceNonResidentMappingPairs(
            &TargetAttribute,
            CompositeRuns,
            NewAllocatedSize,
            DataSize,
            DataSize,
            &MappingUpdate,
            NULL,
            NULL,
            &RecoveryStatus);
    }
    if (Status == STATUS_BUFFER_TOO_SMALL && NT_SUCCESS(RecoveryStatus) && !Retried)
    {
        Retried = TRUE;
        if (MappingUpdate)
        {
            AbortNonResidentMappingUpdate(&MappingUpdate, &RecoveryStatus);
            if (!NT_SUCCESS(RecoveryStatus))
                goto Restore;
        }
        if (OwnerBackup)
        {
            RtlCopyMemory(AttributeOwner->Data,
                          OwnerBackup,
                          AttributeOwner->RecordBufferSize);
            AttributeOwner->Header =
                reinterpret_cast<PFileRecordHeader>(AttributeOwner->Data);
            AttributeOwner->ClearDataRunCache();
        }
        RtlCopyMemory(Data, RecordBackup, RecordBufferSize);
        Header = reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();

        TargetAttribute = GetAttribute(TypeData, Unnamed ? NULL : StreamName);
        AttributeOwner = TargetAttribute
            ? GetAttributeOwner(TargetAttribute)
            : NULL;
        if (!TargetAttribute || !AttributeOwner)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        Status = EnsureAttributeListForMappingGrowth(TypeData,
                                                     Unnamed ? NULL : StreamName,
                                                     &TargetAttribute,
                                                     &AttributeOwner,
                                                     &ListCreated);
        if (!NT_SUCCESS(Status))
            goto Done;
        if (!ListCreated)
        {
            Status = STATUS_BUFFER_TOO_SMALL;
            goto Done;
        }
        RtlCopyMemory(RecordBackup, Data, RecordBufferSize);
        delete[] OwnerBackup;
        OwnerBackup = NULL;
        if (AttributeOwner != this)
        {
            OwnerBackup = new(PagedPool, TAG_FILE_RECORD)
                UCHAR[AttributeOwner->RecordBufferSize];
            if (!OwnerBackup)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Done;
            }
            RtlCopyMemory(OwnerBackup,
                          AttributeOwner->Data,
                          AttributeOwner->RecordBufferSize);
        }
        goto Replace;
    }
    if (!NT_SUCCESS(Status))
        goto Restore;

UpdateRecord:
    if (Unnamed)
    {
        Status = GetStandardInformationForUpdate(&StandardAttribute,
                                                 &Standard);
        if (!NT_SUCCESS(Status))
            goto Restore;
        UNREFERENCED_PARAMETER(StandardAttribute);
        OriginalStorageFlags = Standard->FilePermissions & (FILE_PERM_SPARSE | FILE_PERM_COMPRESSED);
        if (Compress)
            Standard->FilePermissions |= FILE_PERM_COMPRESSED;
        else
            Standard->FilePermissions &= ~FILE_PERM_COMPRESSED;
        StorageFlags = Standard->FilePermissions &
                       (FILE_PERM_SPARSE | FILE_PERM_COMPRESSED);
        NameFields = NTFS_FILE_NAME_UPDATE_STORAGE_FLAGS;
        if (!IsDirectory && TargetAttribute->IsNonResident)
            NameFields |= NTFS_FILE_NAME_UPDATE_SIZES;
        Status = SynchronizeFileNameInformation(NameFields, PhysicalClusters * ClusterSize,
                                                DataSize, 0, 0, StorageFlags);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }
    Status = PrepareAutomaticTimestamps(NTFS_BASIC_INFO_CHANGE_TIME, NULL);
    if (!NT_SUCCESS(Status))
        goto Restore;
    if (!MappingUpdate && Unnamed && TargetAttribute->IsNonResident)
    {
        NewRecordImage = new(PagedPool, TAG_FILE_RECORD) UCHAR[RecordBufferSize];
        if (AttributeOwner != this)
        {
            NewOwnerImage = new(PagedPool, TAG_FILE_RECORD)
                UCHAR[AttributeOwner->RecordBufferSize];
        }
        if (!NewRecordImage ||
            (AttributeOwner != this && !NewOwnerImage))
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Restore;
        }
        RtlCopyMemory(NewRecordImage, Data, RecordBufferSize);
        if (AttributeOwner != this)
        {
            RtlCopyMemory(NewOwnerImage,
                          AttributeOwner->Data,
                          AttributeOwner->RecordBufferSize);
        }
    }
    if (MappingUpdate)
    {
        Status = CommitNonResidentMappingUpdate(&MappingUpdate);
    }
    else
    {
        Status = STATUS_SUCCESS;
        if (AttributeOwner != this)
        {
            OwnerWriteAttempted = TRUE;
            Status = DiskVolume->MFT->WriteFileRecordToMFT(AttributeOwner);
        }
        if (NT_SUCCESS(Status))
        {
            BaseWriteAttempted = TRUE;
            Status = DiskVolume->MFT->WriteFileRecordToMFT(this);
        }
    }
    if (!NT_SUCCESS(Status))
        goto Restore;
    ClearDataRunCache();
    AttributeOwner->ClearDataRunCache();
    Committed = TRUE;
    if (OldPhysicalRuns)
        Status = DiskVolume->ReleaseClusters(OldPhysicalRuns);
    goto Done;

Restore:
    if (MappingUpdate)
    {
        NTSTATUS MappingRecovery;
        AbortNonResidentMappingUpdate(&MappingUpdate, &MappingRecovery);
        if (!NT_SUCCESS(MappingRecovery))
            RecoveryStatus = MappingRecovery;
    }
    if (NewRecordImage && NewOwnerImage && OwnerBackup)
    {
        BOOLEAN BaseKnown = TRUE;
        BOOLEAN OwnerKnown = TRUE;
        BOOLEAN BaseCompressed = !Compress;
        BOOLEAN OwnerCompressed = !Compress;
        BOOLEAN OwnerKeepsNewImage;

        FinalStateKnown = FALSE;
        if (BaseWriteAttempted)
        {
            OwnerCompressed = !!Compress;
            BaseKnown = FALSE;
        }
        else if (OwnerWriteAttempted)
        {
            OwnerKnown = FALSE;
        }

        if (BaseWriteAttempted)
        {
            NTSTATUS RestoreStatus = WriteRecoveryImage(this, RecordBackup);
            NTSTATUS ReadStatus;

            if (NT_SUCCESS(RestoreStatus))
            {
                BaseKnown = TRUE;
                BaseCompressed = !Compress;
            }
            else
            {
                NoteRecoveryFailure(RestoreStatus);
                ReadStatus = ReadBaseCompressionState(&BaseCompressed);
                if (NT_SUCCESS(ReadStatus))
                    BaseKnown = TRUE;
                else
                    NoteRecoveryFailure(ReadStatus);
            }
        }
        else
        {
            ApplyRecoveryImage(this, RecordBackup);
        }

        OwnerKeepsNewImage = BaseWriteAttempted && BaseKnown &&
                             BaseCompressed == !!Compress;
        if (!OwnerKeepsNewImage)
        {
            if (OwnerWriteAttempted)
            {
                NTSTATUS RestoreStatus = WriteRecoveryImage(AttributeOwner,
                                                            OwnerBackup);
                NTSTATUS ReadStatus;

                if (NT_SUCCESS(RestoreStatus))
                {
                    OwnerKnown = TRUE;
                    OwnerCompressed = !Compress;
                }
                else
                {
                    NoteRecoveryFailure(RestoreStatus);
                    ReadStatus = ReadOwnerCompressionState(
                        AttributeOwner->RecordNumber,
                        &OwnerCompressed);
                    if (NT_SUCCESS(ReadStatus))
                        OwnerKnown = TRUE;
                    else
                        NoteRecoveryFailure(ReadStatus);
                }
            }
            else
            {
                ApplyRecoveryImage(AttributeOwner, OwnerBackup);
            }
        }

        if (BaseKnown && OwnerKnown &&
            BaseCompressed != OwnerCompressed)
        {
            NTSTATUS RestoreStatus = WriteRecoveryImage(
                this,
                OwnerCompressed == !!Compress ? NewRecordImage : RecordBackup);
            NTSTATUS ReadStatus;

            if (NT_SUCCESS(RestoreStatus))
            {
                BaseCompressed = OwnerCompressed;
            }
            else
            {
                NoteRecoveryFailure(RestoreStatus);
                ReadStatus = ReadBaseCompressionState(&BaseCompressed);
                if (!NT_SUCCESS(ReadStatus))
                {
                    BaseKnown = FALSE;
                    NoteRecoveryFailure(ReadStatus);
                }
            }
        }

        if (BaseKnown && OwnerKnown &&
            BaseCompressed == OwnerCompressed)
        {
            FinalStateKnown = TRUE;
            FinalCompressedState = OwnerCompressed;
        }
        if (FinalStateKnown && FinalCompressedState == !!Compress)
        {
            ApplyRecoveryImage(this, NewRecordImage);
            ApplyRecoveryImage(AttributeOwner, NewOwnerImage);
        }
        else
        {
            ApplyRecoveryImage(this, RecordBackup);
            ApplyRecoveryImage(AttributeOwner, OwnerBackup);
        }
    }
    else if (NewRecordImage && AttributeOwner == this)
    {
        FinalStateKnown = FALSE;
        FinalCompressedState = !Compress;
        if (BaseWriteAttempted)
        {
            NTSTATUS RestoreStatus = WriteRecoveryImage(this, RecordBackup);
            NTSTATUS ReadStatus;

            if (NT_SUCCESS(RestoreStatus))
            {
                FinalStateKnown = TRUE;
            }
            else
            {
                NoteRecoveryFailure(RestoreStatus);
                ReadStatus = ReadBaseCompressionState(&FinalCompressedState);
                if (NT_SUCCESS(ReadStatus))
                    FinalStateKnown = TRUE;
                else
                    NoteRecoveryFailure(ReadStatus);
            }
        }
        else
        {
            FinalStateKnown = TRUE;
        }
        ApplyRecoveryImage(this,
                           FinalStateKnown && FinalCompressedState == !!Compress
                               ? NewRecordImage
                               : RecordBackup);
    }
    else
    {
        if (OwnerBackup)
        {
            ApplyRecoveryImage(AttributeOwner, OwnerBackup);
            if (OwnerWriteAttempted)
                NoteRecoveryFailure(DiskVolume->MFT->WriteFileRecordToMFT(AttributeOwner));
        }
        ApplyRecoveryImage(this, RecordBackup);
        if (BaseWriteAttempted)
            NoteRecoveryFailure(DiskVolume->MFT->WriteFileRecordToMFT(this));
        FinalStateKnown = NT_SUCCESS(RecoveryStatus);
        FinalCompressedState = !Compress;
    }
    if (NameFields && FinalStateKnown &&
        FinalCompressedState != !!Compress)
    {
        NoteRecoveryFailure(
            SynchronizeFileNameInformation(NameFields,
                                           OriginalPhysicalSize,
                                           DataSize,
                                           0,
                                           0,
                                           OriginalStorageFlags));
    }

Done:
    /* Keep both allocations while the durable compression state is unknown. */
    if (!FinalStateKnown)
        DurableStateUnknown = TRUE;
    if (!NT_SUCCESS(RecoveryStatus))
        Status = RecoveryStatus;
    if (!Committed && FinalStateKnown)
    {
        PDataRun ObsoleteRuns = FinalCompressedState == !!Compress
            ? OldPhysicalRuns
            : NewPhysicalRuns;
        if (ObsoleteRuns)
            (void)DiskVolume->ReleaseClusters(ObsoleteRuns);
    }
    FreeDataRun(OldPhysicalRuns);
    FreeDataRun(NewPhysicalRuns);
    FreeDataRun(CompositeRuns);
    FreeDataRun(InterimRuns);
    delete[] NewOwnerImage;
    delete[] NewRecordImage;
    delete[] OwnerBackup;
    delete[] RecordBackup;
    delete[] Plain;
    delete[] Stored;
    /* the format is changed by now, an allocation that cannot follow does not change that */
    if (Committed && NT_SUCCESS(Status) && ReservedSize != 0)
        (void)ReserveCompressedData(Unnamed ? NULL : StreamName, ReservedSize);
    if (Committed && NT_SUCCESS(Status) && !Compress && DataSize == 0)
        (void)SetFileAllocationSize(TypeData, Unnamed ? NULL : StreamName, 0);
    return Status;
}

NTSTATUS
FileRecord::UpdateNonResidentData(_In_ PAttribute TargetAttribute,
                                  _In_ PUCHAR Buffer,
                                  _In_ PULONG Length,
                                  _In_ ULONGLONG Offset)
{
    NTSTATUS Status;
    ULONGLONG EndOffset;
    ULONGLONG BytesInRun;
    ULONGLONG PreflightOffset;
    ULONG BytesWritten, Chunk, PreflightRemaining;
    PDataRun CurrentRun, Head;

    /*
     * Allocation and mapping-pair growth are preflighted by WriteFileData().
     * The remaining data write is still not journaled until LFS support lands.
     */

    if (!TargetAttribute || !Length ||
        (!Buffer && *Length != 0) ||
        !TargetAttribute->IsNonResident)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (*Length == 0)
        return STATUS_SUCCESS;
    if (TargetAttribute->Flags &
        (ATTR_COMPRESSION_MASK | ATTR_ENCRYPTED | ATTR_SPARSE))
    {
        return STATUS_NOT_IMPLEMENTED;
    }
    if (TargetAttribute->NonResident.FirstVCN != 0 ||
        TargetAttribute->NonResident.InitalizedDataSize >
            TargetAttribute->NonResident.DataSize ||
        TargetAttribute->NonResident.DataSize >
            TargetAttribute->NonResident.AllocatedSize ||
        Offset > ~(ULONGLONG)0 - *Length)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    EndOffset = Offset + *Length;
    if (EndOffset > TargetAttribute->NonResident.AllocatedSize)
    {
        DPRINT1("Write request exceeds the preflighted allocation!\n");
        return STATUS_INVALID_PARAMETER;
    }
    /* Runs belong to the per-record cache; they stay valid until cluster
     * (re)allocation lands, which must invalidate the cache when it does.
     */
    Head = GetCachedDataRuns(TargetAttribute);
    if (!Head)
        return STATUS_FILE_CORRUPT_ERROR;

    if (Offset >
        TargetAttribute->NonResident.InitalizedDataSize)
    {
        Status = ZeroRunBytes(
            DiskVolume,
            Head,
            TargetAttribute->NonResident.InitalizedDataSize,
            Offset -
                TargetAttribute->NonResident.InitalizedDataSize);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    /*
     * Validate the complete target range before issuing the first write.
     * This prevents a later sparse or missing run from turning a request
     * into a silent partial update.
     */
    CurrentRun = Head;
    PreflightOffset = Offset;
    PreflightRemaining = *Length;
    while (CurrentRun && PreflightRemaining != 0)
    {
        BytesInRun = GetRunSize(CurrentRun);
        if (PreflightOffset >= BytesInRun)
        {
            PreflightOffset -= BytesInRun;
        }
        else
        {
            ULONGLONG Available = BytesInRun - PreflightOffset;

            if (CurrentRun->IsSparse)
                return STATUS_NOT_IMPLEMENTED;
            Chunk = Available < PreflightRemaining
                ? (ULONG)Available
                : PreflightRemaining;
            PreflightRemaining -= Chunk;
            PreflightOffset = 0;
        }
        CurrentRun = CurrentRun->NextRun;
    }
    if (PreflightRemaining != 0)
        return STATUS_FILE_CORRUPT_ERROR;

    CurrentRun = Head;
    BytesWritten = 0;

    while (CurrentRun)
    {
        BytesInRun = GetRunSize(CurrentRun);

        if (Offset >= BytesInRun)
        {
            // Skip over this entire data run
            Offset -= BytesInRun;
        }

        else
        {
            if (CurrentRun->IsSparse)
                return STATUS_NOT_IMPLEMENTED;

            // Get data
            Chunk = (ULONG)min(
                (ULONGLONG)(*Length - BytesWritten),
                BytesInRun - Offset);
            Status = DiskVolume->WriteVolume(GetOffset(CurrentRun->LCN) + Offset,
                                             Chunk,
                                             Buffer + BytesWritten);
            if (!NT_SUCCESS(Status))
            {
                DPRINT1("Failed to write data contents!\n");
                return Status;
            }

            // Adjust bytes written
            BytesWritten += Chunk;

            // Are we done writing?
            if (BytesWritten == *Length)
                break;

            // Clear offset
            Offset = 0;
        }

        // Set up next data run
        CurrentRun = CurrentRun->NextRun;
    }

    // Check to make sure we wrote what was requested
    if (BytesWritten != *Length)
    {
        DPRINT1("Failed to write file data!\n");
        return STATUS_FILE_CORRUPT_ERROR;
    }

    if (EndOffset > TargetAttribute->NonResident.DataSize)
        TargetAttribute->NonResident.DataSize = EndOffset;
    if (EndOffset >
        TargetAttribute->NonResident.InitalizedDataSize)
    {
        TargetAttribute->NonResident.InitalizedDataSize = EndOffset;
    }

    return STATUS_SUCCESS;

}
