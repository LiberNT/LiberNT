/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compression routines and the LZNT1 format as described in [MS-XCA]
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include "compression.h"

#define NDEBUG
#include <debug.h>

#define RTLP_COMPRESSION_FORMAT_MASK 0x00FF
#define RTLP_COMPRESSION_ENGINE_MASK 0xFF00
#define RTLP_LAST_COMPRESSION_FORMAT 8

#define LZNT1_CHUNK_SIZE 0x1000
#define LZNT1_HEADER_SIZE sizeof(USHORT)
#define LZNT1_COMPRESSED_CHUNK 0xB000
#define LZNT1_RAW_CHUNK 0x3000
#define LZNT1_COMPRESSED_FLAG 0x8000
#define LZNT1_SIGNATURE_MASK 0x7000
#define LZNT1_SIGNATURE 0x3000
#define LZNT1_SIZE_MASK 0x0FFF
#define LZNT1_MIN_MATCH 3
#define LZNT1_HASH_BITS 13
#define LZNT1_HASH_WAYS 2

#define LZNT1_STANDARD_WORKSPACE 0x10020
#define LZNT1_MAXIMUM_WORKSPACE 0x20
#define LZNT1_FRAGMENT_WORKSPACE LZNT1_CHUNK_SIZE

/* A chunk of 4096 zeros */
static const UCHAR Lznt1ZeroChunk[] = { 0x03, 0xB0, 0x02, 0x00, 0xFC, 0x0F };

/* The more of a chunk is known, the more bits of a token hold the distance. */
static
ULONG
Lznt1LengthBits(
    _In_ ULONG Position)
{
    ULONG LengthBits = 12;

    ASSERT(Position != 0);
    ASSERT(Position <= LZNT1_CHUNK_SIZE);
    while (Position > (1UL << (16 - LengthBits)))
        LengthBits--;

    ASSERT(LengthBits >= 4);
    return LengthBits;
}

static
ULONG
Lznt1MatchLength(
    _In_ const UCHAR *Current,
    _In_ ULONG Distance,
    _In_ ULONG Limit)
{
    ULONG Length;

    for (Length = 0; Length < Limit && Current[Length] == *(Current + Length - Distance); Length++)
        ;

    return Length;
}

static
ULONG
Lznt1SearchAll(
    _In_ const UCHAR *Chunk,
    _In_ ULONG Position,
    _In_ ULONG Limit,
    _Out_ PULONG BestDistance)
{
    ULONG Best = 0, Distance, Length;

    *BestDistance = 0;
    for (Distance = 1; Distance <= Position && Best < Limit; Distance++)
    {
        Length = Lznt1MatchLength(Chunk + Position, Distance, Limit);
        if (Length > Best)
        {
            Best = Length;
            *BestDistance = Distance;
        }
    }

    return Best;
}

/* The table holds the last two places of a hash, counted from one at the start of the whole input. */
static
ULONG
Lznt1SearchTable(
    _Inout_ PULONG Table,
    _In_ const UCHAR *Input,
    _In_ ULONG ChunkStart,
    _In_ ULONG Position,
    _In_ ULONG Limit,
    _Out_ PULONG BestDistance)
{
    const UCHAR *Current = Input + ChunkStart + Position;
    ULONG Best = 0, Length, Way, Place;
    PULONG Slot;

    *BestDistance = 0;
    if (Limit < LZNT1_MIN_MATCH)
        return 0;

    Slot = &Table[LZNT1_HASH_WAYS * (((Current[0] | (Current[1] << 8) | ((ULONG)Current[2] << 16)) * 0x9E3779B1UL) >>
                                     (32 - LZNT1_HASH_BITS))];
    for (Way = 0; Way < LZNT1_HASH_WAYS; Way++)
    {
        Place = Slot[Way];
        if (Place <= ChunkStart)
            break;

        ASSERT(Place <= ChunkStart + Position);
        Length = Lznt1MatchLength(Current, ChunkStart + Position - (Place - 1), Limit);
        if (Length > Best)
        {
            Best = Length;
            *BestDistance = ChunkStart + Position - (Place - 1);
        }
    }

    Slot[1] = Slot[0];
    Slot[0] = ChunkStart + Position + 1;
    return Best;
}

