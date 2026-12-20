/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the states and clear values that resources can be created with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"

#define SHADER_READS 0xc0u
#define GENERIC_READS 0xac3u
#define RAYTRACING 0x400000u
#define TEXTURE_READS 0x1252800u
#define TEXTURE_WRITES 0x8a1400u

#define TARGET D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET
#define DEPTH D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL
#define UNORDERED D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS
#define DENY D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE
#define SIMULTANEOUS D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS

static const D3D12_HEAP_PROPERTIES DefaultHeap = { D3D12_HEAP_TYPE_DEFAULT };

static D3D12_RESOURCE_DESC Texture(UINT Format, UINT Flags, UINT Samples = 1)
{
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 16, 16, 1, 1, (DXGI_FORMAT)Format, { Samples, 0 }, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                       (D3D12_RESOURCE_FLAGS)Flags };
    return Desc;
}

static D3D12_RESOURCE_DESC Buffer(UINT Flags)
{
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, 256, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                       (D3D12_RESOURCE_FLAGS)Flags };
    return Desc;
}

static HRESULT Create(ID3D12Device *Device, const D3D12_HEAP_PROPERTIES &Heap, const D3D12_RESOURCE_DESC &Desc, UINT State, const D3D12_CLEAR_VALUE *Clear)
{
    ID3D12Resource *Resource = NULL;
    const HRESULT hr = Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, (D3D12_RESOURCE_STATES)State, Clear, __uuidof(ID3D12Resource), (void **)&Resource);

    if (Resource)
        Resource->Release();
    return hr;
}

static BOOL StateAllowed(D3D12_HEAP_TYPE Type, const D3D12_RESOURCE_DESC &Desc, UINT State)
{
    UINT Reads = TEXTURE_READS, Writes = TEXTURE_WRITES, Bits = 0;

    if (Type == D3D12_HEAP_TYPE_READBACK)
        return State == D3D12_RESOURCE_STATE_COMMON || State == D3D12_RESOURCE_STATE_COPY_DEST;
    if (State == GENERIC_READS)
        return TRUE;
    if (Type == D3D12_HEAP_TYPE_UPLOAD)
        return !(State & ~(Desc.Flags & DENY ? GENERIC_READS & ~SHADER_READS : GENERIC_READS));
    if (Desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER || (Desc.Flags & SIMULTANEOUS))
        return State != RAYTRACING;
    if (!(Desc.Flags & DENY))
        Reads |= SHADER_READS;
    if (Desc.Flags & TARGET)
        Writes |= D3D12_RESOURCE_STATE_RENDER_TARGET;
    if (Desc.Flags & UNORDERED)
        Writes |= D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    if (Desc.Flags & DEPTH)
    {
        Reads |= D3D12_RESOURCE_STATE_DEPTH_READ;
        Writes |= D3D12_RESOURCE_STATE_DEPTH_WRITE;
    }
    for (UINT Bit = 0; Bit < 32; Bit++)
        Bits += State >> Bit & 1;
    return !(State & ~Reads) || (Bits == 1 && !(State & ~Writes));
}

