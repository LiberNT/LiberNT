/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the compression routines with valid, odd and damaged data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define LZNT1 COMPRESSION_FORMAT_LZNT1
#define XPRESS COMPRESSION_FORMAT_XPRESS
#define HUFFMAN COMPRESSION_FORMAT_XPRESS_HUFF
#define KEPT 0x7777

typedef NTSTATUS (NTAPI *PFN_DECOMPRESS_EX)(USHORT, PUCHAR, ULONG, PUCHAR, ULONG, PULONG, PVOID);
typedef NTSTATUS (NTAPI *PFN_DECOMPRESS_FRAGMENT)(USHORT, PUCHAR, ULONG, PUCHAR, ULONG, ULONG, PULONG, PVOID);

static PFN_DECOMPRESS_EX pRtlDecompressBufferEx;
static PFN_DECOMPRESS_FRAGMENT pRtlDecompressFragment;
static PUCHAR Input, Packed, Output, WorkSpace;

static VOID
Fill(PUCHAR Buffer, ULONG Size, ULONG Kind)
{
    ULONG i, Seed = 0x1234567;

    for (i = 0; i < Size; i++)
    {
        Seed = Seed * 1103515245 + 12345;
        switch (Kind)
        {
            case 0: Buffer[i] = 0; break;
            case 1: Buffer[i] = 'x'; break;
            case 2: Buffer[i] = (UCHAR)(Seed >> 16); break;
            case 3: Buffer[i] = (UCHAR)('a' + ((Seed >> 16) & 3)); break;
            default: Buffer[i] = (UCHAR)(i / 7 + ((Seed >> 16) % 50 == 0)); break;
        }
    }
}

static VOID
Test_WorkSpace(VOID)
{
    static const struct
    {
        USHORT Format;
        NTSTATUS Status;
        ULONG Buffer;
        ULONG Fragment;
    } Tests[] =
    {
        { 0, STATUS_INVALID_PARAMETER, KEPT, KEPT },
        { 1, STATUS_INVALID_PARAMETER, KEPT, KEPT },
        { 0x200, STATUS_INVALID_PARAMETER, KEPT, KEPT },
        { LZNT1, STATUS_SUCCESS, 0x10020, 0x1000 },
        { LZNT1 | 0x100, STATUS_SUCCESS, 0x20, 0x1000 },
        { LZNT1 | 0x200, STATUS_NOT_SUPPORTED, KEPT, KEPT },
        { LZNT1 | 0x300, STATUS_NOT_SUPPORTED, KEPT, KEPT },
        { XPRESS, STATUS_SUCCESS, 0xEF27, 0 },
        { XPRESS | 0x100, STATUS_SUCCESS, 0x60007, 0 },
        { XPRESS | 0x200, STATUS_NOT_SUPPORTED, KEPT, KEPT },
        { HUFFMAN, STATUS_SUCCESS, 0x28A5F, 0x1429 },
        { HUFFMAN | 0x100, STATUS_SUCCESS, 0x159B3F, 0x1429 },
        { 9, STATUS_UNSUPPORTED_COMPRESSION, KEPT, KEPT },
        { 0x209, STATUS_UNSUPPORTED_COMPRESSION, KEPT, KEPT },
    };
    ULONG i, Buffer, Fragment;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        winetest_push_context("format %x", Tests[i].Format);
        Buffer = Fragment = KEPT;
        ok_ntstatus(RtlGetCompressionWorkSpaceSize(Tests[i].Format, &Buffer, &Fragment), Tests[i].Status);
        ok_hex(Buffer, Tests[i].Buffer);
        ok_hex(Fragment, Tests[i].Fragment);
        if (!NT_SUCCESS(Tests[i].Status))
        {
            Buffer = KEPT;
            ok_ntstatus(RtlCompressBuffer(Tests[i].Format, Input, 16, Packed, 0x1000, 4096, &Buffer, WorkSpace), Tests[i].Status);
            ok_hex(Buffer, KEPT);
        }
        winetest_pop_context();
    }
}

