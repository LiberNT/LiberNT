/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the routines that work with lists of compressed chunks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ntifs.h>

#define TAG 'hCmK'
#define KEPT 0x7777
#define LZNT1 COMPRESSION_FORMAT_LZNT1
#define XPRESS 3

static PUCHAR Input, Packed, Output, Tail, WorkSpace;

typedef struct _TEST_INFO
{
    COMPRESSED_DATA_INFO Info;
    ULONG More[20];
} TEST_INFO;

static VOID
Fill(PUCHAR Buffer, ULONG Size, ULONG Kind)
{
    ULONG i, Seed = 0x1234567;

    for (i = 0; i < Size; i++)
    {
        Seed = Seed * 1103515245 + 12345;
        Buffer[i] = Kind == 0 ? 0 : Kind == 1 ? 'x' : (UCHAR)(Seed >> 16);
    }
}

static VOID
Test_Describe(VOID)
{
    static const struct
    {
        USHORT Format;
        USHORT Length;
        UCHAR Data[6];
        NTSTATUS Status;
        ULONG Advance;
        ULONG Offset;
        ULONG Size;
    } Tests[] =
    {
        { 0, 100, { 5, 0xB0 }, STATUS_INVALID_PARAMETER, 0, KEPT, KEPT },
        { 1, 100, { 5, 0xB0 }, STATUS_INVALID_PARAMETER, 0, KEPT, KEPT },
        { 3, 100, { 5, 0xB0 }, STATUS_UNSUPPORTED_COMPRESSION, 0, KEPT, KEPT },
        { 4, 100, { 5, 0xB0 }, STATUS_UNSUPPORTED_COMPRESSION, 0, KEPT, KEPT },
        { 9, 100, { 5, 0xB0 }, STATUS_UNSUPPORTED_COMPRESSION, 0, KEPT, KEPT },
        { LZNT1, 100, { 5, 0xB0 }, STATUS_SUCCESS, 8, 0, 8 },
        { LZNT1 | 0x300, 100, { 5, 0xB0 }, STATUS_SUCCESS, 8, 0, 8 },
        { LZNT1, 8, { 5, 0xB0 }, STATUS_SUCCESS, 8, 0, 8 },
        { LZNT1, 7, { 5, 0xB0 }, STATUS_BAD_COMPRESSION_BUFFER, 0, 0, 8 },
        { LZNT1, 4, { 5, 0xB0 }, STATUS_BAD_COMPRESSION_BUFFER, 0, 0, 8 },
        { LZNT1, 3, { 0, 0xB0 }, STATUS_NO_MORE_ENTRIES, 0, 0, 0 },
        { LZNT1, 4, { 0, 0xB0 }, STATUS_SUCCESS, 3, 0, 3 },
        { LZNT1, 2, { 5, 0xB0 }, STATUS_NO_MORE_ENTRIES, 0, 0, 0 },
        { LZNT1, 0, { 5, 0xB0 }, STATUS_NO_MORE_ENTRIES, 0, 0, 0 },
        { LZNT1, 100, { 0, 0, 1 }, STATUS_NO_MORE_ENTRIES, 0, 0, 0 },
        { LZNT1, 0x1002, { 0xFF, 0x3F }, STATUS_SUCCESS, 0x1002, 2, 0x1000 },
        { LZNT1, 0x1001, { 0xFF, 0x3F }, STATUS_BAD_COMPRESSION_BUFFER, 0, 0, 0x1002 },
        { LZNT1, 100, { 5, 0x30 }, STATUS_BAD_COMPRESSION_BUFFER, 0, 0, 8 },
        { LZNT1, 100, { 5, 0x80 }, STATUS_BAD_COMPRESSION_BUFFER, 0, 0, 8 },
        { LZNT1, 100, { 5, 0xF0 }, STATUS_BAD_COMPRESSION_BUFFER, 0, 0, 8 },
        { LZNT1, 0x1100, { 0xFF, 0xBF }, STATUS_SUCCESS, 0x1002, 0, 0x1002 },
        { LZNT1, 100, { 3, 0xB0, 2, 0, 0xFC, 0x0F }, STATUS_SUCCESS, 6, 0, 0 },
        { LZNT1, 100, { 3, 0xB0, 2, 0, 0xFB, 0x0F }, STATUS_SUCCESS, 6, 0, 0 },
        { LZNT1, 100, { 3, 0xB0, 2, 'x', 0xFC, 0x0F }, STATUS_SUCCESS, 6, 0, 6 },
    };
    PUCHAR Next, Chunk;
    ULONG i, Size;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        RtlZeroMemory(Packed, 0x2000);
        RtlCopyMemory(Packed, Tests[i].Data, sizeof(Tests[i].Data));
        Next = Packed;
        Chunk = Packed + KEPT;
        Size = KEPT;
        ok(RtlDescribeChunk(Tests[i].Format, &Next, Packed + Tests[i].Length, &Chunk, &Size) == Tests[i].Status, "%lu: other status\n", i);
        ok(Next == Packed + Tests[i].Advance, "%lu: moved by %lx\n", i, (ULONG)(Next - Packed));
        ok(Chunk == Packed + Tests[i].Offset, "%lu: chunk at %lx\n", i, (ULONG)(Chunk - Packed));
        ok(Size == Tests[i].Size, "%lu: size %lx\n", i, Size);
    }
}