static void TestStates(ID3D12Device *Device)
{
    static const D3D12_HEAP_PROPERTIES Heaps[] =
    {
        DefaultHeap, { D3D12_HEAP_TYPE_UPLOAD }, { D3D12_HEAP_TYPE_READBACK },
        { D3D12_HEAP_TYPE_CUSTOM, D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE, D3D12_MEMORY_POOL_L0 },
        { D3D12_HEAP_TYPE_CUSTOM, D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE, D3D12_MEMORY_POOL_L0 },
        { D3D12_HEAP_TYPE_CUSTOM, D3D12_CPU_PAGE_PROPERTY_WRITE_BACK, D3D12_MEMORY_POOL_L0 },
    };
    const D3D12_RESOURCE_DESC Descs[] =
    {
        Buffer(0), Buffer(DENY), Buffer(UNORDERED), Texture(28, 0), Texture(28, TARGET), Texture(28, UNORDERED), Texture(28, TARGET | UNORDERED), Texture(28, SIMULTANEOUS),
        Texture(28, SIMULTANEOUS | TARGET), Texture(40, DEPTH), Texture(40, DEPTH | DENY), Texture(45, DEPTH), Texture(28, TARGET, 4), Texture(40, DEPTH, 4), Texture(103, 0), Texture(70, 0),
    };
    static const UINT Whole[] = { 0, GENERIC_READS, 0xac1, 0xac2, 0x8ac3, 0x1ac3, 0xae3, 0xaeb, 0xffffffff, 0x8e0, 0x12528c0, 0x12528e0, 0x8a1400, 0x1000040, 0x1000080, 0x1000800, 0x1000400 };
    static UINT States[4096];
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 Options = {};
    UINT Count = 0;

    Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &Options, sizeof(Options));
    for (UINT Index = 0; Index < ARRAYSIZE(Whole); Index++)
        States[Count++] = Whole[Index];
    for (UINT First = 0; First < 32; First++)
        States[Count++] = 1u << First;
    for (UINT First = 0; First < 25; First++)
        for (UINT Second = 0; Second < First; Second++)
        {
            States[Count++] = 1u << First | 1u << Second;
            for (UINT Third = 0; Third < Second; Third++)
                States[Count++] = 1u << First | 1u << Second | 1u << Third;
        }
    for (UINT Heap = 0; Heap < ARRAYSIZE(Heaps); Heap++)
        for (UINT Index = 0; Index < ARRAYSIZE(Descs); Index++)
        {
            const D3D12_RESOURCE_DESC &Desc = Descs[Index];
            const BOOL Mapped = Heaps[Heap].Type == D3D12_HEAP_TYPE_UPLOAD || Heaps[Heap].Type == D3D12_HEAP_TYPE_READBACK;
            UINT Wrong = 0, State = 0;
            HRESULT Result = S_OK;

            for (UINT Item = 0; Item < Count; Item++)
            {
                const BOOL Allowed = !(Mapped && (Desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || (Desc.Flags & UNORDERED)))
                                  && StateAllowed(Heaps[Heap].Type, Desc, States[Item]);
                HRESULT hr;

                if (States[Item] == RAYTRACING && Options.RaytracingTier != D3D12_RAYTRACING_TIER_NOT_SUPPORTED)
                    continue;
                hr = Create(Device, Heaps[Heap], Desc, States[Item], NULL);
                if (hr != (Allowed ? S_OK : E_INVALIDARG) && !Wrong++)
                {
                    State = States[Item];
                    Result = hr;
                }
            }
            ok(!Wrong, "heap %u (type %u), dimension %u, format %u, flags %#x: %u of %u states wrong, %#x first: %#lx\n", Heap, Heaps[Heap].Type, Desc.Dimension, Desc.Format,
               Desc.Flags, Wrong, Count, State, Result);
        }
}

/* The formats of a family, and for its typed ones whether others clear them too. */
static const struct
{
    UINT Typeless, First, Last;
} Families[] =
{
    { 1, 2, 4 }, { 5, 6, 8 }, { 9, 10, 14 }, { 15, 16, 18 }, { 19, 20, 20 }, { 23, 24, 25 }, { 27, 28, 32 }, { 33, 34, 38 }, { 39, 40, 43 }, { 44, 45, 45 }, { 48, 49, 52 },
    { 53, 54, 59 }, { 60, 61, 64 },
};

static BOOL FormatClears(UINT Resource, UINT Clear, BOOL Depth)
{
    if (Clear == 40 || Clear == 55 || Clear == 20 || Clear == 45)
        return Depth && (Clear == Resource || (Clear == 40 && Resource == 39) || (Clear == 55 && Resource == 53) || (Clear == 20 && Resource == 19) || (Clear == 45 && Resource == 44));
    if (Depth)
        return FALSE;
    if (Resource == 87 || Resource == 90 || Resource == 91)
        return Clear == 87 || Clear == 91;
    if (Resource == 92)
        return Clear == 88 || Clear == 93;
    if (Resource == 24 || Resource == 89)
        return Clear == 24 || Clear == 25;
    if (Resource == 28 || Resource == 29)
        return Clear >= 28 && Clear <= 32;
    for (UINT Index = 0; Index < ARRAYSIZE(Families); Index++)
        if (Resource == Families[Index].Typeless)
            return Clear >= Families[Index].First && Clear <= Families[Index].Last;
    return Resource == Clear;
}