static VOID
Test_RoundTrip(VOID)
{
    static const USHORT Formats[] = { LZNT1, LZNT1 | 0x100, XPRESS, XPRESS | 0x100, HUFFMAN, HUFFMAN | 0x100 };
    static const ULONG Sizes[] = { 1, 7, 8, 9, 300, 4095, 4096, 4097, 12288, 65535, 65536, 65537, 140000 };
    ULONG f, s, Kind, Size, Final;
    BOOLEAN Short;
    NTSTATUS Status;

    for (f = 0; f < RTL_NUMBER_OF(Formats); f++)
    {
        for (s = 0; s < RTL_NUMBER_OF(Sizes); s++)
        {
            for (Kind = 0; Kind < 5; Kind++)
            {
                winetest_push_context("format %x, size %lu, kind %lu", Formats[f], Sizes[s], Kind);
                Fill(Input, Sizes[s], Kind);
                Size = KEPT;
                Short = LOBYTE(Formats[f]) == XPRESS && Sizes[s] < 8;
                Status = RtlCompressBuffer(Formats[f], Input, Sizes[s], Packed, 0x40000, 4096, &Size, WorkSpace);
                ok_ntstatus(Status, Short ? STATUS_BUFFER_TOO_SMALL :
                                    LOBYTE(Formats[f]) == LZNT1 && (!Kind || (Kind == 4 && Sizes[s] == 1)) ? STATUS_BUFFER_ALL_ZEROS : STATUS_SUCCESS);
                if (NT_SUCCESS(Status))
                {
                    if (LOBYTE(Formats[f]) == LZNT1)
                        ok(Packed[Size] == 0 && Packed[Size + 1] == 0, "no end mark: %x %x\n", Packed[Size], Packed[Size + 1]);
                    Final = KEPT;
                    RtlFillMemory(Output, Sizes[s] + 16, 0xAA);
                    ok_ntstatus(pRtlDecompressBufferEx(LOBYTE(Formats[f]), Output, Sizes[s], Packed, Size, &Final, WorkSpace), STATUS_SUCCESS);
                    ok_dec(Final, Sizes[s]);
                    ok(RtlEqualMemory(Input, Output, Sizes[s]), "other data\n");
                    ok_hex(Output[Sizes[s]], 0xAA);
                    if (LOBYTE(Formats[f]) != LZNT1)
                    {
                        ok_ntstatus(RtlCompressBuffer(Formats[f], Input, Sizes[s], Packed, Size - 1, 4096, &Final, WorkSpace),
                                    STATUS_BUFFER_TOO_SMALL);
                        ok_dec(Final, Sizes[s]);
                    }
                }
                else
                {
                    ok_hex(Size, KEPT);
                }
                winetest_pop_context();
            }
        }
    }
}

