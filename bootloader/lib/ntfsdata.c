/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Writable NTFS volumes: compressed files and files kept in a WIM
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <bl.h>
#include "ntfsvol.h"
#include <wimcore.h>
#include <lzx.h>
#include <xpress_huff.h>

#define NV_LZ_BLOCK           4096

#define NV_WOF_TAG            0x80000017
#define NV_WOF_WIM            1
#define NV_WOF_FILE           2
#define NV_WOF_HEAD           0x10
#define NV_WOF_WIM_BYTES      0x60
#define NV_WOF_WIM_BLOB       0x20
#define NV_WOF_WIM_TABLE      0x34
#define NV_WOF_WIM_SIZE       0x48
#define NV_WOF_FILE_BYTES     0x18
#define NV_WOF_ALGORITHM      0x14
#define NV_WOF_STREAM         "WofCompressedData"
#define NV_WOF_WORKSPACE      max(XPRESS_DECOMPRESS_WORKSPACE_SIZE, LZX_DECOMPRESS_WORKSPACE_SIZE)

#define NV_OVERLAY_PATH       "System Volume Information/WimOverlay.dat"
#define NV_OVERLAY_MAGIC      0x66436F57
#define NV_OVERLAY_HEAD       24
#define NV_OVERLAY_ENTRY      40
#define NV_OVERLAY_NAME       0x68
#define NV_OVERLAY_LIMIT      0x10000
#define NV_WIM_PATH_BYTES     1024
#define NV_WIM_CHUNK          0x40000000

typedef struct _NV_BACKING
{
    struct _NV_BACKING* Next;
    PNV_FILE File;
    WimCoreCtx Wim;
} NV_BACKING, *PNV_BACKING;

/* ---- LZNT1 (MS-XCA 2.5) ---- */

static
BOOLEAN
NvExpandBlock(
    _In_reads_bytes_(Length) const UCHAR* Source,
    _In_ ULONG Length,
    _Out_ PUCHAR Target,
    _In_ ULONG Limit,
    _Out_ PULONG Written)
{
    ULONG In = 0, Out = 0, Flags, Bit, Token, Shift, Distance, Count;

    while (In < Length && Out < Limit)
    {
        Flags = Source[In++];
        for (Bit = 0; Bit < 8 && In < Length && Out < Limit; Bit++)
        {
            if (((Flags >> Bit) & 1) == 0)
            {
                Target[Out++] = Source[In++];
                continue;
            }
            if (Length - In < 2 || Out == 0)
                return FALSE;

            Token = (ULONG)NvGet(Source + In, 2);
            In += 2;
            for (Shift = 12; Shift > 4 && Out > 1UL << (16 - Shift); Shift--)
                ;
            Distance = (Token >> Shift) + 1;
            Count = (Token & ((1UL << Shift) - 1)) + 3;
            if (Distance > Out || Count > Limit - Out)
                return FALSE;
            for (; Count != 0; Count--, Out++)
                Target[Out] = Target[Out - Distance];
        }
    }
    *Written = Out;
    return In == Length;
}

static
BOOLEAN
NvExpandUnit(
    _In_reads_bytes_(Length) const UCHAR* Source,
    _In_ ULONG Length,
    _Out_ PUCHAR Target,
    _In_ ULONG Limit)
{
    ULONG In = 0, Out, Head, Size, Written;

    RtlZeroMemory(Target, Limit);
    for (Out = 0; Out < Limit && Length - In >= 2; Out += NV_LZ_BLOCK)
    {
        Head = (ULONG)NvGet(Source + In, 2);
        if (Head == 0)
            return TRUE;
        In += 2;
        Size = (Head & 0x0FFF) + 1;
        if (Size > Length - In)
            return FALSE;
        if ((Head & 0x8000) == 0)
        {
            if (Size > Limit - Out)
                return FALSE;
            RtlCopyMemory(Target + Out, Source + In, Size);
        }
        else if (!NvExpandBlock(Source + In, Size, Target + Out, min(Limit - Out, (ULONG)NV_LZ_BLOCK), &Written))
        {
            return FALSE;
        }
        In += Size;
    }
    return TRUE;
}