static void TestClearFormats(ID3D12Device *Device)
{
    static const UINT Flags[] = { 0, TARGET, DEPTH };
    UINT Targets = 0;

    for (UINT Kind = 0; Kind < ARRAYSIZE(Flags); Kind++)
        for (UINT Format = 1; Format <= DXGI_FORMAT_B4G4R4A4_UNORM; Format++)
        {
            const D3D12_RESOURCE_DESC Desc = Texture(Format, Flags[Kind]);
            UINT Wrong = 0, Bad = 0;
            HRESULT Result = S_OK;

            if (Create(Device, DefaultHeap, Desc, 0, NULL) != S_OK)
                continue;
            Targets += Flags[Kind] != 0;
            for (UINT Clear = 0; Clear <= DXGI_FORMAT_A4B4G4R4_UNORM; Clear++)
            {
                const D3D12_CLEAR_VALUE Value = { (DXGI_FORMAT)Clear };
                const HRESULT hr = Create(Device, DefaultHeap, Desc, 0, &Value);

                if (hr != (Flags[Kind] && FormatClears(Format, Clear, Flags[Kind] == DEPTH) ? S_OK : E_INVALIDARG) && !Wrong++)
                {
                    Bad = Clear;
                    Result = hr;
                }
            }
            ok(!Wrong, "format %u, flags %#x: %u clear formats wrong, %u first: %#lx\n", Format, Flags[Kind], Wrong, Bad, Result);
        }
    ok(Targets > 20, "%u targets\n", Targets);
}

static void TestClearValues(ID3D12Device *Device)
{
    static const struct
    {
        UINT Bits;
        BOOL Depth;
    } Values[] =
    {
        { 0x00000000, TRUE }, { 0x80000000, TRUE }, { 0x3f000000, TRUE }, { 0x3f800000, TRUE }, { 0x3f800001, FALSE }, { 0xbf800000, FALSE }, { 0x80000001, FALSE },
        { 0x00000001, TRUE }, { 0x7149f2ca, FALSE }, { 0x7f800000, FALSE }, { 0xff800000, FALSE }, { 0x7fc00000, FALSE }, { 0xffc00000, FALSE }, { 0x7f800001, FALSE },
    };
    static const UINT DepthFormats[][2] = { { 40, 40 }, { 39, 40 }, { 45, 45 }, { 55, 55 }, { 20, 20 } };

    for (UINT Index = 0; Index < ARRAYSIZE(Values); Index++)
    {
        D3D12_CLEAR_VALUE Value = { DXGI_FORMAT_R8G8B8A8_UNORM };
        HRESULT hr;

        for (UINT Channel = 0; Channel < 4; Channel++)
            memcpy(&Value.Color[Channel], &Values[Index].Bits, sizeof(UINT));
        hr = Create(Device, DefaultHeap, Texture(28, TARGET), 0, &Value);
        ok(hr == S_OK, "colour %#x: %#lx\n", Values[Index].Bits, hr);
        hr = Create(Device, DefaultHeap, Texture(28, 0), 0, &Value);
        ok(hr == E_INVALIDARG, "colour %#x without a target: %#lx\n", Values[Index].Bits, hr);
        Value.Format = DXGI_FORMAT_UNKNOWN;
        hr = Create(Device, DefaultHeap, Buffer(0), 0, &Value);
        ok(hr == E_INVALIDARG, "colour %#x for a buffer: %#lx\n", Values[Index].Bits, hr);
        for (UINT Format = 0; Format < ARRAYSIZE(DepthFormats); Format++)
        {
            Value.Format = (DXGI_FORMAT)DepthFormats[Format][1];
            memcpy(&Value.DepthStencil.Depth, &Values[Index].Bits, sizeof(UINT));
            Value.DepthStencil.Stencil = 0xff;
            hr = Create(Device, DefaultHeap, Texture(DepthFormats[Format][0], DEPTH), 0, &Value);
            ok(hr == (Values[Index].Depth ? S_OK : E_INVALIDARG), "depth %#x, format %u: %#lx\n", Values[Index].Bits, DepthFormats[Format][0], hr);
        }
    }
}

START_TEST(creation_states)
{
    ID3D12Device *Device = d3d12_test_create_device();

    if (!Device)
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    TestStates(Device);
    TestClearFormats(Device);
    TestClearValues(Device);
    ok(Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Device->GetDeviceRemovedReason());
    Device->Release();
}
