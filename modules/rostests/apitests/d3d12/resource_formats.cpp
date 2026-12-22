/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which formats, flags and shapes a resource may combine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"

#define LAST_FORMAT (DXGI_FORMAT_B4G4R4A4_UNORM + 1)
#define XR_BIAS DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM

enum : UINT
{
    TARGET = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
    DEPTH = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,
    ACCESS = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
    DENY = D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE,
    CROSS = D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER,
    SHARED_WRITES = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS,
    DECODED = D3D12_RESOURCE_FLAG_VIDEO_DECODE_REFERENCE_ONLY,
};

static const D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
static UINT Support[LAST_FORMAT + 1];

/* The first and last format of each family that has a typeless member. */
static const struct
{
    UINT First, Last;
} Families[] =
{
    { 1, 4 }, { 5, 8 }, { 9, 14 }, { 15, 18 }, { 19, 22 }, { 23, 25 }, { 27, 32 }, { 33, 38 }, { 39, 43 }, { 44, 47 }, { 48, 52 }, { 53, 59 }, { 60, 64 },
    { 70, 72 }, { 73, 75 }, { 76, 78 }, { 79, 81 }, { 82, 84 }, { 94, 96 }, { 97, 99 },
};

static UINT FamilySupport(UINT Format)
{
    UINT Bits = Support[Format];

    if (Format == XR_BIAS)
        return (Bits | Support[DXGI_FORMAT_R10G10B10A2_UNORM]) & ~D3D12_FORMAT_SUPPORT1_MULTISAMPLE_RENDERTARGET;
    if (Format == DXGI_FORMAT_B8G8R8A8_TYPELESS || Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)
        return Bits | Support[DXGI_FORMAT_B8G8R8A8_UNORM];
    if (Format == DXGI_FORMAT_B8G8R8X8_TYPELESS)
        return Bits | Support[DXGI_FORMAT_B8G8R8X8_UNORM] | D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW;
    for (UINT Index = 0; Index < ARRAYSIZE(Families); Index++)
        for (UINT Member = Families[Index].First; Format >= Families[Index].First && Member <= Families[Index].Last && Format <= Families[Index].Last; Member++)
            Bits |= Support[Member];
    return Bits;
}

static BOOL IsTypeless(UINT Format)
{
    for (UINT Index = 0; Index < ARRAYSIZE(Families); Index++)
        if (Families[Index].First == Format)
            return TRUE;
    return Format == DXGI_FORMAT_B8G8R8A8_TYPELESS || Format == DXGI_FORMAT_B8G8R8X8_TYPELESS;
}

static BOOL HasSamples(ID3D12Device *Device, UINT Format, UINT Count, BOOL Tiled)
{
    D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS Levels = { (DXGI_FORMAT)Format, Count };

    if (Tiled)
        Levels.Flags = D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_TILED_RESOURCE;
    return SUCCEEDED(Device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &Levels, sizeof(Levels))) && Levels.NumQualityLevels;
}

static BOOL SampledWrites;

static BOOL ModelTexture(UINT Format, D3D12_RESOURCE_DIMENSION Dimension, UINT Samples, UINT Flags)
{
    const UINT Bits = Format <= LAST_FORMAT ? Support[Format] : 0, Family = Bits ? FamilySupport(Format) : 0;

    if (!(Bits & (Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D ? D3D12_FORMAT_SUPPORT1_TEXTURE1D : Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D
                  ? D3D12_FORMAT_SUPPORT1_TEXTURE2D : D3D12_FORMAT_SUPPORT1_TEXTURE3D)))
        return FALSE;
    if (((Flags & TARGET) && !(Family & D3D12_FORMAT_SUPPORT1_RENDER_TARGET))
            || ((Flags & DEPTH) && !(Family & D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL))
            || ((Flags & ACCESS) && !(Family & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW)))
        return FALSE;
    if ((Flags & DEPTH) && (Flags & (TARGET | ACCESS | SHARED_WRITES)))
        return FALSE;
    if ((Flags & DENY) && !(Flags & DEPTH))
        return FALSE;
    if (Samples > 1 && (!(Flags & (TARGET | DEPTH)) || (Flags & (SampledWrites ? SHARED_WRITES : ACCESS | SHARED_WRITES))
            || !((IsTypeless(Format) ? Family : Bits) & D3D12_FORMAT_SUPPORT1_MULTISAMPLE_RENDERTARGET)))
        return FALSE;
    return TRUE;
}

static void TestFormats(ID3D12Device *Device)
{
    static const UINT Flags[] = { 0, TARGET, DEPTH, ACCESS, TARGET | ACCESS, DENY, DEPTH | DENY, DEPTH | ACCESS, TARGET | DEPTH, SHARED_WRITES, TARGET | SHARED_WRITES,
                                  ACCESS | SHARED_WRITES, DEPTH | SHARED_WRITES, TARGET | DENY, DECODED, CROSS, TARGET | CROSS };
    static const struct
    {
        D3D12_RESOURCE_DIMENSION Dimension;
        UINT Height;
        UINT16 Depth;
        UINT Samples;
    } Shapes[] =
    {
        { D3D12_RESOURCE_DIMENSION_TEXTURE1D, 1, 1, 1 }, { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 1, 1 }, { D3D12_RESOURCE_DIMENSION_TEXTURE3D, 16, 4, 1 },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 1, 4 },
    };

    const BOOL Software = d3d12_test_is_software(Device);
    D3D12_FEATURE_DATA_D3D12_OPTIONS14 Options14 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS Options = {};

    SampledWrites = SUCCEEDED(Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS14, &Options14, sizeof(Options14)))
                    && Options14.WriteableMSAATexturesSupported;
    ok(Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &Options, sizeof(Options)) == S_OK, "options\n");
    for (UINT Format = 0; Format <= LAST_FORMAT; Format++)
        for (UINT Shape = 0; Shape < ARRAYSIZE(Shapes); Shape++)
            for (UINT Index = 0; Index < ARRAYSIZE(Flags); Index++)
            {
                const BOOL Cross = !!(Flags[Index] & CROSS);
                const D3D12_HEAP_FLAGS HeapFlags = Cross ? (D3D12_HEAP_FLAGS)(D3D12_HEAP_FLAG_SHARED | D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER) : D3D12_HEAP_FLAG_NONE;
                D3D12_RESOURCE_DESC Desc = { Shapes[Shape].Dimension, 0, 16, Shapes[Shape].Height, Shapes[Shape].Depth, 1, (DXGI_FORMAT)Format,
                                             { Shapes[Shape].Samples, 0 }, Cross ? D3D12_TEXTURE_LAYOUT_ROW_MAJOR : D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                             (D3D12_RESOURCE_FLAGS)Flags[Index] };
                BOOL Sized = ModelTexture(Format, Shapes[Shape].Dimension, Shapes[Shape].Samples, Flags[Index]), Made;
                D3D12_RESOURCE_ALLOCATION_INFO Info;
                ID3D12Resource *Resource = NULL;
                HRESULT Hr;

                if (Flags[Index] & DECODED)
                    Sized = FALSE;
                if (Cross && Shape != 1)
                    continue;
                if (Cross && (Flags[Index] & TARGET) && !Options.CrossAdapterRowMajorTextureSupported)
                    Sized = FALSE;
                if (Cross && Format >= DXGI_FORMAT_AYUV && Format <= DXGI_FORMAT_A8P8)
                    Sized = FALSE;
                Info = Device->GetResourceAllocationInfo(0, 1, &Desc);
                /* No view shows the depth of a volume, and the size of a video texture has its own rules: a hardware driver may refuse both. */
                if (!Software && ((Desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D && (Flags[Index] & DEPTH)) || (Format >= DXGI_FORMAT_AYUV && Format <= DXGI_FORMAT_A8P8)))
                    Sized = Sized && Info.SizeInBytes != ~0ull;
                Made = Sized && (!Cross || (Support[Format] & D3D12_FORMAT_SUPPORT1_DISPLAY));
                ok((Info.SizeInBytes != ~0ull) == Sized, "format %u, shape %u, flags %#x: size %#I64x\n", Format, Shape, Flags[Index], Info.SizeInBytes);
                Hr = Device->CreateCommittedResource(&Heap, HeapFlags, &Desc, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource), (void **)&Resource);
                ok(Hr == (Made ? S_OK : E_INVALIDARG), "format %u, shape %u, flags %#x: %#lx\n", Format, Shape, Flags[Index], Hr);
                if (Resource)
                    Resource->Release();
            }
}