static
NTSTATUS
NvLoadUnit(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr,
    _In_ ULONGLONG Unit,
    _In_ ULONG UnitBytes)
{
    PNV_VOLUME Volume = File->Volume;
    ULONGLONG First = Unit * (UnitBytes >> Volume->ClusterShift), Vcn = 0, Part;
    ULONG Backed = 0, Clusters = UnitBytes >> Volume->ClusterShift, i;
    BOOLEAN Hole = FALSE;
    PUCHAR Packed;
    NTSTATUS Status;

    if (!File->Decoded || File->DecodedLength != UnitBytes)
    {
        NvFree(File->Decoded);
        File->Decoded = NvAllocate(UnitBytes);
        File->DecodedLength = UnitBytes;
        File->DecodedUnit = NV_HOLE;
        if (!File->Decoded)
            return STATUS_NO_MEMORY;
    }
    if (File->DecodedUnit == Unit)
        return STATUS_SUCCESS;
    File->DecodedUnit = NV_HOLE;

    /* The clusters of a unit come first and its holes last; no hole means that it did not shrink */
    for (i = 0; i < Attr->Runs.Count && Vcn < First + Clusters; i++)
    {
        const NV_RUN* Run = &Attr->Runs.Run[i];

        if (Vcn + Run->Count > First)
        {
            Part = min(Vcn + Run->Count, First + Clusters) - max(Vcn, First);
            if (Run->Lcn == NV_HOLE)
                Hole = TRUE;
            else if (Hole)
                return STATUS_FILE_CORRUPT_ERROR;
            else
                Backed += (ULONG)Part;
        }
        Vcn += Run->Count;
    }

    if (Backed == 0)
    {
        RtlZeroMemory(File->Decoded, UnitBytes);
        Status = STATUS_SUCCESS;
    }
    else if (Backed == Clusters || !Hole)
    {
        RtlZeroMemory(File->Decoded, UnitBytes);
        Status = NvTransfer(Volume, &Attr->Runs, Unit * UnitBytes, File->Decoded, Backed << Volume->ClusterShift, FALSE);
    }
    else
    {
        Packed = NvAllocate(Backed << Volume->ClusterShift);
        if (!Packed)
            return STATUS_NO_MEMORY;
        Status = NvTransfer(Volume, &Attr->Runs, Unit * UnitBytes, Packed, Backed << Volume->ClusterShift, FALSE);
        if (NT_SUCCESS(Status) && !NvExpandUnit(Packed, Backed << Volume->ClusterShift, File->Decoded, UnitBytes))
            Status = STATUS_FILE_CORRUPT_ERROR;
        NvFree(Packed);
    }

    if (NT_SUCCESS(Status))
        File->DecodedUnit = Unit;
    return Status;
}

NTSTATUS
NvReadCompressed(
    _In_ PNV_FILE File,
    _In_ PNV_ATTR Attr,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    ULONG UnitBytes = File->Volume->ClusterSize << Attr->Unit;
    ULONG Skip, Chunk;
    NTSTATUS Status;

    if ((Attr->Flags & NV_FLAG_COMPRESSED) != 1 || Attr->Unit == 0 || Attr->Unit > 4 || UnitBytes > 0x100000)
        return STATUS_FILE_CORRUPT_ERROR;

    for (; Length != 0; Length -= Chunk)
    {
        Status = NvLoadUnit(File, Attr, Offset / UnitBytes, UnitBytes);
        if (!NT_SUCCESS(Status))
            return Status;
        Skip = (ULONG)(Offset % UnitBytes);
        Chunk = min(Length, UnitBytes - Skip);
        RtlCopyMemory(Buffer, File->Decoded + Skip, Chunk);
        Buffer += Chunk;
        Offset += Chunk;
    }
    return STATUS_SUCCESS;
}

