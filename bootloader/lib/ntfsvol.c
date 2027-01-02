/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Writable NTFS volumes: clusters, file records and attributes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <bl.h>
#include "ntfsvol.h"

#define NV_COPY_BYTES         0x100000
#define NV_LARGE_RUN          256
#define NV_GROW_RECORDS       64
#define NV_LIST_LIMIT         0x40000
#define NV_LIST_RESERVE       0x60
#define NV_LIST_FIXED         0x1A
#define NV_RESIDENT_HEAD      0x18
#define NV_PLAIN_HEAD         0x40
#define NV_SPARSE_HEAD        0x48
#define NV_RECORD_FIXED       0x30
#define NV_RECORD_TAIL        8
#define NV_LARGEST_RUN        17
#define NV_SMALLEST_MOVE      0x60
#define NV_LARGE_REPARSE      0x200
#define NV_UPDATE_NONE        0xFFFF

#define NV_LOG_PAGE           4096
#define NV_LOG_AREA           0x18
#define NV_LOG_PAGE_SIZE      0x10
#define NV_LOG_CLIENTS        0x0C
#define NV_LOG_FLAGS          0x0E
#define NV_LOG_NO_CLIENT      0xFFFF
#define NV_LOG_CLEAN          0x0002

typedef struct _NV_PIECE
{
    struct _NV_PIECE* Next;
    PNV_ATTR Attr;
    ULONG Slot;
    ULONG Instance;
    ULONG FirstRun;
    ULONG RunCount;
    ULONG MapBytes;
    ULONGLONG FirstVcn;
    ULONGLONG Clusters;
    ULONG Size;
} NV_PIECE, *PNV_PIECE;

typedef struct _NV_SLOT
{
    ULONGLONG Reference;
    ULONG Free;
    ULONG Instances;
} NV_SLOT, *PNV_SLOT;

typedef struct _NV_LAYOUT
{
    PNV_FILE File;
    PNV_PIECE Pieces;
    PNV_PIECE* Tail;
    PNV_SLOT Slots;
    ULONG SlotCount;
    ULONG SlotLimit;
    ULONG Capacity;
} NV_LAYOUT, *PNV_LAYOUT;

ULONGLONG
NvGet(
    _In_ const UCHAR* Source,
    _In_ ULONG Width)
{
    ULONGLONG Value = 0;

    ASSERT(Width <= sizeof(Value));

    while (Width-- != 0)
        Value = (Value << 8) | Source[Width];
    return Value;
}

VOID
NvPut(
    _Out_ PUCHAR Target,
    _In_ ULONG Width,
    _In_ ULONGLONG Value)
{
    ULONG i;

    ASSERT(Width <= sizeof(Value));

    for (i = 0; i < Width; i++)
    {
        Target[i] = (UCHAR)Value;
        Value >>= 8;
    }
}

PVOID
NvAllocate(
    _In_ SIZE_T Size)
{
    PVOID Memory = FwAllocate(Size != 0 ? Size : 1);

    if (Memory)
        RtlZeroMemory(Memory, Size);
    return Memory;
}

VOID
NvFree(
    _In_opt_ PVOID Memory)
{
    if (Memory)
        FwFree(Memory);
}

BOOLEAN
NvShiftOf(
    _In_ ULONGLONG Value,
    _Out_ PULONG Shift)
{
    for (*Shift = 0; *Shift < 32; (*Shift)++)
    {
        if (Value == 1ULL << *Shift)
            return TRUE;
    }
    return FALSE;
}

/* ---- Update sequences: the end of every stride carries the same number, so a torn write shows ---- */

VOID
NvProtect(
    _In_ PNV_VOLUME Volume,
    _Inout_ PUCHAR Block,
    _In_ ULONG Length)
{
    ULONG Table = (ULONG)NvGet(Block + 4, 2);
    ULONG Strides = (ULONG)NvGet(Block + 6, 2) - 1;
    ULONG i;

    ASSERT(Strides == Length / Volume->Stride);
    ASSERT(Table + (Strides + 1) * 2 <= Volume->Stride - 2);

    if (++Volume->Update == 0 || Volume->Update == NV_UPDATE_NONE)
        Volume->Update = 1;

    NvPut(Block + Table, 2, Volume->Update);
    for (i = 1; i <= Strides; i++)
    {
        RtlCopyMemory(Block + Table + i * 2, Block + i * Volume->Stride - 2, 2);
        RtlCopyMemory(Block + i * Volume->Stride - 2, Block + Table, 2);
    }
}

BOOLEAN
NvUnprotect(
    _In_ PNV_VOLUME Volume,
    _Inout_ PUCHAR Block,
    _In_ ULONG Length,
    _In_ PCSTR Signature)
{
    ULONG Table = (ULONG)NvGet(Block + 4, 2);
    ULONG Strides = (ULONG)NvGet(Block + 6, 2);
    ULONG i;

    if (!RtlEqualMemory(Block, Signature, 4) ||
        Strides != Length / Volume->Stride + 1 ||
        Table + Strides * 2 > Volume->Stride - 2)
    {
        return FALSE;
    }

    for (i = 1; i < Strides; i++)
    {
        if (!RtlEqualMemory(Block + i * Volume->Stride - 2, Block + Table, 2))
            return FALSE;
        RtlCopyMemory(Block + i * Volume->Stride - 2, Block + Table + i * 2, 2);
    }
    return TRUE;
}

/* ---- Runs ---- */

NTSTATUS
NvAppendRun(
    _Inout_ PNV_RUNS Runs,
    _In_ ULONGLONG Lcn,
    _In_ ULONGLONG Count)
{
    PNV_RUN Last = Runs->Count != 0 ? &Runs->Run[Runs->Count - 1] : NULL;
    PNV_RUN Larger;
    ULONG Limit;

    ASSERT(Count != 0);

    if (Last && (Lcn == NV_HOLE ? Last->Lcn == NV_HOLE : Last->Lcn != NV_HOLE && Last->Lcn + Last->Count == Lcn))
    {
        Last->Count += Count;
        Runs->Clusters += Count;
        return STATUS_SUCCESS;
    }

    ASSERT(Runs->Count <= Runs->Limit);
    ASSERT(Runs->Limit == 0 || Runs->Run != NULL);
    if (Runs->Count == Runs->Limit)
    {
        Limit = Runs->Limit != 0 ? Runs->Limit * 2 : 4;
        Larger = NvAllocate(Limit * sizeof(*Larger));
        if (!Larger)
            return STATUS_NO_MEMORY;
        if (Runs->Count != 0)
            RtlCopyMemory(Larger, Runs->Run, Runs->Count * sizeof(*Larger));
        NvFree(Runs->Run);
        Runs->Run = Larger;
        Runs->Limit = Limit;
    }

    ASSERT(Runs->Run != NULL);
    Runs->Run[Runs->Count].Lcn = Lcn;
    Runs->Run[Runs->Count].Count = Count;
    Runs->Count++;
    Runs->Clusters += Count;
    return STATUS_SUCCESS;
}

VOID
NvClearRuns(
    _Inout_ PNV_RUNS Runs)
{
    NvFree(Runs->Run);
    RtlZeroMemory(Runs, sizeof(*Runs));
}

static
NTSTATUS
NvJoinRuns(
    _Inout_ PNV_RUNS Runs,
    _In_ const NV_RUNS* More)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;

    for (i = 0; NT_SUCCESS(Status) && i < More->Count; i++)
        Status = NvAppendRun(Runs, More->Run[i].Lcn, More->Run[i].Count);
    return Status;
}

static
ULONG
NvUnsignedWidth(
    _In_ ULONGLONG Value)
{
    ULONG Width = 1;

    while (Width < 8 && (Value >> (Width * 8 - 1)) != 0)
        Width++;
    return Width;
}

static
ULONG
NvSignedWidth(
    _In_ LONGLONG Value)
{
    return NvUnsignedWidth((ULONGLONG)(Value < 0 ? ~Value : Value));
}

/* Encodes runs from First on until Limit bytes are used, the closing zero included, and returns the length */
static
ULONG
NvEncodeRuns(
    _In_ const NV_RUNS* Runs,
    _In_ ULONG First,
    _In_ ULONG Count,
    _In_ ULONG Limit,
    _Out_opt_ PUCHAR Target,
    _Out_ PULONG Done)
{
    ULONG Used = 1, CountWidth, StepWidth, i;
    ULONGLONG Previous = 0;
    LONGLONG Step = 0;

    ASSERT(Limit != 0);

    for (i = First; i < First + Count; i++)
    {
        const NV_RUN* Run = &Runs->Run[i];

        CountWidth = NvUnsignedWidth(Run->Count);
        StepWidth = 0;
        if (Run->Lcn != NV_HOLE)
        {
            Step = (LONGLONG)(Run->Lcn - Previous);
            StepWidth = NvSignedWidth(Step);
            Previous = Run->Lcn;
        }
        if (1 + CountWidth + StepWidth > Limit - Used)
            break;

        if (Target)
        {
            Target[Used - 1] = (UCHAR)(CountWidth | (StepWidth << 4));
            NvPut(Target + Used, CountWidth, Run->Count);
            NvPut(Target + Used + CountWidth, StepWidth, (ULONGLONG)Step);
        }
        Used += 1 + CountWidth + StepWidth;
    }

    if (Target)
        Target[Used - 1] = 0;
    *Done = i - First;
    return Used;
}

static
NTSTATUS
NvDecodeRuns(
    _In_ PNV_VOLUME Volume,
    _In_reads_bytes_(Length) const UCHAR* Source,
    _In_ ULONG Length,
    _Inout_ PNV_RUNS Runs)
{
    ULONGLONG Lcn = 0, Count, Step;
    ULONG CountWidth, StepWidth, Offset = 0;
    NTSTATUS Status;

    for (;;)
    {
        if (Offset >= Length)
            return STATUS_FILE_CORRUPT_ERROR;
        if (Source[Offset] == 0)
            return STATUS_SUCCESS;

        CountWidth = Source[Offset] & 0x0F;
        StepWidth = Source[Offset] >> 4;
        if (CountWidth == 0 || CountWidth > 8 || StepWidth > 8 || CountWidth + StepWidth >= Length - Offset)
            return STATUS_FILE_CORRUPT_ERROR;

        Count = NvGet(Source + Offset + 1, CountWidth);
        Step = NvGet(Source + Offset + 1 + CountWidth, StepWidth);
        Offset += 1 + CountWidth + StepWidth;

        if (StepWidth != 0 && StepWidth < 8 && (Step >> (StepWidth * 8 - 1)) != 0)
            Step |= ~0ULL << (StepWidth * 8);
        Lcn += Step;

        if (Count == 0 ||
            Count > ((ULONGLONG)MAXLONGLONG >> Volume->ClusterShift) - Runs->Clusters ||
            (StepWidth != 0 && (Lcn >= Volume->ClusterCount || Count > Volume->ClusterCount - Lcn)))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        Status = NvAppendRun(Runs, StepWidth != 0 ? Lcn : NV_HOLE, Count);
        if (!NT_SUCCESS(Status))
            return Status;
    }
}

