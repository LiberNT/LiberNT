/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shading rates from the command list, the primitive and an image
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include "shading_rates.h"

#define TARGET_SIZE 64u
#define NO_IMAGE 0u
#define FULL_IMAGE 1u
#define SMALL_IMAGE 2u

struct RATE_CASE
{
    D3D12_SHADING_RATE Base;
    UINT Primitive;
    D3D12_SHADING_RATE_COMBINER First;
    D3D12_SHADING_RATE_COMBINER Second;
    UINT Image;
    BOOL Cleared;
    BOOL Mesh;
};

static const RATE_CASE RateCases[] =
{
    { D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, FULL_IMAGE, FALSE },
    { D3D12_SHADING_RATE_1X2, D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, FULL_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X1, D3D12_SHADING_RATE_1X2, D3D12_SHADING_RATE_COMBINER_OVERRIDE, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, NO_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X1, D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_COMBINER_MIN, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, NO_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X1, D3D12_SHADING_RATE_1X2, D3D12_SHADING_RATE_COMBINER_MAX, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, NO_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, D3D12_SHADING_RATE_COMBINER_OVERRIDE, FULL_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X1, D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, D3D12_SHADING_RATE_COMBINER_MIN, FULL_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X1, D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, D3D12_SHADING_RATE_COMBINER_MAX, FULL_IMAGE, FALSE },
    { D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_2X1, D3D12_SHADING_RATE_COMBINER_OVERRIDE, D3D12_SHADING_RATE_COMBINER_MAX, FULL_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_COMBINER_OVERRIDE, D3D12_SHADING_RATE_COMBINER_MIN, FULL_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, D3D12_SHADING_RATE_COMBINER_OVERRIDE, SMALL_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, D3D12_SHADING_RATE_COMBINER_OVERRIDE, NO_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_COMBINER_OVERRIDE, D3D12_SHADING_RATE_COMBINER_OVERRIDE, FULL_IMAGE, TRUE },
    { D3D12_SHADING_RATE_2X1, D3D12_SHADING_RATE_1X2, D3D12_SHADING_RATE_COMBINER_SUM, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, NO_IMAGE, FALSE },
    { D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_COMBINER_SUM, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, NO_IMAGE, FALSE },
    { D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_COMBINER_OVERRIDE, D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, NO_IMAGE, FALSE, TRUE },
    { D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_1X2, D3D12_SHADING_RATE_COMBINER_MAX, D3D12_SHADING_RATE_COMBINER_MAX, FULL_IMAGE, FALSE, TRUE },
};

static const BYTE TileRates[] = { D3D12_SHADING_RATE_2X2, D3D12_SHADING_RATE_1X1, D3D12_SHADING_RATE_1X2, D3D12_SHADING_RATE_2X1, D3D12_SHADING_RATE_2X2 };

static UINT TileRate(UINT X, UINT Y)
{
    return TileRates[(X + Y * 3) % _countof(TileRates)];
}

static UINT MaxRate;

static UINT CombineAxis(UINT A, UINT B, D3D12_SHADING_RATE_COMBINER Combiner)
{
    switch (Combiner)
    {
        case D3D12_SHADING_RATE_COMBINER_OVERRIDE:
            return B;
        case D3D12_SHADING_RATE_COMBINER_MIN:
            return min(A, B);
        case D3D12_SHADING_RATE_COMBINER_MAX:
            return max(A, B);
        case D3D12_SHADING_RATE_COMBINER_SUM:
            return min(MaxRate, A + B);
        default:
            return A;
    }
}

static UINT Combine(UINT A, UINT B, D3D12_SHADING_RATE_COMBINER Combiner)
{
    return CombineAxis(A >> 2, B >> 2, Combiner) << 2 | CombineAxis(A & 3, B & 3, Combiner);
}