static VOID
Test_Reserve(VOID)
{
    static const struct
    {
        USHORT Room;
        USHORT Size;
        NTSTATUS Status;
        ULONG Advance;
        ULONG Offset;
    } Tests[] =
    {
        { 7, 0, STATUS_BUFFER_TOO_SMALL, 6, 0 },
        { 8, 0, STATUS_SUCCESS, 6, 0 },
        { 2, 1, STATUS_BUFFER_TOO_SMALL, 1, 0 },
        { 3, 1, STATUS_SUCCESS, 1, 0 },
        { 0x100, 0x20, STATUS_SUCCESS, 0x20, 0 },
        { 0x100, 0xFE, STATUS_SUCCESS, 0xFE, 0 },
        { 0x100, 0xFF, STATUS_BUFFER_TOO_SMALL, 0xFF, 0 },
        { 0x100, 0x101, STATUS_BUFFER_TOO_SMALL, 0, 0 },
        { 0x1003, 0x1000, STATUS_BUFFER_TOO_SMALL, 0x1002, 0 },
        { 0x1004, 0x1000, STATUS_SUCCESS, 0x1002, 2 },
        { 0x1800, 0x1001, STATUS_SUCCESS, 0x1001, 0 },
    };
    static const UCHAR Zero[] = { 3, 0xB0, 2, 0, 0xFC, 0x0F, 0, 0 };
    static const UCHAR Two[] = { 3, 0xB0, 2, 'x', 0xFC, 0x0F, 5, 0xB0, 0, 1, 2, 3, 4, 5, 0, 0 };
    PUCHAR Next, Chunk;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        RtlZeroMemory(Packed, 0x2000);
        Next = Packed;
        Chunk = NULL;
        ok(RtlReserveChunk(LZNT1, &Next, Packed + Tests[i].Room, &Chunk, Tests[i].Size) == Tests[i].Status, "%lu: other status\n", i);
        ok(Next == Packed + Tests[i].Advance, "%lu: moved by %lx\n", i, (ULONG)(Next - Packed));
        ok(Chunk == Packed + Tests[i].Offset, "%lu: chunk at %lx\n", i, (ULONG)(Chunk - Packed));
        if (NT_SUCCESS(Tests[i].Status) && !Tests[i].Size)
            ok(RtlEqualMemory(Packed, Zero, sizeof(Zero)), "%lu: no chunk of zeros\n", i);
        else if (Tests[i].Offset)
            ok(Packed[0] == 0xFF && Packed[1] == 0x3F, "%lu: header %02x %02x\n", i, Packed[0], Packed[1]);
        else
            ok(!Packed[0] && !Packed[1], "%lu: header %02x %02x\n", i, Packed[0], Packed[1]);
    }

    /* The header of the chunk behind the replaced one moves along */
    RtlZeroMemory(Packed, 0x2000);
    RtlCopyMemory(Packed, Two, sizeof(Two));
    Next = Packed;
    ok_eq_hex(RtlReserveChunk(LZNT1, &Next, Packed + 0x100, &Chunk, 0x10), STATUS_SUCCESS);
    ok(Next == Packed + 0x10, "moved by %lx\n", (ULONG)(Next - Packed));
    ok(Packed[0x10] == 5 && Packed[0x11] == 0xB0, "header %02x %02x\n", Packed[0x10], Packed[0x11]);

    RtlFillMemory(Packed, 0x2000, 0xEE);
    Next = Packed;
    Chunk = NULL;
    ok_eq_hex(RtlReserveChunk(LZNT1, &Next, Packed + 0x100, &Chunk, 0x10), STATUS_BAD_COMPRESSION_BUFFER);
    ok_eq_pointer(Next, Packed);
    ok_eq_pointer(Chunk, NULL);
    ok_eq_hex(RtlReserveChunk(1, &Next, Packed + 0x100, &Chunk, 0x10), STATUS_INVALID_PARAMETER);
    ok_eq_hex(RtlReserveChunk(3, &Next, Packed + 0x100, &Chunk, 0x10), STATUS_UNSUPPORTED_COMPRESSION);
}