enum VERDICT : BYTE { Refused, SizeOnly, TooLarge, Made };

static const struct
{
    UINT Dimension;
    UINT64 Width;
    UINT Height;
    UINT16 Depth, Levels;
    UINT Format, Samples, Quality, Layout, Flags, Alignment;
    VERDICT Verdict;
} Shapes[] =
{
    { 3, 16384, 1, 1, 1, 28, 1, 0, 0, 0, 0, Made }, { 3, 1, 16384, 1, 1, 28, 1, 0, 0, 0, 0, Made }, { 2, 16384, 1, 1, 1, 28, 1, 0, 0, 0, 0, Made },
    { 2, 16384, 1, 1, 0, 28, 1, 0, 0, 0, 0, Made }, { 2, 16385, 1, 1, 1, 28, 1, 0, 0, 0, 0, Refused },
    { 2, 16385, 1, 1, 0, 28, 1, 0, 0, 0, 0, Refused }, { 2, 32, 2, 1, 1, 28, 1, 0, 0, 0, 0, Refused }, { 4, 2048, 1, 1, 1, 28, 1, 0, 0, 0, 0, Made },
    { 4, 2049, 1, 1, 1, 28, 1, 0, 0, 0, 0, Refused }, { 4, 1, 2048, 1, 1, 28, 1, 0, 0, 0, 0, Made }, { 4, 1, 2049, 1, 1, 28, 1, 0, 0, 0, 0, Refused },
    { 4, 1, 1, 2048, 1, 28, 1, 0, 0, 0, 0, Made }, { 4, 1, 1, 2049, 1, 28, 1, 0, 0, 0, 0, Refused }, { 2, 1, 1, 0, 1, 28, 1, 0, 0, 0, 0, Refused },
    { 3, 1, 1, 0, 1, 28, 1, 0, 0, 0, 0, Refused }, { 2, 1, 1, 2048, 1, 28, 1, 0, 0, 0, 0, Made }, { 3, 1, 1, 2048, 1, 28, 1, 0, 0, 0, 0, Made },
    { 2, 1, 1, 2049, 1, 28, 1, 0, 0, 0, 0, Refused }, { 3, 1, 1, 2049, 1, 28, 1, 0, 0, 0, 0, Refused },
    { 4, 32, 32, 0, 1, 28, 1, 0, 0, 0, 0, Refused }, { 3, 32, 0, 1, 1, 28, 1, 0, 0, 0, 0, Refused }, { 3, 0, 32, 1, 1, 28, 1, 0, 0, 0, 0, Refused },
    { 0, 32, 32, 1, 1, 28, 1, 0, 0, 0, 0, Refused }, { 5, 32, 32, 1, 1, 28, 1, 0, 0, 0, 0, Refused }, { 9, 32, 32, 1, 1, 28, 1, 0, 0, 0, 0, Refused },
    { 3, 32, 32, 1, 0, 28, 1, 0, 0, 0, 0, Made }, { 3, 32, 4, 1, 0, 28, 1, 0, 0, 0, 0, Made }, { 4, 4, 4, 32, 0, 28, 1, 0, 0, 0, 0, Made },
    { 2, 32, 1, 1, 0, 28, 1, 0, 0, 0, 0, Made }, { 3, 32, 32, 1, 5, 28, 1, 0, 0, 0, 0, Made }, { 3, 32, 4, 1, 5, 28, 1, 0, 0, 0, 0, Made },
    { 4, 4, 4, 32, 5, 28, 1, 0, 0, 0, 0, Made }, { 2, 32, 1, 1, 5, 28, 1, 0, 0, 0, 0, Made }, { 3, 32, 32, 1, 6, 28, 1, 0, 0, 0, 0, Made },
    { 3, 32, 4, 1, 6, 28, 1, 0, 0, 0, 0, Made }, { 4, 4, 4, 32, 6, 28, 1, 0, 0, 0, 0, Made }, { 2, 32, 1, 1, 6, 28, 1, 0, 0, 0, 0, Made },
    { 3, 32, 32, 1, 7, 28, 1, 0, 0, 0, 0, Made }, { 3, 32, 4, 1, 7, 28, 1, 0, 0, 0, 0, Made }, { 4, 4, 4, 32, 7, 28, 1, 0, 0, 0, 0, Made },
    { 2, 32, 1, 1, 7, 28, 1, 0, 0, 0, 0, Made }, { 3, 32, 32, 1, 15, 28, 1, 0, 0, 0, 0, Made }, { 3, 32, 4, 1, 15, 28, 1, 0, 0, 0, 0, Made },
    { 4, 4, 4, 32, 15, 28, 1, 0, 0, 0, 0, Made }, { 2, 32, 1, 1, 15, 28, 1, 0, 0, 0, 0, Made }, { 3, 32, 32, 1, 16, 28, 1, 0, 0, 0, 0, Made },
    { 3, 32, 4, 1, 16, 28, 1, 0, 0, 0, 0, Made }, { 4, 4, 4, 32, 16, 28, 1, 0, 0, 0, 0, Made }, { 2, 32, 1, 1, 16, 28, 1, 0, 0, 0, 0, Made },
    { 3, 32, 32, 1, 100, 28, 1, 0, 0, 0, 0, Made }, { 3, 32, 4, 1, 100, 28, 1, 0, 0, 0, 0, Made }, { 4, 4, 4, 32, 100, 28, 1, 0, 0, 0, 0, Made },
    { 2, 32, 1, 1, 100, 28, 1, 0, 0, 0, 0, Made }, { 3, 32, 32, 1, 1, 28, 0, 0, 0, 1, 0, Refused }, { 3, 32, 32, 1, 1, 28, 0, 1, 0, 1, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 0, ~0u, 0, 1, 0, Refused }, { 3, 32, 32, 1, 1, 28, 2, 0, 0, 1, 0, Made }, { 3, 32, 32, 1, 1, 28, 2, 1, 0, 1, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 2, ~0u, 0, 1, 0, Made }, { 3, 32, 32, 1, 1, 28, 3, 0, 0, 1, 0, Refused }, { 3, 32, 32, 1, 1, 28, 3, 1, 0, 1, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 3, ~0u, 0, 1, 0, Refused }, { 3, 32, 32, 1, 1, 28, 4, 0, 0, 1, 0, Made }, { 3, 32, 32, 1, 1, 28, 4, 1, 0, 1, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 4, ~0u, 0, 1, 0, Made }, { 3, 32, 32, 1, 1, 28, 8, 0, 0, 1, 0, Made }, { 3, 32, 32, 1, 1, 28, 8, 1, 0, 1, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 8, ~0u, 0, 1, 0, Made }, { 3, 32, 32, 1, 1, 28, 16, 0, 0, 1, 0, Made }, { 3, 32, 32, 1, 1, 28, 16, 1, 0, 1, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 16, ~0u, 0, 1, 0, Made }, { 3, 32, 32, 1, 1, 28, 32, 0, 0, 1, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 32, 1, 0, 1, 0, Refused }, { 3, 32, 32, 1, 1, 28, 32, ~0u, 0, 1, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 1, 1, 0, 0, 0, Made }, { 3, 32, 32, 1, 1, 28, 4, ~1u, 0, 1, 0, Made }, { 3, 32, 32, 1, 1, 28, 1, ~0u, 0, 0, 0, Made },
    { 3, 32, 32, 1, 0, 28, 4, 0, 0, 1, 0, Refused }, { 3, 32, 32, 1, 2, 28, 4, 0, 0, 1, 0, Refused }, { 3, 32, 32, 2, 1, 28, 4, 0, 0, 1, 0, Made },
    { 3, 1, 1, 2048, 1, 28, 4, 0, 0, 1, 0, Made }, { 4, 32, 32, 4, 1, 28, 4, 0, 0, 1, 0, Refused }, { 2, 32, 1, 1, 1, 28, 4, 0, 0, 1, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 4, 0, 0, 2, 0, Made }, { 3, 32, 32, 1, 2, 40, 4, 0, 0, 2, 0, Refused }, { 3, 32, 32, 2, 1, 40, 4, 0, 0, 2, 0, Made },
    { 3, 5, 5, 1, 1, 71, 1, 0, 0, 0, 0, Made }, { 3, 4, 4, 1, 1, 71, 1, 0, 0, 0, 0, Made }, { 3, 4, 4, 1, 3, 71, 1, 0, 0, 0, 0, Made },
    { 3, 4, 4, 1, 4, 71, 1, 0, 0, 0, 0, Made }, { 3, 6, 8, 1, 1, 71, 1, 0, 0, 0, 0, Made }, { 3, 8, 6, 1, 1, 71, 1, 0, 0, 0, 0, Made },
    { 3, 2, 2, 1, 1, 71, 1, 0, 0, 0, 0, Made }, { 3, 1, 1, 1, 1, 71, 1, 0, 0, 0, 0, Made }, { 3, 8, 8, 1, 4, 71, 1, 0, 0, 0, 0, Made },
    { 3, 12, 12, 1, 0, 71, 1, 0, 0, 0, 0, Made }, { 3, 20, 20, 1, 5, 71, 1, 0, 0, 0, 0, Made }, { 3, 5, 5, 1, 1, 98, 1, 0, 0, 0, 0, Made },
    { 3, 4, 4, 1, 1, 98, 1, 0, 0, 0, 0, Made }, { 3, 4, 4, 1, 3, 98, 1, 0, 0, 0, 0, Made }, { 3, 4, 4, 1, 4, 98, 1, 0, 0, 0, 0, Made },
    { 3, 6, 8, 1, 1, 98, 1, 0, 0, 0, 0, Made }, { 3, 8, 6, 1, 1, 98, 1, 0, 0, 0, 0, Made }, { 3, 2, 2, 1, 1, 98, 1, 0, 0, 0, 0, Made },
    { 3, 1, 1, 1, 1, 98, 1, 0, 0, 0, 0, Made }, { 3, 8, 8, 1, 4, 98, 1, 0, 0, 0, 0, Made }, { 3, 12, 12, 1, 0, 98, 1, 0, 0, 0, 0, Made },
    { 3, 20, 20, 1, 5, 98, 1, 0, 0, 0, 0, Made }, { 3, 32, 32, 3, 1, 71, 1, 0, 0, 0, 0, Made }, { 4, 32, 32, 3, 1, 71, 1, 0, 0, 0, 0, Made },
    { 4, 32, 32, 4, 3, 71, 1, 0, 0, 0, 0, Made }, { 4, 5, 32, 4, 1, 71, 1, 0, 0, 0, 0, Made }, { 2, 32, 1, 1, 1, 71, 1, 0, 0, 0, 0, Refused },
    { 3, 32, 32, 1, 1, 71, 1, 0, 0, 1, 0, Refused }, { 3, 5, 5, 1, 1, 68, 1, 0, 0, 0, 0, Refused }, { 3, 4, 3, 1, 1, 68, 1, 0, 0, 0, 0, Made },
    { 3, 4, 4, 1, 2, 68, 1, 0, 0, 0, 0, Made }, { 3, 4, 4, 1, 0, 68, 1, 0, 0, 0, 0, Made }, { 3, 1, 1, 1, 1, 68, 1, 0, 0, 0, 0, Refused },
    { 3, 2, 1, 1, 1, 68, 1, 0, 0, 0, 0, Made }, { 3, 6, 6, 1, 1, 68, 1, 0, 0, 0, 0, Made }, { 3, 5, 5, 1, 1, 69, 1, 0, 0, 0, 0, Refused },
    { 3, 4, 3, 1, 1, 69, 1, 0, 0, 0, 0, Made }, { 3, 4, 4, 1, 2, 69, 1, 0, 0, 0, 0, Made }, { 3, 4, 4, 1, 0, 69, 1, 0, 0, 0, 0, Made },
    { 3, 1, 1, 1, 1, 69, 1, 0, 0, 0, 0, Refused }, { 3, 2, 1, 1, 1, 69, 1, 0, 0, 0, 0, Made }, { 3, 6, 6, 1, 1, 69, 1, 0, 0, 0, 0, Made },
    { 3, 5, 5, 1, 1, 107, 1, 0, 0, 0, 0, Refused }, { 3, 4, 3, 1, 1, 107, 1, 0, 0, 0, 0, Made }, { 3, 4, 4, 1, 2, 107, 1, 0, 0, 0, 0, Refused },
    { 3, 4, 4, 1, 0, 107, 1, 0, 0, 0, 0, Refused }, { 3, 1, 1, 1, 1, 107, 1, 0, 0, 0, 0, Refused }, { 3, 2, 1, 1, 1, 107, 1, 0, 0, 0, 0, Made },
    { 3, 6, 6, 1, 1, 107, 1, 0, 0, 0, 0, Made }, { 3, 5, 4, 1, 1, 103, 1, 0, 0, 0, 0, Refused }, { 3, 4, 5, 1, 1, 103, 1, 0, 0, 0, 0, Refused },
    { 3, 4, 4, 1, 2, 103, 1, 0, 0, 0, 0, Refused }, { 3, 4, 4, 1, 0, 103, 1, 0, 0, 0, 0, Refused }, { 3, 4, 4, 2, 1, 103, 1, 0, 0, 0, 0, Made },
    { 3, 2, 2, 1, 1, 103, 1, 0, 0, 0, 0, Made }, { 3, 6, 6, 1, 1, 103, 1, 0, 0, 0, 0, Made }, { 3, 5, 4, 1, 1, 106, 1, 0, 0, 0, 0, Refused },
    { 3, 4, 5, 1, 1, 106, 1, 0, 0, 0, 0, Refused }, { 3, 4, 4, 1, 2, 106, 1, 0, 0, 0, 0, Refused }, { 3, 4, 4, 1, 0, 106, 1, 0, 0, 0, 0, Refused },
    { 3, 4, 4, 2, 1, 106, 1, 0, 0, 0, 0, Made }, { 3, 2, 2, 1, 1, 106, 1, 0, 0, 0, 0, Made }, { 3, 6, 6, 1, 1, 106, 1, 0, 0, 0, 0, Made },
    { 3, 32, 32, 1, 1, 103, 1, 0, 0, 1, 0, Made }, { 3, 32, 32, 1, 1, 103, 1, 0, 0, 4, 0, Made }, { 3, 32, 32, 2, 1, 103, 1, 0, 0, 1, 0, Made },
    { 4, 32, 32, 1, 1, 103, 1, 0, 0, 0, 0, Refused }, { 3, 32, 32, 1, 1, 103, 4, 0, 0, 1, 0, Refused }, { 3, 32, 32, 1, 0, 19, 1, 0, 0, 2, 0, Made },
    { 3, 32, 32, 3, 1, 19, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 6, 0, 19, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 1, 1, 19, 1, 0, 0, 0, 0, Made },
    { 2, 32, 1, 1, 1, 19, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 1, 1, 19, 1, 0, 0, 10, 0, Made }, { 3, 32, 32, 1, 0, 19, 1, 0, 0, 0, 0, Made },
    { 3, 32, 32, 1, 0, 20, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 3, 1, 20, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 6, 0, 20, 1, 0, 0, 2, 0, Made },
    { 3, 32, 32, 1, 1, 20, 1, 0, 0, 0, 0, Made }, { 2, 32, 1, 1, 1, 20, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 1, 1, 20, 1, 0, 0, 10, 0, Made },
    { 3, 32, 32, 1, 0, 20, 1, 0, 0, 0, 0, Made }, { 3, 32, 32, 1, 0, 44, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 3, 1, 44, 1, 0, 0, 2, 0, Made },
    { 3, 32, 32, 6, 0, 44, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 1, 1, 44, 1, 0, 0, 0, 0, Made }, { 2, 32, 1, 1, 1, 44, 1, 0, 0, 2, 0, Made },
    { 3, 32, 32, 1, 1, 44, 1, 0, 0, 10, 0, Made }, { 3, 32, 32, 1, 0, 44, 1, 0, 0, 0, 0, Made }, { 3, 32, 32, 1, 0, 45, 1, 0, 0, 2, 0, Made },
    { 3, 32, 32, 3, 1, 45, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 6, 0, 45, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 1, 1, 45, 1, 0, 0, 0, 0, Made },
    { 2, 32, 1, 1, 1, 45, 1, 0, 0, 2, 0, Made }, { 3, 32, 32, 1, 1, 45, 1, 0, 0, 10, 0, Made }, { 3, 32, 32, 1, 0, 45, 1, 0, 0, 0, 0, Made },
    { 3, 32, 32, 1, 1, 28, 1, 0, 0, 0, 0x1, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 0, 0x1, Refused },
    { 3, 32, 32, 1, 1, 28, 1, 0, 0, 0, 0x1000, Made }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 1, 0x1000, Refused },
    { 3, 32, 32, 1, 1, 28, 4, 0, 0, 1, 0x1000, Refused }, { 3, 256, 256, 1, 1, 28, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 32, 32, 1, 1, 71, 1, 0, 0, 0, 0x1000, Made }, { 4, 32, 32, 4, 1, 28, 1, 0, 0, 0, 0x1000, Made },
    { 2, 32, 1, 1, 1, 28, 1, 0, 0, 0, 0x1000, Made }, { 3, 1024, 1024, 1, 1, 28, 4, 0, 0, 1, 0x1000, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 2, 0x1000, Refused }, { 3, 32, 32, 1, 1, 103, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 32, 32, 1, 1, 28, 1, 0, 0, 4, 0x1000, Made }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 32, 0x1000, Made },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 0, 0x1000, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 0, 0x10000, Made },
    { 3, 32, 32, 1, 1, 28, 1, 0, 0, 1, 0x10000, Made }, { 3, 32, 32, 1, 1, 28, 4, 0, 0, 1, 0x10000, Made },
    { 3, 256, 256, 1, 1, 28, 1, 0, 0, 0, 0x10000, Made }, { 3, 32, 32, 1, 1, 71, 1, 0, 0, 0, 0x10000, Made },
    { 4, 32, 32, 4, 1, 28, 1, 0, 0, 0, 0x10000, Made }, { 2, 32, 1, 1, 1, 28, 1, 0, 0, 0, 0x10000, Made },
    { 3, 1024, 1024, 1, 1, 28, 4, 0, 0, 1, 0x10000, Made }, { 3, 32, 32, 1, 1, 40, 1, 0, 0, 2, 0x10000, Made },
    { 3, 32, 32, 1, 1, 103, 1, 0, 0, 0, 0x10000, Made }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 4, 0x10000, Made },
    { 3, 32, 32, 1, 1, 28, 1, 0, 0, 32, 0x10000, Made }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 0, 0x10000, Made },
    { 3, 32, 32, 1, 1, 28, 1, 0, 0, 0, 0x400000, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 1, 0x400000, Refused },
    { 3, 32, 32, 1, 1, 28, 4, 0, 0, 1, 0x400000, Made }, { 3, 256, 256, 1, 1, 28, 1, 0, 0, 0, 0x400000, Refused },
    { 3, 32, 32, 1, 1, 71, 1, 0, 0, 0, 0x400000, Refused }, { 4, 32, 32, 4, 1, 28, 1, 0, 0, 0, 0x400000, Refused },
    { 2, 32, 1, 1, 1, 28, 1, 0, 0, 0, 0x400000, Refused }, { 3, 1024, 1024, 1, 1, 28, 4, 0, 0, 1, 0x400000, Made },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 2, 0x400000, Refused }, { 3, 32, 32, 1, 1, 103, 1, 0, 0, 0, 0x400000, Refused },
    { 3, 32, 32, 1, 1, 28, 1, 0, 0, 4, 0x400000, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 32, 0x400000, Refused },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 0, 0x400000, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 0, 0x10001, Refused },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 0, 0x10001, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 1, 0, 0, SizeOnly },
    { 3, 32, 32, 1, 1, 28, 1, 0, 1, 1, 0, SizeOnly }, { 3, 32, 32, 1, 1, 103, 1, 0, 1, 0, 0, Refused },
    { 3, 32, 32, 1, 2, 28, 1, 0, 1, 0, 0, Refused }, { 3, 32, 32, 2, 1, 28, 1, 0, 1, 0, 0, Refused },
    { 3, 32, 32, 1, 1, 71, 1, 0, 1, 0, 0, SizeOnly }, { 4, 32, 32, 2, 1, 28, 1, 0, 1, 0, 0, Refused }, { 2, 32, 1, 1, 1, 28, 1, 0, 1, 0, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 1, 2, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 1, 4, 0, SizeOnly },
    { 3, 32, 32, 1, 1, 28, 4, 0, 1, 1, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 1, 32, 0, SizeOnly },
    { 3, 32, 32, 1, 1, 87, 1, 0, 1, 0, 0, SizeOnly }, { 3, 32, 32, 1, 1, 107, 1, 0, 1, 0, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 2, 0, 0, Made },
    { 3, 32, 32, 1, 1, 28, 1, 0, 2, 1, 0, Made }, { 3, 32, 32, 1, 1, 103, 1, 0, 2, 0, 0, Refused }, { 3, 32, 32, 1, 2, 28, 1, 0, 2, 0, 0, Made },
    { 3, 32, 32, 2, 1, 28, 1, 0, 2, 0, 0, Refused }, { 3, 32, 32, 1, 1, 71, 1, 0, 2, 0, 0, Made }, { 4, 32, 32, 2, 1, 28, 1, 0, 2, 0, 0, Made },
    { 2, 32, 1, 1, 1, 28, 1, 0, 2, 0, 0, Refused }, { 3, 32, 32, 1, 1, 40, 1, 0, 2, 2, 0, Made }, { 3, 32, 32, 1, 1, 28, 1, 0, 2, 4, 0, Made },
    { 3, 32, 32, 1, 1, 28, 4, 0, 2, 1, 0, Made }, { 3, 32, 32, 1, 1, 28, 1, 0, 2, 32, 0, Made }, { 3, 32, 32, 1, 1, 87, 1, 0, 2, 0, 0, Made },
    { 3, 32, 32, 1, 1, 107, 1, 0, 2, 0, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 3, 0, 0, Made }, { 3, 32, 32, 1, 1, 28, 1, 0, 3, 1, 0, Made },
    { 3, 32, 32, 1, 1, 103, 1, 0, 3, 0, 0, Made }, { 3, 32, 32, 1, 2, 28, 1, 0, 3, 0, 0, Made }, { 3, 32, 32, 2, 1, 28, 1, 0, 3, 0, 0, Made },
    { 3, 32, 32, 1, 1, 71, 1, 0, 3, 0, 0, Made }, { 4, 32, 32, 2, 1, 28, 1, 0, 3, 0, 0, Made }, { 2, 32, 1, 1, 1, 28, 1, 0, 3, 0, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 3, 2, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 3, 4, 0, Made }, { 3, 32, 32, 1, 1, 28, 4, 0, 3, 1, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 1, 0, 3, 32, 0, Made }, { 3, 32, 32, 1, 1, 87, 1, 0, 3, 0, 0, Made }, { 3, 32, 32, 1, 1, 107, 1, 0, 3, 0, 0, Made },
    { 3, 32, 32, 1, 1, 28, 1, 0, 4, 0, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 4, 1, 0, Refused }, { 3, 32, 32, 1, 2, 28, 1, 0, 4, 0, 0, Refused },
    { 3, 32, 32, 2, 1, 28, 1, 0, 4, 0, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 4, 4, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 1, 0, 4, 32, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 9, 0, 0, Refused },
    { 3, 32, 32, 1, 2, 28, 1, 0, 9, 0, 0, Refused }, { 3, 32, 32, 2, 1, 28, 1, 0, 9, 0, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 0, 0, Made },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 1, 0, Made }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 2, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 3, 0, Refused },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 4, 0, Made }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 5, 0, Made }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 6, 0, Refused },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 7, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 8, 0, Made }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 9, 0, Made },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 10, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 11, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 12, 0, Made },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 13, 0, Made }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 14, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 15, 0, Refused },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 16, 0, SizeOnly }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 17, 0, SizeOnly }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 32, 0, Refused },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 33, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 34, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 36, 0, Refused },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 64, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 72, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 128, 0, Refused },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 136, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 256, 0, Made }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 260, 0, Made },
    { 1, 64, 1, 1, 1, 0, 1, 0, 1, 512, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 1, 4096, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 1, 0, 0, 128, 0, Refused }, { 3, 32, 32, 1, 1, 40, 1, 0, 0, 128, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 1, 0, 0, 136, 0, Refused }, { 3, 32, 32, 1, 1, 40, 1, 0, 0, 136, 0, Refused },
    { 3, 32, 32, 1, 1, 28, 1, 0, 0, 256, 0, Made }, { 3, 32, 32, 1, 1, 40, 1, 0, 0, 256, 0, Made }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 260, 0, Made },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 260, 0, Made }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 512, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 512, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 516, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 516, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 4096, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 4096, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 11, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 11, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 14, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 14, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 42, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 42, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 24, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 24, 0, Refused }, { 3, 32, 32, 1, 1, 28, 1, 0, 0, 26, 0, Refused },
    { 3, 32, 32, 1, 1, 40, 1, 0, 0, 26, 0, SizeOnly }, { 1, 0, 1, 1, 1, 0, 1, 0, 1, 0, 0, Refused }, { 1, 1, 1, 1, 1, 0, 1, 0, 1, 0, 0, Made },
    { 1, 1099511627776ull, 1, 1, 1, 0, 1, 0, 1, 0, 0, TooLarge }, { 1, 18446744073709551615ull, 1, 1, 1, 0, 1, 0, 1, 0, 0, TooLarge },
    { 1, 4294967296ull, 1, 1, 1, 0, 1, 0, 1, 0, 0, TooLarge }, { 1, 64, 0, 1, 1, 0, 1, 0, 1, 0, 0, Refused },
    { 1, 64, 2, 1, 1, 0, 1, 0, 1, 0, 0, Refused }, { 1, 64, 1, 0, 1, 0, 1, 0, 1, 0, 0, Refused }, { 1, 64, 1, 2, 1, 0, 1, 0, 1, 0, 0, Refused },
    { 1, 64, 1, 1, 0, 0, 1, 0, 1, 0, 0, Refused }, { 1, 64, 1, 1, 2, 0, 1, 0, 1, 0, 0, Refused }, { 1, 64, 1, 1, 1, 28, 1, 0, 1, 0, 0, Refused },
    { 1, 64, 1, 1, 1, 39, 1, 0, 1, 0, 0, Refused }, { 1, 64, 1, 1, 1, 0, 0, 0, 1, 0, 0, Refused }, { 1, 64, 1, 1, 1, 0, 2, 0, 1, 0, 0, Refused },
    { 1, 64, 1, 1, 1, 0, 1, 1, 1, 0, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 0, 0, 0, Refused }, { 1, 64, 1, 1, 1, 0, 1, 0, 2, 0, 0, Refused },
    { 1, 64, 1, 1, 1, 0, 1, 0, 3, 0, 0, Refused }, { 3, 32, 32, 1, 1, 66, 1, 0, 0, 0, 0, Refused }, { 3, 32, 32, 1, 1, 0, 1, 0, 0, 0, 0, Refused },
    { 3, 32, 32, 1, 1, 104, 1, 0, 0, 0, 0, Refused }, { 3, 32, 32, 1, 1, 200, 1, 0, 0, 0, 0, Refused },
    { 3, 32, 32, 1, 1, ~0u, 1, 0, 0, 0, 0, Refused }, { 3, 32, 32, 1, 1, 26, 1, 0, 0, 5, 0, Made }, { 3, 32, 32, 1, 1, 67, 1, 0, 0, 0, 0, Made },
    { 3, 32, 32, 1, 1, 67, 1, 0, 0, 4, 0, Refused }, { 4, 32, 32, 2, 1, 89, 1, 0, 0, 0, 0, Refused }, { 2, 32, 1, 1, 1, 89, 1, 0, 0, 0, 0, Refused },
    { 3, 128, 128, 1, 1, 28, 1, 0, 2, 0, 0, Made }, { 3, 128, 128, 1, 2, 28, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 2, 28, 1, 0, 2, 0, 0, Made },
    { 3, 256, 256, 1, 3, 28, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 1, 28, 1, 0, 2, 0, 0, Made }, { 3, 200, 200, 1, 1, 28, 1, 0, 2, 0, 0, Made },
    { 3, 129, 128, 1, 1, 28, 1, 0, 2, 0, 0, Made }, { 3, 256, 128, 1, 1, 28, 1, 0, 2, 0, 0, Made }, { 3, 127, 127, 1, 1, 28, 1, 0, 2, 0, 0, Made },
    { 3, 64, 128, 1, 1, 28, 1, 0, 2, 0, 0, Made }, { 3, 1024, 1024, 1, 4, 28, 1, 0, 2, 0, 0, Made }, { 3, 1024, 1024, 1, 5, 28, 1, 0, 2, 0, 0, Made },
    { 3, 384, 256, 1, 2, 28, 1, 0, 2, 0, 0, Made }, { 3, 384, 256, 1, 1, 28, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 0, 28, 1, 0, 2, 0, 0, Made },
    { 3, 512, 256, 1, 1, 71, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 1, 71, 1, 0, 2, 0, 0, Made }, { 3, 512, 256, 1, 2, 71, 1, 0, 2, 0, 0, Made },
    { 3, 500, 256, 1, 1, 71, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 1, 61, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 1, 2, 1, 0, 2, 0, 0, Made },
    { 3, 128, 128, 1, 1, 61, 1, 0, 2, 0, 0, Made }, { 3, 128, 128, 1, 1, 2, 1, 0, 2, 0, 0, Made }, { 3, 128, 128, 1, 1, 28, 1, 0, 2, 1, 0, Made },
    { 3, 64, 64, 1, 1, 28, 4, 0, 2, 1, 0, Made }, { 3, 128, 128, 1, 1, 28, 4, 0, 2, 1, 0, Made }, { 3, 128, 128, 1, 1, 28, 2, 0, 2, 1, 0, Refused },
    { 3, 128, 64, 1, 1, 28, 2, 0, 2, 1, 0, Refused }, { 3, 32, 32, 1, 1, 28, 8, 0, 2, 1, 0, Refused }, { 3, 128, 128, 2, 1, 28, 1, 0, 2, 0, 0, Made },
    { 3, 128, 128, 2, 2, 28, 1, 0, 2, 0, 0, Refused }, { 3, 256, 256, 2, 2, 28, 1, 0, 2, 0, 0, Made },
    { 3, 256, 256, 2, 3, 28, 1, 0, 2, 0, 0, Refused }, { 3, 256, 256, 2, 1, 28, 1, 0, 2, 0, 0, Made }, { 3, 200, 200, 2, 1, 28, 1, 0, 2, 0, 0, Made },
    { 3, 129, 128, 2, 1, 28, 1, 0, 2, 0, 0, Made }, { 3, 256, 128, 2, 1, 28, 1, 0, 2, 0, 0, Made }, { 3, 127, 127, 2, 1, 28, 1, 0, 2, 0, 0, Refused },
    { 3, 64, 128, 2, 1, 28, 1, 0, 2, 0, 0, Refused }, { 3, 1024, 1024, 2, 4, 28, 1, 0, 2, 0, 0, Made },
    { 3, 1024, 1024, 2, 5, 28, 1, 0, 2, 0, 0, Refused }, { 3, 384, 256, 2, 2, 28, 1, 0, 2, 0, 0, Made },
    { 3, 384, 256, 2, 1, 28, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 2, 0, 28, 1, 0, 2, 0, 0, Refused }, { 3, 512, 256, 2, 1, 71, 1, 0, 2, 0, 0, Made },
    { 3, 256, 256, 2, 1, 71, 1, 0, 2, 0, 0, Refused }, { 3, 512, 256, 2, 2, 71, 1, 0, 2, 0, 0, Refused },
    { 3, 500, 256, 2, 1, 71, 1, 0, 2, 0, 0, Refused }, { 3, 256, 256, 2, 1, 61, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 2, 1, 2, 1, 0, 2, 0, 0, Made },
    { 3, 128, 128, 2, 1, 61, 1, 0, 2, 0, 0, Refused }, { 3, 128, 128, 2, 1, 2, 1, 0, 2, 0, 0, Made }, { 3, 128, 128, 2, 1, 28, 1, 0, 2, 1, 0, Made },
    { 3, 64, 64, 2, 1, 28, 4, 0, 2, 1, 0, Made }, { 3, 128, 128, 2, 1, 28, 4, 0, 2, 1, 0, Made }, { 3, 128, 128, 2, 1, 28, 2, 0, 2, 1, 0, Refused },
    { 3, 128, 64, 2, 1, 28, 2, 0, 2, 1, 0, Refused }, { 3, 32, 32, 2, 1, 28, 8, 0, 2, 1, 0, Refused }, { 4, 32, 32, 1, 1, 28, 1, 0, 2, 0, 0, Made },
    { 4, 64, 64, 1, 2, 28, 1, 0, 2, 0, 0, Made }, { 4, 32, 32, 16, 1, 28, 1, 0, 2, 0, 0, Made }, { 4, 64, 64, 16, 2, 28, 1, 0, 2, 0, 0, Made },
    { 4, 32, 32, 17, 1, 28, 1, 0, 2, 0, 0, Made }, { 4, 64, 64, 17, 2, 28, 1, 0, 2, 0, 0, Made }, { 4, 32, 32, 32, 1, 28, 1, 0, 2, 0, 0, Made },
    { 4, 64, 64, 32, 2, 28, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 1, 5, 1, 0, 2, 0, 0, Refused },
    { 3, 256, 256, 1, 1, 19, 1, 0, 2, 0, 0, Refused }, { 3, 256, 256, 1, 1, 44, 1, 0, 2, 0, 0, Refused },
    { 3, 256, 256, 1, 1, 67, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 1, 68, 1, 0, 2, 0, 0, Refused }, { 3, 256, 256, 1, 1, 40, 1, 0, 2, 0, 0, Made },
    { 3, 256, 256, 1, 1, 26, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 1, 85, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 1, 115, 1, 0, 2, 0, 0, Made },
    { 3, 256, 256, 1, 1, 39, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 1, 53, 1, 0, 2, 0, 0, Made }, { 3, 256, 256, 1, 1, 20, 1, 0, 2, 0, 0, Refused },
    { 3, 256, 256, 1, 1, 28, 4, 0, 0, 1, 0x10000, Made }, { 3, 256, 256, 1, 1, 28, 4, 0, 0, 1, 0, Made },
    { 3, 256, 256, 1, 1, 28, 2, 0, 0, 1, 0x10000, Made }, { 3, 256, 256, 1, 1, 40, 4, 0, 0, 2, 0x10000, Made },
    { 3, 512, 512, 1, 1, 28, 4, 0, 0, 1, 0x10000, Made }, { 3, 512, 512, 1, 1, 28, 4, 0, 0, 1, 0, Made },
    { 3, 512, 512, 1, 1, 28, 2, 0, 0, 1, 0x10000, Made }, { 3, 512, 512, 1, 1, 40, 4, 0, 0, 2, 0x10000, Made },
    { 3, 724, 724, 1, 1, 28, 4, 0, 0, 1, 0x10000, Made }, { 3, 724, 724, 1, 1, 28, 4, 0, 0, 1, 0, Made },
    { 3, 724, 724, 1, 1, 28, 2, 0, 0, 1, 0x10000, Made }, { 3, 724, 724, 1, 1, 40, 4, 0, 0, 2, 0x10000, Made },
    { 3, 725, 725, 1, 1, 28, 4, 0, 0, 1, 0x10000, Made }, { 3, 725, 725, 1, 1, 28, 4, 0, 0, 1, 0, Made },
    { 3, 725, 725, 1, 1, 28, 2, 0, 0, 1, 0x10000, Made }, { 3, 725, 725, 1, 1, 40, 4, 0, 0, 2, 0x10000, Made },
    { 3, 1000, 1000, 1, 1, 28, 4, 0, 0, 1, 0x10000, Made }, { 3, 1000, 1000, 1, 1, 28, 4, 0, 0, 1, 0, Made },
    { 3, 1000, 1000, 1, 1, 28, 2, 0, 0, 1, 0x10000, Made }, { 3, 1000, 1000, 1, 1, 40, 4, 0, 0, 2, 0x10000, Made },
    { 3, 1024, 1024, 1, 1, 28, 4, 0, 0, 1, 0, Made }, { 3, 1024, 1024, 1, 1, 28, 2, 0, 0, 1, 0x10000, Made },
    { 3, 1024, 1024, 1, 1, 40, 4, 0, 0, 2, 0x10000, Made }, { 3, 64, 64, 1, 1, 28, 1, 0, 0, 0, 0x1000, Made },
    { 3, 64, 64, 2, 1, 28, 1, 0, 0, 0, 0x1000, Made }, { 3, 64, 64, 1, 0, 28, 1, 0, 0, 0, 0x1000, Made },
    { 3, 64, 64, 1, 1, 61, 1, 0, 0, 0, 0x1000, Made }, { 3, 64, 64, 2, 1, 61, 1, 0, 0, 0, 0x1000, Made },
    { 3, 64, 64, 1, 0, 61, 1, 0, 0, 0, 0x1000, Made }, { 3, 64, 64, 1, 1, 71, 1, 0, 0, 0, 0x1000, Made },
    { 3, 64, 64, 2, 1, 71, 1, 0, 0, 0, 0x1000, Made }, { 3, 64, 64, 1, 0, 71, 1, 0, 0, 0, 0x1000, Made },
    { 3, 64, 64, 1, 1, 10, 1, 0, 0, 0, 0x1000, Made }, { 3, 64, 64, 2, 1, 10, 1, 0, 0, 0, 0x1000, Made },
    { 3, 64, 64, 1, 0, 10, 1, 0, 0, 0, 0x1000, Made }, { 3, 64, 64, 1, 1, 2, 1, 0, 0, 0, 0x1000, Made },
    { 3, 64, 64, 2, 1, 2, 1, 0, 0, 0, 0x1000, Made }, { 3, 64, 64, 1, 0, 2, 1, 0, 0, 0, 0x1000, Made },
    { 4, 64, 64, 4, 1, 28, 1, 0, 0, 0, 0x1000, Refused }, { 3, 64, 64, 1, 1, 107, 1, 0, 0, 0, 0x1000, Made },
    { 3, 64, 64, 1, 1, 28, 1, 0, 0, 8, 0x1000, Refused }, { 3, 64, 64, 1, 1, 28, 1, 0, 0, 32, 0x1000, Made },
    { 3, 64, 64, 1, 1, 28, 1, 0, 0, 4, 0x1000, Made }, { 3, 100, 100, 1, 1, 28, 1, 0, 0, 0, 0x1000, Made },
    { 3, 100, 100, 2, 1, 28, 1, 0, 0, 0, 0x1000, Made }, { 3, 100, 100, 1, 0, 28, 1, 0, 0, 0, 0x1000, Made },
    { 3, 100, 100, 1, 1, 61, 1, 0, 0, 0, 0x1000, Made }, { 3, 100, 100, 2, 1, 61, 1, 0, 0, 0, 0x1000, Made },
    { 3, 100, 100, 1, 0, 61, 1, 0, 0, 0, 0x1000, Made }, { 3, 100, 100, 1, 1, 71, 1, 0, 0, 0, 0x1000, Made },
    { 3, 100, 100, 2, 1, 71, 1, 0, 0, 0, 0x1000, Made }, { 3, 100, 100, 1, 0, 71, 1, 0, 0, 0, 0x1000, Made },
    { 3, 100, 100, 1, 1, 10, 1, 0, 0, 0, 0x1000, Refused }, { 3, 100, 100, 2, 1, 10, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 100, 100, 1, 0, 10, 1, 0, 0, 0, 0x1000, Refused }, { 3, 100, 100, 1, 1, 2, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 100, 100, 2, 1, 2, 1, 0, 0, 0, 0x1000, Refused }, { 3, 100, 100, 1, 0, 2, 1, 0, 0, 0, 0x1000, Refused },
    { 4, 100, 100, 4, 1, 28, 1, 0, 0, 0, 0x1000, Refused }, { 3, 100, 100, 1, 1, 107, 1, 0, 0, 0, 0x1000, Made },
    { 3, 100, 100, 1, 1, 28, 1, 0, 0, 8, 0x1000, Refused }, { 3, 100, 100, 1, 1, 28, 1, 0, 0, 32, 0x1000, Made },
    { 3, 100, 100, 1, 1, 28, 1, 0, 0, 4, 0x1000, Made }, { 3, 128, 128, 1, 1, 28, 1, 0, 0, 0, 0x1000, Made },
    { 3, 128, 128, 2, 1, 28, 1, 0, 0, 0, 0x1000, Made }, { 3, 128, 128, 1, 0, 28, 1, 0, 0, 0, 0x1000, Made },
    { 3, 128, 128, 1, 1, 61, 1, 0, 0, 0, 0x1000, Made }, { 3, 128, 128, 2, 1, 61, 1, 0, 0, 0, 0x1000, Made },
    { 3, 128, 128, 1, 0, 61, 1, 0, 0, 0, 0x1000, Made }, { 3, 128, 128, 1, 1, 71, 1, 0, 0, 0, 0x1000, Made },
    { 3, 128, 128, 2, 1, 71, 1, 0, 0, 0, 0x1000, Made }, { 3, 128, 128, 1, 0, 71, 1, 0, 0, 0, 0x1000, Made },
    { 3, 128, 128, 1, 1, 10, 1, 0, 0, 0, 0x1000, Refused }, { 3, 128, 128, 2, 1, 10, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 128, 128, 1, 0, 10, 1, 0, 0, 0, 0x1000, Refused }, { 3, 128, 128, 1, 1, 2, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 128, 128, 2, 1, 2, 1, 0, 0, 0, 0x1000, Refused }, { 3, 128, 128, 1, 0, 2, 1, 0, 0, 0, 0x1000, Refused },
    { 4, 128, 128, 4, 1, 28, 1, 0, 0, 0, 0x1000, Refused }, { 3, 128, 128, 1, 1, 107, 1, 0, 0, 0, 0x1000, Made },
    { 3, 128, 128, 1, 1, 28, 1, 0, 0, 8, 0x1000, Refused }, { 3, 128, 128, 1, 1, 28, 1, 0, 0, 32, 0x1000, Made },
    { 3, 128, 128, 1, 1, 28, 1, 0, 0, 4, 0x1000, Made }, { 3, 129, 129, 1, 1, 28, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 129, 129, 2, 1, 28, 1, 0, 0, 0, 0x1000, Refused }, { 3, 129, 129, 1, 0, 28, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 129, 129, 1, 1, 61, 1, 0, 0, 0, 0x1000, Made }, { 3, 129, 129, 2, 1, 61, 1, 0, 0, 0, 0x1000, Made },
    { 3, 129, 129, 1, 0, 61, 1, 0, 0, 0, 0x1000, Made }, { 3, 129, 129, 1, 1, 71, 1, 0, 0, 0, 0x1000, Made },
    { 3, 129, 129, 2, 1, 71, 1, 0, 0, 0, 0x1000, Made }, { 3, 129, 129, 1, 0, 71, 1, 0, 0, 0, 0x1000, Made },
    { 3, 129, 129, 1, 1, 10, 1, 0, 0, 0, 0x1000, Refused }, { 3, 129, 129, 2, 1, 10, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 129, 129, 1, 0, 10, 1, 0, 0, 0, 0x1000, Refused }, { 3, 129, 129, 1, 1, 2, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 129, 129, 2, 1, 2, 1, 0, 0, 0, 0x1000, Refused }, { 3, 129, 129, 1, 0, 2, 1, 0, 0, 0, 0x1000, Refused },
    { 4, 129, 129, 4, 1, 28, 1, 0, 0, 0, 0x1000, Refused }, { 3, 129, 129, 1, 1, 28, 1, 0, 0, 8, 0x1000, Refused },
    { 3, 129, 129, 1, 1, 28, 1, 0, 0, 32, 0x1000, Refused }, { 3, 129, 129, 1, 1, 28, 1, 0, 0, 4, 0x1000, Refused },
    { 3, 256, 256, 2, 1, 28, 1, 0, 0, 0, 0x1000, Refused }, { 3, 256, 256, 1, 0, 28, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 256, 256, 1, 1, 61, 1, 0, 0, 0, 0x1000, Made }, { 3, 256, 256, 2, 1, 61, 1, 0, 0, 0, 0x1000, Made },
    { 3, 256, 256, 1, 0, 61, 1, 0, 0, 0, 0x1000, Made }, { 3, 256, 256, 1, 1, 71, 1, 0, 0, 0, 0x1000, Made },
    { 3, 256, 256, 2, 1, 71, 1, 0, 0, 0, 0x1000, Made }, { 3, 256, 256, 1, 0, 71, 1, 0, 0, 0, 0x1000, Made },
    { 3, 256, 256, 1, 1, 10, 1, 0, 0, 0, 0x1000, Refused }, { 3, 256, 256, 2, 1, 10, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 256, 256, 1, 0, 10, 1, 0, 0, 0, 0x1000, Refused }, { 3, 256, 256, 1, 1, 2, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 256, 256, 2, 1, 2, 1, 0, 0, 0, 0x1000, Refused }, { 3, 256, 256, 1, 0, 2, 1, 0, 0, 0, 0x1000, Refused },
    { 4, 256, 256, 4, 1, 28, 1, 0, 0, 0, 0x1000, Refused }, { 3, 256, 256, 1, 1, 107, 1, 0, 0, 0, 0x1000, Refused },
    { 3, 256, 256, 1, 1, 28, 1, 0, 0, 8, 0x1000, Refused }, { 3, 256, 256, 1, 1, 28, 1, 0, 0, 32, 0x1000, Refused },
    { 3, 256, 256, 1, 1, 28, 1, 0, 0, 4, 0x1000, Refused }, { 1, 8589934592ull, 1, 1, 1, 0, 1, 0, 1, 0, 0, TooLarge },
    { 1, 9223372036854775808ull, 1, 1, 1, 0, 1, 0, 1, 0, 0, TooLarge }, { 1, 18446744073709486080ull, 1, 1, 1, 0, 1, 0, 1, 0, 0, TooLarge },
    { 1, 18446744073709486079ull, 1, 1, 1, 0, 1, 0, 1, 0, 0, TooLarge }, { 3, 16385, 1, 2, 1, 61, 1, 0, 0, 0, 0, Refused },
    { 3, 1, 16385, 2, 1, 61, 1, 0, 0, 0, 0, Refused }, { 3, 16385, 1, 1, 1, 28, 4, 0, 0, 1, 0, Refused },
    { 3, 1, 32768, 2, 1, 61, 1, 0, 0, 0, 0, Refused },
};