static ID3D12Resource *CreateTexture(ID3D12Device *Device, DXGI_FORMAT Format, UINT Width, UINT Height, UINT Layers, UINT Mips, UINT Samples,
                                     D3D12_RESOURCE_FLAGS Flags, D3D12_RESOURCE_STATES State)
{
    D3D12_HEAP_PROPERTIES Heap = {};
    D3D12_RESOURCE_DESC Desc = {};
    ID3D12Resource *Resource = NULL;
    HRESULT Hr;

    Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    Desc.Width = Width;
    Desc.Height = Height;
    Desc.DepthOrArraySize = (UINT16)Layers;
    Desc.MipLevels = (UINT16)Mips;
    Desc.Format = Format;
    Desc.SampleDesc.Count = Samples;
    Desc.Flags = Flags;
    Hr = Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&Resource));
    ok(Hr == S_OK, "format %u, %ux%u, %u layers, %u mips, %u samples: %#lx\n", Format, Width, Height, Layers, Mips, Samples, Hr);
    return Resource;
}

static ID3D12Resource *CreateBuffer(ID3D12Device *Device, UINT64 Size, D3D12_HEAP_TYPE Type)
{
    D3D12_HEAP_PROPERTIES Heap = {};
    D3D12_RESOURCE_DESC Desc = {};
    ID3D12Resource *Resource = NULL;
    HRESULT Hr;

    Heap.Type = Type;
    Desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    Desc.Width = Size;
    Desc.Height = 1;
    Desc.DepthOrArraySize = 1;
    Desc.MipLevels = 1;
    Desc.SampleDesc.Count = 1;
    Desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Hr = Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc,
                                         Type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                         __uuidof(ID3D12Resource), reinterpret_cast<void **>(&Resource));
    ok(Hr == S_OK, "buffer of %I64u bytes: %#lx\n", Size, Hr);
    return Resource;
}

static BOOL Tier2;

static void CheckImageCall(ID3D12Device *Device, D3D12_COMMAND_LIST_TYPE Type, ID3D12Resource *Image, HRESULT Expected, const char *What)
{
    ID3D12CommandAllocator *Allocator = NULL;
    ID3D12GraphicsCommandList5 *List = NULL;
    HRESULT Hr;

    Device->CreateCommandAllocator(Type, __uuidof(ID3D12CommandAllocator), reinterpret_cast<void **>(&Allocator));
    if (Allocator)
        Device->CreateCommandList(0, Type, Allocator, NULL, __uuidof(ID3D12GraphicsCommandList5), reinterpret_cast<void **>(&List));
    ok(List != NULL, "%s, list type %d: no list\n", What, Type);
    if (List)
    {
        List->RSSetShadingRateImage(Image);
        Hr = List->Close();
        if (Hr == E_FAIL && Expected == S_OK && !Tier2)
            skip("%s, list type %d: the driver has no shading rate image\n", What, Type);
        else
            ok(Hr == Expected, "%s, list type %d: %#lx, expected %#lx\n", What, Type, Hr, Expected);
        List->Release();
    }
    if (Allocator)
        Allocator->Release();
}