/* ---- Files whose contents are kept elsewhere ---- */

static
PNV_ATTR
NvBackingPointer(
    _In_ PNV_FILE File)
{
    PNV_ATTR Reparse = NvFindAttr(File, NV_TYPE_REPARSE, NULL);

    if (Reparse && Reparse->Resident && Reparse->ValueLength >= NV_WOF_FILE_BYTES &&
        NvGet(Reparse->Value, 4) == NV_WOF_TAG)
    {
        return Reparse;
    }
    return NULL;
}

BOOLEAN
NvIsBacked(
    _In_ PNV_FILE File)
{
    return NvBackingPointer(File) != NULL;
}

static
void*
NvWimAllocate(
    size_t Size,
    void* Context)
{
    UNREFERENCED_PARAMETER(Context);
    return FwAllocate(Size);
}

static
void
NvWimFree(
    void* Memory,
    void* Context)
{
    UNREFERENCED_PARAMETER(Context);
    NvFree(Memory);
}

static
int
NvWimRead(
    void* Context,
    uint64_t Offset,
    void* Buffer,
    size_t Size)
{
    PNV_FILE File = Context;
    PNV_ATTR Data = NvFindAttr(File, NV_TYPE_DATA, NULL);
    PUCHAR Output = Buffer;
    ULONG Chunk;

    for (; Data && Size != 0; Size -= Chunk, Offset += Chunk, Output += Chunk)
    {
        Chunk = (ULONG)min(Size, (size_t)NV_WIM_CHUNK);
        if (!NT_SUCCESS(NvReadAttr(File, Data, Offset, Output, Chunk)))
            return -1;
    }
    return Data ? 0 : -1;
}

static
BOOLEAN
NvOverlayPath(
    _In_reads_bytes_(Length) const UCHAR* Source,
    _In_ ULONG Length,
    _Out_writes_bytes_(NV_WIM_PATH_BYTES) PCHAR Path)
{
    ULONG Used = 0, i, Char;

    for (i = 0; i + 2 <= Length; i += 2)
    {
        Char = (ULONG)NvGet(Source + i, 2);
        if (Char == 0)
        {
            Path[Used] = ANSI_NULL;
            return Used != 0;
        }
        if (Used + 4 > NV_WIM_PATH_BYTES || (Char >= 0xD800 && Char < 0xE000))
            return FALSE;
        if (Char < 0x80)
        {
            Path[Used++] = (CHAR)Char;
        }
        else if (Char < 0x800)
        {
            Path[Used++] = (CHAR)(0xC0 | (Char >> 6));
            Path[Used++] = (CHAR)(0x80 | (Char & 0x3F));
        }
        else
        {
            Path[Used++] = (CHAR)(0xE0 | (Char >> 12));
            Path[Used++] = (CHAR)(0x80 | ((Char >> 6) & 0x3F));
            Path[Used++] = (CHAR)(0x80 | (Char & 0x3F));
        }
    }
    return FALSE;
}

static
PNV_BACKING
NvOpenWim(
    _In_ PNV_VOLUME Volume,
    _In_ const CHAR* Path)
{
    WimCoreAllocator Allocator = {NvWimAllocate, NvWimFree, NULL};
    PNV_BACKING Backing = NvAllocate(sizeof(*Backing));
    PNV_ATTR Data;

    if (!Backing)
        return NULL;
    wimcore_init(&Backing->Wim);
    if (NT_SUCCESS(NvLookup(Volume, Path, &Backing->File)))
    {
        Data = NvFindAttr(Backing->File, NV_TYPE_DATA, NULL);
        if (Data && !NvIsBacked(Backing->File) &&
            wimcore_open(&Backing->Wim, &Allocator, NvWimRead, Backing->File, Data->DataSize) == 0)
        {
            return Backing;
        }
        wimcore_close(&Backing->Wim);
        NvCloseFile(Backing->File);
    }
    NvFree(Backing);
    return NULL;
}