static void TestShapes(ID3D12Device *Device)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS Options = {};
    const BOOL Software = d3d12_test_is_software(Device);
    UINT Missing = 0;

    ok(Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &Options, sizeof(Options)) == S_OK, "options\n");
    for (UINT Index = 0; Index < ARRAYSIZE(Shapes); Index++)
    {
        const D3D12_RESOURCE_DESC Desc = { (D3D12_RESOURCE_DIMENSION)Shapes[Index].Dimension, Shapes[Index].Alignment, Shapes[Index].Width, Shapes[Index].Height,
                                           Shapes[Index].Depth, Shapes[Index].Levels, (DXGI_FORMAT)Shapes[Index].Format, { Shapes[Index].Samples, Shapes[Index].Quality },
                                           (D3D12_TEXTURE_LAYOUT)Shapes[Index].Layout, (D3D12_RESOURCE_FLAGS)Shapes[Index].Flags };
        const BOOL Texture = Desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER, Cross = Texture && Desc.Layout == D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_HEAP_FLAGS HeapFlags = Cross ? (D3D12_HEAP_FLAGS)(D3D12_HEAP_FLAG_SHARED | D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER) : D3D12_HEAP_FLAG_NONE;
        const BOOL SharedExponentWrites = Desc.Format == DXGI_FORMAT_R9G9B9E5_SHAREDEXP && Desc.Flags == D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        const VERDICT Verdict = SharedExponentWrites && (Support[Desc.Format] & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW) ? Made : Shapes[Index].Verdict;
        /* Only creation is defined for row-major writes without the capability, and for depth stencil resources with simultaneous access. */
        const BOOL AnySize = !Software && Verdict == SizeOnly && ((Cross && (Desc.Flags & (TARGET | ACCESS)) && !Options.CrossAdapterRowMajorTextureSupported)
                || ((Desc.Flags & DEPTH) && (Desc.Flags & CROSS)));
        const HRESULT Wanted = Verdict == Made ? S_OK : Verdict == TooLarge ? E_OUTOFMEMORY : E_INVALIDARG;
        D3D12_RESOURCE_ALLOCATION_INFO Info;
        ID3D12Resource *Resource = NULL;
        HRESULT Hr;

        /* Hardware drivers only have to handle D3D12_REQ_MIP_LEVELS levels, choose the error for a buffer that is too large, and may have a video engine. */
        if (!Software && ((Verdict != Refused && Desc.MipLevels > D3D12_REQ_MIP_LEVELS) || Verdict == TooLarge
                || (Verdict == Refused && ((Desc.Flags & D3D12_RESOURCE_FLAG_VIDEO_ENCODE_REFERENCE_ONLY) || Desc.Format == DXGI_FORMAT_P010))))
        {
            Missing++;
            continue;
        }
        /* What the adapter lacks is refused everywhere. */
        if (Texture && Verdict != Refused
                && (!(Support[Desc.Format] & (D3D12_FORMAT_SUPPORT1_TEXTURE1D | D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_TEXTURE3D))
                || (Desc.Layout == D3D12_TEXTURE_LAYOUT_64KB_STANDARD_SWIZZLE && !Options.StandardSwizzle64KBSupported)
                || (Desc.Layout == D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE && !Options.TiledResourcesTier)
                || (Desc.SampleDesc.Count > 1 && !HasSamples(Device, Desc.Format, Desc.SampleDesc.Count, Desc.Layout == D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE))))
        {
            Missing++;
            continue;
        }
        if (Desc.Layout == D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE && Verdict == Refused
                && (!Options.TiledResourcesTier || Options.TiledResourcesTier > D3D12_TILED_RESOURCES_TIER_3))
            continue;
        Info = Device->GetResourceAllocationInfo(0, 1, &Desc);
        ok(AnySize ? Info.SizeInBytes != 0 : (Info.SizeInBytes != ~0ull) == (Verdict != Refused), "shape %u (%u: %I64u x %u x %u, %u levels, format %u, %u samples, quality %u, layout %u, flags %#x, alignment %#I64x): size %#I64x\n",
           Index, Desc.Dimension, Desc.Width, Desc.Height, Desc.DepthOrArraySize, Desc.MipLevels, Desc.Format, Desc.SampleDesc.Count, Desc.SampleDesc.Quality,
           Desc.Layout, Desc.Flags, Desc.Alignment, Info.SizeInBytes);
        if (Verdict != Refused && Desc.Alignment)
            ok(Info.Alignment == Desc.Alignment, "shape %u: alignment %#I64x, expected %#I64x\n", Index, Info.Alignment, Desc.Alignment);
        Hr = Device->CreateCommittedResource(&Heap, HeapFlags, &Desc, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource), (void **)&Resource);
        ok(Hr == Wanted, "shape %u (%u: %I64u x %u x %u, %u levels, format %u, %u samples, quality %u, layout %u, flags %#x, alignment %#I64x): %#lx, expected %#lx\n",
           Index, Desc.Dimension, Desc.Width, Desc.Height, Desc.DepthOrArraySize, Desc.MipLevels, Desc.Format, Desc.SampleDesc.Count, Desc.SampleDesc.Quality,
           Desc.Layout, Desc.Flags, Desc.Alignment, Hr, Wanted);
        if (Resource && Desc.MipLevels)
            ok(Resource->GetDesc().MipLevels == Desc.MipLevels, "shape %u: %u levels\n", Index, Resource->GetDesc().MipLevels);
        if (Resource)
            Resource->Release();
    }
    trace("%u of %u shapes need more than this adapter has; row-major cross-adapter textures %d, format support of R9G9B9E5 %#x\n", Missing, (UINT)ARRAYSIZE(Shapes),
          Options.CrossAdapterRowMajorTextureSupported, Support[DXGI_FORMAT_R9G9B9E5_SHAREDEXP]);
}

