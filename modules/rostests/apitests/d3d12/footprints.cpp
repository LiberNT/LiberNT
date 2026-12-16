/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the buffer layouts that copies of every format and shape need
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"

#define MAX_PARTS 64
#define PITCH D3D12_TEXTURE_DATA_PITCH_ALIGNMENT
#define PLACEMENT D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT

/* The bytes of a block and its size in texels, for ranges of formats. */
static const struct
{
    UINT First, Last, Bytes, Width, Height;
} Blocks[] =
{
    { 1, 4, 16, 1, 1 }, { 5, 8, 12, 1, 1 }, { 9, 22, 8, 1, 1 }, { 23, 47, 4, 1, 1 }, { 48, 59, 2, 1, 1 }, { 60, 65, 1, 1, 1 }, { 67, 67, 4, 1, 1 }, { 68, 69, 4, 2, 1 },
    { 70, 72, 8, 4, 4 }, { 73, 78, 16, 4, 4 }, { 79, 81, 8, 4, 4 }, { 82, 84, 16, 4, 4 }, { 85, 86, 2, 1, 1 }, { 87, 93, 4, 1, 1 }, { 94, 99, 16, 4, 4 },
    { 100, 101, 4, 1, 1 }, { 102, 102, 8, 1, 1 }, { 103, 103, 1, 1, 1 }, { 104, 105, 2, 1, 1 }, { 106, 106, 1, 1, 1 }, { 107, 107, 4, 2, 1 }, { 108, 109, 8, 2, 1 },
    { 111, 113, 1, 1, 1 }, { 114, 115, 2, 1, 1 },
};

struct PART
{
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT Layout;
    UINT Rows;
    UINT64 RowBytes;
};

static UINT64 Align(UINT64 Value, UINT64 Alignment)
{
    return (Value + Alignment - 1) / Alignment * Alignment;
}

static UINT ChainLevels(const D3D12_RESOURCE_DESC &Desc)
{
    UINT64 Size = max(Desc.Width, (UINT64)Desc.Height);
    UINT Levels = 1;

    if (Desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D)
        Size = max(Size, (UINT64)Desc.DepthOrArraySize);
    for (; Size > 1; Size /= 2)
        Levels++;
    return Levels;
}

static BOOL ModelPart(const D3D12_RESOURCE_DESC &Desc, UINT Subresource, PART *Part, UINT64 *Bytes)
{
    const BOOL Video = Desc.Format == DXGI_FORMAT_NV12 || Desc.Format == DXGI_FORMAT_P010 || Desc.Format == DXGI_FORMAT_P016;
    const BOOL Stencil = (Desc.Format >= DXGI_FORMAT_R32G8X24_TYPELESS && Desc.Format <= DXGI_FORMAT_X32_TYPELESS_G8X24_UINT)
                      || (Desc.Format >= DXGI_FORMAT_R24G8_TYPELESS && Desc.Format <= DXGI_FORMAT_X24_TYPELESS_G8_UINT);
    const BOOL Opaque = Desc.Format == DXGI_FORMAT_420_OPAQUE, Volume = Desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    const UINT Levels = Desc.MipLevels ? Desc.MipLevels : ChainLevels(Desc), Layers = Volume ? 1 : Desc.DepthOrArraySize;
    const UINT Planes = Video || Stencil ? 2 : 1, Alignment = PITCH * (Opaque ? 2 : Planes), Plane = Subresource / (Levels * Layers), Level = Subresource % Levels;
    D3D12_SUBRESOURCE_FOOTPRINT &Print = Part->Layout.Footprint;
    UINT Block = 0, Texel;
    UINT64 Slice;

    if (Subresource >= Levels * Layers * Planes)
        return FALSE;
    while (Block < ARRAYSIZE(Blocks) && (Desc.Format < Blocks[Block].First || Desc.Format > Blocks[Block].Last))
        Block++;
    if (Block == ARRAYSIZE(Blocks))
        return FALSE;
    Texel = Blocks[Block].Bytes;
    Print.Format = Desc.Format;
    Print.Width = max((UINT)(Desc.Width >> min(Level, 31u)), 1u);
    Print.Height = max(Desc.Height >> min(Level, 31u), 1u);
    Print.Depth = Volume ? max((UINT)Desc.DepthOrArraySize >> min(Level, 31u), 1u) : 1;
    if (Opaque)
        Print.Format = DXGI_FORMAT_R8_TYPELESS;
    if (Stencil)
    {
        Texel = Plane ? 1 : 4;
        Print.Format = Plane ? DXGI_FORMAT_R8_TYPELESS : DXGI_FORMAT_R32_TYPELESS;
    }
    if (Video)
    {
        Print.Format = Texel == 1 ? (Plane ? DXGI_FORMAT_R8G8_TYPELESS : DXGI_FORMAT_R8_TYPELESS) : (Plane ? DXGI_FORMAT_R16G16_TYPELESS : DXGI_FORMAT_R16_TYPELESS);
        if (Plane)
        {
            Print.Width /= 2;
            Print.Height /= 2;
            Texel *= 2;
        }
    }
    Print.Width = (UINT)Align(Print.Width, Blocks[Block].Width);
    Print.Height = (UINT)Align(Print.Height, Blocks[Block].Height);
    Part->Rows = Print.Height / Blocks[Block].Height;
    Part->RowBytes = (UINT64)Print.Width / Blocks[Block].Width * Texel;
    Print.RowPitch = (UINT)Align(Part->RowBytes, Alignment);
    Slice = (UINT64)Print.RowPitch * (Part->Rows - 1) + Part->RowBytes;
    *Bytes = Align(Slice, Alignment) * (Print.Depth - 1) + Slice;
    return TRUE;
}