static VOID
Test_Compress(VOID)
{
    static const UCHAR Run[] = { 0x03, 0xB0, 0x02, 'x', 0xFC, 0x0F };
    static const UCHAR Words[] = "abcabcabcabcdabcd";
    static const UCHAR PackedWords[] = { 0x08, 0xB0, 0x28, 'a', 'b', 'c', 0x06, 0x20, 'd', 0x01, 0x30 };
    ULONG Size;

    Fill(Input, 4096, 1);
    for (Size = 5; Size < 10; Size++)
    {
        ULONG Final = KEPT;

        winetest_push_context("room %lu", Size);
        RtlFillMemory(Packed, 16, 0xEE);
        ok_ntstatus(RtlCompressBuffer(LZNT1, Input, 4096, Packed, Size, 4096, &Final, WorkSpace),
                    Size < 6 ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS);
        ok_hex(Final, Size < 6 ? KEPT : 6);
        if (Size >= 6)
            ok(RtlEqualMemory(Packed, Run, 6), "other data\n");
        ok_hex(Packed[6], Size < 8 ? 0xEE : 0);
        ok_hex(Packed[7], Size < 8 ? 0xEE : 0);
        ok_hex(Packed[8], 0xEE);
        winetest_pop_context();
    }

    Size = KEPT;
    ok_ntstatus(RtlCompressBuffer(LZNT1 | 0x100, (PUCHAR)Words, sizeof(Words) - 1, Packed, 100, 4096, &Size, WorkSpace), STATUS_SUCCESS);
    ok_dec(Size, sizeof(PackedWords));
    ok(RtlEqualMemory(Packed, PackedWords, sizeof(PackedWords)), "other data\n");
    Size = KEPT;
    ok_ntstatus(RtlCompressBuffer(LZNT1, (PUCHAR)Words, 8, Packed, 10, 4096, &Size, WorkSpace), STATUS_SUCCESS);
    ok_dec(Size, 8);
    Size = KEPT;
    ok_ntstatus(RtlCompressBuffer(LZNT1, (PUCHAR)"abcdefgh", 8, Packed, 10, 4096, &Size, WorkSpace), STATUS_SUCCESS);
    ok_dec(Size, 10);
    ok(RtlEqualMemory(Packed, "\x07\x30" "abcdefgh", 10), "other data\n");
    ok_ntstatus(RtlCompressBuffer(LZNT1, (PUCHAR)"abcdefgh", 8, Packed, 9, 4096, &Size, WorkSpace), STATUS_BUFFER_TOO_SMALL);

    Size = KEPT;
    ok_ntstatus(RtlCompressBuffer(LZNT1, Input, 0, Packed, 100, 4096, &Size, WorkSpace), STATUS_BUFFER_ALL_ZEROS);
    ok_dec(Size, 0);
    Size = KEPT;
    ok_ntstatus(RtlCompressBuffer(XPRESS, Input, 4096, Packed, 63, 4096, &Size, WorkSpace), STATUS_BUFFER_TOO_SMALL);
    ok_hex(Size, KEPT);
    ok_ntstatus(RtlCompressBuffer(XPRESS, Input, 4096, Packed, 64, 4096, &Size, WorkSpace), STATUS_SUCCESS);
    ok_hex(Size, 0xB);
    Size = KEPT;
    ok_ntstatus(RtlCompressBuffer(HUFFMAN, Input, 4096, Packed, 299, 4096, &Size, WorkSpace), STATUS_BUFFER_TOO_SMALL);
    ok_hex(Size, KEPT);
    ok_ntstatus(RtlCompressBuffer(HUFFMAN, Input, 4096, Packed, 300, 4096, &Size, WorkSpace), STATUS_SUCCESS);
    ok_ntstatus(RtlCompressBuffer(HUFFMAN, Input, 0, Packed, 300, 4096, &Size, WorkSpace), STATUS_SUCCESS);
    ok_dec(Size, 260);
}