static void TestArguments(ID3D12Device *Device)
{
    static const struct
    {
        const char *Name;
        DXGI_FORMAT Format;
        UINT Layers;
        UINT Mips;
        UINT Samples;
        D3D12_RESOURCE_FLAGS Flags;
        HRESULT Hr;
    } Images[] =
    {
        { "image", DXGI_FORMAT_R8_UINT, 1, 1, 1, D3D12_RESOURCE_FLAG_NONE, S_OK },
        { "writeable image", DXGI_FORMAT_R8_UINT, 1, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, S_OK },
        { "render target", DXGI_FORMAT_R8_UINT, 1, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, S_OK },
        { "two layers", DXGI_FORMAT_R8_UINT, 2, 1, 1, D3D12_RESOURCE_FLAG_NONE, E_INVALIDARG },
        { "two mips", DXGI_FORMAT_R8_UINT, 1, 2, 1, D3D12_RESOURCE_FLAG_NONE, E_INVALIDARG },
        { "four samples", DXGI_FORMAT_R8_UINT, 1, 1, 4, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, E_INVALIDARG },
        { "normalized", DXGI_FORMAT_R8_UNORM, 1, 1, 1, D3D12_RESOURCE_FLAG_NONE, E_INVALIDARG },
        { "typeless", DXGI_FORMAT_R8_TYPELESS, 1, 1, 1, D3D12_RESOURCE_FLAG_NONE, E_INVALIDARG },
        { "signed", DXGI_FORMAT_R8_SINT, 1, 1, 1, D3D12_RESOURCE_FLAG_NONE, E_INVALIDARG },
    };
    ID3D12Resource *Buffer;

    CheckImageCall(Device, D3D12_COMMAND_LIST_TYPE_DIRECT, NULL, S_OK, "no image");
    CheckImageCall(Device, D3D12_COMMAND_LIST_TYPE_BUNDLE, NULL, S_OK, "no image");
    CheckImageCall(Device, D3D12_COMMAND_LIST_TYPE_COMPUTE, NULL, E_FAIL, "no image");
    CheckImageCall(Device, D3D12_COMMAND_LIST_TYPE_COPY, NULL, E_FAIL, "no image");
    for (UINT i = 0; i < _countof(Images); ++i)
    {
        ID3D12Resource *Image = CreateTexture(Device, Images[i].Format, 8, 8, Images[i].Layers, Images[i].Mips, Images[i].Samples, Images[i].Flags,
                                              D3D12_RESOURCE_STATE_COMMON);

        if (!Image)
            continue;
        CheckImageCall(Device, D3D12_COMMAND_LIST_TYPE_DIRECT, Image, Images[i].Hr, Images[i].Name);
        CheckImageCall(Device, D3D12_COMMAND_LIST_TYPE_BUNDLE, Image, Images[i].Hr, Images[i].Name);
        Image->Release();
    }
    Buffer = CreateBuffer(Device, 256, D3D12_HEAP_TYPE_UPLOAD);
    if (Buffer)
    {
        CheckImageCall(Device, D3D12_COMMAND_LIST_TYPE_DIRECT, Buffer, E_INVALIDARG, "buffer");
        Buffer->Release();
    }
}