static void Check(ID3D12Device *Device, const D3D12_RESOURCE_DESC &Desc, UINT First, UINT Count, UINT64 Base)
{
    const D3D12_RESOURCE_ALLOCATION_INFO Info = Device->GetResourceAllocationInfo(0, 1, &Desc);
    const BOOL Buffer = Desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT Layouts[MAX_PARTS + 1];
    BOOL Valid = Buffer ? Desc.Width < ~0u && (!Count || (!First && Count == 1)) : Info.SizeInBytes != ~0ull;
    UINT64 RowBytes[MAX_PARTS + 1], Total = 1, Wanted = 0, OnlyTotal = 1;
    UINT Rows[MAX_PARTS + 1], Wrong = 0, Bad = 0;
    PART Parts[MAX_PARTS];

    memset(Parts, 0xff, sizeof(Parts));
    memset(Layouts, 0x55, sizeof(Layouts));
    memset(Rows, 0x55, sizeof(Rows));
    memset(RowBytes, 0x55, sizeof(RowBytes));
    for (UINT Index = 0; Valid && Index < Count; Index++)
    {
        UINT64 Bytes = Desc.Width;

        if (Buffer)
        {
            Parts[0].Layout.Footprint = { DXGI_FORMAT_UNKNOWN, (UINT)Desc.Width, 1, 1, (UINT)Align(Desc.Width, PITCH) };
            Parts[0].Rows = 1;
            Parts[0].RowBytes = Desc.Width;
        }
        else if (First + Index < First || !ModelPart(Desc, First + Index, &Parts[Index], &Bytes))
        {
            Valid = FALSE;
            break;
        }
        Wanted = Align(Wanted, PLACEMENT);
        Parts[Index].Layout.Offset = Base + Wanted;
        Wanted += Bytes;
    }
    if (!Valid)
    {
        memset(Parts, 0xff, sizeof(Parts));
        Wanted = ~0ull;
    }
    Device->GetCopyableFootprints(&Desc, First, Count, Base, Layouts, Rows, RowBytes, &Total);
    for (UINT Index = 0; Index < Count; Index++)
    {
        const PART &Part = Parts[Index];

        if ((Layouts[Index].Offset != Part.Layout.Offset || memcmp(&Layouts[Index].Footprint, &Part.Layout.Footprint, sizeof(Part.Layout.Footprint))
                || Rows[Index] != Part.Rows || RowBytes[Index] != Part.RowBytes) && !Wrong++)
            Bad = Index;
    }
    ok(!Wrong && Total == Wanted,
       "dimension %u, %I64u x %u x %u, %u levels, format %u, first %u of %u: %u wrong, total %#I64x, expected %#I64x; %u at %#I64x: format %u, %u x %u x %u, pitch %#x, "
       "rows %u of %#I64x; expected %#I64x: format %u, %u x %u x %u, pitch %#x, rows %u of %#I64x\n",
       Desc.Dimension, Desc.Width, Desc.Height, Desc.DepthOrArraySize, Desc.MipLevels, Desc.Format, First, Count, Wrong, Total, Wanted, Bad, Layouts[Bad].Offset,
       Layouts[Bad].Footprint.Format, Layouts[Bad].Footprint.Width, Layouts[Bad].Footprint.Height, Layouts[Bad].Footprint.Depth, Layouts[Bad].Footprint.RowPitch,
       Rows[Bad], RowBytes[Bad], Parts[Bad].Layout.Offset, Parts[Bad].Layout.Footprint.Format, Parts[Bad].Layout.Footprint.Width, Parts[Bad].Layout.Footprint.Height,
       Parts[Bad].Layout.Footprint.Depth, Parts[Bad].Layout.Footprint.RowPitch, Parts[Bad].Rows, Parts[Bad].RowBytes);
    ok(Rows[Count] == 0x55555555 && RowBytes[Count] == 0x5555555555555555ull && Layouts[Count].Offset == 0x5555555555555555ull, "written past %u parts\n", Count);
    Device->GetCopyableFootprints(&Desc, First, Count, Base, NULL, NULL, NULL, &OnlyTotal);
    ok(OnlyTotal == Total, "only the total: %#I64x, expected %#I64x\n", OnlyTotal, Total);
}