/* The overlay file names every WIM that files of this volume point into */
static
NTSTATUS
NvOpenWims(
    _In_ PNV_VOLUME Volume)
{
    CHAR Path[NV_WIM_PATH_BYTES];
    ULONG Count, Offset, Length, Size, i;
    PNV_BACKING Backing;
    PNV_FILE File;
    PNV_ATTR Data;
    PUCHAR Overlay;
    NTSTATUS Status;

    if (Volume->Backing)
        return STATUS_SUCCESS;

    Status = NvLookup(Volume, NV_OVERLAY_PATH, &File);
    if (!NT_SUCCESS(Status))
        return Status;

    Data = NvFindAttr(File, NV_TYPE_DATA, NULL);
    Size = Data && Data->DataSize <= NV_OVERLAY_LIMIT ? (ULONG)Data->DataSize : 0;
    Overlay = NvAllocate(Size);
    if (!Overlay || Size < NV_OVERLAY_HEAD || !NT_SUCCESS(NvReadAttr(File, Data, 0, Overlay, Size)) ||
        NvGet(Overlay, 4) != NV_OVERLAY_MAGIC)
    {
        NvFree(Overlay);
        NvCloseFile(File);
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Count = (ULONG)NvGet(Overlay + 12, 4);
    for (i = 0; i < Count && (Size - NV_OVERLAY_HEAD) / NV_OVERLAY_ENTRY > i; i++)
    {
        const UCHAR* Entry = Overlay + NV_OVERLAY_HEAD + i * NV_OVERLAY_ENTRY;

        Offset = (ULONG)NvGet(Entry + 8, 4);
        Length = (ULONG)NvGet(Entry + 12, 4);
        if (Offset > Size || Length > Size - Offset || Length < NV_OVERLAY_NAME)
            continue;
        if (!NvOverlayPath(Overlay + Offset + NV_OVERLAY_NAME, Length - NV_OVERLAY_NAME, Path))
            continue;
        Backing = NvOpenWim(Volume, Path);
        if (Backing)
        {
            Backing->Next = Volume->Backing;
            Volume->Backing = Backing;
        }
    }
    NvFree(Overlay);
    NvCloseFile(File);
    return Volume->Backing ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR;
}

VOID
NvCloseBacking(
    _In_ PNV_VOLUME Volume)
{
    PNV_BACKING Backing;

    while ((Backing = Volume->Backing) != NULL)
    {
        Volume->Backing = Backing->Next;
        wimcore_close(&Backing->Wim);
        NvCloseFile(Backing->File);
        NvFree(Backing);
    }
}

static
NTSTATUS
NvLoadFromWim(
    _In_ PNV_FILE File,
    _In_ const NV_ATTR* Pointer,
    _Out_ PUCHAR Target,
    _In_ ULONG Size)
{
    PNV_BACKING Backing;
    NTSTATUS Status;

    if (Pointer->ValueLength < NV_WOF_WIM_BYTES || NvGet(Pointer->Value + NV_WOF_WIM_SIZE, 8) != Size)
        return STATUS_FILE_CORRUPT_ERROR;

    Status = NvOpenWims(File->Volume);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Backing = File->Volume->Backing; Backing; Backing = Backing->Next)
    {
        if (wimcore_read_blob_into(&Backing->Wim, Pointer->Value + NV_WOF_WIM_BLOB, Target, Size, NULL, NULL, NULL) == 0)
            return STATUS_SUCCESS;
    }
    return STATUS_FILE_CORRUPT_ERROR;
}