static ID3D12Resource *CreateImage(struct d3d12_test_context *Context, UINT Tiles, ID3D12Resource **Upload)
{
    D3D12_TEXTURE_COPY_LOCATION Source = {}, Destination = {};
    ID3D12Resource *Image;
    BYTE *Data = NULL;

    Image = CreateTexture(Context->device, DXGI_FORMAT_R8_UINT, Tiles, Tiles, 1, 1, 1, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    *Upload = CreateBuffer(Context->device, 256 * Tiles, D3D12_HEAP_TYPE_UPLOAD);
    if (!Image || !*Upload || FAILED((*Upload)->Map(0, NULL, reinterpret_cast<void **>(&Data))))
        return Image;
    for (UINT y = 0; y < Tiles; ++y)
        for (UINT x = 0; x < Tiles; ++x)
            Data[256 * y + x] = (BYTE)TileRate(x, y);
    (*Upload)->Unmap(0, NULL);
    Source.pResource = *Upload;
    Source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    Source.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8_UINT;
    Source.PlacedFootprint.Footprint.Width = Tiles;
    Source.PlacedFootprint.Footprint.Height = Tiles;
    Source.PlacedFootprint.Footprint.Depth = 1;
    Source.PlacedFootprint.Footprint.RowPitch = 256;
    Destination.pResource = Image;
    Context->list->CopyTextureRegion(&Destination, 0, 0, 0, &Source, NULL);
    d3d12_test_transition(Context->list, Image, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE);
    return Image;
}

static BOOL CheckCase(const DWORD *Texels, UINT Case, UINT TileSize, UINT ImageTiles, BOOL Required)
{
    const RATE_CASE *Rates = &RateCases[Case];
    UINT Wrong = 0;

    for (UINT y = 0; y < TARGET_SIZE; ++y)
    {
        for (UINT x = 0; x < TARGET_SIZE; ++x)
        {
            const UINT TileX = x / TileSize, TileY = y / TileSize;
            const BOOL Inside = Rates->Image == FULL_IMAGE || (Rates->Image == SMALL_IMAGE && TileX < ImageTiles && TileY < ImageTiles);
            const UINT ImageRate = Inside ? TileRate(TileX, TileY) : (UINT)D3D12_SHADING_RATE_1X1;
            const UINT Rate = Rates->Cleared ? (UINT)D3D12_SHADING_RATE_1X1 : Combine(Combine(Rates->Base, Rates->Primitive, Rates->First), ImageRate, Rates->Second);
            const UINT Width = 1u << (Rate >> 2), Height = 1u << (Rate & 3);
            const DWORD Expected = Rate | (2 * (x & ~(Width - 1)) + Width) << 8 | (2 * (y & ~(Height - 1)) + Height) << 20;
            const DWORD Value = Texels[y * TARGET_SIZE + x];

            if (Value == Expected)
                continue;
            if (!Wrong++ && Required)
                trace("case %u: pixel %u,%u: %#lx, expected %#lx\n", Case, x, y, Value, Expected);
        }
    }
    if (Required)
        ok(!Wrong, "case %u: %u wrong pixels\n", Case, Wrong);
    return !Wrong;
}

static ID3D12PipelineState *CreateMeshPipeline(ID3D12Device *Device, ID3D12RootSignature *Signature)
{
    struct
    {
        struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; ID3D12RootSignature *Signature; } Root;
        struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_SHADER_BYTECODE Code; } Mesh;
        struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_SHADER_BYTECODE Code; } Pixel;
        struct alignas(void *) { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_RASTERIZER_DESC Desc; } Rasterizer;
        struct alignas(void *) { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_DEPTH_STENCIL_DESC Desc; } DepthStencil;
        struct alignas(void *) { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_RT_FORMAT_ARRAY Formats; } Targets;
    } Stream;
    D3D12_PIPELINE_STATE_STREAM_DESC Desc = { sizeof(Stream), &Stream };
    ID3D12PipelineState *Pipeline = NULL;
    ID3D12Device2 *Device2 = NULL;
    HRESULT Hr;

    ZeroMemory(&Stream, sizeof(Stream));
    Stream.Root.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE;
    Stream.Root.Signature = Signature;
    Stream.Mesh.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS;
    Stream.Mesh.Code.pShaderBytecode = shading_rate_ms_code;
    Stream.Mesh.Code.BytecodeLength = sizeof(shading_rate_ms_code);
    Stream.Pixel.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS;
    Stream.Pixel.Code.pShaderBytecode = shading_rate_ps_code;
    Stream.Pixel.Code.BytecodeLength = sizeof(shading_rate_ps_code);
    Stream.Rasterizer.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER;
    Stream.Rasterizer.Desc.FillMode = D3D12_FILL_MODE_SOLID;
    Stream.Rasterizer.Desc.CullMode = D3D12_CULL_MODE_NONE;
    Stream.DepthStencil.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL;
    Stream.Targets.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS;
    Stream.Targets.Formats.NumRenderTargets = 1;
    Stream.Targets.Formats.RTFormats[0] = DXGI_FORMAT_R32_UINT;
    Device->QueryInterface(__uuidof(ID3D12Device2), reinterpret_cast<void **>(&Device2));
    if (!Device2)
        return NULL;
    Hr = Device2->CreatePipelineState(&Desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&Pipeline));
    ok(Hr == S_OK, "mesh pipeline: %#lx\n", Hr);
    Device2->Release();
    return Pipeline;
}