/* Levels past the end of the chain have one texel each. */
static void TestLongChain(d3d12_test_context *Context)
{
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 4, 4, 2, 100, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                       D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET };
    static const UINT Levels[] = { 0, 2, 3, 99 };
    static const FLOAT Colors[][4] = { { 1.0f }, { 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f, 1.0f } };
    static const UINT Texels[] = { 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000 };
    const D3D12_HEAP_PROPERTIES BackHeap = { D3D12_HEAP_TYPE_READBACK };
    const D3D12_RESOURCE_DESC BackDesc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, 4 * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 },
                                           D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE };
    const D3D12_CPU_DESCRIPTOR_HANDLE View = d3d12_test_rtv(Context, 0);
    ID3D12Resource *Texture = NULL, *Back = NULL;
    const BYTE *Data = NULL;
    HRESULT Hr;

    Hr = Context->device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_RENDER_TARGET, NULL, __uuidof(ID3D12Resource),
                                                  (void **)&Texture);
    ok(Hr == S_OK, "long chain: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    Hr = Context->device->CreateCommittedResource(&BackHeap, D3D12_HEAP_FLAG_NONE, &BackDesc, D3D12_RESOURCE_STATE_COPY_DEST, NULL, __uuidof(ID3D12Resource),
                                                  (void **)&Back);
    ok(Hr == S_OK, "readback: %#lx\n", Hr);
    if (FAILED(Hr))
    {
        Texture->Release();
        return;
    }
    Context->allocator->Reset();
    Context->list->Reset(Context->allocator, NULL);
    for (UINT Index = 0; Index < ARRAYSIZE(Levels); Index++)
    {
        D3D12_RENDER_TARGET_VIEW_DESC ViewDesc = { Desc.Format, D3D12_RTV_DIMENSION_TEXTURE2DARRAY };
        D3D12_TEXTURE_COPY_LOCATION From = { Texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, To = { Back, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
        const D3D12_BOX Box = { 0, 0, 0, 1, 1, 1 };

        ViewDesc.Texture2DArray.MipSlice = Levels[Index];
        ViewDesc.Texture2DArray.FirstArraySlice = 1;
        ViewDesc.Texture2DArray.ArraySize = 1;
        Context->device->CreateRenderTargetView(Texture, &ViewDesc, View);
        Context->list->ClearRenderTargetView(View, Colors[Index], 0, NULL);
        d3d12_test_transition(Context->list, Texture, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        From.SubresourceIndex = Desc.MipLevels + Levels[Index];
        To.PlacedFootprint.Offset = Index * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
        To.PlacedFootprint.Footprint = { Desc.Format, 1, 1, 1, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT };
        Context->list->CopyTextureRegion(&To, 0, 0, 0, &From, &Box);
        d3d12_test_transition(Context->list, Texture, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    ok(d3d12_test_execute(Context, Context->list, D3D12_TEST_WAIT), "long chain: not finished\n");
    Hr = Back->Map(0, NULL, (void **)&Data);
    ok(Hr == S_OK, "map: %#lx\n", Hr);
    for (UINT Index = 0; Index < ARRAYSIZE(Levels) && Hr == S_OK; Index++)
    {
        const UINT Texel = *reinterpret_cast<const UINT *>(Data + Index * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);

        ok(Texel == Texels[Index], "level %u: %#x, expected %#x\n", Levels[Index], Texel, Texels[Index]);
    }
    if (Hr == S_OK)
        Back->Unmap(0, NULL);
    Back->Release();
    Texture->Release();
}

START_TEST(resource_formats)
{
    d3d12_test_context Context;

    if (!d3d12_test_init(&Context))
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    Context.list->Close();
    for (UINT Format = DXGI_FORMAT_UNKNOWN + 1; Format <= LAST_FORMAT; Format++)
    {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT Caps = { (DXGI_FORMAT)Format };

        if (SUCCEEDED(Context.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &Caps, sizeof(Caps))))
            Support[Format] = Caps.Support1;
    }
    TestFormats(Context.device);
    TestShapes(Context.device);
    if (d3d12_test_is_software(Context.device))
        TestLongChain(&Context);
    ok(Context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Context.device->GetDeviceRemovedReason());
    d3d12_test_destroy(&Context);
}