NTSTATUS
NvTransfer(
    _In_ PNV_VOLUME Volume,
    _In_ const NV_RUNS* Runs,
    _In_ ULONGLONG Offset,
    _Inout_ PUCHAR Buffer,
    _In_ ULONG Length,
    _In_ BOOLEAN Write)
{
    ULONGLONG Bytes;
    ULONG Chunk, i;

    for (i = 0; Length != 0 && i < Runs->Count; i++)
    {
        const NV_RUN* Run = &Runs->Run[i];

        Bytes = Run->Count << Volume->ClusterShift;
        if (Offset >= Bytes)
        {
            Offset -= Bytes;
            continue;
        }

        Chunk = (ULONG)min((ULONGLONG)Length, Bytes - Offset);
        if (Run->Lcn == NV_HOLE)
        {
            if (Write)
                return STATUS_NOT_SUPPORTED;
            RtlZeroMemory(Buffer, Chunk);
        }
        else if (Write)
        {
            Volume->Written = TRUE;
            if (!DkWrite(&Volume->Device, (Run->Lcn << Volume->ClusterShift) + Offset, Chunk, Buffer))
            {
                Volume->Failure = STATUS_UNEXPECTED_IO_ERROR;
                return STATUS_UNEXPECTED_IO_ERROR;
            }
        }
        else if (!DkRead(&Volume->Device, (Run->Lcn << Volume->ClusterShift) + Offset, Chunk, Buffer))
        {
            return STATUS_UNEXPECTED_IO_ERROR;
        }

        Buffer += Chunk;
        Length -= Chunk;
        Offset = 0;
    }

    return Length == 0 ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR;
}

NTSTATUS
NvZeroRange(
    _In_ PNV_VOLUME Volume,
    _In_ const NV_RUNS* Runs,
    _In_ ULONGLONG Offset,
    _In_ ULONGLONG Length)
{
    ULONG Limit = (ULONG)min(Length, (ULONGLONG)NV_COPY_BYTES);
    NTSTATUS Status = STATUS_SUCCESS;
    PUCHAR Zeros;
    ULONG Chunk;

    if (Length == 0)
        return STATUS_SUCCESS;

    Zeros = NvAllocate(Limit);
    if (!Zeros)
        return STATUS_NO_MEMORY;

    for (; NT_SUCCESS(Status) && Length != 0; Length -= Chunk)
    {
        Chunk = (ULONG)min(Length, (ULONGLONG)Limit);
        Status = NvTransfer(Volume, Runs, Offset, Zeros, Chunk, TRUE);
        Offset += Chunk;
    }
    NvFree(Zeros);
    return Status;
}

/* ---- Free clusters ---- */

static
NTSTATUS
NvLoadWindow(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Cluster)
{
    PNV_ATTR Bits = NvFindAttr(Volume->Bitmap, NV_TYPE_DATA, NULL);
    ULONGLONG Start = Cluster / 8 / NV_WINDOW_BYTES * NV_WINDOW_BYTES;
    ULONGLONG Total = (Volume->ClusterCount + 7) / 8;
    ULONG Length;
    NTSTATUS Status;

    ASSERT(Cluster < Volume->ClusterCount);

    if (Volume->WindowLength != 0 && Volume->WindowStart == Start)
        return STATUS_SUCCESS;
    if (!Bits || Bits->Resident || Bits->DataSize < Total)
        return STATUS_FILE_CORRUPT_ERROR;

    Length = (ULONG)min(Total - Start, (ULONGLONG)NV_WINDOW_BYTES);
    Volume->WindowLength = 0;
    Status = NvTransfer(Volume, &Bits->Runs, Start, Volume->Window, Length, FALSE);
    if (NT_SUCCESS(Status))
    {
        Volume->WindowStart = Start;
        Volume->WindowLength = Length;
    }
    return Status;
}

static
BOOLEAN
NvWindowBit(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Cluster)
{
    ULONGLONG Byte = Cluster / 8 - Volume->WindowStart;

    ASSERT(Byte < Volume->WindowLength);
    return (Volume->Window[Byte] >> (Cluster % 8)) & 1;
}