static
ULONG
Lznt1CompressChunk(
    _In_ const UCHAR *Input,
    _In_ ULONG ChunkStart,
    _In_ ULONG ChunkSize,
    _Out_writes_bytes_(OutputSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _Inout_opt_ PULONG Table,
    _Out_ PBOOLEAN AllZero)
{
    const UCHAR *Chunk = Input + ChunkStart;
    ULONG Position = 0, Used = 0, Tag = 0, Bit = 8;
    ULONG Length, Distance, LengthBits, Limit;
    UCHAR Seen = 0;
    USHORT Token;

    ASSERT(ChunkSize != 0);
    ASSERT(ChunkSize <= LZNT1_CHUNK_SIZE);

    while (Position < ChunkSize)
    {
        if (Bit == 8)
        {
            if (Used == OutputSize)
                return 0;
            Tag = Used++;
            Output[Tag] = 0;
            Bit = 0;
        }

        Length = 0;
        LengthBits = 0;
        if (Position != 0 || Table != NULL)
        {
            LengthBits = (Position != 0) ? Lznt1LengthBits(Position) : 12;
            Limit = min(ChunkSize - Position, (1UL << LengthBits) - 1 + LZNT1_MIN_MATCH);
            if (Table != NULL)
                Length = Lznt1SearchTable(Table, Input, ChunkStart, Position, Limit, &Distance);
            else
                Length = Lznt1SearchAll(Chunk, Position, Limit, &Distance);
        }

        if (Length >= LZNT1_MIN_MATCH)
        {
            if (OutputSize - Used < sizeof(Token))
                return 0;

            Token = (USHORT)(((Distance - 1) << LengthBits) | (Length - LZNT1_MIN_MATCH));
            Output[Used++] = (UCHAR)Token;
            Output[Used++] = (UCHAR)(Token >> 8);
            Output[Tag] |= (UCHAR)(1 << Bit);
            Position += Length;
        }
        else
        {
            if (Used == OutputSize)
                return 0;

            Seen |= Chunk[Position];
            Output[Used++] = Chunk[Position++];
        }

        Bit++;
    }

    ASSERT(Position == ChunkSize);
    if (Seen != 0)
        *AllZero = FALSE;
    return Used;
}

static
NTSTATUS
Lznt1Compress(
    _In_reads_bytes_(InputSize) PUCHAR Input,
    _In_ ULONG InputSize,
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _Out_ PULONG FinalSize,
    _In_ BOOLEAN Best,
    _Out_ PVOID WorkSpace)
{
    PULONG Table = Best ? NULL : (PULONG)ALIGN_UP_POINTER_BY(WorkSpace, sizeof(ULONG));
    ULONG Position, Used = 0, ChunkSize, Packed, Room;
    BOOLEAN AllZero = TRUE;

    C_ASSERT(LZNT1_HASH_WAYS * sizeof(ULONG) * (1UL << LZNT1_HASH_BITS) + sizeof(ULONG) <= LZNT1_STANDARD_WORKSPACE);

    if (Table != NULL)
        RtlZeroMemory(Table, LZNT1_HASH_WAYS * sizeof(ULONG) * (1UL << LZNT1_HASH_BITS));

    for (Position = 0; Position < InputSize; Position += ChunkSize)
    {
        ChunkSize = min(InputSize - Position, LZNT1_CHUNK_SIZE);
        Room = OutputSize - Used;
        Packed = 0;
        if (Room > LZNT1_HEADER_SIZE)
        {
            Packed = Lznt1CompressChunk(Input,
                                        Position,
                                        ChunkSize,
                                        Output + Used + LZNT1_HEADER_SIZE,
                                        min(Room - LZNT1_HEADER_SIZE, LZNT1_CHUNK_SIZE),
                                        Table,
                                        &AllZero);
        }

        if (Packed != 0)
        {
            *(UNALIGNED USHORT *)(Output + Used) = (USHORT)(LZNT1_COMPRESSED_CHUNK | (Packed - 1));
        }
        else
        {
            if (Room < LZNT1_HEADER_SIZE + ChunkSize)
                return STATUS_BUFFER_TOO_SMALL;

            Packed = ChunkSize;
            AllZero = FALSE;
            *(UNALIGNED USHORT *)(Output + Used) = (USHORT)(LZNT1_RAW_CHUNK | (Packed - 1));
            RtlCopyMemory(Output + Used + LZNT1_HEADER_SIZE, Input + Position, ChunkSize);
        }

        Used += LZNT1_HEADER_SIZE + Packed;
        ASSERT(Used <= OutputSize);
    }

    if (OutputSize - Used >= LZNT1_HEADER_SIZE)
        *(UNALIGNED USHORT *)(Output + Used) = 0;

    *FinalSize = Used;
    return AllZero ? STATUS_BUFFER_ALL_ZEROS : STATUS_SUCCESS;
}

static
NTSTATUS
Lznt1DecompressChunk(
    _Out_writes_bytes_to_(OutputSize, *Written) PUCHAR Output,
    _In_ ULONG OutputSize,
    _In_reads_bytes_(InputSize) const UCHAR *Input,
    _In_ ULONG InputSize,
    _Out_ PULONG Written)
{
    const UCHAR *End = Input + InputSize;
    ULONG Position = 0, Bit = 8, LengthBits, Length, Distance;
    UCHAR Tags = 0;
    USHORT Token;

    while (Position < OutputSize && Input < End)
    {
        if (Bit == 8)
        {
            Tags = *Input++;
            Bit = 0;
            continue;
        }

        if (!(Tags & (1 << Bit++)))
        {
            Output[Position++] = *Input++;
            continue;
        }

        if (Position == 0 || End - Input < sizeof(Token))
            return STATUS_BAD_COMPRESSION_BUFFER;

        Token = *(UNALIGNED const USHORT *)Input;
        Input += sizeof(Token);
        LengthBits = Lznt1LengthBits(min(Position, LZNT1_CHUNK_SIZE));
        Length = (Token & ((1UL << LengthBits) - 1)) + LZNT1_MIN_MATCH;
        Distance = (Token >> LengthBits) + 1;
        if (Distance > Position)
            return STATUS_BAD_COMPRESSION_BUFFER;

        for (Length = min(Length, OutputSize - Position); Length != 0; Length--, Position++)
            Output[Position] = Output[Position - Distance];
    }

    *Written = Position;
    return STATUS_SUCCESS;
}

/* A chunk that holds less than its size is followed by zeros, unless it is the last one. */
static
NTSTATUS
Lznt1Decompress(
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _In_reads_bytes_(InputSize) const UCHAR *Input,
    _In_ ULONG InputSize,
    _Out_ PULONG FinalSize)
{
    ULONG Used = 0, Written, ChunkSize;
    const UCHAR *End = Input + InputSize;
    NTSTATUS Status;
    USHORT Header;

    if (InputSize < LZNT1_HEADER_SIZE || *(UNALIGNED const USHORT *)Input == 0)
        return STATUS_BAD_COMPRESSION_BUFFER;

    do
    {
        Header = *(UNALIGNED const USHORT *)Input;
        if (Header == 0)
            break;

        Input += LZNT1_HEADER_SIZE;
        ChunkSize = (Header & LZNT1_SIZE_MASK) + 1;
        if ((ULONG_PTR)(End - Input) < ChunkSize)
            return STATUS_BAD_COMPRESSION_BUFFER;

        if (Header & LZNT1_COMPRESSED_FLAG)
        {
            Status = Lznt1DecompressChunk(Output + Used, OutputSize - Used, Input, ChunkSize, &Written);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        else
        {
            Written = min(ChunkSize, OutputSize - Used);
            RtlCopyMemory(Output + Used, Input, Written);
        }

        Input += ChunkSize;
        if (Written < LZNT1_CHUNK_SIZE &&
            OutputSize - Used > LZNT1_CHUNK_SIZE &&
            End - Input >= LZNT1_HEADER_SIZE &&
            *(UNALIGNED const USHORT *)Input != 0)
        {
            RtlZeroMemory(Output + Used + Written, LZNT1_CHUNK_SIZE - Written);
            Written = LZNT1_CHUNK_SIZE;
        }

        Used += Written;
        if (Written < LZNT1_CHUNK_SIZE)
            break;
    } while (Used < OutputSize && End - Input >= LZNT1_HEADER_SIZE);

    ASSERT(Used <= OutputSize);
    *FinalSize = Used;
    return STATUS_SUCCESS;
}

/*
 * A fragment reads a raw chunk as a full one, but goes on behind the size that its header gives. A chunk that does not
 * fit the output as a whole goes through the workspace, and one that is short ends the fragment there.
 */
static
NTSTATUS
Lznt1DecompressFragment(
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _In_reads_bytes_(InputSize) const UCHAR *Input,
    _In_ ULONG InputSize,
    _In_ ULONG Offset,
    _Out_ PULONG FinalSize,
    _Out_writes_bytes_(LZNT1_CHUNK_SIZE) PUCHAR WorkSpace)
{
    ULONG Used = 0, Written, ChunkSize, Needed, Copied;
    const UCHAR *End = Input + InputSize;
    NTSTATUS Status;
    USHORT Header;

    if (InputSize < LZNT1_HEADER_SIZE || *(UNALIGNED const USHORT *)Input == 0)
        return STATUS_BAD_COMPRESSION_BUFFER;

    while (End - Input >= LZNT1_HEADER_SIZE)
    {
        Header = *(UNALIGNED const USHORT *)Input;
        if (Header == 0)
            break;

        Input += LZNT1_HEADER_SIZE;
        ChunkSize = (Header & LZNT1_SIZE_MASK) + 1;
        if (Offset >= LZNT1_CHUNK_SIZE)
        {
            if ((ULONG_PTR)(End - Input) < ChunkSize)
                return STATUS_BAD_COMPRESSION_BUFFER;

            Offset -= LZNT1_CHUNK_SIZE;
            Input += ChunkSize;
            continue;
        }

        Copied = min(LZNT1_CHUNK_SIZE - Offset, OutputSize - Used);
        Needed = (Header & LZNT1_COMPRESSED_FLAG) ? ChunkSize : max(ChunkSize, Offset + Copied);
        if ((ULONG_PTR)(End - Input) < Needed)
            return STATUS_BAD_COMPRESSION_BUFFER;

        if (!(Header & LZNT1_COMPRESSED_FLAG))
        {
            RtlCopyMemory(Output + Used, Input + Offset, Copied);
        }
        else if (Offset == 0 && OutputSize - Used >= LZNT1_CHUNK_SIZE)
        {
            Status = Lznt1DecompressChunk(Output + Used, OutputSize - Used, Input, ChunkSize, &Written);
            if (!NT_SUCCESS(Status))
                return Status;

            Copied = Written;
        }
        else
        {
            Status = Lznt1DecompressChunk(WorkSpace, LZNT1_CHUNK_SIZE, Input, ChunkSize, &Written);
            if (!NT_SUCCESS(Status))
                return Status;

            /* Windows gives back what the workspace held behind a short chunk, this gives back zeros. */
            if (Written < Offset)
            {
                RtlZeroMemory(WorkSpace + Written, LZNT1_CHUNK_SIZE - Written);
                Written = LZNT1_CHUNK_SIZE;
            }

            Copied = min(Written - Offset, OutputSize - Used);
            RtlCopyMemory(Output + Used, WorkSpace + Offset, Copied);
            if (Written < LZNT1_CHUNK_SIZE)
            {
                Used += Copied;
                break;
            }
        }

        Input += ChunkSize;
        Used += Copied;
        if (Used == OutputSize)
            break;

        Offset = 0;
    }

    ASSERT(Used <= OutputSize);
    *FinalSize = Used;
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpCheckCompressionFormat(
    _In_ USHORT Format)
{
    Format &= RTLP_COMPRESSION_FORMAT_MASK;
    if (Format == COMPRESSION_FORMAT_NONE || Format == COMPRESSION_FORMAT_DEFAULT)
        return STATUS_INVALID_PARAMETER;
    /* TODO: the formats after XPRESS_HUFF are missing */
    if (Format > COMPRESSION_FORMAT_XPRESS_HUFF)
        return STATUS_UNSUPPORTED_COMPRESSION;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlGetCompressionWorkSpaceSize(
    _In_ USHORT CompressionFormatAndEngine,
    _Out_ PULONG CompressBufferWorkSpaceSize,
    _Out_ PULONG CompressFragmentWorkSpaceSize)
{
    USHORT Engine = CompressionFormatAndEngine & RTLP_COMPRESSION_ENGINE_MASK;
    BOOLEAN Best = (BOOLEAN)(Engine == COMPRESSION_ENGINE_MAXIMUM);
    NTSTATUS Status;

    Status = RtlpCheckCompressionFormat(CompressionFormatAndEngine);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Engine != COMPRESSION_ENGINE_STANDARD && !Best)
        return STATUS_NOT_SUPPORTED;

    switch (CompressionFormatAndEngine & RTLP_COMPRESSION_FORMAT_MASK)
    {
        case COMPRESSION_FORMAT_LZNT1:
            *CompressBufferWorkSpaceSize = Best ? LZNT1_MAXIMUM_WORKSPACE : LZNT1_STANDARD_WORKSPACE;
            *CompressFragmentWorkSpaceSize = LZNT1_FRAGMENT_WORKSPACE;
            break;

        case COMPRESSION_FORMAT_XPRESS:
            *CompressBufferWorkSpaceSize = RtlpXpressWorkSpaceSize(Best);
            *CompressFragmentWorkSpaceSize = 0;
            break;

        case COMPRESSION_FORMAT_XPRESS_HUFF:
            *CompressBufferWorkSpaceSize = RtlpXpressHuffmanWorkSpaceSize(Best);
            *CompressFragmentWorkSpaceSize = RTLP_XPRESS_HUFFMAN_DECODER_SIZE + 9;
            break;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlCompressBuffer(
    _In_ USHORT CompressionFormatAndEngine,
    _In_reads_bytes_(UncompressedBufferSize) PUCHAR UncompressedBuffer,
    _In_ ULONG UncompressedBufferSize,
    _Out_writes_bytes_to_(CompressedBufferSize, *FinalCompressedSize) PUCHAR CompressedBuffer,
    _In_ ULONG CompressedBufferSize,
    _In_ ULONG UncompressedChunkSize,
    _Out_ PULONG FinalCompressedSize,
    _In_ PVOID WorkSpace)
{
    USHORT Engine = CompressionFormatAndEngine & RTLP_COMPRESSION_ENGINE_MASK;
    BOOLEAN Best = (BOOLEAN)(Engine == COMPRESSION_ENGINE_MAXIMUM);
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(UncompressedChunkSize);

    Status = RtlpCheckCompressionFormat(CompressionFormatAndEngine);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Engine != COMPRESSION_ENGINE_STANDARD && !Best)
        return STATUS_NOT_SUPPORTED;

    switch (CompressionFormatAndEngine & RTLP_COMPRESSION_FORMAT_MASK)
    {
        case COMPRESSION_FORMAT_LZNT1:
            return Lznt1Compress(UncompressedBuffer, UncompressedBufferSize, CompressedBuffer,
                                 CompressedBufferSize, FinalCompressedSize, Best, WorkSpace);

        case COMPRESSION_FORMAT_XPRESS:
            return RtlpXpressCompress(UncompressedBuffer, UncompressedBufferSize, CompressedBuffer,
                                      CompressedBufferSize, FinalCompressedSize, Best, WorkSpace);

        default:
            return RtlpXpressHuffmanCompress(UncompressedBuffer, UncompressedBufferSize, CompressedBuffer,
                                             CompressedBufferSize, FinalCompressedSize, Best, WorkSpace);
    }
}

NTSTATUS
NTAPI
RtlDecompressBufferEx(
    _In_ USHORT CompressionFormat,
    _Out_writes_bytes_to_(UncompressedBufferSize, *FinalUncompressedSize) PUCHAR UncompressedBuffer,
    _In_ ULONG UncompressedBufferSize,
    _In_reads_bytes_(CompressedBufferSize) PUCHAR CompressedBuffer,
    _In_ ULONG CompressedBufferSize,
    _Out_ PULONG FinalUncompressedSize,
    _In_opt_ PVOID WorkSpace)
{
    NTSTATUS Status;

    Status = RtlpCheckCompressionFormat(CompressionFormat);
    if (!NT_SUCCESS(Status))
        return Status;

    switch (CompressionFormat & RTLP_COMPRESSION_FORMAT_MASK)
    {
        case COMPRESSION_FORMAT_LZNT1:
            return Lznt1Decompress(UncompressedBuffer, UncompressedBufferSize, CompressedBuffer,
                                   CompressedBufferSize, FinalUncompressedSize);

        case COMPRESSION_FORMAT_XPRESS:
            return RtlpXpressDecompress(UncompressedBuffer, UncompressedBufferSize, CompressedBuffer,
                                        CompressedBufferSize, FinalUncompressedSize);

        default:
            if (WorkSpace == NULL)
                return STATUS_INVALID_USER_BUFFER;
            return RtlpXpressHuffmanDecompress(UncompressedBuffer, UncompressedBufferSize, CompressedBuffer,
                                               CompressedBufferSize, FinalUncompressedSize, WorkSpace);
    }
}

NTSTATUS
NTAPI
RtlDecompressBuffer(
    _In_ USHORT CompressionFormat,
    _Out_writes_bytes_to_(UncompressedBufferSize, *FinalUncompressedSize) PUCHAR UncompressedBuffer,
    _In_ ULONG UncompressedBufferSize,
    _In_reads_bytes_(CompressedBufferSize) PUCHAR CompressedBuffer,
    _In_ ULONG CompressedBufferSize,
    _Out_ PULONG FinalUncompressedSize)
{
    return RtlDecompressBufferEx(CompressionFormat, UncompressedBuffer, UncompressedBufferSize, CompressedBuffer,
                                 CompressedBufferSize, FinalUncompressedSize, NULL);
}

NTSTATUS
NTAPI
RtlDecompressFragment(
    _In_ USHORT CompressionFormat,
    _Out_writes_bytes_to_(UncompressedFragmentSize, *FinalUncompressedSize) PUCHAR UncompressedFragment,
    _In_ ULONG UncompressedFragmentSize,
    _In_reads_bytes_(CompressedBufferSize) PUCHAR CompressedBuffer,
    _In_ ULONG CompressedBufferSize,
    _In_range_(<, CompressedBufferSize) ULONG FragmentOffset,
    _Out_ PULONG FinalUncompressedSize,
    _In_ PVOID WorkSpace)
{
    NTSTATUS Status;

    Status = RtlpCheckCompressionFormat(CompressionFormat);
    if (!NT_SUCCESS(Status))
        return Status;
    if ((CompressionFormat & RTLP_COMPRESSION_FORMAT_MASK) != COMPRESSION_FORMAT_LZNT1)
        return STATUS_UNSUPPORTED_COMPRESSION;

    return Lznt1DecompressFragment(UncompressedFragment, UncompressedFragmentSize, CompressedBuffer,
                                   CompressedBufferSize, FragmentOffset, FinalUncompressedSize, WorkSpace);
}

NTSTATUS
NTAPI
RtlDecompressBufferEx2(
    _In_ USHORT CompressionFormat,
    _Out_writes_bytes_to_(UncompressedBufferSize, *FinalUncompressedSize) PUCHAR UncompressedBuffer,
    _In_ ULONG UncompressedBufferSize,
    _In_reads_bytes_(CompressedBufferSize) PUCHAR CompressedBuffer,
    _In_ ULONG CompressedBufferSize,
    _In_ ULONG UncompressedChunkSize,
    _Out_ PULONG FinalUncompressedSize,
    _In_opt_ PVOID WorkSpace)
{
    /* TODO: chunk sizes other than 4096 bytes are not honored */
    UNREFERENCED_PARAMETER(UncompressedChunkSize);

    return RtlDecompressBufferEx(CompressionFormat, UncompressedBuffer, UncompressedBufferSize, CompressedBuffer,
                                 CompressedBufferSize, FinalUncompressedSize, WorkSpace);
}

NTSTATUS
NTAPI
RtlDecompressFragmentEx(
    _In_ USHORT CompressionFormat,
    _Out_writes_bytes_to_(UncompressedFragmentSize, *FinalUncompressedSize) PUCHAR UncompressedFragment,
    _In_ ULONG UncompressedFragmentSize,
    _In_reads_bytes_(CompressedBufferSize) PUCHAR CompressedBuffer,
    _In_ ULONG CompressedBufferSize,
    _In_ ULONG FragmentOffset,
    _In_ ULONG UncompressedChunkSize,
    _Out_ PULONG FinalUncompressedSize,
    _In_ PVOID WorkSpace)
{
    UNREFERENCED_PARAMETER(UncompressedChunkSize);

    return RtlDecompressFragment(CompressionFormat, UncompressedFragment, UncompressedFragmentSize, CompressedBuffer,
                                 CompressedBufferSize, FragmentOffset, FinalUncompressedSize, WorkSpace);
}

static
NTSTATUS
RtlpCheckChunkFormat(
    _In_ USHORT Format)
{
    NTSTATUS Status = RtlpCheckCompressionFormat(Format);

    if (NT_SUCCESS(Status) && (Format & RTLP_COMPRESSION_FORMAT_MASK) != COMPRESSION_FORMAT_LZNT1)
        Status = STATUS_UNSUPPORTED_COMPRESSION;
    return Status;
}

/* Two bytes of zeros end a list of chunks, and what is not longer than that and a byte holds no chunk. */
NTSTATUS
NTAPI
RtlDescribeChunk(
    _In_ USHORT CompressionFormat,
    _Inout_ PUCHAR *CompressedBuffer,
    _In_ PUCHAR EndOfCompressedBufferPlus1,
    _Out_ PUCHAR *ChunkBuffer,
    _Out_ PULONG ChunkSize)
{
    PUCHAR Chunk = *CompressedBuffer;
    ULONG Size;
    NTSTATUS Status;
    USHORT Header;

    Status = RtlpCheckChunkFormat(CompressionFormat);
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(Chunk <= EndOfCompressedBufferPlus1);
    *ChunkBuffer = Chunk;
    *ChunkSize = 0;
    if (EndOfCompressedBufferPlus1 - Chunk <= LZNT1_HEADER_SIZE + 1)
        return STATUS_NO_MORE_ENTRIES;

    Header = *(UNALIGNED USHORT *)Chunk;
    if (Header == 0)
        return STATUS_NO_MORE_ENTRIES;

    Size = LZNT1_HEADER_SIZE + (Header & LZNT1_SIZE_MASK) + 1;
    *ChunkSize = Size;
    if ((Header & LZNT1_SIGNATURE_MASK) != LZNT1_SIGNATURE || (ULONG_PTR)(EndOfCompressedBufferPlus1 - Chunk) < Size)
        return STATUS_BAD_COMPRESSION_BUFFER;

    if (!(Header & LZNT1_COMPRESSED_FLAG))
    {
        if (Size != LZNT1_HEADER_SIZE + LZNT1_CHUNK_SIZE)
            return STATUS_BAD_COMPRESSION_BUFFER;

        *ChunkBuffer = Chunk + LZNT1_HEADER_SIZE;
        *ChunkSize = LZNT1_CHUNK_SIZE;
    }
    else if (Size == sizeof(Lznt1ZeroChunk) && RtlEqualMemory(Chunk, Lznt1ZeroChunk, 4))
    {
        *ChunkSize = 0;
    }

    *CompressedBuffer = Chunk + Size;
    return STATUS_SUCCESS;
}

/* The chunk at the position is replaced, and the header behind it moves to the end of the new one. */
NTSTATUS
NTAPI
RtlReserveChunk(
    _In_ USHORT CompressionFormat,
    _Inout_ PUCHAR *CompressedBuffer,
    _In_ PUCHAR EndOfCompressedBufferPlus1,
    _Out_ PUCHAR *ChunkBuffer,
    _In_ ULONG ChunkSize)
{
    PUCHAR Chunk = *CompressedBuffer, Next = Chunk, OldBuffer;
    ULONG Size = ChunkSize, OldSize;
    NTSTATUS Status;
    USHORT Header = 0;

    Status = RtlDescribeChunk(CompressionFormat, &Next, EndOfCompressedBufferPlus1, &OldBuffer, &OldSize);
    if (!NT_SUCCESS(Status) && Status != STATUS_NO_MORE_ENTRIES)
        return Status;
    if (EndOfCompressedBufferPlus1 - Next >= LZNT1_HEADER_SIZE)
        Header = *(UNALIGNED USHORT *)Next;

    *ChunkBuffer = Chunk;
    if ((ULONG_PTR)(EndOfCompressedBufferPlus1 - Chunk) < ChunkSize)
        return STATUS_BUFFER_TOO_SMALL;

    if (ChunkSize == 0)
        Size = sizeof(Lznt1ZeroChunk);
    else if (ChunkSize == LZNT1_CHUNK_SIZE)
        Size = LZNT1_HEADER_SIZE + LZNT1_CHUNK_SIZE;

    *CompressedBuffer = Chunk + Size;
    if ((ULONG_PTR)(EndOfCompressedBufferPlus1 - Chunk) < (ULONG_PTR)Size + LZNT1_HEADER_SIZE)
        return STATUS_BUFFER_TOO_SMALL;

    if (ChunkSize == 0)
    {
        RtlCopyMemory(Chunk, Lznt1ZeroChunk, sizeof(Lznt1ZeroChunk));
    }
    else if (ChunkSize == LZNT1_CHUNK_SIZE)
    {
        *(UNALIGNED USHORT *)Chunk = LZNT1_RAW_CHUNK | (LZNT1_CHUNK_SIZE - 1);
        *ChunkBuffer = Chunk + LZNT1_HEADER_SIZE;
    }

    *(UNALIGNED USHORT *)(Chunk + Size) = Header;
    return STATUS_SUCCESS;
}

/* The chunks have to save a sixteenth of the data, as the documentation asks for a buffer of that size. */
NTSTATUS
NTAPI
RtlCompressChunks(
    _In_reads_bytes_(UncompressedBufferSize) PUCHAR UncompressedBuffer,
    _In_ ULONG UncompressedBufferSize,
    _Out_writes_bytes_(CompressedBufferSize) PUCHAR CompressedBuffer,
    _In_range_(>=, (UncompressedBufferSize - (UncompressedBufferSize / 16))) ULONG CompressedBufferSize,
    _Inout_updates_bytes_(CompressedDataInfoLength) PCOMPRESSED_DATA_INFO CompressedDataInfo,
    _In_range_(>, sizeof(COMPRESSED_DATA_INFO)) ULONG CompressedDataInfoLength,
    _In_ PVOID WorkSpace)
{
    ULONG ChunkSize = 1UL << CompressedDataInfo->ChunkShift;
    ULONG Room = min(CompressedBufferSize, UncompressedBufferSize - UncompressedBufferSize / 16);
    ULONG Size, Final;
    NTSTATUS Status;

    ASSERT(CompressedDataInfo->ChunkShift < 32);
    UNREFERENCED_PARAMETER(CompressedDataInfoLength);

    CompressedDataInfo->NumberOfChunks = 0;
    do
    {
        Size = min(UncompressedBufferSize, ChunkSize);
        Final = 0;
        Status = RtlCompressBuffer(CompressedDataInfo->CompressionFormatAndEngine, UncompressedBuffer, Size,
                                   CompressedBuffer, Room, LZNT1_CHUNK_SIZE, &Final, WorkSpace);
        if (Status == STATUS_BUFFER_ALL_ZEROS)
        {
            Final = 0;
        }
        else if (!NT_SUCCESS(Status))
        {
            if (Room < ChunkSize)
                return STATUS_BUFFER_TOO_SMALL;

            Final = ChunkSize;
            RtlCopyMemory(CompressedBuffer, UncompressedBuffer, Size);
            RtlZeroMemory(CompressedBuffer + Size, ChunkSize - Size);
        }

        ASSERT(Final <= Room);
        CompressedDataInfo->CompressedChunkSizes[CompressedDataInfo->NumberOfChunks++] = Final;
        CompressedBuffer += Final;
        Room -= Final;
        UncompressedBuffer += Size;
        UncompressedBufferSize -= Size;
    } while (UncompressedBufferSize != 0);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlDecompressChunks(
    _Out_writes_bytes_(UncompressedBufferSize) PUCHAR UncompressedBuffer,
    _In_ ULONG UncompressedBufferSize,
    _In_reads_bytes_(CompressedBufferSize) PUCHAR CompressedBuffer,
    _In_ ULONG CompressedBufferSize,
    _In_reads_bytes_(CompressedTailSize) PUCHAR CompressedTail,
    _In_ ULONG CompressedTailSize,
    _In_ PCOMPRESSED_DATA_INFO CompressedDataInfo)
{
    ULONG ChunkSize = 1UL << CompressedDataInfo->ChunkShift;
    ULONG Index, Size, Packed, Final;
    PUCHAR Chunk, Joined;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(CompressedDataInfo->ChunkShift < 32);

    for (Index = 0; Index < CompressedDataInfo->NumberOfChunks && UncompressedBufferSize != 0; Index++)
    {
        Packed = CompressedDataInfo->CompressedChunkSizes[Index];
        Size = min(UncompressedBufferSize, ChunkSize);
        Joined = NULL;
        Final = 0;

        if (CompressedBufferSize == 0)
        {
            CompressedBuffer = CompressedTail;
            CompressedBufferSize = CompressedTailSize;
            CompressedTailSize = 0;
        }

        Chunk = CompressedBuffer;
        if (Packed > CompressedBufferSize)
        {
            if (Packed - CompressedBufferSize > CompressedTailSize)
                return STATUS_BAD_COMPRESSION_BUFFER;

            Joined = RtlpAllocateMemory(Packed, 'pmoC');
            if (Joined == NULL)
                return STATUS_INSUFFICIENT_RESOURCES;

            RtlCopyMemory(Joined, CompressedBuffer, CompressedBufferSize);
            RtlCopyMemory(Joined + CompressedBufferSize, CompressedTail, Packed - CompressedBufferSize);
            CompressedBuffer = CompressedTail + (Packed - CompressedBufferSize);
            CompressedBufferSize = CompressedTailSize - (Packed - CompressedBufferSize);
            CompressedTailSize = 0;
            Chunk = Joined;
        }
        else
        {
            CompressedBuffer += Packed;
            CompressedBufferSize -= Packed;
        }

        if (Packed == ChunkSize)
        {
            RtlCopyMemory(UncompressedBuffer, Chunk, Size);
            Final = Size;
        }
        else if (Packed != 0)
        {
            Status = RtlDecompressBuffer(CompressedDataInfo->CompressionFormatAndEngine, UncompressedBuffer, Size,
                                         Chunk, Packed, &Final);
        }

        if (Joined != NULL)
            RtlpFreeMemory(Joined, 'pmoC');
        if (!NT_SUCCESS(Status))
            return Status;

        ASSERT(Final <= Size);
        RtlZeroMemory(UncompressedBuffer + Final, Size - Final);
        UncompressedBuffer += Size;
        UncompressedBufferSize -= Size;
    }

    RtlZeroMemory(UncompressedBuffer, UncompressedBufferSize);
    return STATUS_SUCCESS;
}