static VOID
Test_Chunks(USHORT Format, UCHAR Shift, ULONG Kinds, ULONG Size, NTSTATUS Status, ULONG Count, const ULONG *Sizes)
{
    TEST_INFO Info;
    ULONG i, Cut, Total = 0;
    NTSTATUS Result;

    for (i = 0; i * 4096 < Size; i++)
        Fill(Input + i * 4096, 4096, (Kinds >> (4 * i)) & 15);
    RtlFillMemory(&Info, sizeof(Info), 0xCC);
    Info.Info.CompressionFormatAndEngine = Format;
    Info.Info.CompressionUnitShift = 16;
    Info.Info.ChunkShift = Shift;
    Info.Info.ClusterShift = 12;
    Result = RtlCompressChunks(Input, Size, Packed, 0x8000, &Info.Info, sizeof(Info), WorkSpace);
    ok(Result == Status, "format %x, kinds %lx, size %lx: status %lx\n", Format, Kinds, Size, Result);
    ok(Info.Info.NumberOfChunks == Count, "format %x, kinds %lx, size %lx: %u chunks\n", Format, Kinds, Size, Info.Info.NumberOfChunks);
    for (i = 0; i < Count; i++)
    {
        if (Sizes)
            ok(Info.Info.CompressedChunkSizes[i] == Sizes[i], "format %x, kinds %lx, size %lx: chunk %lu has %lx bytes\n", Format, Kinds, Size, i,
               Info.Info.CompressedChunkSizes[i]);
        Total += Info.Info.CompressedChunkSizes[i];
    }
    if (!NT_SUCCESS(Result) || !NT_SUCCESS(Status) || !Size)
        return;

    for (Cut = 0; Cut <= Total; Cut += (Total > 100 ? 41 : 1))
    {
        RtlFillMemory(Output, Size + 0x1100, 0xAA);
        RtlFillMemory(Tail, 0x8000, 0xDD);
        RtlCopyMemory(Tail, Packed, Total);
        RtlFillMemory(Tail + 0x8000, 0x8000, 0xDD);
        RtlCopyMemory(Tail + 0x8000, Packed + Cut, Total - Cut);
        RtlFillMemory(Tail + Cut, 0x8000 - Cut, 0xDD);
        Result = RtlDecompressChunks(Output, Size + 0x1010, Tail, Cut, Tail + 0x8000, Total - Cut, &Info.Info);
        ok(Result == STATUS_SUCCESS, "format %x, kinds %lx, size %lx, cut %lx of %lx: status %lx\n", Format, Kinds, Size, Cut, Total, Result);
        if (NT_SUCCESS(Result))
        {
            ok(RtlEqualMemory(Output, Input, Size), "format %x, kinds %lx, size %lx, cut %lx: other data\n", Format, Kinds, Size, Cut);
            for (i = 0; i < 0x1010 && !Output[Size + i]; i++)
                NOTHING;
            ok(i == 0x1010, "format %x, kinds %lx, size %lx, cut %lx: byte %lx behind the data\n", Format, Kinds, Size, Cut, i);
            /* Windows joins a split chunk of 0x1002 bytes in the last 0x1000 bytes of the output buffer */
            ok(Output[Size + 0x1012] == 0xAA, "written behind the buffer\n");
        }
    }

    for (Cut = 0; Cut < 2; Cut++)
    {
        RtlFillMemory(Output, Size + 0x1100, 0xAA);
        Result = RtlDecompressChunks(Output, Size - Cut * 100, Packed, Total, NULL, 0, &Info.Info);
        ok(Result == (Cut && Format == XPRESS ? STATUS_BAD_COMPRESSION_BUFFER : STATUS_SUCCESS), "format %x, kinds %lx, size %lx: status %lx for %lx less\n",
           Format, Kinds, Size, Result, Cut * 100);
        if (NT_SUCCESS(Result))
            ok(RtlEqualMemory(Output, Input, Size - Cut * 100), "format %x, kinds %lx, size %lx: other data\n", Format, Kinds, Size);
        ok(Output[Size - Cut * 100] == 0xAA, "written behind the buffer\n");
    }
}