static VOID
Test_Damaged(VOID)
{
    static const struct
    {
        USHORT Format;
        UCHAR Size;
        UCHAR Data[20];
        ULONG Room;
        NTSTATUS Status;
        ULONG Final;
    } Tests[] =
    {
        { LZNT1, 0, { 0 }, 16, STATUS_BAD_COMPRESSION_BUFFER },
        { LZNT1, 1, { 3 }, 16, STATUS_BAD_COMPRESSION_BUFFER },
        { LZNT1, 2, { 0, 0 }, 16, STATUS_BAD_COMPRESSION_BUFFER },
        { LZNT1, 6, { 0x03, 0xB0, 0x02, 'x', 0xFC, 0x0F }, 0x2000, STATUS_SUCCESS, 0x1000 },
        { LZNT1, 6, { 0x03, 0xB0, 0x02, 'x', 0xFC, 0x0F }, 100, STATUS_SUCCESS, 100 },
        { LZNT1, 6, { 0x03, 0xB0, 0x02, 'x', 0xFC, 0x0F }, 0, STATUS_SUCCESS, 0 },
        { LZNT1, 5, { 0x03, 0xB0, 0x02, 'x', 0xFC }, 100, STATUS_BAD_COMPRESSION_BUFFER },
        { LZNT1, 6, { 0x03, 0xF0, 0x02, 'x', 0x05, 0x00 }, 100, STATUS_SUCCESS, 9 },
        { LZNT1, 6, { 0x03, 0x80, 0x02, 'x', 0x05, 0x00 }, 100, STATUS_SUCCESS, 9 },
        { LZNT1, 6, { 0x03, 0x00, 'a', 'b', 'c', 'd' }, 100, STATUS_SUCCESS, 4 },
        { LZNT1, 6, { 0x03, 0xB0, 0x01, 0x05, 0x00, 'x' }, 100, STATUS_BAD_COMPRESSION_BUFFER },
        { LZNT1, 6, { 0x03, 0xB0, 0x02, 'x', 0x05, 0x10 }, 100, STATUS_BAD_COMPRESSION_BUFFER },
        { LZNT1, 5, { 0x02, 0xB0, 0x02, 'x', 0x05 }, 100, STATUS_BAD_COMPRESSION_BUFFER },
        { LZNT1, 3, { 0x00, 0xB0, 0x02 }, 100, STATUS_SUCCESS, 0 },
        { LZNT1, 10, { 0x02, 0xB0, 0x00, 'a', 'b', 0x02, 0xB0, 0x00, 'c', 'd' }, 0x2000, STATUS_SUCCESS, 0x1002 },
        { LZNT1, 10, { 0x02, 0xB0, 0x00, 'a', 'b', 0x02, 0xB0, 0x00, 'c', 'd' }, 0x1000, STATUS_SUCCESS, 2 },
        { LZNT1, 10, { 0x02, 0xB0, 0x00, 'a', 'b', 0x00, 0x00, 0x00, 'c', 'd' }, 0x2000, STATUS_SUCCESS, 2 },
        { XPRESS, 4, { 0xFF, 0xFF, 0xFF, 0xDE }, 5, STATUS_BAD_COMPRESSION_BUFFER },
        { XPRESS, 5, { 0xFF, 0xFF, 0xFF, 0x7F, 'x' }, 1, STATUS_SUCCESS, 1 },
        { XPRESS, 5, { 0xFF, 0xFF, 0xFF, 0x7F, 'x' }, 2, STATUS_SUCCESS, 1 },
        { XPRESS, 7, { 0xFF, 0xFF, 0xFF, 0x7F, 'x', 0x04, 0x00 }, 8, STATUS_SUCCESS, 8 },
        { XPRESS, 7, { 0xFF, 0xFF, 0xFF, 0x7F, 'x', 0x04, 0x00 }, 7, STATUS_BAD_COMPRESSION_BUFFER },
        { XPRESS, 7, { 0xFF, 0xFF, 0xFF, 0x7F, 'x', 0x0C, 0x00 }, 100, STATUS_BAD_COMPRESSION_BUFFER },
        { XPRESS, 8, { 0xFF, 0xFF, 0xFF, 0x7F, 'x', 0x04, 0x00, 0x01 }, 8, STATUS_SUCCESS, 8 },
        { XPRESS, 8, { 0xFF, 0xFF, 0xFF, 0x7F, 'x', 0x04, 0x00, 0x01 }, 9, STATUS_BAD_COMPRESSION_BUFFER },
        { XPRESS, 6, { 0x00, 0x00, 0x00, 0x00, 'a', 'b' }, 2, STATUS_BAD_COMPRESSION_BUFFER },
        { 0, 6, { 0 }, 100, STATUS_INVALID_PARAMETER },
        { 1, 6, { 0 }, 100, STATUS_INVALID_PARAMETER },
        { 9, 6, { 0 }, 100, STATUS_UNSUPPORTED_COMPRESSION },
        { LZNT1 | 0xFF00, 6, { 0x03, 0xB0, 0x02, 'x', 0xFC, 0x0F }, 0x2000, STATUS_SUCCESS, 0x1000 },
    };
    ULONG i, Final;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        winetest_push_context("%lu, format %x", i, Tests[i].Format);
        RtlFillMemory(Output, 0x2010, 0xAA);
        RtlCopyMemory(Packed, Tests[i].Data, Tests[i].Size);
        Final = KEPT;
        Status = RtlDecompressBuffer(Tests[i].Format, Output, Tests[i].Room, Packed, Tests[i].Size, &Final);
        ok_ntstatus(Status, Tests[i].Status);
        if (NT_SUCCESS(Tests[i].Status))
            ok_hex(Final, Tests[i].Final);
        ok_hex(Output[Tests[i].Room], 0xAA);
        winetest_pop_context();
    }
}