NTSTATUS
NvMarkClusters(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Lcn,
    _In_ ULONGLONG Count,
    _In_ BOOLEAN Used)
{
    PNV_ATTR Bits = NvFindAttr(Volume->Bitmap, NV_TYPE_DATA, NULL);
    ULONGLONG End = Lcn + Count, Stop;
    ULONG First, Last;
    NTSTATUS Status;

    if (End < Lcn || End > Volume->ClusterCount)
        return STATUS_FILE_CORRUPT_ERROR;

    while (Lcn < End)
    {
        Status = NvLoadWindow(Volume, Lcn);
        if (!NT_SUCCESS(Status))
            return Status;

        Stop = min(End, (Volume->WindowStart + Volume->WindowLength) * 8);
        First = (ULONG)(Lcn / 8 - Volume->WindowStart);
        Last = (ULONG)((Stop - 1) / 8 - Volume->WindowStart);
        for (; Lcn < Stop; Lcn++)
        {
            PUCHAR Byte = &Volume->Window[Lcn / 8 - Volume->WindowStart];

            if (Used)
                *Byte |= (UCHAR)(1 << (Lcn % 8));
            else
                *Byte &= (UCHAR)~(1 << (Lcn % 8));
        }

        First = First / Volume->SectorSize * Volume->SectorSize;
        Last = min(NV_ALIGN(Last + 1, Volume->SectorSize), Volume->WindowLength);
        Status = NvTransfer(Volume, &Bits->Runs, Volume->WindowStart + First, Volume->Window + First, Last - First, TRUE);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

/* Frees everything past the first Keep clusters */
VOID
NvReleaseRuns(
    _In_ PNV_VOLUME Volume,
    _Inout_ PNV_RUNS Runs,
    _In_ ULONGLONG Keep)
{
    ULONGLONG Excess, Part;
    PNV_RUN Run;

    while (Runs->Clusters > Keep)
    {
        ASSERT(Runs->Count != 0);
        Excess = Runs->Clusters - Keep;
        Run = &Runs->Run[Runs->Count - 1];
        Part = min(Excess, Run->Count);
        Run->Count -= Part;
        Runs->Clusters -= Part;

        /* A cluster that stays marked is only lost space, and a failed write already stops the volume */
        if (Run->Lcn != NV_HOLE)
            (VOID)NvMarkClusters(Volume, Run->Lcn + Run->Count, Part, FALSE);
        if (Run->Count == 0)
            Runs->Count--;
    }
    if (Keep == 0)
        NvClearRuns(Runs);
}

NTSTATUS
NvClaimClusters(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Count,
    _In_ ULONGLONG Hint,
    _Inout_ PNV_RUNS Runs)
{
    ULONGLONG Kept = Runs->Clusters, Goal = Runs->Clusters + Count;
    ULONGLONG Smallest = min(Count, (ULONGLONG)NV_LARGE_RUN);
    ULONGLONG Cursor, Scanned, Start, Length;
    BOOLEAN Hinted = Hint != 0, Append = Hinted;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!Hinted || Hint >= Volume->ClusterCount)
        Hint = Volume->NextCluster;

    /* The first pass takes only long runs, the second whatever is left */
    for (;;)
    {
        Cursor = Hint < Volume->ClusterCount ? Hint : 0;
        for (Scanned = 0; Runs->Clusters < Goal && Scanned < Volume->ClusterCount;)
        {
            Status = NvLoadWindow(Volume, Cursor);
            if (!NT_SUCCESS(Status))
                goto Failed;

            Start = Cursor;
            for (Length = 0; Cursor < Volume->ClusterCount && Length < Goal - Runs->Clusters; Cursor++, Length++)
            {
                Status = NvLoadWindow(Volume, Cursor);
                if (!NT_SUCCESS(Status))
                    goto Failed;
                if (NvWindowBit(Volume, Cursor))
                    break;
            }

            if (Length != 0 && (Length >= min(Smallest, Goal - Runs->Clusters) || (Append && Start == Hint)))
            {
                Status = NvMarkClusters(Volume, Start, Length, TRUE);
                if (!NT_SUCCESS(Status))
                    goto Failed;
                Status = NvAppendRun(Runs, Start, Length);
                if (!NT_SUCCESS(Status))
                {
                    (VOID)NvMarkClusters(Volume, Start, Length, FALSE);
                    goto Failed;
                }
            }

            if (Length == 0)
            {
                Cursor++;
                while (Cursor < Volume->ClusterCount &&
                       Cursor % 8 == 0 &&
                       Cursor / 8 - Volume->WindowStart < Volume->WindowLength &&
                       Volume->Window[Cursor / 8 - Volume->WindowStart] == 0xFF)
                {
                    Cursor += 8;
                }
            }
            Scanned += Cursor - Start;
            if (Cursor >= Volume->ClusterCount)
                Cursor = 0;
        }

        if (Runs->Clusters >= Goal)
            break;
        if (Smallest <= 1)
        {
            Status = STATUS_DISK_FULL;
            goto Failed;
        }
        Smallest = 1;
        Append = FALSE;
    }

    ASSERT(Runs->Clusters == Goal);
    if (Count != 0)
    {
        Cursor = Runs->Run[Runs->Count - 1].Lcn + Runs->Run[Runs->Count - 1].Count;
        if (!Hinted || Cursor > Volume->NextCluster)
            Volume->NextCluster = Cursor;
    }
    return STATUS_SUCCESS;

Failed:
    NvReleaseRuns(Volume, Runs, Kept);
    return Status;
}

NTSTATUS
NvCountFree(
    _In_ PNV_VOLUME Volume,
    _Out_ PULONGLONG Free)
{
    ULONGLONG Cluster;
    NTSTATUS Status;

    *Free = 0;
    for (Cluster = 0; Cluster < Volume->ClusterCount; Cluster++)
    {
        Status = NvLoadWindow(Volume, Cluster);
        if (!NT_SUCCESS(Status))
            return Status;
        while (Cluster % 8 == 0 &&
               Cluster + 8 <= Volume->ClusterCount &&
               Cluster / 8 - Volume->WindowStart < Volume->WindowLength &&
               (Volume->Window[Cluster / 8 - Volume->WindowStart] == 0 ||
                Volume->Window[Cluster / 8 - Volume->WindowStart] == 0xFF))
        {
            if (Volume->Window[Cluster / 8 - Volume->WindowStart] == 0)
                *Free += 8;
            Cluster += 8;
        }
        if (Cluster >= Volume->ClusterCount)
            break;
        if (Cluster / 8 - Volume->WindowStart >= Volume->WindowLength)
        {
            Cluster--;
            continue;
        }
        if (!NvWindowBit(Volume, Cluster))
            (*Free)++;
    }
    return STATUS_SUCCESS;
}

/* ---- File records ---- */

static
ULONG
NvRecordHead(
    _In_ PNV_VOLUME Volume)
{
    return NV_ALIGN(NV_RECORD_FIXED + (Volume->RecordSize / Volume->Stride + 1) * 2, 8);
}

static
VOID
NvStartRecord(
    _In_ PNV_VOLUME Volume,
    _Out_ PUCHAR Record,
    _In_ ULONGLONG Number,
    _In_ ULONG Sequence,
    _In_ ULONG Flags)
{
    ULONG Head = NvRecordHead(Volume);

    RtlZeroMemory(Record, Volume->RecordSize);
    RtlCopyMemory(Record, "FILE", 4);
    NvPut(Record + 0x04, 2, NV_RECORD_FIXED);
    NvPut(Record + 0x06, 2, Volume->RecordSize / Volume->Stride + 1);
    NvPut(Record + 0x10, 2, Sequence);
    NvPut(Record + 0x14, 2, Head);
    NvPut(Record + 0x16, 2, Flags);
    NvPut(Record + 0x18, 4, Head + NV_RECORD_TAIL);
    NvPut(Record + 0x1C, 4, Volume->RecordSize);
    NvPut(Record + 0x2C, 4, Number);
    NvPut(Record + Head, 4, NV_TYPE_END);
}

static
NTSTATUS
NvWriteRecord(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Number,
    _Inout_ PUCHAR Record)
{
    NTSTATUS Status;

    NvProtect(Volume, Record, Volume->RecordSize);
    Status = NvTransfer(Volume, &Volume->MftData->Runs, Number * Volume->RecordSize, Record, Volume->RecordSize, TRUE);
    if (NT_SUCCESS(Status) && Number < max((ULONG)NV_MIRROR_RECORDS, Volume->ClusterSize / Volume->RecordSize) &&
        !DkWrite(&Volume->Device,
                 (Volume->MirrorLcn << Volume->ClusterShift) + Number * Volume->RecordSize,
                 Volume->RecordSize,
                 Record))
    {
        Volume->Failure = STATUS_UNEXPECTED_IO_ERROR;
        Status = STATUS_UNEXPECTED_IO_ERROR;
    }
    return Status;
}

static
NTSTATUS
NvReadRecord(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Number,
    _Out_ PUCHAR Record)
{
    NTSTATUS Status;

    if (!Volume->MftData || Number >= Volume->MftData->ValidSize / Volume->RecordSize)
        return STATUS_FILE_CORRUPT_ERROR;

    Status = NvTransfer(Volume, &Volume->MftData->Runs, Number * Volume->RecordSize, Record, Volume->RecordSize, FALSE);
    if (NT_SUCCESS(Status) && !NvUnprotect(Volume, Record, Volume->RecordSize, "FILE"))
        Status = STATUS_FILE_CORRUPT_ERROR;
    return Status;
}

NTSTATUS
NvWriteBlankRecords(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG First,
    _In_ ULONGLONG Count)
{
    PUCHAR Record = NvAllocate(Volume->RecordSize);
    NTSTATUS Status = Record ? STATUS_SUCCESS : STATUS_NO_MEMORY;

    for (; NT_SUCCESS(Status) && Count != 0; First++, Count--)
    {
        NvStartRecord(Volume, Record, First, 1, 0);
        Status = NvWriteRecord(Volume, First, Record);
    }
    NvFree(Record);
    return Status;
}

static
NTSTATUS
NvSetRecordBit(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Number,
    _In_ BOOLEAN Used)
{
    PNV_ATTR Bits = NvFindAttr(Volume->Mft, NV_TYPE_BITMAP, NULL);
    ULONG Byte = (ULONG)(Number / 8);

    ASSERT(Byte < Volume->MftBitBytes);

    if (Used)
        Volume->MftBits[Byte] |= (UCHAR)(1 << (Number % 8));
    else
        Volume->MftBits[Byte] &= (UCHAR)~(1 << (Number % 8));

    if (!Bits)
        return STATUS_FILE_CORRUPT_ERROR;
    if (Bits->Resident)
    {
        Bits->Value[Byte] = Volume->MftBits[Byte];
        return NvStoreFile(Volume->Mft);
    }
    return NvTransfer(Volume, &Bits->Runs, Byte, &Volume->MftBits[Byte], 1, TRUE);
}

static
NTSTATUS
NvGrowMft(
    _In_ PNV_VOLUME Volume)
{
    PNV_ATTR Data = Volume->MftData;
    PNV_ATTR Bits = NvFindAttr(Volume->Mft, NV_TYPE_BITMAP, NULL);
    ULONGLONG OldClusters = Data->Runs.Clusters;
    ULONGLONG OldRecords = Data->DataSize / Volume->RecordSize;
    ULONGLONG Clusters = NV_ALIGN((ULONGLONG)NV_GROW_RECORDS * Volume->RecordSize, Volume->ClusterSize) >> Volume->ClusterShift;
    ULONGLONG Hint = 0, NewRecords;
    ULONG BitBytes;
    PUCHAR Larger;
    NTSTATUS Status;

    if (!Bits || Data->Runs.Count == 0 || Data->Runs.Clusters << Volume->ClusterShift != Data->DataSize)
        return STATUS_FILE_CORRUPT_ERROR;

    Hint = Data->Runs.Run[Data->Runs.Count - 1].Lcn + Data->Runs.Run[Data->Runs.Count - 1].Count;
    Status = NvClaimClusters(Volume, Clusters, Hint, &Data->Runs);
    if (!NT_SUCCESS(Status))
        return Status;

    NewRecords = (Data->Runs.Clusters << Volume->ClusterShift) / Volume->RecordSize;
    BitBytes = (ULONG)NV_ALIGN((NewRecords + 7) / 8, 8);
    Larger = NvAllocate(BitBytes);
    if (!Larger)
    {
        Status = STATUS_NO_MEMORY;
        goto Failed;
    }
    RtlCopyMemory(Larger, Volume->MftBits, min(Volume->MftBitBytes, BitBytes));

    Status = NvWriteBlankRecords(Volume, OldRecords, NewRecords - OldRecords);
    if (NT_SUCCESS(Status) && BitBytes > Volume->MftBitBytes)
        Status = NvSetValue(Volume->Mft, Bits, Larger, BitBytes);
    if (!NT_SUCCESS(Status))
    {
        NvFree(Larger);
        goto Failed;
    }

    if (BitBytes > Volume->MftBitBytes)
    {
        NvFree(Volume->MftBits);
        Volume->MftBits = Larger;
        Volume->MftBitBytes = BitBytes;
    }
    else
    {
        NvFree(Larger);
    }
    Data->DataSize = NewRecords * Volume->RecordSize;
    Data->ValidSize = Data->DataSize;

    /* The model already describes the new clusters, so a store that fails here cannot be taken back */
    Status = NvStoreFile(Volume->Mft);
    if (!NT_SUCCESS(Status))
        Volume->Failure = Status;
    return Status;

Failed:
    NvReleaseRuns(Volume, &Data->Runs, OldClusters);
    return Status;
}

NTSTATUS
NvClaimRecord(
    _In_ PNV_VOLUME Volume,
    _In_ BOOLEAN ForMft,
    _Out_ PULONGLONG Reference)
{
    ULONGLONG Records, Number, End;
    ULONG Sequence = 1;
    PUCHAR Record;
    NTSTATUS Status;

    *Reference = 0;
    for (;;)
    {
        Records = Volume->MftData->DataSize / Volume->RecordSize;
        Number = ForMft ? NV_RECORD_SPARE : max(Volume->NextRecord, (ULONG)NV_RECORD_FIRST_USER);
        End = ForMft ? NV_RECORD_FIRST_USER : min(Records, (ULONGLONG)Volume->MftBitBytes * 8);
        while (Number < End && (Volume->MftBits[Number / 8] >> (Number % 8)) & 1)
            Number++;
        if (Number < End)
            break;
        if (ForMft)
            return STATUS_DISK_FULL;

        Status = NvGrowMft(Volume);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Record = NvAllocate(Volume->RecordSize);
    if (!Record)
        return STATUS_NO_MEMORY;

    if (NT_SUCCESS(NvReadRecord(Volume, Number, Record)))
    {
        /* A free bit under a record in use means the bitmap cannot be trusted */
        if ((NvGet(Record + 0x16, 2) & NV_FILE_IN_USE) != 0)
        {
            NvFree(Record);
            return STATUS_FILE_CORRUPT_ERROR;
        }
        Sequence = (ULONG)NvGet(Record + 0x10, 2);
        if (Sequence == 0)
            Sequence = 1;
    }
    NvFree(Record);

    Status = NvSetRecordBit(Volume, Number, TRUE);
    if (NT_SUCCESS(Status))
    {
        *Reference = NV_REFERENCE(Number, Sequence);
        if (!ForMft)
            Volume->NextRecord = (ULONG)Number + 1;
    }
    return Status;
}

NTSTATUS
NvReleaseRecord(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Reference)
{
    ULONGLONG Number = NV_NUMBER(Reference);
    ULONG Sequence = ((ULONG)(Reference >> 48) + 1) & 0xFFFF;
    PUCHAR Record = NvAllocate(Volume->RecordSize);
    NTSTATUS Status;

    if (!Record)
        return STATUS_NO_MEMORY;

    NvStartRecord(Volume, Record, Number, Sequence != 0 ? Sequence : 1, 0);
    Status = NvWriteRecord(Volume, Number, Record);
    NvFree(Record);
    if (NT_SUCCESS(Status))
        Status = NvSetRecordBit(Volume, Number, FALSE);
    if (NT_SUCCESS(Status) && Number >= NV_RECORD_FIRST_USER && Number < Volume->NextRecord)
        Volume->NextRecord = (ULONG)Number;
    return Status;
}

/* ---- The attributes of a file in memory ---- */

static
VOID
NvFreeAttr(
    _In_ PNV_ATTR Attr)
{
    NvFree(Attr->Value);
    NvClearRuns(&Attr->Runs);
    NvFree(Attr);
}

static
VOID
NvFreeAttrs(
    _Inout_ PNV_ATTR* First)
{
    PNV_ATTR Attr;

    while ((Attr = *First) != NULL)
    {
        *First = Attr->Next;
        NvFreeAttr(Attr);
    }
}

static
LONG
NvCompareNames(
    _In_ PNV_VOLUME Volume,
    _In_ const NV_ATTR* First,
    _In_ const NV_ATTR* Second)
{
    WCHAR Left, Right;
    ULONG i;

    for (i = 0; i < First->NameChars && i < Second->NameChars; i++)
    {
        Left = Volume->UpCase ? Volume->UpCase[First->Name[i]] : First->Name[i];
        Right = Volume->UpCase ? Volume->UpCase[Second->Name[i]] : Second->Name[i];
        if (Left != Right)
            return Left < Right ? -1 : 1;
    }
    return (LONG)First->NameChars - (LONG)Second->NameChars;
}

static
BOOLEAN
NvAttrIsNamed(
    _In_ const NV_ATTR* Attr,
    _In_opt_ PCSTR Name)
{
    ULONG i;

    for (i = 0; i < Attr->NameChars; i++)
    {
        if (!Name || Name[i] == ANSI_NULL || Attr->Name[i] != (UCHAR)Name[i])
            return FALSE;
    }
    return !Name || Name[i] == ANSI_NULL;
}

PNV_ATTR
NvFindAttr(
    _In_ PNV_FILE File,
    _In_ ULONG Type,
    _In_opt_ PCSTR Name)
{
    PNV_ATTR Attr;

    for (Attr = File->Attributes; Attr; Attr = Attr->Next)
    {
        if (Attr->Type == Type && NvAttrIsNamed(Attr, Name))
            return Attr;
    }
    return NULL;
}

static
VOID
NvLinkAttr(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr)
{
    PNV_ATTR* Link = &File->Attributes;

    while (*Link &&
           ((*Link)->Type < Attr->Type ||
            ((*Link)->Type == Attr->Type && NvCompareNames(File->Volume, *Link, Attr) <= 0)))
    {
        Link = &(*Link)->Next;
    }
    Attr->Next = *Link;
    *Link = Attr;
}

PNV_ATTR
NvAddAttr(
    _In_ PNV_FILE File,
    _In_ ULONG Type,
    _In_opt_ PCSTR Name,
    _In_reads_bytes_opt_(Length) const VOID* Value,
    _In_ ULONG Length)
{
    ULONG Chars = 0;
    PNV_ATTR Attr;

    while (Name && Name[Chars] != ANSI_NULL)
        Chars++;

    Attr = NvAllocate(sizeof(*Attr) + Chars * sizeof(WCHAR));
    if (!Attr)
        return NULL;

    Attr->Type = Type;
    Attr->NameChars = Chars;
    while (Chars-- != 0)
        Attr->Name[Chars] = (UCHAR)Name[Chars];

    Attr->Resident = TRUE;
    Attr->Value = NvAllocate(Length);
    if (!Attr->Value)
    {
        NvFree(Attr);
        return NULL;
    }
    if (Value)
        RtlCopyMemory(Attr->Value, Value, Length);
    Attr->ValueLength = Length;
    Attr->DataSize = Length;
    Attr->ValidSize = Length;
    NvLinkAttr(File, Attr);
    return Attr;
}

VOID
NvRemoveAttr(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr)
{
    PNV_ATTR* Link = &File->Attributes;

    while (*Link != Attr)
    {
        ASSERT(*Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = Attr->Next;
    NvFreeAttr(Attr);
}

static
NTSTATUS
NvParseAttr(
    _In_ PNV_VOLUME Volume,
    _In_reads_bytes_(Length) const UCHAR* Source,
    _In_ ULONG Length,
    _Out_ PNV_ATTR* Result)
{
    ULONG NameOffset = (ULONG)NvGet(Source + 0x0A, 2);
    ULONG Chars = Source[9], Offset, i;
    ULONGLONG Highest;
    NTSTATUS Status = STATUS_FILE_CORRUPT_ERROR;
    PNV_ATTR Attr;

    *Result = NULL;
    if (Source[8] > 1 || (Chars != 0 && (NameOffset > Length || Chars * 2 > Length - NameOffset)))
        return STATUS_FILE_CORRUPT_ERROR;

    Attr = NvAllocate(sizeof(*Attr) + Chars * sizeof(WCHAR));
    if (!Attr)
        return STATUS_NO_MEMORY;

    Attr->Type = (ULONG)NvGet(Source, 4);
    Attr->Flags = (ULONG)NvGet(Source + 0x0C, 2);
    Attr->Instance = (ULONG)NvGet(Source + 0x0E, 2);
    Attr->Resident = Source[8] == 0;
    Attr->NameChars = Chars;
    for (i = 0; i < Chars; i++)
        Attr->Name[i] = (WCHAR)NvGet(Source + NameOffset + i * 2, 2);

    if (Attr->Resident)
    {
        Attr->ValueLength = (ULONG)NvGet(Source + 0x10, 4);
        Offset = (ULONG)NvGet(Source + 0x14, 2);
        Attr->Indexed = Source[0x16] & 1;
        if (Offset > Length || Attr->ValueLength > Length - Offset)
            goto Failed;
        Attr->Value = NvAllocate(Attr->ValueLength);
        if (!Attr->Value)
        {
            Status = STATUS_NO_MEMORY;
            goto Failed;
        }
        RtlCopyMemory(Attr->Value, Source + Offset, Attr->ValueLength);
        Attr->DataSize = Attr->ValueLength;
        Attr->ValidSize = Attr->ValueLength;
    }
    else
    {
        if (Length < NV_PLAIN_HEAD)
            goto Failed;
        Attr->LowestVcn = NvGet(Source + 0x10, 8);
        Highest = NvGet(Source + 0x18, 8);
        Offset = (ULONG)NvGet(Source + 0x20, 2);
        Attr->Unit = Source[0x22];
        Attr->DataSize = NvGet(Source + 0x30, 8);
        Attr->ValidSize = NvGet(Source + 0x38, 8);
        if (Offset > Length)
            goto Failed;
        Status = NvDecodeRuns(Volume, Source + Offset, Length - Offset, &Attr->Runs);
        if (!NT_SUCCESS(Status))
            goto Failed;
        Status = STATUS_FILE_CORRUPT_ERROR;
        if (Highest + 1 != Attr->LowestVcn + Attr->Runs.Clusters)
            goto Failed;
        if (Attr->LowestVcn == 0 &&
            (Attr->ValidSize > Attr->DataSize || Attr->DataSize > NvGet(Source + 0x28, 8) || Attr->Unit > 8))
        {
            goto Failed;
        }
    }

    *Result = Attr;
    return STATUS_SUCCESS;

Failed:
    NvFreeAttr(Attr);
    return Status;
}

static
NTSTATUS
NvParseRecord(
    _In_ PNV_VOLUME Volume,
    _In_ const UCHAR* Record,
    _In_ ULONGLONG Number,
    _Inout_ PNV_ATTR* Pieces)
{
    ULONG Used = (ULONG)NvGet(Record + 0x18, 4);
    ULONG Offset = (ULONG)NvGet(Record + 0x14, 2);
    ULONG Length;
    PNV_ATTR Attr;
    NTSTATUS Status;

    while (*Pieces)
        Pieces = &(*Pieces)->Next;

    if (Used > Volume->RecordSize || Offset < NV_RECORD_FIXED)
        return STATUS_FILE_CORRUPT_ERROR;

    for (;; Offset += Length)
    {
        if (Offset > Used || Used - Offset < 4)
            return STATUS_FILE_CORRUPT_ERROR;
        if (NvGet(Record + Offset, 4) == NV_TYPE_END)
            return STATUS_SUCCESS;
        if (Used - Offset < NV_RESIDENT_HEAD)
            return STATUS_FILE_CORRUPT_ERROR;

        Length = (ULONG)NvGet(Record + Offset + 4, 4);
        if (Length < NV_RESIDENT_HEAD || Length % 8 != 0 || Length > Used - Offset)
            return STATUS_FILE_CORRUPT_ERROR;

        Status = NvParseAttr(Volume, Record + Offset, Length, &Attr);
        if (!NT_SUCCESS(Status))
            return Status;
        Attr->Home = Number;
        *Pieces = Attr;
        Pieces = &Attr->Next;
    }
}

static
NTSTATUS
NvAddExtension(
    _In_ PNV_FILE File,
    _In_ ULONGLONG Reference)
{
    PULONGLONG Larger = NvAllocate((File->ExtensionCount + 1) * sizeof(*Larger));

    if (!Larger)
        return STATUS_NO_MEMORY;
    if (File->ExtensionCount != 0)
        RtlCopyMemory(Larger, File->Extensions, File->ExtensionCount * sizeof(*Larger));
    Larger[File->ExtensionCount++] = Reference;
    NvFree(File->Extensions);
    File->Extensions = Larger;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NvLoadExtension(
    _In_ PNV_FILE File,
    _In_ ULONGLONG Reference,
    _Inout_ PNV_ATTR* Pieces)
{
    PNV_VOLUME Volume = File->Volume;
    PUCHAR Record;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < File->ExtensionCount; i++)
    {
        if (File->Extensions[i] == Reference)
            return STATUS_SUCCESS;
    }

    Record = NvAllocate(Volume->RecordSize);
    if (!Record)
        return STATUS_NO_MEMORY;

    Status = NvReadRecord(Volume, NV_NUMBER(Reference), Record);
    if (NT_SUCCESS(Status) &&
        ((NvGet(Record + 0x16, 2) & NV_FILE_IN_USE) == 0 ||
         NvGet(Record + 0x10, 2) != Reference >> 48 ||
         NV_NUMBER(NvGet(Record + 0x20, 8)) != File->Number))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
    }
    if (NT_SUCCESS(Status))
        Status = NvParseRecord(Volume, Record, NV_NUMBER(Reference), Pieces);
    if (NT_SUCCESS(Status))
        Status = NvAddExtension(File, Reference);
    NvFree(Record);
    return Status;
}

/* Moves one piece out of the loaded records into the model, or joins it to the attribute it continues */
static
NTSTATUS
NvAdoptPiece(
    _In_ PNV_FILE File,
    _Inout_ PNV_ATTR* Pieces,
    _In_ ULONGLONG Home,
    _In_ ULONG Type,
    _In_ ULONG Instance)
{
    PNV_ATTR Piece, Whole;
    NTSTATUS Status;

    while (*Pieces && ((*Pieces)->Home != Home || (*Pieces)->Type != Type || (*Pieces)->Instance != Instance))
        Pieces = &(*Pieces)->Next;
    Piece = *Pieces;
    if (!Piece)
        return STATUS_FILE_CORRUPT_ERROR;
    *Pieces = Piece->Next;
    Piece->Next = NULL;

    if (Piece->Resident || Piece->LowestVcn == 0)
    {
        NvLinkAttr(File, Piece);
        if (File->Number == NV_RECORD_MFT && Type == NV_TYPE_DATA && Piece->NameChars == 0)
            File->Volume->MftData = Piece;
        return STATUS_SUCCESS;
    }

    for (Whole = File->Attributes; Whole; Whole = Whole->Next)
    {
        if (Whole->Type == Type && !Whole->Resident &&
            NvCompareNames(File->Volume, Whole, Piece) == 0 &&
            Whole->Runs.Clusters == Piece->LowestVcn)
        {
            break;
        }
    }
    Status = Whole ? NvJoinRuns(&Whole->Runs, &Piece->Runs) : STATUS_FILE_CORRUPT_ERROR;
    NvFreeAttr(Piece);
    return Status;
}

static
NTSTATUS
NvLoadAttributes(
    _In_ PNV_FILE File,
    _In_ const UCHAR* Record)
{
    PNV_ATTR Pieces = NULL, List;
    PUCHAR Entries = NULL;
    ULONG Size = 0, Offset, Length;
    NTSTATUS Status;

    Status = NvParseRecord(File->Volume, Record, File->Number, &Pieces);
    if (!NT_SUCCESS(Status))
        goto Done;

    for (List = Pieces; List && List->Type != NV_TYPE_LIST; List = List->Next)
        ;

    if (!List)
    {
        while (NT_SUCCESS(Status) && Pieces)
        {
            if (!Pieces->Resident && Pieces->LowestVcn != 0)
                Status = STATUS_FILE_CORRUPT_ERROR;
            else
                Status = NvAdoptPiece(File, &Pieces, File->Number, Pieces->Type, Pieces->Instance);
        }
        goto Done;
    }

    Status = STATUS_FILE_CORRUPT_ERROR;
    if (List->DataSize > NV_LIST_LIMIT || (!List->Resident && List->ValidSize != List->DataSize))
        goto Done;
    Size = (ULONG)List->DataSize;
    Entries = NvAllocate(Size);
    if (!Entries)
    {
        Status = STATUS_NO_MEMORY;
        goto Done;
    }
    if (List->Resident)
        RtlCopyMemory(Entries, List->Value, Size);
    else if (!NT_SUCCESS(NvTransfer(File->Volume, &List->Runs, 0, Entries, Size, FALSE)))
        goto Done;
    File->ListRuns = List->Runs;
    RtlZeroMemory(&List->Runs, sizeof(List->Runs));

    Status = STATUS_SUCCESS;
    for (Offset = 0; NT_SUCCESS(Status) && Offset < Size; Offset += Length)
    {
        PUCHAR Entry = Entries + Offset;
        ULONGLONG Reference;

        Length = Size - Offset >= NV_LIST_FIXED ? (ULONG)NvGet(Entry + 4, 2) : 0;
        if (Length < NV_LIST_FIXED || Length > Size - Offset)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            break;
        }
        Reference = NvGet(Entry + 0x10, 8);
        if (NV_NUMBER(Reference) != File->Number)
            Status = NvLoadExtension(File, Reference, &Pieces);
        if (NT_SUCCESS(Status))
        {
            Status = NvAdoptPiece(File,
                                  &Pieces,
                                  NV_NUMBER(Reference),
                                  (ULONG)NvGet(Entry, 4),
                                  (ULONG)NvGet(Entry + 0x18, 2));
        }
    }

    /* Storing the file would drop an attribute that its own list does not name */
    if (NT_SUCCESS(Status) && (!Pieces || Pieces->Type != NV_TYPE_LIST || Pieces->Next))
        Status = STATUS_FILE_CORRUPT_ERROR;

Done:
    NvFreeAttrs(&Pieces);
    NvFree(Entries);
    return Status;
}

static
VOID
NvDestroyFile(
    _In_ PNV_FILE File)
{
    ASSERT(!File->Listed);

    NvFreeAttrs(&File->Attributes);
    NvClearRuns(&File->ListRuns);
    NvFree(File->Extensions);
    NvFree(File->Decoded);
    if (File->Backing)
        FwFreePages(File->Backing, (SIZE_T)File->BackingSize);
    NvFree(File);
}

PNV_FILE
NvNewFile(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Reference,
    _In_ ULONG Flags)
{
    PNV_FILE File = NvAllocate(sizeof(*File));

    if (File)
    {
        File->Volume = Volume;
        File->References = 1;
        File->Number = NV_NUMBER(Reference);
        File->Sequence = (ULONG)(Reference >> 48);
        File->Flags = Flags | NV_FILE_IN_USE;
        File->DecodedUnit = NV_HOLE;
        File->Listed = TRUE;
        File->Next = Volume->Files;
        Volume->Files = File;
    }
    return File;
}

VOID
NvForgetFile(
    _In_ PNV_FILE File)
{
    PNV_FILE* Link = &File->Volume->Files;

    if (!File->Listed)
        return;
    while (*Link != File)
    {
        ASSERT(*Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = File->Next;
    File->Listed = FALSE;
}

VOID
NvCloseFile(
    _In_opt_ PNV_FILE File)
{
    if (!File)
        return;

    ASSERT(File->References != 0);
    if (--File->References == 0)
    {
        NvForgetFile(File);
        NvDestroyFile(File);
    }
}

NTSTATUS
NvOpenFile(
    _In_ PNV_VOLUME Volume,
    _In_ ULONGLONG Reference,
    _Out_ PNV_FILE* Result)
{
    ULONG Sequence = (ULONG)(Reference >> 48);
    PNV_FILE File;
    PUCHAR Record;
    NTSTATUS Status;

    *Result = NULL;
    for (File = Volume->Files; File; File = File->Next)
    {
        if (File->Number == NV_NUMBER(Reference))
        {
            if (Sequence != 0 && Sequence != File->Sequence)
                return STATUS_FILE_CORRUPT_ERROR;
            File->References++;
            *Result = File;
            return STATUS_SUCCESS;
        }
    }

    Record = NvAllocate(Volume->RecordSize);
    if (!Record)
        return STATUS_NO_MEMORY;

    Status = NvReadRecord(Volume, NV_NUMBER(Reference), Record);
    if (NT_SUCCESS(Status) &&
        ((NvGet(Record + 0x16, 2) & NV_FILE_IN_USE) == 0 ||
         NvGet(Record + 0x20, 8) != 0 ||
         (Sequence != 0 && Sequence != NvGet(Record + 0x10, 2))))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
    }
    if (NT_SUCCESS(Status))
    {
        File = NvNewFile(Volume,
                         NV_REFERENCE(NV_NUMBER(Reference), NvGet(Record + 0x10, 2)),
                         (ULONG)NvGet(Record + 0x16, 2));
        Status = STATUS_NO_MEMORY;
        if (File)
        {
            File->Lsn = NvGet(Record + 8, 8);
            File->Links = (ULONG)NvGet(Record + 0x12, 2);
            Status = NvLoadAttributes(File, Record);
            if (NT_SUCCESS(Status))
                *Result = File;
            else
                NvCloseFile(File);
        }
    }
    NvFree(Record);
    return Status;
}

/* ---- Laying a file out over its records ---- */

static
ULONG
NvPieceHead(
    _In_ const NV_ATTR* Attr)
{
    if (Attr->Resident)
        return NV_ALIGN(NV_RESIDENT_HEAD + Attr->NameChars * 2, 8);
    return NV_ALIGN(((Attr->Flags & (NV_FLAG_COMPRESSED | NV_FLAG_SPARSE)) ? NV_SPARSE_HEAD : NV_PLAIN_HEAD) +
                    Attr->NameChars * 2, 8);
}

static
ULONG
NvAttrSize(
    _In_ const NV_ATTR* Attr)
{
    ULONG Done;

    if (Attr->Resident)
        return NV_ALIGN(NvPieceHead(Attr) + Attr->ValueLength, 8);
    return NV_ALIGN(NvPieceHead(Attr) + NvEncodeRuns(&Attr->Runs, 0, Attr->Runs.Count, MAXULONG, NULL, &Done), 8);
}

BOOLEAN
NvFitsOneRecord(
    _In_ PNV_FILE File,
    _In_ ULONG Extra)
{
    ULONGLONG Total = (ULONGLONG)NvRecordHead(File->Volume) + NV_RECORD_TAIL + Extra;
    PNV_ATTR Attr;

    for (Attr = File->Attributes; Attr; Attr = Attr->Next)
        Total += NvAttrSize(Attr);
    return Total <= File->Volume->RecordSize;
}

static
BOOLEAN
NvStaysInBase(
    _In_ PNV_FILE File,
    _In_ const NV_ATTR* Attr)
{
    return Attr->Type == NV_TYPE_STANDARD ||
           Attr->Type == NV_TYPE_ROOT ||
           Attr->Type == NV_TYPE_VOLUME_NAME ||
           Attr->Type == NV_TYPE_VOLUME_INFO ||
           (File->Number == NV_RECORD_MFT && Attr->Type == NV_TYPE_DATA);
}

static
BOOLEAN
NvMayLeaveRecord(
    _In_ const NV_ATTR* Attr)
{
    return Attr->Resident &&
           Attr->ValueLength > NV_SMALLEST_MOVE &&
           (Attr->Type == NV_TYPE_DATA || Attr->Type == NV_TYPE_SECURITY || Attr->Type == NV_TYPE_BITMAP ||
            Attr->Type == NV_TYPE_EA || Attr->Type == NV_TYPE_LOGGED ||
            (Attr->Type == NV_TYPE_REPARSE && Attr->ValueLength > NV_LARGE_REPARSE));
}

static
NTSTATUS
NvMoveOut(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr)
{
    PNV_VOLUME Volume = File->Volume;
    ULONG Length = NV_ALIGN(Attr->ValueLength, Volume->ClusterSize);
    NV_RUNS Runs = {0};
    PUCHAR Padded;
    NTSTATUS Status;

    ASSERT(Attr->Resident);
    ASSERT(Attr->ValueLength != 0);

    Padded = NvAllocate(Length);
    if (!Padded)
        return STATUS_NO_MEMORY;
    RtlCopyMemory(Padded, Attr->Value, Attr->ValueLength);

    Status = NvClaimClusters(Volume, Length >> Volume->ClusterShift, 0, &Runs);
    if (NT_SUCCESS(Status))
    {
        Status = NvTransfer(Volume, &Runs, 0, Padded, Length, TRUE);
        if (!NT_SUCCESS(Status))
            NvReleaseRuns(Volume, &Runs, 0);
    }
    NvFree(Padded);
    if (!NT_SUCCESS(Status))
        return Status;

    Attr->Resident = FALSE;
    Attr->Indexed = FALSE;
    Attr->DataSize = Attr->ValueLength;
    Attr->ValidSize = Attr->ValueLength;
    Attr->Runs = Runs;
    NvFree(Attr->Value);
    Attr->Value = NULL;
    Attr->ValueLength = 0;
    return STATUS_SUCCESS;
}

static
VOID
NvFreeLayout(
    _Inout_ PNV_LAYOUT Layout)
{
    PNV_PIECE Piece;

    while ((Piece = Layout->Pieces) != NULL)
    {
        Layout->Pieces = Piece->Next;
        NvFree(Piece);
    }
    NvFree(Layout->Slots);
}

static
NTSTATUS
NvAddSlot(
    _Inout_ PNV_LAYOUT Layout)
{
    PNV_SLOT Larger;

    if (Layout->SlotCount == Layout->SlotLimit)
    {
        Larger = NvAllocate((Layout->SlotLimit + 8) * sizeof(*Larger));
        if (!Larger)
            return STATUS_NO_MEMORY;
        if (Layout->SlotCount != 0)
            RtlCopyMemory(Larger, Layout->Slots, Layout->SlotCount * sizeof(*Larger));
        NvFree(Layout->Slots);
        Layout->Slots = Larger;
        Layout->SlotLimit += 8;
    }
    Layout->Slots[Layout->SlotCount].Free = Layout->Capacity;
    Layout->SlotCount++;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NvAddPiece(
    _Inout_ PNV_LAYOUT Layout,
    _In_ PNV_ATTR Attr,
    _In_ ULONG Slot,
    _In_ ULONG FirstRun,
    _In_ ULONGLONG FirstVcn,
    _In_ ULONG Room)
{
    PNV_PIECE Piece = NvAllocate(sizeof(*Piece));
    ULONG i;

    if (!Piece)
        return STATUS_NO_MEMORY;

    Piece->Attr = Attr;
    Piece->Slot = Slot;
    Piece->FirstRun = FirstRun;
    Piece->FirstVcn = FirstVcn;
    if (Attr->Resident)
    {
        Piece->Size = NvAttrSize(Attr);
    }
    else
    {
        Piece->MapBytes = NvEncodeRuns(&Attr->Runs,
                                       FirstRun,
                                       Attr->Runs.Count - FirstRun,
                                       Room - NvPieceHead(Attr),
                                       NULL,
                                       &Piece->RunCount);
        for (i = 0; i < Piece->RunCount; i++)
            Piece->Clusters += Attr->Runs.Run[FirstRun + i].Count;
        Piece->Size = NV_ALIGN(NvPieceHead(Attr) + Piece->MapBytes, 8);
    }

    ASSERT(Piece->Size <= Layout->Slots[Slot].Free);
    Layout->Slots[Slot].Free -= Piece->Size;
    *Layout->Tail = Piece;
    Layout->Tail = &Piece->Next;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NvPlaceAttr(
    _Inout_ PNV_LAYOUT Layout,
    _In_ PNV_ATTR Attr)
{
    ULONG Size = NvAttrSize(Attr), Slot, First = 0;
    ULONGLONG Vcn = 0;
    PNV_PIECE Piece;
    NTSTATUS Status;
    BOOLEAN Pinned = NvStaysInBase(Layout->File, Attr);

    for (Slot = 0; Slot < Layout->SlotCount; Slot++)
    {
        if (Size <= Layout->Slots[Slot].Free)
            return NvAddPiece(Layout, Attr, Slot, 0, 0, Layout->Slots[Slot].Free);
        if (Pinned)
            break;
    }

    if (Attr->Resident && (Pinned || Size > Layout->Capacity))
        return STATUS_INSUFFICIENT_RESOURCES;

    if (Size <= Layout->Capacity && !Pinned)
    {
        Status = NvAddSlot(Layout);
        return NT_SUCCESS(Status)
            ? NvAddPiece(Layout, Attr, Layout->SlotCount - 1, 0, 0, Layout->Capacity) : Status;
    }

    /* The run list is longer than a record: every slot takes as many runs as it has room for */
    for (Slot = 0; First < Attr->Runs.Count; Slot++)
    {
        if (Slot == Layout->SlotCount)
        {
            Status = NvAddSlot(Layout);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        if (Layout->Slots[Slot].Free < NvPieceHead(Attr) + NV_LARGEST_RUN + 8)
        {
            if (Pinned && Slot == 0)
                return STATUS_INSUFFICIENT_RESOURCES;
            continue;
        }
        Status = NvAddPiece(Layout, Attr, Slot, First, Vcn, Layout->Slots[Slot].Free);
        if (!NT_SUCCESS(Status))
            return Status;
        Piece = CONTAINING_RECORD(Layout->Tail, NV_PIECE, Next);
        ASSERT(Piece->RunCount != 0);
        First += Piece->RunCount;
        Vcn += Piece->Clusters;
    }
    return STATUS_SUCCESS;
}

static
VOID
NvEmitPiece(
    _In_ PNV_VOLUME Volume,
    _In_ const NV_PIECE* Piece,
    _Out_ PUCHAR Target)
{
    const NV_ATTR* Attr = Piece->Attr;
    ULONG NameOffset, Head = NvPieceHead(Attr), Done, i;
    ULONGLONG Backed = 0;

    NvPut(Target, 4, Attr->Type);
    NvPut(Target + 4, 4, Piece->Size);
    Target[8] = !Attr->Resident;
    Target[9] = (UCHAR)Attr->NameChars;
    NvPut(Target + 0x0C, 2, Attr->Flags);
    NvPut(Target + 0x0E, 2, Piece->Instance);

    if (Attr->Resident)
    {
        NameOffset = NV_RESIDENT_HEAD;
        NvPut(Target + 0x10, 4, Attr->ValueLength);
        NvPut(Target + 0x14, 2, Head);
        Target[0x16] = Attr->Indexed;
        RtlCopyMemory(Target + Head, Attr->Value, Attr->ValueLength);
    }
    else
    {
        NameOffset = (Attr->Flags & (NV_FLAG_COMPRESSED | NV_FLAG_SPARSE)) ? NV_SPARSE_HEAD : NV_PLAIN_HEAD;
        NvPut(Target + 0x10, 8, Piece->FirstVcn);
        NvPut(Target + 0x18, 8, Piece->FirstVcn + Piece->Clusters - 1);
        NvPut(Target + 0x20, 2, Head);
        Target[0x22] = Attr->Unit;
        if (Piece->FirstVcn == 0)
        {
            NvPut(Target + 0x28, 8, Attr->Runs.Clusters << Volume->ClusterShift);
            NvPut(Target + 0x30, 8, Attr->DataSize);
            NvPut(Target + 0x38, 8, Attr->ValidSize);
            if (NameOffset == NV_SPARSE_HEAD)
            {
                for (i = 0; i < Attr->Runs.Count; i++)
                    Backed += Attr->Runs.Run[i].Lcn != NV_HOLE ? Attr->Runs.Run[i].Count : 0;
                NvPut(Target + 0x40, 8, Backed << Volume->ClusterShift);
            }
        }
        (VOID)NvEncodeRuns(&Attr->Runs, Piece->FirstRun, Piece->RunCount, Piece->MapBytes, Target + Head, &Done);
        ASSERT(Done == Piece->RunCount);
    }

    if (Attr->NameChars != 0 || Attr->Resident)
        NvPut(Target + 0x0A, 2, NameOffset);
    for (i = 0; i < Attr->NameChars; i++)
        NvPut(Target + NameOffset + i * 2, 2, Attr->Name[i]);
}

static
NTSTATUS
NvEmitSlot(
    _In_ const NV_LAYOUT* Layout,
    _In_ ULONG Slot,
    _In_opt_ const NV_PIECE* List,
    _Out_ PUCHAR Record)
{
    PNV_FILE File = Layout->File;
    PNV_VOLUME Volume = File->Volume;
    ULONGLONG Reference = Layout->Slots[Slot].Reference;
    ULONG Offset = NvRecordHead(Volume);
    const NV_PIECE* Piece;
    const NV_ATTR* Attr;

    NvStartRecord(Volume,
                  Record,
                  NV_NUMBER(Reference),
                  (ULONG)(Reference >> 48),
                  Slot == 0 ? File->Flags : NV_FILE_IN_USE);
    if (Slot == 0)
    {
        NvPut(Record + 0x08, 8, File->Lsn);
        NvPut(Record + 0x12, 2, File->Links);
    }
    else
    {
        NvPut(Record + 0x20, 8, Layout->Slots[0].Reference);
    }

    for (Attr = File->Attributes; Attr; Attr = Attr->Next)
    {
        if (Slot == 0 && List && Attr->Type > NV_TYPE_LIST)
        {
            NvEmitPiece(Volume, List, Record + Offset);
            Offset += List->Size;
            List = NULL;
        }
        for (Piece = Layout->Pieces; Piece; Piece = Piece->Next)
        {
            if (Piece->Attr == Attr && Piece->Slot == Slot)
            {
                NvEmitPiece(Volume, Piece, Record + Offset);
                Offset += Piece->Size;
            }
        }
    }

    ASSERT(Slot != 0 || !List);
    ASSERT(Offset + NV_RECORD_TAIL <= Volume->RecordSize);
    NvPut(Record + Offset, 4, NV_TYPE_END);
    NvPut(Record + 0x18, 4, Offset + NV_RECORD_TAIL);
    NvPut(Record + 0x28, 2, Layout->Slots[Slot].Instances);
    return NvWriteRecord(Volume, NV_NUMBER(Reference), Record);
}

static
PUCHAR
NvBuildList(
    _In_ const NV_LAYOUT* Layout,
    _Out_ PULONG Length)
{
    const NV_PIECE* Piece;
    const NV_ATTR* Attr;
    PUCHAR List, Entry;
    ULONG Size = 0, i;

    for (Piece = Layout->Pieces; Piece; Piece = Piece->Next)
        Size += NV_ALIGN(NV_LIST_FIXED + Piece->Attr->NameChars * 2, 8);

    *Length = Size;
    List = NvAllocate(Size);
    if (!List)
        return NULL;

    Entry = List;
    for (Attr = Layout->File->Attributes; Attr; Attr = Attr->Next)
    {
        for (Piece = Layout->Pieces; Piece; Piece = Piece->Next)
        {
            if (Piece->Attr != Attr)
                continue;
            Size = NV_ALIGN(NV_LIST_FIXED + Attr->NameChars * 2, 8);
            NvPut(Entry, 4, Attr->Type);
            NvPut(Entry + 4, 2, Size);
            Entry[6] = (UCHAR)Attr->NameChars;
            Entry[7] = NV_LIST_FIXED;
            NvPut(Entry + 8, 8, Piece->FirstVcn);
            NvPut(Entry + 0x10, 8, Layout->Slots[Piece->Slot].Reference);
            NvPut(Entry + 0x18, 2, Piece->Instance);
            for (i = 0; i < Attr->NameChars; i++)
                NvPut(Entry + NV_LIST_FIXED + i * 2, 2, Attr->Name[i]);
            Entry += Size;
        }
    }
    ASSERT(Entry == List + *Length);
    return List;
}

static
NTSTATUS
NvStoreSpread(
    _In_ PNV_FILE File,
    _Inout_ PNV_LAYOUT Layout,
    _Out_ PUCHAR Record,
    _Out_ PNV_RUNS NewListRuns)
{
    PNV_VOLUME Volume = File->Volume;
    PNV_ATTR List = NULL, Attr;
    NV_PIECE ListPiece = {0};
    NV_FILE Holder = {0};
    PUCHAR Value = NULL;
    ULONG Length, Pass, Slot;
    PNV_PIECE Piece;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Layout->Slots[0].Free >= NV_LIST_RESERVE);
    Layout->Slots[0].Free -= NV_LIST_RESERVE;

    for (Pass = 0; Pass < 2; Pass++)
    {
        for (Attr = File->Attributes; NT_SUCCESS(Status) && Attr; Attr = Attr->Next)
        {
            if (NvStaysInBase(File, Attr) == (Pass == 0))
                Status = NvPlaceAttr(Layout, Attr);
        }
    }

    for (Slot = 1; NT_SUCCESS(Status) && Slot < Layout->SlotCount; Slot++)
    {
        if (Slot > File->ExtensionCount)
        {
            ULONGLONG Reference;

            Status = NvClaimRecord(Volume, File->Number == NV_RECORD_MFT, &Reference);
            if (NT_SUCCESS(Status))
                Status = NvAddExtension(File, Reference);
        }
        if (NT_SUCCESS(Status))
            Layout->Slots[Slot].Reference = File->Extensions[Slot - 1];
    }
    if (!NT_SUCCESS(Status))
        return Status;

    Layout->Slots[0].Instances = 1;
    for (Piece = Layout->Pieces; Piece; Piece = Piece->Next)
        Piece->Instance = Layout->Slots[Piece->Slot].Instances++;

    Value = NvBuildList(Layout, &Length);
    if (!Value)
        return STATUS_NO_MEMORY;
    Holder.Volume = Volume;
    List = NvAddAttr(&Holder, NV_TYPE_LIST, NULL, Value, Length);
    NvFree(Value);
    if (!List)
        return STATUS_NO_MEMORY;

    if (NvAttrSize(List) > Layout->Slots[0].Free + NV_LIST_RESERVE)
        Status = NvMoveOut(&Holder, List);
    ListPiece.Attr = List;
    ListPiece.Size = NvAttrSize(List);
    ListPiece.RunCount = List->Runs.Count;
    ListPiece.Clusters = List->Runs.Clusters;
    ListPiece.MapBytes = ListPiece.Size - NvPieceHead(List);
    if (NT_SUCCESS(Status) && ListPiece.Size > Layout->Slots[0].Free + NV_LIST_RESERVE)
        Status = STATUS_DISK_FULL;

    for (Slot = Layout->SlotCount; NT_SUCCESS(Status) && Slot-- != 0;)
        Status = NvEmitSlot(Layout, Slot, Slot == 0 ? &ListPiece : NULL, Record);

    if (NT_SUCCESS(Status))
    {
        *NewListRuns = List->Runs;
        RtlZeroMemory(&List->Runs, sizeof(List->Runs));
    }
    else
    {
        NvReleaseRuns(Volume, &List->Runs, 0);
    }
    NvFreeAttrs(&Holder.Attributes);
    return Status;
}

NTSTATUS
NvStoreFile(
    _In_ PNV_FILE File)
{
    PNV_VOLUME Volume = File->Volume;
    ULONG OldExtensions = File->ExtensionCount, Needed;
    NV_LAYOUT Layout = {0};
    NV_RUNS OldList, NewList = {0};
    PNV_ATTR Attr, Largest;
    PUCHAR Record = NULL;
    NTSTATUS Status;

    ASSERT(File->Listed);
    ASSERT((File->Flags & NV_FILE_IN_USE) != 0);

    if (!NT_SUCCESS(Volume->Failure))
        return Volume->Failure;

    while (!NvFitsOneRecord(File, 0))
    {
        Largest = NULL;
        for (Attr = File->Attributes; Attr; Attr = Attr->Next)
        {
            if (NvMayLeaveRecord(Attr) && (!Largest || Attr->ValueLength > Largest->ValueLength))
                Largest = Attr;
        }
        if (!Largest)
            break;
        Status = NvMoveOut(File, Largest);
        if (!NT_SUCCESS(Status))
            goto Failed;
    }

    Layout.File = File;
    Layout.Tail = &Layout.Pieces;
    Layout.Capacity = Volume->RecordSize - NvRecordHead(Volume) - NV_RECORD_TAIL;
    Status = NvAddSlot(&Layout);
    Record = NvAllocate(Volume->RecordSize);
    if (!NT_SUCCESS(Status) || !Record)
    {
        Status = STATUS_NO_MEMORY;
        goto Failed;
    }
    Layout.Slots[0].Reference = NV_REFERENCE(File->Number, File->Sequence);

    if (NvFitsOneRecord(File, 0))
    {
        for (Attr = File->Attributes; NT_SUCCESS(Status) && Attr; Attr = Attr->Next)
        {
            Status = NvAddPiece(&Layout, Attr, 0, 0, 0, Layout.Slots[0].Free);
            if (NT_SUCCESS(Status))
                CONTAINING_RECORD(Layout.Tail, NV_PIECE, Next)->Instance = Layout.Slots[0].Instances++;
        }
        if (NT_SUCCESS(Status))
            Status = NvEmitSlot(&Layout, 0, NULL, Record);
    }
    else
    {
        Status = NvStoreSpread(File, &Layout, Record, &NewList);
    }
    if (!NT_SUCCESS(Status))
        goto Failed;

    OldList = File->ListRuns;
    File->ListRuns = NewList;
    NvReleaseRuns(Volume, &OldList, 0);

    Needed = Layout.SlotCount - 1;
    while (NT_SUCCESS(Status) && File->ExtensionCount > Needed)
        Status = NvReleaseRecord(Volume, File->Extensions[--File->ExtensionCount]);
    NvFreeLayout(&Layout);
    NvFree(Record);
    return Status;

Failed:
    while (File->ExtensionCount > OldExtensions && NT_SUCCESS(Volume->Failure))
        (VOID)NvReleaseRecord(Volume, File->Extensions[--File->ExtensionCount]);
    if (File == Volume->Mft || File == Volume->Bitmap)
        Volume->Failure = Status;
    else
        NvForgetFile(File);
    NvFreeLayout(&Layout);
    NvFree(Record);
    return Status;
}

/* ---- Attribute contents ---- */

NTSTATUS
NvReadAttr(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    PUCHAR Output = Buffer;
    ULONG Stored;

    if (Offset > Attr->DataSize || Length > Attr->DataSize - Offset)
        return STATUS_END_OF_FILE;
    if (Attr->Resident)
    {
        RtlCopyMemory(Output, Attr->Value + (ULONG)Offset, Length);
        return STATUS_SUCCESS;
    }
    if ((Attr->Flags & NV_FLAG_ENCRYPTED) != 0)
        return STATUS_ACCESS_DENIED;

    Stored = Offset < Attr->ValidSize ? (ULONG)min(Attr->ValidSize - Offset, (ULONGLONG)Length) : 0;
    RtlZeroMemory(Output + Stored, Length - Stored);
    if (Stored == 0)
        return STATUS_SUCCESS;
    if ((Attr->Flags & NV_FLAG_COMPRESSED) != 0)
        return NvReadCompressed(File, Attr, Offset, Output, Stored);
    return NvTransfer(File->Volume, &Attr->Runs, Offset, Output, Stored, FALSE);
}

/* Writes and grows a plain attribute; the caller stores the file */
NTSTATUS
NvWriteAttr(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr,
    _In_ ULONGLONG Offset,
    _In_reads_bytes_(Length) const VOID* Buffer,
    _In_ ULONG Length)
{
    PNV_VOLUME Volume = File->Volume;
    ULONGLONG End = Offset + Length, Clusters, OldClusters, Hint = 0;
    NTSTATUS Status;
    PUCHAR Larger;

    if (End < Offset || End > (ULONGLONG)MAXLONGLONG - Volume->ClusterSize)
        return STATUS_INVALID_PARAMETER;
    if (Length == 0)
        return STATUS_SUCCESS;
    if ((Attr->Flags & (NV_FLAG_COMPRESSED | NV_FLAG_ENCRYPTED | NV_FLAG_SPARSE)) != 0)
        return STATUS_NOT_SUPPORTED;

    if (Attr->Resident && End <= Volume->RecordSize / 2)
    {
        if (End > Attr->ValueLength)
        {
            Larger = NvAllocate((ULONG)End);
            if (!Larger)
                return STATUS_NO_MEMORY;
            RtlCopyMemory(Larger, Attr->Value, Attr->ValueLength);
            NvFree(Attr->Value);
            Attr->Value = Larger;
            Attr->ValueLength = (ULONG)End;
            Attr->DataSize = End;
            Attr->ValidSize = End;
        }
        RtlCopyMemory(Attr->Value + (ULONG)Offset, Buffer, Length);
        return STATUS_SUCCESS;
    }

    if (Attr->Resident)
    {
        if (Attr->ValueLength != 0)
        {
            Status = NvMoveOut(File, Attr);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        else
        {
            NvFree(Attr->Value);
            Attr->Value = NULL;
            Attr->Resident = FALSE;
        }
    }

    OldClusters = Attr->Runs.Clusters;
    Clusters = NV_ALIGN(End, (ULONGLONG)Volume->ClusterSize) >> Volume->ClusterShift;
    if (Clusters > OldClusters)
    {
        if (Attr->Runs.Count != 0 && Attr->Runs.Run[Attr->Runs.Count - 1].Lcn != NV_HOLE)
            Hint = Attr->Runs.Run[Attr->Runs.Count - 1].Lcn + Attr->Runs.Run[Attr->Runs.Count - 1].Count;
        Status = NvClaimClusters(Volume, Clusters - OldClusters, Hint, &Attr->Runs);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Status = STATUS_SUCCESS;
    if (Offset > Attr->ValidSize)
        Status = NvZeroRange(Volume, &Attr->Runs, Attr->ValidSize, Offset - Attr->ValidSize);
    if (NT_SUCCESS(Status))
        Status = NvTransfer(Volume, &Attr->Runs, Offset, (PUCHAR)Buffer, Length, TRUE);
    if (NT_SUCCESS(Status) && Clusters > OldClusters)
        Status = NvZeroRange(Volume, &Attr->Runs, End, (Attr->Runs.Clusters << Volume->ClusterShift) - End);
    if (!NT_SUCCESS(Status))
    {
        NvReleaseRuns(Volume, &Attr->Runs, OldClusters);
        return Status;
    }

    Attr->ValidSize = max(Attr->ValidSize, End);
    Attr->DataSize = max(Attr->DataSize, End);
    return STATUS_SUCCESS;
}

/* Replaces the whole value and keeps it wherever it lives now */
NTSTATUS
NvSetValue(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr,
    _In_reads_bytes_(Length) const VOID* Value,
    _In_ ULONG Length)
{
    PUCHAR Copy;

    if (!Attr->Resident)
        return NvWriteAttr(File, Attr, 0, Value, Length);

    Copy = NvAllocate(Length);
    if (!Copy)
        return STATUS_NO_MEMORY;
    RtlCopyMemory(Copy, Value, Length);
    NvFree(Attr->Value);
    Attr->Value = Copy;
    Attr->ValueLength = Length;
    Attr->DataSize = Length;
    Attr->ValidSize = Length;
    return STATUS_SUCCESS;
}

/* ---- Volumes ---- */

static
BOOLEAN
NvReadBootSector(
    _Inout_ PNV_VOLUME Volume)
{
    UCHAR Boot[512];
    ULONG SectorShift, SectorsShift, Shift;
    ULONGLONG Sectors;

    if (!DkRead(&Volume->Device, 0, sizeof(Boot), Boot) ||
        !RtlEqualMemory(Boot + 3, "NTFS    ", 8) ||
        NvGet(Boot + 0x1FE, 2) != 0xAA55 ||
        !NvShiftOf(NvGet(Boot + 0x0B, 2), &SectorShift) ||
        SectorShift < 9 || SectorShift > 12)
    {
        return FALSE;
    }

    if (Boot[0x0D] > 0x80)
        SectorsShift = 0x100 - Boot[0x0D];
    else if (!NvShiftOf(Boot[0x0D], &SectorsShift))
        return FALSE;

    Volume->SectorSize = 1UL << SectorShift;
    Volume->ClusterShift = SectorShift + SectorsShift;
    if (Volume->ClusterShift > 21)
        return FALSE;
    Volume->ClusterSize = 1UL << Volume->ClusterShift;

    Sectors = NvGet(Boot + 0x28, 8);
    if (Sectors == 0 || Sectors > Volume->Device.Length >> SectorShift)
        return FALSE;
    Volume->ClusterCount = Sectors >> SectorsShift;
    Volume->MftLcn = NvGet(Boot + 0x30, 8);
    Volume->MirrorLcn = NvGet(Boot + 0x38, 8);

    if (Boot[0x40] > 0x80)
        Shift = 0x100 - Boot[0x40];
    else if (NvShiftOf(Boot[0x40], &Shift))
        Shift += Volume->ClusterShift;
    else
        return FALSE;
    if (Shift < 10 || Shift > 12)
        return FALSE;
    Volume->RecordSize = 1UL << Shift;
    return Volume->MftLcn < Volume->ClusterCount && Volume->MirrorLcn < Volume->ClusterCount;
}

static
NTSTATUS
NvLoadMft(
    _Inout_ PNV_VOLUME Volume)
{
    PUCHAR Record = NvAllocate(Volume->RecordSize);
    ULONG Strides;
    NTSTATUS Status = STATUS_FILE_CORRUPT_ERROR;

    if (!Record)
        return STATUS_NO_MEMORY;

    /* TODO: a volume whose first MFT record is damaged is refused; its mirror could stand in for reading */
    if (!DkRead(&Volume->Device, Volume->MftLcn << Volume->ClusterShift, Volume->RecordSize, Record))
        goto Done;

    Strides = (ULONG)NvGet(Record + 6, 2);
    if (Strides < 2 || Volume->RecordSize % (Strides - 1) != 0)
        goto Done;
    Volume->Stride = Volume->RecordSize / (Strides - 1);
    if (Volume->Stride != 512 && Volume->Stride != Volume->SectorSize)
        goto Done;
    if (!NvUnprotect(Volume, Record, Volume->RecordSize, "FILE") ||
        (NvGet(Record + 0x16, 2) & NV_FILE_IN_USE) == 0)
    {
        goto Done;
    }

    Volume->Mft = NvNewFile(Volume, NV_REFERENCE(0, NvGet(Record + 0x10, 2)), (ULONG)NvGet(Record + 0x16, 2));
    if (!Volume->Mft)
    {
        Status = STATUS_NO_MEMORY;
        goto Done;
    }
    Volume->Mft->Lsn = NvGet(Record + 8, 8);
    Volume->Mft->Links = (ULONG)NvGet(Record + 0x12, 2);
    Status = NvLoadAttributes(Volume->Mft, Record);
    if (NT_SUCCESS(Status) &&
        (!Volume->MftData || Volume->MftData->Resident || Volume->MftData->Runs.Count == 0 ||
         Volume->MftData->Runs.Run[0].Lcn != Volume->MftLcn ||
         Volume->MftData->ValidSize != Volume->MftData->DataSize ||
         Volume->MftData->DataSize > Volume->MftData->Runs.Clusters << Volume->ClusterShift ||
         Volume->MftData->DataSize / Volume->RecordSize < NV_RECORD_FIRST_USER ||
         Volume->MftData->DataSize / Volume->RecordSize > MAXULONG))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
    }

Done:
    NvFree(Record);
    return Status;
}

static
NTSTATUS
NvLoadUpCase(
    _Inout_ PNV_VOLUME Volume)
{
    PNV_FILE File;
    PNV_ATTR Data;
    PWCHAR Table;
    NTSTATUS Status;
    ULONG i;

    Table = NvAllocate(NV_UPCASE_CHARS * sizeof(WCHAR));
    if (!Table)
        return STATUS_NO_MEMORY;

    Status = NvOpenFile(Volume, NV_RECORD_UPCASE, &File);
    if (NT_SUCCESS(Status))
    {
        Data = NvFindAttr(File, NV_TYPE_DATA, NULL);
        Status = Data && Data->DataSize == NV_UPCASE_CHARS * sizeof(WCHAR)
            ? NvReadAttr(File, Data, 0, Table, NV_UPCASE_CHARS * sizeof(WCHAR)) : STATUS_FILE_CORRUPT_ERROR;
        NvCloseFile(File);
    }
    if (!NT_SUCCESS(Status))
    {
        NvFree(Table);
        return Status;
    }

    for (i = 0; i < NV_UPCASE_CHARS; i++)
        Table[i] = (WCHAR)NvGet((PUCHAR)&Table[i], 2);
    Volume->UpCase = Table;
    return STATUS_SUCCESS;
}

NTSTATUS
NvLoadMftBits(
    _In_ PNV_VOLUME Volume)
{
    PNV_ATTR Bits = NvFindAttr(Volume->Mft, NV_TYPE_BITMAP, NULL);

    if (!Bits || Bits->DataSize > MAXULONG || Bits->DataSize < NV_RECORD_FIRST_USER / 8 ||
        Bits->DataSize * 8 < Volume->MftData->DataSize / Volume->RecordSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Volume->MftBitBytes = (ULONG)Bits->DataSize;
    Volume->MftBits = NvAllocate(Volume->MftBitBytes);
    return Volume->MftBits ? NvReadAttr(Volume->Mft, Bits, 0, Volume->MftBits, Volume->MftBitBytes) : STATUS_NO_MEMORY;
}

/* A log with work left in it owns the metadata: nothing may be written behind it */
static
NTSTATUS
NvLogIsIdle(
    _In_ PNV_FILE Log,
    _In_ PNV_ATTR Data,
    _Out_ PBOOLEAN Blank)
{
    ULONGLONG Best = 0, Lsn, Position = 0;
    BOOLEAN Idle = TRUE, Seen = FALSE;
    ULONG Area, Page, Size = NV_LOG_PAGE;
    PUCHAR Buffer;
    NTSTATUS Status = STATUS_SUCCESS;

    *Blank = FALSE;
    Buffer = NvAllocate(NV_LOG_PAGE);
    if (!Buffer)
        return STATUS_NO_MEMORY;

    for (Page = 0; NT_SUCCESS(Status) && Page < 2; Page++, Position = Size)
    {
        Status = NvReadAttr(Log, Data, Position, Buffer, NV_LOG_PAGE);
        if (!NT_SUCCESS(Status) || NvGet(Buffer, 4) == 0xFFFFFFFF)
            continue;

        Area = (ULONG)NvGet(Buffer + NV_LOG_AREA, 2);
        if (!RtlEqualMemory(Buffer, "RSTR", 4) || Area < 0x20 || Area > 0x1E0)
        {
            Status = STATUS_VOLUME_DIRTY;
            break;
        }
        if (Page == 0)
            Size = (ULONG)NvGet(Buffer + NV_LOG_PAGE_SIZE, 4);

        Lsn = NvGet(Buffer + Area, 8);
        if (!Seen || Lsn > Best)
        {
            Best = Lsn;
            Idle = NvGet(Buffer + Area + NV_LOG_CLIENTS, 2) == NV_LOG_NO_CLIENT ||
                   (NvGet(Buffer + Area + NV_LOG_FLAGS, 2) & NV_LOG_CLEAN) != 0;
        }
        Seen = TRUE;
    }
    NvFree(Buffer);

    if (NT_SUCCESS(Status) && !Idle)
        Status = STATUS_VOLUME_DIRTY;
    *Blank = !Seen;
    return Status;
}

/* Works backwards, so that the restart pages are the last to go and an interrupted run starts over */
static
NTSTATUS
NvBlankLog(
    _In_ PNV_VOLUME Volume,
    _In_ PNV_ATTR Data)
{
    PUCHAR Ones = FwAllocate(NV_COPY_BYTES);
    ULONGLONG Left = Data->DataSize;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Chunk;

    if (!Ones)
        return STATUS_NO_MEMORY;
    RtlFillMemory(Ones, NV_COPY_BYTES, 0xFF);

    while (NT_SUCCESS(Status) && Left != 0)
    {
        Chunk = (ULONG)(Left % NV_COPY_BYTES);
        if (Chunk == 0)
            Chunk = NV_COPY_BYTES;
        Left -= Chunk;
        Status = NvTransfer(Volume, &Data->Runs, Left, Ones, Chunk, TRUE);
    }
    NvFree(Ones);
    return Status;
}

static
NTSTATUS
NvPrepareLog(
    _In_ PNV_VOLUME Volume)
{
    PNV_FILE Log;
    PNV_ATTR Data;
    BOOLEAN Blank = FALSE;
    NTSTATUS Status;

    Status = NvOpenFile(Volume, NV_RECORD_LOG, &Log);
    if (!NT_SUCCESS(Status))
        return Status;

    Data = NvFindAttr(Log, NV_TYPE_DATA, NULL);
    if (!Data || Data->Resident || Data->DataSize < 2 * NV_LOG_PAGE)
        Status = STATUS_FILE_CORRUPT_ERROR;
    else
        Status = NvLogIsIdle(Log, Data, &Blank);
    if (NT_SUCCESS(Status) && !Blank)
        Status = NvBlankLog(Volume, Data);
    NvCloseFile(Log);
    return Status;
}

NTSTATUS
NvBeginWrite(
    _In_ PNV_VOLUME Volume)
{
    ULONGLONG Zone;
    PNV_ATTR Info;
    PNV_FILE File;
    NTSTATUS Status;

    if (!NT_SUCCESS(Volume->Failure))
        return Volume->Failure;
    if (Volume->Writable)
        return STATUS_SUCCESS;

    Status = NvOpenFile(Volume, NV_RECORD_VOLUME, &File);
    if (NT_SUCCESS(Status))
    {
        Info = NvFindAttr(File, NV_TYPE_VOLUME_INFO, NULL);
        if (!Info || !Info->Resident || Info->ValueLength < 12)
            Status = STATUS_FILE_CORRUPT_ERROR;
        else if (Info->Value[8] != 3)
            Status = STATUS_NOT_SUPPORTED;
        NvCloseFile(File);
    }
    if (NT_SUCCESS(Status) && !Volume->MftBits)
        Status = NvLoadMftBits(Volume);
    if (NT_SUCCESS(Status))
        Status = NvPrepareLog(Volume);
    if (!NT_SUCCESS(Status))
    {
        NvFree(Volume->MftBits);
        Volume->MftBits = NULL;
        return Status;
    }

    /* Files start past a zone the MFT can grow into; allocation wraps into it once the rest is full */
    Zone = Volume->MftData->Runs.Run[Volume->MftData->Runs.Count - 1].Lcn +
           Volume->MftData->Runs.Run[Volume->MftData->Runs.Count - 1].Count +
           Volume->ClusterCount / 8;
    Volume->NextCluster = Zone < Volume->ClusterCount ? Zone : 0;
    Volume->NextRecord = NV_RECORD_FIRST_USER;
    Volume->Writable = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS
NvOpenVolume(
    _In_ PDK_DEVICE Device,
    _Out_ PNV_VOLUME* Result)
{
    PNV_VOLUME Volume = NvAllocate(sizeof(*Volume));
    NTSTATUS Status;

    *Result = NULL;
    if (!Volume)
        return STATUS_NO_MEMORY;

    Volume->Device = *Device;
    Volume->IndexSize = 4096;
    Volume->Failure = STATUS_SUCCESS;
    Volume->Time = NvReadClock();
    Volume->Update = (USHORT)(Volume->Time >> 20);
    Volume->Window = NvAllocate(NV_WINDOW_BYTES);

    if (!Volume->Window)
        Status = STATUS_NO_MEMORY;
    else if (!NvReadBootSector(Volume))
        Status = STATUS_UNRECOGNIZED_VOLUME;
    else
        Status = NvLoadMft(Volume);
    if (NT_SUCCESS(Status))
        Status = NvLoadUpCase(Volume);
    if (NT_SUCCESS(Status))
        Status = NvOpenFile(Volume, NV_RECORD_BITMAP, &Volume->Bitmap);

    if (!NT_SUCCESS(Status))
    {
        NvCloseVolume(Volume);
        return Status;
    }
    *Result = Volume;
    return STATUS_SUCCESS;
}

VOID
NvCloseVolume(
    _In_ PNV_VOLUME Volume)
{
    NvCloseBacking(Volume);
    NvCloseFile(Volume->Bitmap);
    NvCloseFile(Volume->Mft);

    /* Handles the caller left open die with the volume */
    while (Volume->Files)
    {
        PNV_FILE File = Volume->Files;

        NvForgetFile(File);
        NvDestroyFile(File);
    }
    NvFree(Volume->MftBits);
    NvFree(Volume->Window);
    NvFree(Volume->UpCase);
    NvFree(Volume);
}