START_TEST(RtlChunksKM)
{
    static const ULONG Mixed[] = { 0, 6, 0x1002 }, First[] = { 0x1002, 6, 6, 6 }, Runs[] = { 6, 6, 6, 6 }, Zeros[4];
    static const ULONG Large[] = { 12, 12 }, Three[] = { 0x1002, 0x1002, 0x1002 }, Raw[] = { 0x1000, 0x1000, 0x1000 }, Express[] = { 11, 11, 11, 11 };
    PUCHAR Memory;

    Memory = ExAllocatePoolWithTag(NonPagedPoolNx, 0x30000, TAG);
    WorkSpace = ExAllocatePoolWithTag(NonPagedPoolNx, 0x61000, TAG);
    if (skip(Memory != NULL && WorkSpace != NULL, "no memory\n"))
        return;
    Input = Memory;
    Packed = Memory + 0x8000;
    Output = Memory + 0x10000;
    Tail = Memory + 0x20000;

    Test_Describe();
    Test_Reserve();
    Test_Chunks(LZNT1, 12, 0x210, 0x3000, STATUS_SUCCESS, 3, Mixed);
    Test_Chunks(LZNT1, 12, 0x1112, 0x4000, STATUS_SUCCESS, 4, First);
    Test_Chunks(LZNT1, 12, 0x1111, 0x4000, STATUS_SUCCESS, 4, Runs);
    Test_Chunks(LZNT1 | 0x100, 12, 0x1111, 0x4000, STATUS_SUCCESS, 4, Runs);
    Test_Chunks(LZNT1, 12, 0, 0x4000, STATUS_SUCCESS, 4, Zeros);
    Test_Chunks(LZNT1, 12, 0, 0, STATUS_SUCCESS, 1, Zeros);
    Test_Chunks(LZNT1, 13, 0x1111, 0x4000, STATUS_SUCCESS, 2, Large);
    Test_Chunks(LZNT1, 12, 0x2222, 0x4000, STATUS_BUFFER_TOO_SMALL, 3, Three);
    Test_Chunks(LZNT1, 12, 0x2, 0x1000, STATUS_BUFFER_TOO_SMALL, 0, NULL);
    Test_Chunks(LZNT1, 12, 0x2222, 0x3400, STATUS_BUFFER_TOO_SMALL, 3, Three);
    Test_Chunks(LZNT1, 12, 0x2111, 0x3100, STATUS_SUCCESS, 4, NULL);
    Test_Chunks(XPRESS, 12, 0x1111, 0x4000, STATUS_SUCCESS, 4, Express);
    Test_Chunks(0, 12, 0x2222, 0x4000, STATUS_BUFFER_TOO_SMALL, 3, Raw);
    Test_Chunks(9, 12, 0x2222, 0x4000, STATUS_BUFFER_TOO_SMALL, 3, Raw);
    Test_Chunks(LZNT1 | 0x200, 12, 0x2222, 0x4000, STATUS_BUFFER_TOO_SMALL, 3, Raw);

    ExFreePoolWithTag(WorkSpace, TAG);
    ExFreePoolWithTag(Memory, TAG);
}