static VOID
Test_Huffman(VOID)
{
    ULONG Size, Final;

    Fill(Input, 5000, 3);
    Size = 0;
    ok_ntstatus(RtlCompressBuffer(HUFFMAN, Input, 5000, Packed, 0x40000, 4096, &Size, WorkSpace), STATUS_SUCCESS);

    ok_ntstatus(RtlDecompressBuffer(HUFFMAN, Output, 5000, Packed, Size, &Final), STATUS_INVALID_USER_BUFFER);
    ok_ntstatus(pRtlDecompressBufferEx(HUFFMAN, Output, 5000, Packed, Size, &Final, WorkSpace), STATUS_SUCCESS);
    ok_ntstatus(pRtlDecompressBufferEx(HUFFMAN, Output, 5001, Packed, Size, &Final, WorkSpace), STATUS_BAD_COMPRESSION_BUFFER);
    ok_ntstatus(pRtlDecompressBufferEx(HUFFMAN, Output, 100, Packed, Size, &Final, WorkSpace), STATUS_BAD_COMPRESSION_BUFFER);
    ok_ntstatus(pRtlDecompressBufferEx(HUFFMAN, Output, 5000, Packed, Size - 20, &Final, WorkSpace), STATUS_BAD_COMPRESSION_BUFFER);
    ok_ntstatus(pRtlDecompressBufferEx(HUFFMAN, Output, 5000, Packed, 259, &Final, WorkSpace), STATUS_BAD_COMPRESSION_BUFFER);
    Final = KEPT;
    ok_ntstatus(pRtlDecompressBufferEx(HUFFMAN, Output, 0, Packed, 259, &Final, WorkSpace), STATUS_SUCCESS);
    ok_dec(Final, 0);

    RtlZeroMemory(Packed, 256);
    ok_ntstatus(pRtlDecompressBufferEx(HUFFMAN, Output, 5000, Packed, Size, &Final, WorkSpace), STATUS_BAD_COMPRESSION_BUFFER);
    Packed['x' / 2] = 1;
    RtlZeroMemory(Packed + 256, 100);
    Final = KEPT;
    RtlFillMemory(Output, 100, 0xAA);
    ok_ntstatus(pRtlDecompressBufferEx(HUFFMAN, Output, 8, Packed, 262, &Final, WorkSpace), STATUS_SUCCESS);
    ok_dec(Final, 8);
    ok(RtlEqualMemory(Output, "xxxxxxxx\xAA", 9), "other data\n");
}

static VOID
Test_Fragment(VOID)
{
    static const ULONG Offsets[] = { 0, 1, 100, 4095, 4096, 5000, 8191, 8192, 9000, 9999, 12288 };
    static const UCHAR Raw[] = { 0x03, 0x30, 'a', 'b', 'c', 'd' };
    static const UCHAR Short[] = { 0x02, 0xB0, 0x00, 'a', 'b', 0x05, 0xB0, 0x00 };
    static const UCHAR Run[] = { 0x03, 0xB0, 0x02, 'x', 0xFC, 0x0F };
    ULONG i, Room, Size, Final, Left;

    Fill(Input, 10000, 4);
    Size = 0;
    ok_ntstatus(RtlCompressBuffer(LZNT1, Input, 10000, Packed, 0x40000, 4096, &Size, WorkSpace), STATUS_SUCCESS);
    for (i = 0; i < RTL_NUMBER_OF(Offsets); i++)
    {
        for (Room = 1; Room < 20000; Room = Room * 7 + 3)
        {
            winetest_push_context("offset %lu, room %lu", Offsets[i], Room);
            Left = min(Room, 10000 - min(Offsets[i], 10000));
            Final = KEPT;
            RtlFillMemory(Output, Room + 1, 0xAA);
            ok_ntstatus(pRtlDecompressFragment(LZNT1, Output, Room, Packed, Size, Offsets[i], &Final, WorkSpace), STATUS_SUCCESS);
            ok_dec(Final, Left);
            ok(RtlEqualMemory(Output, Input + Offsets[i], Left), "other data\n");
            ok_hex(Output[Left], 0xAA);
            winetest_pop_context();
        }
    }

    Fill(Input, 4096, 2);
    ok_ntstatus(RtlCompressBuffer(LZNT1, Input, 4096, Packed, 0x40000, 4096, &Size, WorkSpace), STATUS_SUCCESS);
    ok_dec(Size, 4098);
    ok_ntstatus(pRtlDecompressFragment(LZNT1, Output, 100, Packed, Size, 50, &Final, WorkSpace), STATUS_SUCCESS);
    ok_dec(Final, 100);
    ok(RtlEqualMemory(Output, Input + 50, 100), "other data\n");

    RtlCopyMemory(Packed, Raw, sizeof(Raw));
    ok_ntstatus(RtlDecompressBuffer(LZNT1, Output, 100, Packed, sizeof(Raw), &Final), STATUS_SUCCESS);
    ok_dec(Final, 4);
    ok_ntstatus(pRtlDecompressFragment(LZNT1, Output, 100, Packed, sizeof(Raw), 0, &Final, WorkSpace), STATUS_BAD_COMPRESSION_BUFFER);
    ok_ntstatus(pRtlDecompressFragment(LZNT1, Output, 100, Packed, 0, 0, &Final, WorkSpace), STATUS_BAD_COMPRESSION_BUFFER);

    /* A short chunk in front of a damaged one */
    RtlCopyMemory(Packed, Short, sizeof(Short));
    Final = KEPT;
    ok_ntstatus(pRtlDecompressFragment(LZNT1, Output, 4095, Packed, sizeof(Short), 0, &Final, WorkSpace), STATUS_SUCCESS);
    ok_dec(Final, 2);
    ok_ntstatus(pRtlDecompressFragment(LZNT1, Output, 4096, Packed, sizeof(Short), 0, &Final, WorkSpace), STATUS_BAD_COMPRESSION_BUFFER);
    Final = KEPT;
    ok_ntstatus(pRtlDecompressFragment(LZNT1, Output, 4096, Packed, sizeof(Short), 1, &Final, WorkSpace), STATUS_SUCCESS);
    ok_dec(Final, 1);
    ok_hex(Output[0], 'b');

    /* A raw chunk with a small size in its header */
    RtlFillMemory(Packed, 0x1100, 'r');
    RtlCopyMemory(Packed, Raw, 2);
    RtlCopyMemory(Packed + 6, Run, sizeof(Run));
    Final = KEPT;
    ok_ntstatus(pRtlDecompressFragment(LZNT1, Output, 8192, Packed, 0x1002, 0, &Final, WorkSpace), STATUS_SUCCESS);
    ok_dec(Final, 8192);
    ok_hex(Output[0], 'r');
    ok_hex(Output[4], 0x03);
    ok_hex(Output[4095], 'r');
    ok_hex(Output[4096], 'x');
    ok_hex(Output[8191], 'x');
    ok_ntstatus(pRtlDecompressFragment(XPRESS, Output, 100, Packed, sizeof(Raw), 0, &Final, WorkSpace), STATUS_UNSUPPORTED_COMPRESSION);
    ok_ntstatus(pRtlDecompressFragment(HUFFMAN, Output, 100, Packed, sizeof(Raw), 0, &Final, WorkSpace), STATUS_UNSUPPORTED_COMPRESSION);
    ok_ntstatus(pRtlDecompressFragment(9, Output, 100, Packed, sizeof(Raw), 0, &Final, WorkSpace), STATUS_UNSUPPORTED_COMPRESSION);
    ok_ntstatus(pRtlDecompressFragment(1, Output, 100, Packed, sizeof(Raw), 0, &Final, WorkSpace), STATUS_INVALID_PARAMETER);
}