static void TestRates(struct d3d12_test_context *Context, const D3D12_FEATURE_DATA_D3D12_OPTIONS6 *Options)
{
    const UINT Tiles = TARGET_SIZE / Options->ShadingRateImageTileSize, SmallTiles = Tiles / 2, Cases = _countof(RateCases);
    const D3D12_VIEWPORT Viewport = { 0.0f, 0.0f, (float)TARGET_SIZE, (float)TARGET_SIZE, 0.0f, 1.0f };
    const D3D12_RECT Scissor = { 0, 0, (LONG)TARGET_SIZE, (LONG)TARGET_SIZE };
    ID3D12Resource *Target, *Image, *SmallImage, *Uploads[2] = {}, *Readback;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
    ID3D12GraphicsCommandList5 *List = NULL;
    ID3D12RootSignature *Signature = NULL;
    D3D12_FEATURE_DATA_D3D12_OPTIONS12 Options12 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS10 Options10 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS7 Options7 = {};
    ID3D12PipelineState *Pipeline = NULL, *MeshPipeline = NULL;
    const UINT TexelSize = Cases * TARGET_SIZE * TARGET_SIZE * sizeof(DWORD);
    ID3D12GraphicsCommandList6 *MeshList = NULL;
    D3D12_QUERY_HEAP_DESC QueryDesc = {};
    BOOL Sum = TRUE, MeshRate = TRUE;
    ID3D12QueryHeap *Queries = NULL;
    DWORD *Texels = NULL;
    HRESULT Hr;

    Hr = Context->device->CreateRootSignature(0, shading_rate_vs_code, sizeof(shading_rate_vs_code), __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&Signature));
    ok(Hr == S_OK, "root signature: %#lx\n", Hr);
    Desc.pRootSignature = Signature;
    Desc.VS.pShaderBytecode = shading_rate_vs_code;
    Desc.VS.BytecodeLength = sizeof(shading_rate_vs_code);
    Desc.PS.pShaderBytecode = shading_rate_ps_code;
    Desc.PS.BytecodeLength = sizeof(shading_rate_ps_code);
    Desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    Desc.SampleMask = ~0u;
    Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    Desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    Desc.NumRenderTargets = 1;
    Desc.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
    Desc.SampleDesc.Count = 1;
    Hr = Context->device->CreateGraphicsPipelineState(&Desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&Pipeline));
    if (Options->VariableShadingRateTier < D3D12_VARIABLE_SHADING_RATE_TIER_2)
    {
        ok(Hr == E_INVALIDARG || (Hr == S_OK && Options->VariableShadingRateTier == D3D12_VARIABLE_SHADING_RATE_TIER_1), "pipeline without tier 2: %#lx\n", Hr);
        skip("no shading rate image\n");
    }
    else
    {
        ok(Hr == S_OK, "pipeline: %#lx\n", Hr);
        ok(Options->ShadingRateImageTileSize == 8 || Options->ShadingRateImageTileSize == 16, "tile size %u\n", Options->ShadingRateImageTileSize);
    }
    Context->list->QueryInterface(__uuidof(ID3D12GraphicsCommandList5), reinterpret_cast<void **>(&List));
    if (!Pipeline || !List || !Tiles)
    {
        if (List)
            List->Release();
        if (Pipeline)
            Pipeline->Release();
        if (Signature)
            Signature->Release();
        return;
    }
    MaxRate = Options->AdditionalShadingRatesSupported ? D3D12_AXIS_SHADING_RATE_4X : D3D12_AXIS_SHADING_RATE_2X;
    Context->device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &Options7, sizeof(Options7));
    Context->device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS10, &Options10, sizeof(Options10));
    Context->device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &Options12, sizeof(Options12));
    if (Options7.MeshShaderTier != D3D12_MESH_SHADER_TIER_NOT_SUPPORTED && Options10.MeshShaderPerPrimitiveShadingRateSupported)
    {
        MeshPipeline = CreateMeshPipeline(Context->device, Signature);
        List->QueryInterface(__uuidof(ID3D12GraphicsCommandList6), reinterpret_cast<void **>(&MeshList));
        QueryDesc.Type = D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS1;
        QueryDesc.Count = 1;
        Context->device->CreateQueryHeap(&QueryDesc, __uuidof(ID3D12QueryHeap), reinterpret_cast<void **>(&Queries));
        ok(Queries != NULL, "no query heap\n");
    }
    Context->allocator->Reset();
    List->Reset(Context->allocator, NULL);
    Image = CreateImage(Context, Tiles, &Uploads[0]);
    SmallImage = CreateImage(Context, SmallTiles, &Uploads[1]);
    Target = CreateTexture(Context->device, DXGI_FORMAT_R32_UINT, TARGET_SIZE, TARGET_SIZE, Cases, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                           D3D12_RESOURCE_STATE_RENDER_TARGET);
    Readback = CreateBuffer(Context->device, TexelSize + sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS1), D3D12_HEAP_TYPE_READBACK);
    if (Image && SmallImage && Target && Readback)
    {
        for (UINT i = 0; i < Cases; ++i)
        {
            const D3D12_SHADING_RATE_COMBINER Combiners[2] = { RateCases[i].First, RateCases[i].Second };
            D3D12_CPU_DESCRIPTOR_HANDLE View = d3d12_test_rtv(Context, 0);
            D3D12_RENDER_TARGET_VIEW_DESC ViewDesc = {};

            if (RateCases[i].Mesh && (!MeshPipeline || !MeshList || !Queries))
                continue;
            ViewDesc.Format = DXGI_FORMAT_R32_UINT;
            ViewDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
            ViewDesc.Texture2DArray.FirstArraySlice = i;
            ViewDesc.Texture2DArray.ArraySize = 1;
            Context->device->CreateRenderTargetView(Target, &ViewDesc, View);
            List->RSSetShadingRate(RateCases[i].Base, Combiners);
            List->RSSetShadingRateImage(RateCases[i].Image == FULL_IMAGE ? Image : RateCases[i].Image == SMALL_IMAGE ? SmallImage : NULL);
            if (RateCases[i].Cleared)
                List->ClearState(NULL);
            List->OMSetRenderTargets(1, &View, FALSE, NULL);
            List->RSSetViewports(1, &Viewport);
            List->RSSetScissorRects(1, &Scissor);
            List->SetGraphicsRootSignature(Signature);
            List->SetPipelineState(RateCases[i].Mesh ? MeshPipeline : Pipeline);
            List->SetGraphicsRoot32BitConstant(0, RateCases[i].Primitive, 0);
            if (RateCases[i].Mesh)
            {
                List->BeginQuery(Queries, D3D12_QUERY_TYPE_PIPELINE_STATISTICS1, 0);
                MeshList->DispatchMesh(1, 1, 1);
                List->EndQuery(Queries, D3D12_QUERY_TYPE_PIPELINE_STATISTICS1, 0);
                continue;
            }
            List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            List->DrawInstanced(3, 1, 0, 0);
        }
        d3d12_test_transition(List, Target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        for (UINT i = 0; i < Cases; ++i)
        {
            D3D12_TEXTURE_COPY_LOCATION Source = {}, Destination = {};

            Source.pResource = Target;
            Source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            Source.SubresourceIndex = i;
            Destination.pResource = Readback;
            Destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            Destination.PlacedFootprint.Offset = i * TARGET_SIZE * TARGET_SIZE * sizeof(DWORD);
            Destination.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32_UINT;
            Destination.PlacedFootprint.Footprint.Width = TARGET_SIZE;
            Destination.PlacedFootprint.Footprint.Height = TARGET_SIZE;
            Destination.PlacedFootprint.Footprint.Depth = 1;
            Destination.PlacedFootprint.Footprint.RowPitch = TARGET_SIZE * sizeof(DWORD);
            List->CopyTextureRegion(&Destination, 0, 0, 0, &Source, NULL);
        }
        if (MeshPipeline && MeshList && Queries)
            List->ResolveQueryData(Queries, D3D12_QUERY_TYPE_PIPELINE_STATISTICS1, 0, 1, Readback, TexelSize);
        ok(d3d12_test_execute(Context, List, D3D12_TEST_WAIT), "the draws did not complete\n");
        Hr = Readback->Map(0, NULL, reinterpret_cast<void **>(&Texels));
        ok(Hr == S_OK, "Map: %#lx\n", Hr);
        for (UINT i = 0; Texels && i < Cases; ++i)
        {
            const BOOL UsesSum = RateCases[i].First == D3D12_SHADING_RATE_COMBINER_SUM;
            const BOOL Right = CheckCase(Texels + i * TARGET_SIZE * TARGET_SIZE, i, Options->ShadingRateImageTileSize, SmallTiles, !UsesSum && !RateCases[i].Mesh);

            if (UsesSum)
                Sum = Sum && Right;
            if (RateCases[i].Mesh)
                MeshRate = MeshRate && Right;
        }
        ok(!Options10.VariableRateShadingSumCombinerSupported == !Sum, "sum combiner: reported %d, works %d\n", Options10.VariableRateShadingSumCombinerSupported, Sum);
        if (Texels && MeshPipeline && MeshList && Queries)
        {
            const UINT64 Primitives = ((const D3D12_QUERY_DATA_PIPELINE_STATISTICS1 *)((const BYTE *)Texels + TexelSize))->MSPrimitives;

            ok(!Options10.MeshShaderPerPrimitiveShadingRateSupported == !MeshRate, "mesh shader rate: reported %d, works %d\n",
               Options10.MeshShaderPerPrimitiveShadingRateSupported, MeshRate);
            ok(Primitives == 1 || Primitives == 2, "%I64u primitives\n", Primitives);
            ok(Options12.MSPrimitivesPipelineStatisticIncludesCulledPrimitives == (Primitives == 2 ? D3D12_TRI_STATE_TRUE : D3D12_TRI_STATE_FALSE),
               "%I64u primitives counted, reported %d\n", Primitives, Options12.MSPrimitivesPipelineStatisticIncludesCulledPrimitives);
        }
    }
    ok(Context->device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Context->device->GetDeviceRemovedReason());
    if (Readback)
        Readback->Release();
    if (Target)
        Target->Release();
    if (SmallImage)
        SmallImage->Release();
    if (Image)
        Image->Release();
    for (UINT i = 0; i < _countof(Uploads); ++i)
        if (Uploads[i])
            Uploads[i]->Release();
    if (Queries)
        Queries->Release();
    if (MeshList)
        MeshList->Release();
    if (MeshPipeline)
        MeshPipeline->Release();
    List->Release();
    Pipeline->Release();
    Signature->Release();
}