static D3D12_RESOURCE_DESC Describe(UINT Dimension, UINT64 Width, UINT Height, UINT Depth, UINT Levels, UINT Format, UINT Flags = 0, UINT Samples = 1)
{
    const D3D12_RESOURCE_DESC Desc = { (D3D12_RESOURCE_DIMENSION)Dimension, 0, Width, Height, (UINT16)Depth, (UINT16)Levels, (DXGI_FORMAT)Format, { Samples, 0 },
                                       Dimension == D3D12_RESOURCE_DIMENSION_BUFFER ? D3D12_TEXTURE_LAYOUT_ROW_MAJOR : D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                       (D3D12_RESOURCE_FLAGS)Flags };
    return Desc;
}

START_TEST(footprints)
{
    static const struct
    {
        UINT Dimension, Width, Height, Depth, Levels, First, Count;
        UINT64 Base;
    } Shapes[] =
    {
        { 3, 36, 20, 1, 1, 0, 1, 0 }, { 3, 36, 20, 1, 1, 0, 2, 0 }, { 3, 36, 20, 1, 1, 1, 1, 7 }, { 3, 36, 20, 2, 1, 0, 4, 0 }, { 3, 13, 7, 2, 3, 0, 6, 0 },
        { 3, 13, 7, 2, 3, 0, 12, 0 }, { 3, 14, 7, 1, 0, 0, 4, 0 }, { 4, 13, 7, 5, 0, 0, 4, 0 }, { 4, 64, 32, 9, 3, 1, 2, 0x100 }, { 2, 13, 1, 2, 0, 0, 8, 0 },
        { 2, 300, 1, 1, 1, 0, 1, 0 }, { 3, 300, 130, 2, 2, 1, 3, 0x1234 }, { 3, 300, 130, 2, 2, 3, 3, 0x200 }, { 3, 1, 1, 1, 1, 0, 1, 0 }, { 3, 4, 4, 1, 9, 0, 9, 0 },
        { 3, 4, 4, 1, 9, 9, 0, 0 }, { 3, 4, 4, 1, 9, 10, 0, 0 }, { 3, 4, 4, 1, 9, ~0u, 2, 0 }, { 3, 4, 4, 1, 9, 8, 2, 0 }, { 3, 256, 4, 1, 1, 0, 1, ~0ull - 5 },
    };
    static const UINT64 Widths[] = { 0, 1, 255, 256, 257, 100000, 0x7fffffff, 0xfffffdff, 0xffffff00, 0xffffff01, 0xfffffffe, 0xffffffff, 0x100000000ull };
    static const UINT Flags[] = { 1, 2, 3, 4, 8, 10, 32, 64 };
    ID3D12Device *Device = d3d12_test_create_device();

    if (!Device)
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    for (UINT Format = 0; Format <= DXGI_FORMAT_A4B4G4R4_UNORM + 1; Format++)
        for (UINT Index = 0; Index < ARRAYSIZE(Shapes); Index++)
            Check(Device, Describe(Shapes[Index].Dimension, Shapes[Index].Width, Shapes[Index].Height, Shapes[Index].Depth, Shapes[Index].Levels, Format), Shapes[Index].First,
                  Shapes[Index].Count, Shapes[Index].Base);
    for (UINT Index = 0; Index < ARRAYSIZE(Widths); Index++)
    {
        const D3D12_RESOURCE_DESC Desc = Describe(D3D12_RESOURCE_DIMENSION_BUFFER, Widths[Index], 1, 1, 1, DXGI_FORMAT_UNKNOWN);

        if (!Widths[Index])
            continue;
        Check(Device, Desc, 0, 1, 0);
        Check(Device, Desc, 0, 1, 0x123);
        Check(Device, Desc, 0, 2, 0);
        Check(Device, Desc, 1, 1, 0);
        Check(Device, Desc, 0, 0, 0);
        Check(Device, Desc, 3, 0, 0);
    }
    for (UINT Index = 0; Index < ARRAYSIZE(Flags); Index++)
    {
        Check(Device, Describe(D3D12_RESOURCE_DIMENSION_TEXTURE2D, 40, 24, 2, 3, DXGI_FORMAT_R8G8B8A8_UNORM, Flags[Index]), 0, 6, 0);
        Check(Device, Describe(D3D12_RESOURCE_DIMENSION_TEXTURE2D, 40, 24, 2, 3, DXGI_FORMAT_R32_TYPELESS, Flags[Index]), 0, 6, 0);
        Check(Device, Describe(D3D12_RESOURCE_DIMENSION_TEXTURE2D, 40, 24, 2, 1, DXGI_FORMAT_R8G8B8A8_UNORM, Flags[Index], 4), 0, 2, 0);
        Check(Device, Describe(D3D12_RESOURCE_DIMENSION_TEXTURE2D, 40, 24, 2, 1, DXGI_FORMAT_D24_UNORM_S8_UINT, Flags[Index], 4), 0, 4, 0);
    }
    ok(Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Device->GetDeviceRemovedReason());
    Device->Release();
}