static NTSTATUS NTAPI
MissingDecompressBufferEx(USHORT Format, PUCHAR Out, ULONG OutSize, PUCHAR In, ULONG InSize, PULONG Final, PVOID Work)
{
    UNREFERENCED_PARAMETER(Work);
    return RtlDecompressBuffer(Format, Out, OutSize, In, InSize, Final);
}

START_TEST(RtlCompression)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");

    pRtlDecompressBufferEx = (PFN_DECOMPRESS_EX)GetProcAddress(Ntdll, "RtlDecompressBufferEx");
    pRtlDecompressFragment = (PFN_DECOMPRESS_FRAGMENT)GetProcAddress(Ntdll, "RtlDecompressFragment");
    ok(pRtlDecompressBufferEx != NULL, "RtlDecompressBufferEx is not exported\n");
    if (!pRtlDecompressBufferEx)
        pRtlDecompressBufferEx = MissingDecompressBufferEx;

    Input = VirtualAlloc(NULL, 0x40000, MEM_COMMIT, PAGE_READWRITE);
    Packed = VirtualAlloc(NULL, 0x50000, MEM_COMMIT, PAGE_READWRITE);
    Output = VirtualAlloc(NULL, 0x40000, MEM_COMMIT, PAGE_READWRITE);
    WorkSpace = VirtualAlloc(NULL, 0x160000, MEM_COMMIT, PAGE_READWRITE);
    if (!Input || !Packed || !Output || !WorkSpace)
    {
        skip("no memory\n");
        return;
    }

    Test_WorkSpace();
    Test_Compress();
    Test_Damaged();
    Test_Fragment();
    Test_Huffman();
    Test_RoundTrip();
}