static void RunShadingRates(void *)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS6 Options = {};
    struct d3d12_test_context Context;
    UINT Tiles;

    if (!d3d12_test_init(&Context))
        return;
    ok(d3d12_test_execute(&Context, Context.list, D3D12_TEST_WAIT), "the empty list did not complete\n");
    Context.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &Options, sizeof(Options));
    trace("tier %u, per primitive %d, additional %d, tile %u\n", Options.VariableShadingRateTier, Options.PerPrimitiveShadingRateSupportedWithViewportIndexing,
          Options.AdditionalShadingRatesSupported, Options.ShadingRateImageTileSize);
    Tiles = Options.ShadingRateImageTileSize;
    if (Options.VariableShadingRateTier < D3D12_VARIABLE_SHADING_RATE_TIER_2)
        ok(!Tiles && !Options.PerPrimitiveShadingRateSupportedWithViewportIndexing, "tier %u: tile size %u\n", Options.VariableShadingRateTier, Tiles);
    Tier2 = Options.VariableShadingRateTier >= D3D12_VARIABLE_SHADING_RATE_TIER_2;
    TestArguments(Context.device);
    if (Options.VariableShadingRateTier < D3D12_VARIABLE_SHADING_RATE_TIER_2)
        Options.ShadingRateImageTileSize = TARGET_SIZE + 1;
    TestRates(&Context, &Options);
    d3d12_test_destroy(&Context);
}

START_TEST(shading_rates)
{
    d3d12_test_bounded("shading_rates", RunShadingRates, NULL, D3D12_TEST_BUDGET);
}