static
NTSTATUS
NvLoadFromStream(
    _In_ PNV_FILE File,
    _In_ const NV_ATTR* Pointer,
    _Out_ PUCHAR Target,
    _In_ ULONG Size)
{
    static const ULONG ChunkSizes[] = {0x1000, 0x8000, 0x2000, 0x4000};
    PNV_ATTR Stream = NvFindAttr(File, NV_TYPE_DATA, NV_WOF_STREAM);
    ULONG Algorithm = (ULONG)NvGet(Pointer->Value + NV_WOF_ALGORITHM, 4);
    ULONG Chunk, Chunks, TableBytes, Packed, Plain, i;
    ULONGLONG Start = 0, End;
    PUCHAR Table = NULL, Source = NULL;
    PVOID Workspace = NULL;
    NTSTATUS Status;

    if (!Stream || Algorithm >= RTL_NUMBER_OF(ChunkSizes))
        return STATUS_FILE_CORRUPT_ERROR;

    Chunk = ChunkSizes[Algorithm];
    Chunks = Size / Chunk + (Size % Chunk != 0);
    TableBytes = (Chunks - 1) * 4;
    if (Stream->DataSize < TableBytes)
        return STATUS_FILE_CORRUPT_ERROR;

    Table = NvAllocate(TableBytes);
    Source = NvAllocate(Chunk);
    Workspace = NvAllocate(NV_WOF_WORKSPACE);
    Status = Table && Source && Workspace ? NvReadAttr(File, Stream, 0, Table, TableBytes) : STATUS_NO_MEMORY;

    for (i = 0; NT_SUCCESS(Status) && i < Chunks; i++, Start = End)
    {
        End = i + 1 < Chunks ? NvGet(Table + i * 4, 4) : Stream->DataSize - TableBytes;
        Plain = i + 1 < Chunks ? Chunk : Size - i * Chunk;
        if (End <= Start || End - Start > Plain || End > Stream->DataSize - TableBytes)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            break;
        }
        Packed = (ULONG)(End - Start);
        Status = NvReadAttr(File, Stream, TableBytes + Start, Source, Packed);
        if (!NT_SUCCESS(Status))
            break;

        if (Packed == Plain)
            RtlCopyMemory(Target + i * Chunk, Source, Plain);
        else if (Algorithm == 1
                     ? lzx_decompress_static(Source, Packed, Target + i * Chunk, Plain, Workspace) != LZX_OK
                     : xpress_huff_decompress_static(Source, Packed, Target + i * Chunk, Plain, Workspace) != 0)
            Status = STATUS_FILE_CORRUPT_ERROR;
    }

    NvFree(Workspace);
    NvFree(Source);
    NvFree(Table);
    return Status;
}

NTSTATUS
NvReadBacked(
    _In_ PNV_FILE File,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    PNV_ATTR Pointer = NvBackingPointer(File);
    PNV_ATTR Data = NvFindAttr(File, NV_TYPE_DATA, NULL);
    PUCHAR Contents;
    NTSTATUS Status;

    ASSERT(Pointer != NULL);

    if (!Data || Data->DataSize > MAXULONG)
        return STATUS_FILE_CORRUPT_ERROR;
    if (Offset > Data->DataSize || Length > Data->DataSize - Offset)
        return STATUS_END_OF_FILE;
    if (Length == 0)
        return STATUS_SUCCESS;

    if (!File->Backing)
    {
        Contents = FwAllocatePages((SIZE_T)Data->DataSize);
        if (!Contents)
            return STATUS_NO_MEMORY;
        switch ((ULONG)NvGet(Pointer->Value + 0x0C, 4))
        {
            case NV_WOF_WIM:
                Status = NvLoadFromWim(File, Pointer, Contents, (ULONG)Data->DataSize);
                break;
            case NV_WOF_FILE:
                Status = NvLoadFromStream(File, Pointer, Contents, (ULONG)Data->DataSize);
                break;
            default:
                Status = STATUS_NOT_SUPPORTED;
        }
        if (!NT_SUCCESS(Status))
        {
            FwFreePages(Contents, (SIZE_T)Data->DataSize);
            return Status;
        }
        File->Backing = Contents;
        File->BackingSize = Data->DataSize;
    }

    RtlCopyMemory(Buffer, File->Backing + (SIZE_T)Offset, Length);
    return STATUS_SUCCESS;
}
