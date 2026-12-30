/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     An invalid view or sampler description removes the device with DXGI_ERROR_INVALID_CALL
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

#define UPLOAD_SIZE 0x20000u

struct view_env
{
    ID3D12Device *device;
    ID3D12DescriptorHeap *views;
    ID3D12DescriptorHeap *samplers;
    ID3D12Resource *upload;
};

static void DestroyEnv(struct view_env *env)
{
    if (env->upload) env->upload->Release();
    if (env->samplers) env->samplers->Release();
    if (env->views) env->views->Release();
    if (env->device) env->device->Release();
    memset(env, 0, sizeof(*env));
}

static ID3D12DescriptorHeap *CreateHeap(ID3D12Device *device, D3D12_DESCRIPTOR_HEAP_TYPE type)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc = {};
    ID3D12DescriptorHeap *heap = NULL;
    HRESULT hr;

    desc.Type = type;
    desc.NumDescriptors = 1;
    hr = device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));
    ok(hr == S_OK, "CreateDescriptorHeap(%u): %#lx\n", type, hr);
    return heap;
}

static BOOL CreateEnv(struct view_env *env)
{
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_UPLOAD };
    D3D12_RESOURCE_DESC desc = {};
    HRESULT hr;

    memset(env, 0, sizeof(*env));
    if (!(env->device = d3d12_test_create_device())) return FALSE;
    env->views = CreateHeap(env->device, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    env->samplers = CreateHeap(env->device, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = UPLOAD_SIZE;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = env->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
            NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&env->upload));
    ok(hr == S_OK, "CreateCommittedResource: %#lx\n", hr);
    if (env->views && env->samplers && env->upload) return TRUE;
    DestroyEnv(env);
    return FALSE;
}

static void TestConstantBufferViews(void)
{
    static const struct
    {
        const char *name;
        BOOL null_desc;
        UINT64 offset;
        UINT size;
        BOOL valid;
    }
    tests[] =
    {
        { "null description", TRUE, 0, 0, TRUE },
        { "smallest", FALSE, 0, 256, TRUE },
        { "largest", FALSE, 0x400, 0x10000, TRUE },
        { "empty", FALSE, 0x100, 0, TRUE },
        { "misplaced", FALSE, 0x40, 256, FALSE },
        { "odd size", FALSE, 0, 0x1f0, FALSE },
        { "oversized", FALSE, 0, 0x10100, FALSE },
    };
    D3D12_CONSTANT_BUFFER_VIEW_DESC desc;
    struct view_env env = {};
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        if (!env.device && !CreateEnv(&env)) return;
        desc.BufferLocation = env.upload->GetGPUVirtualAddress() + tests[i].offset;
        desc.SizeInBytes = tests[i].size;
        env.device->CreateConstantBufferView(tests[i].null_desc ? NULL : &desc,
                env.views->GetCPUDescriptorHandleForHeapStart());
        hr = env.device->GetDeviceRemovedReason();
        ok(hr == (tests[i].valid ? S_OK : DXGI_ERROR_INVALID_CALL), "constant buffer view %s: removed reason %#lx\n",
                tests[i].name, hr);
        if (FAILED(env.device->GetDeviceRemovedReason())) DestroyEnv(&env);
    }
    DestroyEnv(&env);
}

static BOOL AnisotropicPointMipSupported(void)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS19 options = {};
    ID3D12Device *device;
    BOOL supported;

    if (!(device = d3d12_test_create_device())) return FALSE;
    supported = SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS19, &options, sizeof(options)))
            && options.AnisoFilterWithPointMipSupported;
    device->Release();
    return supported;
}

static void TestSamplers(void)
{
    static const struct
    {
        const char *name;
        UINT filter;
        UINT address[3];
        FLOAT bias;
        UINT anisotropy;
        UINT func;
        FLOAT min_lod;
        FLOAT max_lod;
        BOOL valid;
    }
    tests[] =
    {
        { "point", 0x00, { 1, 1, 1 }, 0.0f, 1, 1, 0.0f, 1000.0f, TRUE },
        { "linear", 0x15, { 3, 3, 3 }, 0.0f, 0, 0, 0.0f, 1000.0f, TRUE },
        { "comparison anisotropic", 0xd5, { 1, 2, 4 }, 0.0f, 8, 2, 0.0f, 1000.0f, TRUE },
        { "maximum point", 0x180, { 5, 5, 5 }, 0.0f, 1, 8, 0.0f, 1000.0f, TRUE },
        { "anisotropic without anisotropy", 0x55, { 1, 1, 1 }, 0.0f, 0, 1, 0.0f, 1000.0f, TRUE },
        { "lowest bias", 0x00, { 1, 1, 1 }, -16.0f, 1, 1, 0.0f, 1000.0f, TRUE },
        { "highest bias", 0x00, { 1, 1, 1 }, 15.99f, 1, 1, 0.0f, 1000.0f, TRUE },
        { "highest anisotropy", 0x00, { 1, 1, 1 }, 0.0f, 16, 1, 0.0f, 1000.0f, TRUE },
        { "plain filter, unknown function", 0x15, { 1, 1, 1 }, 0.0f, 1, 12, 0.0f, 1000.0f, TRUE },
        { "lod range reversed", 0x00, { 1, 1, 1 }, 0.0f, 1, 1, 5.0f, 1.0f, TRUE },
        { "filter bit 1", 0x02, { 1, 1, 1 }, 0.0f, 1, 1, 0.0f, 1000.0f, FALSE },
        { "filter bit 5", 0x20, { 1, 1, 1 }, 0.0f, 1, 1, 0.0f, 1000.0f, FALSE },
        { "filter bit 10", 0x400, { 1, 1, 1 }, 0.0f, 1, 1, 0.0f, 1000.0f, FALSE },
        { "anisotropic point", 0x41, { 1, 1, 1 }, 0.0f, 1, 1, 0.0f, 1000.0f, FALSE },
        { "anisotropic point mag", 0x51, { 1, 1, 1 }, 0.0f, 1, 1, 0.0f, 1000.0f, FALSE },
        { "address u zero", 0x00, { 0, 1, 1 }, 0.0f, 1, 1, 0.0f, 1000.0f, FALSE },
        { "address w seven", 0x00, { 1, 1, 7 }, 0.0f, 1, 1, 0.0f, 1000.0f, FALSE },
        { "bias too low", 0x00, { 1, 1, 1 }, -17.0f, 1, 1, 0.0f, 1000.0f, FALSE },
        { "bias too high", 0x00, { 1, 1, 1 }, 16.5f, 1, 1, 0.0f, 1000.0f, FALSE },
        { "anisotropy too high", 0x00, { 1, 1, 1 }, 0.0f, 32, 1, 0.0f, 1000.0f, FALSE },
        { "comparison, unknown function", 0x80, { 1, 1, 1 }, 0.0f, 1, 12, 0.0f, 1000.0f, FALSE },
        { "comparison, no function", 0x95, { 1, 1, 1 }, 0.0f, 1, 0, 0.0f, 1000.0f, FALSE },
    };
    D3D12_SAMPLER_DESC desc = {};
    struct view_env env = {};
    BOOL point_mip;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        if (!env.device && !CreateEnv(&env)) return;
        desc.Filter = static_cast<D3D12_FILTER>(tests[i].filter);
        desc.AddressU = static_cast<D3D12_TEXTURE_ADDRESS_MODE>(tests[i].address[0]);
        desc.AddressV = static_cast<D3D12_TEXTURE_ADDRESS_MODE>(tests[i].address[1]);
        desc.AddressW = static_cast<D3D12_TEXTURE_ADDRESS_MODE>(tests[i].address[2]);
        desc.MipLODBias = tests[i].bias;
        desc.MaxAnisotropy = tests[i].anisotropy;
        desc.ComparisonFunc = static_cast<D3D12_COMPARISON_FUNC>(tests[i].func);
        desc.MinLOD = tests[i].min_lod;
        desc.MaxLOD = tests[i].max_lod;
        env.device->CreateSampler(&desc, env.samplers->GetCPUDescriptorHandleForHeapStart());
        hr = env.device->GetDeviceRemovedReason();
        ok(hr == (tests[i].valid ? S_OK : DXGI_ERROR_INVALID_CALL), "sampler %s: removed reason %#lx\n",
                tests[i].name, hr);
        if (FAILED(env.device->GetDeviceRemovedReason())) DestroyEnv(&env);
    }
    DestroyEnv(&env);

    point_mip = AnisotropicPointMipSupported();
    if (!CreateEnv(&env)) return;
    desc.Filter = D3D12_FILTER_MIN_MAG_ANISOTROPIC_MIP_POINT;
    desc.AddressU = desc.AddressV = desc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    desc.MipLODBias = 0.0f;
    desc.MaxAnisotropy = 4;
    desc.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    desc.MinLOD = 0.0f;
    desc.MaxLOD = 1000.0f;
    env.device->CreateSampler(&desc, env.samplers->GetCPUDescriptorHandleForHeapStart());
    hr = env.device->GetDeviceRemovedReason();
    ok(hr == (point_mip ? S_OK : DXGI_ERROR_INVALID_CALL), "anisotropic filter with point mip (supported %d): %#lx\n",
            point_mip, hr);
    DestroyEnv(&env);
}

enum test_resource
{
    RES_NONE,
    RES_BUFFER,
    RES_RGBA_TYPELESS,
    RES_RGBA_UNORM,
    RES_RGBA_SNORM,
    RES_HALF_ARRAY,
    RES_VOLUME,
    RES_LINE,
    RES_D24_TYPELESS,
    RES_D24,
    RES_D32S8,
    RES_D32,
    RES_R32_UINT,
    RES_D32_DENIED,
    RES_BUFFER_UAV,
    RES_RGBA_TYPELESS_UAV,
    RES_RGBA_UNORM_RT,
    RES_HALF_ARRAY_RT,
    RES_VOLUME_UAV,
    RES_VOLUME_RT,
    RES_LINE_RT,
    RES_D32_ARRAY,
    RES_D24_CUBE,
    RES_D24_LINE,
};

static ID3D12Resource *CreateTestResource(ID3D12Device *device, enum test_resource kind)
{
    static const struct
    {
        D3D12_RESOURCE_DIMENSION dimension;
        UINT64 width;
        UINT height;
        UINT16 depth_or_array;
        UINT16 mips;
        DXGI_FORMAT format;
        UINT flags;
    }
    kinds[] =
    {
        { D3D12_RESOURCE_DIMENSION_UNKNOWN },
        { D3D12_RESOURCE_DIMENSION_BUFFER, 4096, 1, 1, 1, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 32, 32, 1, 0, DXGI_FORMAT_R8G8B8A8_TYPELESS, D3D12_RESOURCE_FLAG_NONE },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_NONE },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_SNORM, D3D12_RESOURCE_FLAG_NONE },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 8, 8, 12, 2, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_NONE },
        { D3D12_RESOURCE_DIMENSION_TEXTURE3D, 8, 8, 4, 2, DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_FLAG_NONE },
        { D3D12_RESOURCE_DIMENSION_TEXTURE1D, 32, 1, 3, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_NONE },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 1, 1, DXGI_FORMAT_R24G8_TYPELESS,
          D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 1, 1, DXGI_FORMAT_D24_UNORM_S8_UINT,
          D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 1, 1, DXGI_FORMAT_D32_FLOAT_S8X24_UINT,
          D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 1, 1, DXGI_FORMAT_D32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 1, 1, DXGI_FORMAT_R32_UINT, D3D12_RESOURCE_FLAG_NONE },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 1, 1, DXGI_FORMAT_D32_FLOAT,
          static_cast<UINT>(D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE },
        { D3D12_RESOURCE_DIMENSION_BUFFER, 8192, 1, 1, 1, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 32, 32, 1, 0, DXGI_FORMAT_R8G8B8A8_TYPELESS,
          static_cast<UINT>(D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM,
          static_cast<UINT>(D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 8, 8, 12, 2, DXGI_FORMAT_R16G16B16A16_FLOAT,
          D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET },
        { D3D12_RESOURCE_DIMENSION_TEXTURE3D, 8, 8, 4, 2, DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS },
        { D3D12_RESOURCE_DIMENSION_TEXTURE3D, 8, 8, 4, 2, DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET },
        { D3D12_RESOURCE_DIMENSION_TEXTURE1D, 32, 1, 3, 1, DXGI_FORMAT_R8G8B8A8_UNORM,
          D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 3, 1, DXGI_FORMAT_D32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL },
        { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 16, 16, 6, 1, DXGI_FORMAT_D24_UNORM_S8_UINT,
          D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL },
        { D3D12_RESOURCE_DIMENSION_TEXTURE1D, 32, 1, 3, 1, DXGI_FORMAT_D24_UNORM_S8_UINT,
          D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL },
    };
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *resource = NULL;
    HRESULT hr;

    if (kind == RES_NONE) return NULL;
    desc.Dimension = kinds[kind].dimension;
    desc.Width = kinds[kind].width;
    desc.Height = kinds[kind].height;
    desc.DepthOrArraySize = kinds[kind].depth_or_array;
    desc.MipLevels = kinds[kind].mips;
    desc.Format = kinds[kind].format;
    desc.SampleDesc.Count = 1;
    desc.Layout = desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER ? D3D12_TEXTURE_LAYOUT_ROW_MAJOR
            : D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc.Flags = static_cast<D3D12_RESOURCE_FLAGS>(kinds[kind].flags);
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
    ok(hr == S_OK, "CreateCommittedResource(%u): %#lx\n", kind, hr);
    return resource;
}

#define ALL ~0u
#define MAP(a, b, c, d) D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(a, b, c, d)

static void FillShaderResourceView(D3D12_SHADER_RESOURCE_VIEW_DESC *desc, UINT64 first, UINT a, UINT b, UINT c)
{
    switch (desc->ViewDimension)
    {
        case D3D12_SRV_DIMENSION_BUFFER:
            desc->Buffer.FirstElement = first;
            desc->Buffer.NumElements = a;
            desc->Buffer.StructureByteStride = b;
            desc->Buffer.Flags = static_cast<D3D12_BUFFER_SRV_FLAGS>(c);
            break;
        case D3D12_SRV_DIMENSION_TEXTURE1D:
            desc->Texture1D.MostDetailedMip = a;
            desc->Texture1D.MipLevels = b;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE1DARRAY:
            desc->Texture1DArray.MostDetailedMip = a;
            desc->Texture1DArray.MipLevels = b;
            desc->Texture1DArray.FirstArraySlice = static_cast<UINT>(first);
            desc->Texture1DArray.ArraySize = c;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE2D:
            desc->Texture2D.MostDetailedMip = a;
            desc->Texture2D.MipLevels = b;
            desc->Texture2D.PlaneSlice = c;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE2DARRAY:
            desc->Texture2DArray.MostDetailedMip = a;
            desc->Texture2DArray.MipLevels = b;
            desc->Texture2DArray.FirstArraySlice = static_cast<UINT>(first);
            desc->Texture2DArray.ArraySize = c;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY:
            desc->Texture2DMSArray.FirstArraySlice = static_cast<UINT>(first);
            desc->Texture2DMSArray.ArraySize = c;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE3D:
            desc->Texture3D.MostDetailedMip = a;
            desc->Texture3D.MipLevels = b;
            break;
        case D3D12_SRV_DIMENSION_TEXTURECUBE:
            desc->TextureCube.MostDetailedMip = a;
            desc->TextureCube.MipLevels = b;
            break;
        case D3D12_SRV_DIMENSION_TEXTURECUBEARRAY:
            desc->TextureCubeArray.MostDetailedMip = a;
            desc->TextureCubeArray.MipLevels = b;
            desc->TextureCubeArray.First2DArrayFace = static_cast<UINT>(first);
            desc->TextureCubeArray.NumCubes = c;
            break;
        default:
            break;
    }
}

static void TestShaderResourceViews(void)
{
    static const struct
    {
        const char *name;
        enum test_resource resource;
        BOOL null_desc;
        DXGI_FORMAT format;
        UINT dimension;
        UINT mapping;
        UINT64 first;
        UINT a, b, c;
        BOOL valid;
    }
    tests[] =
    {
        { "buffer", RES_BUFFER, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 1024, 0, 0, TRUE },
        { "buffer swizzled", RES_BUFFER, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_BUFFER,
          MAP(3, 2, 1, 0), 0, 1024, 0, 0, TRUE },
        { "buffer past end", RES_BUFFER, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_BUFFER, 0, 1, 1024, 0, 0,
          FALSE },
        { "buffer no elements", RES_BUFFER, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 0, 0, 0,
          FALSE },
        { "buffer typeless", RES_BUFFER, FALSE, DXGI_FORMAT_R32_TYPELESS, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 16, 0, 0,
          FALSE },
        { "buffer unknown", RES_BUFFER, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 16, 0, 0, FALSE },
        { "buffer compressed", RES_BUFFER, FALSE, DXGI_FORMAT_BC1_UNORM, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 16, 0, 0,
          FALSE },
        { "buffer flags", RES_BUFFER, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 16, 0, 2, FALSE },
        { "structured", RES_BUFFER, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 256, 16, 0, TRUE },
        { "structured past end", RES_BUFFER, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 257, 16, 0,
          FALSE },
        { "structured typed", RES_BUFFER, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 16, 16, 0,
          FALSE },
        { "structured raw", RES_BUFFER, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 16, 16,
          D3D12_BUFFER_SRV_FLAG_RAW, FALSE },
        { "structured swizzled", RES_BUFFER, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_BUFFER, MAP(1, 1, 1, 1),
          0, 16, 16, 0, FALSE },
        { "raw", RES_BUFFER, FALSE, DXGI_FORMAT_R32_TYPELESS, D3D12_SRV_DIMENSION_BUFFER, 0, 4, 1020, 0,
          D3D12_BUFFER_SRV_FLAG_RAW, TRUE },
        { "raw misaligned", RES_BUFFER, FALSE, DXGI_FORMAT_R32_TYPELESS, D3D12_SRV_DIMENSION_BUFFER, 0, 2, 16, 0,
          D3D12_BUFFER_SRV_FLAG_RAW, FALSE },
        { "raw typed", RES_BUFFER, FALSE, DXGI_FORMAT_R32_UINT, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 16, 0,
          D3D12_BUFFER_SRV_FLAG_RAW, FALSE },
        { "buffer without description", RES_BUFFER, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, FALSE },
        { "buffer as texture", RES_BUFFER, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0,
          FALSE },
        { "texture as buffer", RES_RGBA_UNORM, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 16,
          0, 0, FALSE },
        { "typeless", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL,
          0, TRUE },
        { "typeless srgb", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D12_SRV_DIMENSION_TEXTURE2D, 0,
          0, 0, ALL, 0, TRUE },
        { "typeless unknown", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0,
          ALL, 0, FALSE },
        { "typeless as typeless", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_TYPELESS,
          D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0, FALSE },
        { "typeless other family", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, 0,
          0, 0, ALL, 0, FALSE },
        { "typeless without description", RES_RGBA_TYPELESS, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, FALSE },
        { "last mip", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 5, ALL,
          0, TRUE },
        { "mip past end", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 6,
          ALL, 0, FALSE },
        { "all mips", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, 6,
          0, TRUE },
        { "too many mips", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0,
          7, 0, FALSE },
        { "no mips", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, 0,
          FALSE },
        { "mip window past end", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0,
          0, 2, 5, 0, FALSE },
        { "second plane", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0,
          ALL, 1, FALSE },
        { "mapping without marker", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM,
          D3D12_SRV_DIMENSION_TEXTURE2D, 0x688, 0, 0, ALL, 0, FALSE },
        { "mapping component seven", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM,
          D3D12_SRV_DIMENSION_TEXTURE2D, MAP(7, 1, 2, 3), 0, 0, ALL, 0, FALSE },
        { "mapping high bit", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D,
          MAP(0, 1, 2, 3) | 0x4000, 0, 0, ALL, 0, FALSE },
        { "mapping constants", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D,
          MAP(5, 4, 0, 1), 0, 0, ALL, 0, TRUE },
        { "volume dimension", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE3D, 0, 0,
          0, ALL, 0, FALSE },
        { "line dimension", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE1D, 0, 0,
          0, ALL, 0, FALSE },
        { "multisample dimension", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM,
          D3D12_SRV_DIMENSION_TEXTURE2DMS, 0, 0, 0, 0, 0, TRUE },
        { "unknown dimension", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_UNKNOWN, 0, 0,
          0, 0, 0, FALSE },
        { "dimension twelve", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, 12, 0, 0, 0, 0, 0, FALSE },
        { "single slice array", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM,
          D3D12_SRV_DIMENSION_TEXTURE2DARRAY, 0, 0, 0, ALL, 1, TRUE },
        { "slice past end", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2DARRAY,
          0, 1, 0, ALL, 1, FALSE },
        { "empty array", RES_RGBA_TYPELESS, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2DARRAY, 0, 0,
          0, ALL, 0, FALSE },
        { "unknown format", RES_RGBA_TYPELESS, FALSE, static_cast<DXGI_FORMAT>(120), D3D12_SRV_DIMENSION_TEXTURE2D, 0,
          0, 0, ALL, 0, FALSE },
        { "typed", RES_RGBA_UNORM, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0,
          TRUE },
        { "typed without description", RES_RGBA_UNORM, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, TRUE },
        { "typed unknown", RES_RGBA_UNORM, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0,
          TRUE },
        { "typed as uint", RES_RGBA_UNORM, FALSE, DXGI_FORMAT_R8G8B8A8_UINT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL,
          0, TRUE },
        { "typed as srgb", RES_RGBA_UNORM, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0,
          0, ALL, 0, TRUE },
        { "typed as typeless", RES_RGBA_UNORM, FALSE, DXGI_FORMAT_R8G8B8A8_TYPELESS, D3D12_SRV_DIMENSION_TEXTURE2D, 0,
          0, 0, ALL, 0, FALSE },
        { "typed other family", RES_RGBA_UNORM, FALSE, DXGI_FORMAT_B8G8R8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0,
          0, ALL, 0, FALSE },
        { "snorm as unorm", RES_RGBA_SNORM, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0,
          ALL, 0, TRUE },
        { "float as unorm", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_R16G16B16A16_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0,
          0, ALL, 0, FALSE },
        { "float as uint", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_R16G16B16A16_UINT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0,
          ALL, 0, FALSE },
        { "uint as float", RES_R32_UINT, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0,
          FALSE },
        { "cube", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURECUBE, 0, 0, 0, ALL, 0, TRUE },
        { "all cubes", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURECUBEARRAY, 0, 0, 0, ALL,
          ALL, TRUE },
        { "second cube", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURECUBEARRAY, 0, 6, 0, ALL,
          1, TRUE },
        { "cube past end", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURECUBEARRAY, 0, 7, 0,
          ALL, 1, FALSE },
        { "three cubes", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURECUBEARRAY, 0, 0, 0, ALL,
          3, FALSE },
        { "no cube left", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURECUBEARRAY, 0, 7, 0, ALL,
          ALL, FALSE },
        { "remaining slices", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURE2DARRAY, 0, 4, 0,
          ALL, ALL, TRUE },
        { "slices past end", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURE2DARRAY, 0, 4, 0,
          ALL, 9, FALSE },
        { "first slice past end", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURE2DARRAY, 0, 12,
          0, ALL, 1, FALSE },
        { "volume", RES_VOLUME, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE3D, 0, 0, 1, ALL, 0, TRUE },
        { "volume mips past end", RES_VOLUME, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE3D, 0, 0, 0, 3,
          0, FALSE },
        { "volume without description", RES_VOLUME, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, TRUE },
        { "line array", RES_LINE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE1DARRAY, 0, 1, 0, ALL,
          2, TRUE },
        { "line array past end", RES_LINE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE1DARRAY, 0, 1,
          0, ALL, 3, FALSE },
        { "line", RES_LINE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE1D, 0, 0, 0, ALL, 0, TRUE },
        { "line without description", RES_LINE, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, TRUE },
        { "depth plane", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, D3D12_SRV_DIMENSION_TEXTURE2D, 0,
          0, 0, ALL, 0, TRUE },
        { "stencil plane", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_X24_TYPELESS_G8_UINT, D3D12_SRV_DIMENSION_TEXTURE2D, 0,
          0, 0, ALL, 1, TRUE },
        { "stencil in depth plane", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_X24_TYPELESS_G8_UINT,
          D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0, FALSE },
        { "depth in stencil plane", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
          D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 1, FALSE },
        { "depth format", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0,
          0, ALL, 0, FALSE },
        { "depth other family", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0,
          ALL, 0, FALSE },
        { "depth without description", RES_D24_TYPELESS, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, FALSE },
        { "typed depth plane", RES_D24, FALSE, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0,
          ALL, 0, TRUE },
        { "typed stencil plane", RES_D24, FALSE, DXGI_FORMAT_X24_TYPELESS_G8_UINT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0,
          0, ALL, 1, TRUE },
        { "wide depth plane", RES_D32S8, FALSE, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, D3D12_SRV_DIMENSION_TEXTURE2D, 0,
          0, 0, ALL, 0, TRUE },
        { "wide stencil plane", RES_D32S8, FALSE, DXGI_FORMAT_X32_TYPELESS_G8X24_UINT, D3D12_SRV_DIMENSION_TEXTURE2D, 0,
          0, 0, ALL, 1, TRUE },
        { "multisampled depth", RES_D24, FALSE, DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
          D3D12_SRV_DIMENSION_TEXTURE2DMS, 0, 0, 0, 0, 0, TRUE },
        { "multisampled stencil", RES_D24, FALSE, DXGI_FORMAT_X24_TYPELESS_G8_UINT,
          D3D12_SRV_DIMENSION_TEXTURE2DMS, 0, 0, 0, 0, 0, TRUE },
        { "multisampled array depth", RES_D24_CUBE, FALSE, DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
          D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY, 0, 0, 0, 0, 6, TRUE },
        { "multisampled array stencil", RES_D24_CUBE, FALSE, DXGI_FORMAT_X24_TYPELESS_G8_UINT,
          D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY, 0, 0, 0, 0, 6, TRUE },
        { "cube depth", RES_D24_CUBE, FALSE, DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
          D3D12_SRV_DIMENSION_TEXTURECUBE, 0, 0, 0, ALL, 0, TRUE },
        { "cube stencil", RES_D24_CUBE, FALSE, DXGI_FORMAT_X24_TYPELESS_G8_UINT,
          D3D12_SRV_DIMENSION_TEXTURECUBE, 0, 0, 0, ALL, 0, TRUE },
        { "cube array depth", RES_D24_CUBE, FALSE, DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
          D3D12_SRV_DIMENSION_TEXTURECUBEARRAY, 0, 0, 0, ALL, 1, TRUE },
        { "cube array stencil", RES_D24_CUBE, FALSE, DXGI_FORMAT_X24_TYPELESS_G8_UINT,
          D3D12_SRV_DIMENSION_TEXTURECUBEARRAY, 0, 0, 0, ALL, 1, TRUE },
        { "line depth", RES_D24_LINE, FALSE, DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
          D3D12_SRV_DIMENSION_TEXTURE1D, 0, 0, 0, ALL, 0, TRUE },
        { "line stencil", RES_D24_LINE, FALSE, DXGI_FORMAT_X24_TYPELESS_G8_UINT,
          D3D12_SRV_DIMENSION_TEXTURE1D, 0, 0, 0, ALL, 0, TRUE },
        { "line array depth", RES_D24_LINE, FALSE, DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
          D3D12_SRV_DIMENSION_TEXTURE1DARRAY, 0, 0, 0, ALL, 3, TRUE },
        { "line array stencil", RES_D24_LINE, FALSE, DXGI_FORMAT_X24_TYPELESS_G8_UINT,
          D3D12_SRV_DIMENSION_TEXTURE1DARRAY, 0, 0, 0, ALL, 3, TRUE },
        { "wide multisampled stencil", RES_D32S8, FALSE, DXGI_FORMAT_X32_TYPELESS_G8X24_UINT, D3D12_SRV_DIMENSION_TEXTURE2DMS,
          0, 0, 0, 0, 0, TRUE },
        { "multisampled depth format", RES_D24, FALSE, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D12_SRV_DIMENSION_TEXTURE2DMS,
          0, 0, 0, 0, 0, FALSE },
        { "depth as float", RES_D32, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0, TRUE },
        { "depth as uint", RES_D32, FALSE, DXGI_FORMAT_R32_UINT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0, FALSE },
        { "depth as depth", RES_D32, FALSE, DXGI_FORMAT_D32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0, FALSE },
        { "depth resource without description", RES_D32, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, FALSE },
        { "denied", RES_D32_DENIED, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0, FALSE },
        { "null texture", RES_NONE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0,
          TRUE },
        { "null buffer", RES_NONE, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_BUFFER, 0, 0, 16, 0, 0, TRUE },
        { "null typeless", RES_NONE, FALSE, DXGI_FORMAT_R8G8B8A8_TYPELESS, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL,
          0, FALSE },
        { "null unknown", RES_NONE, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_SRV_DIMENSION_TEXTURE2D, 0, 0, 0, ALL, 0, FALSE },
        { "null without description", RES_NONE, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, FALSE },
    };
    D3D12_SHADER_RESOURCE_VIEW_DESC desc;
    ID3D12Resource *resource;
    struct view_env env = {};
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        if (!env.device && !CreateEnv(&env)) return;
        resource = CreateTestResource(env.device, tests[i].resource);
        memset(&desc, 0, sizeof(desc));
        desc.Format = tests[i].format;
        desc.ViewDimension = static_cast<D3D12_SRV_DIMENSION>(tests[i].dimension);
        desc.Shader4ComponentMapping = tests[i].mapping ? tests[i].mapping : D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        FillShaderResourceView(&desc, tests[i].first, tests[i].a, tests[i].b, tests[i].c);
        env.device->CreateShaderResourceView(resource, tests[i].null_desc ? NULL : &desc,
                env.views->GetCPUDescriptorHandleForHeapStart());
        hr = env.device->GetDeviceRemovedReason();
        ok(hr == (tests[i].valid ? S_OK : DXGI_ERROR_INVALID_CALL), "shader resource view %s: removed reason %#lx\n",
                tests[i].name, hr);
        if (resource) resource->Release();
        if (FAILED(env.device->GetDeviceRemovedReason())) DestroyEnv(&env);
    }
    DestroyEnv(&env);
}

static void TestUnorderedAccessViews(void)
{
    static const struct
    {
        const char *name;
        enum test_resource resource;
        BOOL null_desc;
        BOOL counter;
        DXGI_FORMAT format;
        UINT dimension;
        UINT64 first;
        UINT a, b, c;
        UINT counter_offset;
        BOOL valid;
    }
    tests[] =
    {
        { "structured", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_BUFFER, 0, 512, 16, 0, 0,
          TRUE },
        { "structured past end", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_BUFFER, 0, 513,
          16, 0, 0, FALSE },
        { "counter", RES_BUFFER_UAV, FALSE, TRUE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_BUFFER, 0, 256, 16, 0, 0,
          TRUE },
        { "counter in second page", RES_BUFFER_UAV, FALSE, TRUE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_BUFFER, 0, 256,
          16, 0, 4096, TRUE },
        { "counter misaligned", RES_BUFFER_UAV, FALSE, TRUE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_BUFFER, 0, 256,
          16, 0, 2048, FALSE },
        { "counter past end", RES_BUFFER_UAV, FALSE, TRUE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_BUFFER, 0, 256, 16,
          0, 8192, FALSE },
        { "counter on typed view", RES_BUFFER_UAV, FALSE, TRUE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_BUFFER, 0, 16,
          0, 0, 0, FALSE },
        { "counter on raw view", RES_BUFFER_UAV, FALSE, TRUE, DXGI_FORMAT_R32_TYPELESS, D3D12_UAV_DIMENSION_BUFFER, 0,
          16, 0, D3D12_BUFFER_UAV_FLAG_RAW, 0, FALSE },
        { "counter offset without counter", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_UNKNOWN,
          D3D12_UAV_DIMENSION_BUFFER, 0, 16, 16, 0, 4096, FALSE },
        { "structured typed", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_BUFFER, 0, 16, 16,
          0, 0, FALSE },
        { "structured raw", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_BUFFER, 0, 16, 16,
          D3D12_BUFFER_UAV_FLAG_RAW, 0, FALSE },
        { "raw", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R32_TYPELESS, D3D12_UAV_DIMENSION_BUFFER, 4, 16, 0,
          D3D12_BUFFER_UAV_FLAG_RAW, 0, TRUE },
        { "raw misaligned", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R32_TYPELESS, D3D12_UAV_DIMENSION_BUFFER, 2, 16, 0,
          D3D12_BUFFER_UAV_FLAG_RAW, 0, FALSE },
        { "raw typed", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_BUFFER, 0, 16, 0,
          D3D12_BUFFER_UAV_FLAG_RAW, 0, FALSE },
        { "buffer flags", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_BUFFER, 0, 16, 0, 2, 0,
          FALSE },
        { "typed buffer", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_BUFFER, 0, 2048, 0, 0,
          0, TRUE },
        { "typed buffer past end", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_BUFFER, 1,
          2048, 0, 0, 0, FALSE },
        { "rgba buffer", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_UAV_DIMENSION_BUFFER, 0, 16, 0,
          0, 0, TRUE },
        { "srgb buffer", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D12_UAV_DIMENSION_BUFFER, 0,
          16, 0, 0, 0, FALSE },
        { "typeless buffer", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R32_TYPELESS, D3D12_UAV_DIMENSION_BUFFER, 0, 16,
          0, 0, 0, FALSE },
        { "unknown buffer", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_BUFFER, 0, 16, 0, 0,
          0, FALSE },
        { "buffer no elements", RES_BUFFER_UAV, FALSE, FALSE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_BUFFER, 0, 0, 0,
          0, 0, FALSE },
        { "buffer without description", RES_BUFFER_UAV, TRUE, FALSE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, FALSE },
        { "buffer without access", RES_BUFFER, FALSE, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_BUFFER, 0, 16, 16,
          0, 0, FALSE },
        { "last mip", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_UAV_DIMENSION_TEXTURE2D, 0,
          5, 0, 0, 0, TRUE },
        { "mip past end", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_UAV_DIMENSION_TEXTURE2D,
          0, 6, 0, 0, 0, FALSE },
        { "typeless as uint32", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_TEXTURE2D,
          0, 0, 0, 0, 0, TRUE },
        { "typeless as float32", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R32_FLOAT,
          D3D12_UAV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, 0, TRUE },
        { "srgb", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D12_UAV_DIMENSION_TEXTURE2D, 0,
          0, 0, 0, 0, FALSE },
        { "typeless unknown", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_TEXTURE2D, 0,
          0, 0, 0, 0, FALSE },
        { "second plane", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_UAV_DIMENSION_TEXTURE2D,
          0, 0, 0, 1, 0, FALSE },
        { "volume dimension", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM,
          D3D12_UAV_DIMENSION_TEXTURE3D, 0, 0, 0, ALL, 0, FALSE },
        { "unknown dimension", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM,
          D3D12_UAV_DIMENSION_UNKNOWN, 0, 0, 0, 0, 0, FALSE },
        { "dimension nine", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, 9, 0, 0, 0, 0, 0, FALSE },
        { "single slice array", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM,
          D3D12_UAV_DIMENSION_TEXTURE2DARRAY, 0, 0, 0, 1, 0, TRUE },
        { "slice past end", RES_RGBA_TYPELESS_UAV, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM,
          D3D12_UAV_DIMENSION_TEXTURE2DARRAY, 1, 0, 0, 1, 0, FALSE },
        { "typeless without description", RES_RGBA_TYPELESS_UAV, TRUE, FALSE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0,
          FALSE },
        { "typed without description", RES_RGBA_UNORM_RT, TRUE, FALSE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, TRUE },
        { "typed as uint32", RES_RGBA_UNORM_RT, FALSE, FALSE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_TEXTURE2D, 0, 0,
          0, 0, 0, TRUE },
        { "typed as uint", RES_RGBA_UNORM_RT, FALSE, FALSE, DXGI_FORMAT_R8G8B8A8_UINT, D3D12_UAV_DIMENSION_TEXTURE2D, 0,
          0, 0, 0, 0, TRUE },
        { "typed other family", RES_RGBA_UNORM_RT, FALSE, FALSE, DXGI_FORMAT_B8G8R8A8_UNORM,
          D3D12_UAV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, 0, FALSE },
        { "without access", RES_HALF_ARRAY, FALSE, FALSE, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_UAV_DIMENSION_TEXTURE2D,
          0, 0, 0, 0, 0, FALSE },
        { "volume slices", RES_VOLUME_UAV, FALSE, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_UAV_DIMENSION_TEXTURE3D, 1, 1, 0,
          ALL, 0, TRUE },
        { "volume slices past end", RES_VOLUME_UAV, FALSE, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_UAV_DIMENSION_TEXTURE3D,
          1, 1, 0, 2, 0, FALSE },
        { "volume first slice past end", RES_VOLUME_UAV, FALSE, FALSE, DXGI_FORMAT_R32_FLOAT,
          D3D12_UAV_DIMENSION_TEXTURE3D, 2, 1, 0, ALL, 0, FALSE },
        { "float volume as uint", RES_VOLUME_UAV, FALSE, FALSE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_TEXTURE3D, 0,
          0, 0, ALL, 0, FALSE },
        { "volume without description", RES_VOLUME_UAV, TRUE, FALSE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, TRUE },
        { "null texture", RES_NONE, FALSE, FALSE, DXGI_FORMAT_R32_UINT, D3D12_UAV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, 0,
          TRUE },
        { "null typeless", RES_NONE, FALSE, FALSE, DXGI_FORMAT_R32_TYPELESS, D3D12_UAV_DIMENSION_TEXTURE2D, 0, 0, 0, 0,
          0, FALSE },
        { "null unknown", RES_NONE, FALSE, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_UAV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, 0,
          FALSE },
        { "null without description", RES_NONE, TRUE, FALSE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, 0, FALSE },
    };
    D3D12_UNORDERED_ACCESS_VIEW_DESC desc;
    ID3D12Resource *resource;
    struct view_env env = {};
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        if (!env.device && !CreateEnv(&env)) return;
        resource = CreateTestResource(env.device, tests[i].resource);
        memset(&desc, 0, sizeof(desc));
        desc.Format = tests[i].format;
        desc.ViewDimension = static_cast<D3D12_UAV_DIMENSION>(tests[i].dimension);
        switch (desc.ViewDimension)
        {
            case D3D12_UAV_DIMENSION_BUFFER:
                desc.Buffer.FirstElement = tests[i].first;
                desc.Buffer.NumElements = tests[i].a;
                desc.Buffer.StructureByteStride = tests[i].b;
                desc.Buffer.CounterOffsetInBytes = tests[i].counter_offset;
                desc.Buffer.Flags = static_cast<D3D12_BUFFER_UAV_FLAGS>(tests[i].c);
                break;
            case D3D12_UAV_DIMENSION_TEXTURE2D:
                desc.Texture2D.MipSlice = tests[i].a;
                desc.Texture2D.PlaneSlice = tests[i].c;
                break;
            case D3D12_UAV_DIMENSION_TEXTURE2DARRAY:
                desc.Texture2DArray.MipSlice = tests[i].a;
                desc.Texture2DArray.FirstArraySlice = static_cast<UINT>(tests[i].first);
                desc.Texture2DArray.ArraySize = tests[i].c;
                break;
            case D3D12_UAV_DIMENSION_TEXTURE3D:
                desc.Texture3D.MipSlice = tests[i].a;
                desc.Texture3D.FirstWSlice = static_cast<UINT>(tests[i].first);
                desc.Texture3D.WSize = tests[i].c;
                break;
            default:
                break;
        }
        env.device->CreateUnorderedAccessView(resource, tests[i].counter ? resource : NULL,
                tests[i].null_desc ? NULL : &desc, env.views->GetCPUDescriptorHandleForHeapStart());
        hr = env.device->GetDeviceRemovedReason();
        ok(hr == (tests[i].valid ? S_OK : DXGI_ERROR_INVALID_CALL), "unordered access view %s: removed reason %#lx\n",
                tests[i].name, hr);
        if (resource) resource->Release();
        if (FAILED(env.device->GetDeviceRemovedReason())) DestroyEnv(&env);
    }
    DestroyEnv(&env);
}

static void TestRenderTargetViews(void)
{
    static const struct
    {
        const char *name;
        enum test_resource resource;
        BOOL null_desc;
        DXGI_FORMAT format;
        UINT dimension;
        UINT first;
        UINT mip, count, plane;
        BOOL valid;
    }
    tests[] =
    {
        { "typed", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, TRUE },
        { "typed as srgb", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 0,
          0, 0, TRUE },
        { "typed as uint", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UINT, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 0, 0, 0,
          TRUE },
        { "typed as typeless", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_R8G8B8A8_TYPELESS, D3D12_RTV_DIMENSION_TEXTURE2D, 0,
          0, 0, 0, FALSE },
        { "compressed", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_BC1_UNORM, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 0, 0, 0,
          FALSE },
        { "typed other family", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_B8G8R8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 0,
          0, 0, FALSE },
        { "typed without description", RES_RGBA_UNORM_RT, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, TRUE },
        { "volume dimension", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE3D, 0, 0,
          ALL, 0, FALSE },
        { "second plane", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 0, 0, 1,
          FALSE },
        { "mip past end", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 1, 0, 0,
          FALSE },
        { "unknown dimension", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_UNKNOWN, 0, 0, 0,
          0, FALSE },
        { "dimension nine", RES_RGBA_UNORM_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, 9, 0, 0, 0, 0, FALSE },
        { "last mip", RES_RGBA_TYPELESS_UAV, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 5, 0, 0,
          TRUE },
        { "typeless mip past end", RES_RGBA_TYPELESS_UAV, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM,
          D3D12_RTV_DIMENSION_TEXTURE2D, 0, 6, 0, 0, FALSE },
        { "typeless unknown", RES_RGBA_TYPELESS_UAV, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 0, 0,
          0, FALSE },
        { "typeless without description", RES_RGBA_TYPELESS_UAV, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, FALSE },
        { "remaining slices", RES_HALF_ARRAY_RT, FALSE, DXGI_FORMAT_R16G16B16A16_FLOAT,
          D3D12_RTV_DIMENSION_TEXTURE2DARRAY, 3, 1, ALL, 0, TRUE },
        { "slices past end", RES_HALF_ARRAY_RT, FALSE, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RTV_DIMENSION_TEXTURE2DARRAY,
          3, 0, 10, 0, FALSE },
        { "empty array", RES_HALF_ARRAY_RT, FALSE, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RTV_DIMENSION_TEXTURE2DARRAY, 0,
          0, 0, 0, FALSE },
        { "float as uint", RES_HALF_ARRAY_RT, FALSE, DXGI_FORMAT_R16G16B16A16_UINT, D3D12_RTV_DIMENSION_TEXTURE2DARRAY, 0,
          0, 1, 0, FALSE },
        { "array without description", RES_HALF_ARRAY_RT, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, TRUE },
        { "without target flag", RES_HALF_ARRAY, FALSE, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RTV_DIMENSION_TEXTURE2D, 0,
          0, 0, 0, FALSE },
        { "line array", RES_LINE_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE1DARRAY, 1, 0, 2, 0,
          TRUE },
        { "line array past end", RES_LINE_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE1DARRAY, 1, 0,
          3, 0, FALSE },
        { "line", RES_LINE_RT, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE1D, 0, 0, 0, 0, TRUE },
        { "volume", RES_VOLUME_RT, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_RTV_DIMENSION_TEXTURE3D, 0, 0, ALL, 0, TRUE },
        { "volume second mip", RES_VOLUME_RT, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_RTV_DIMENSION_TEXTURE3D, 1, 1, 1, 0,
          TRUE },
        { "volume slices past end", RES_VOLUME_RT, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_RTV_DIMENSION_TEXTURE3D, 1, 1, 2, 0,
          FALSE },
        { "buffer", RES_BUFFER, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_RTV_DIMENSION_BUFFER, 0, 0, 16, 0, FALSE },
        { "depth resource", RES_D32, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, FALSE },
        { "null texture", RES_NONE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, TRUE },
        { "null typeless", RES_NONE, FALSE, DXGI_FORMAT_R8G8B8A8_TYPELESS, D3D12_RTV_DIMENSION_TEXTURE2D, 0, 0, 0, 0,
          FALSE },
        { "null without description", RES_NONE, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, FALSE },
    };
    D3D12_RENDER_TARGET_VIEW_DESC desc;
    ID3D12DescriptorHeap *heap;
    ID3D12Resource *resource;
    struct view_env env = {};
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        if (!env.device && !CreateEnv(&env)) return;
        resource = CreateTestResource(env.device, tests[i].resource);
        heap = CreateHeap(env.device, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        memset(&desc, 0, sizeof(desc));
        desc.Format = tests[i].format;
        desc.ViewDimension = static_cast<D3D12_RTV_DIMENSION>(tests[i].dimension);
        switch (desc.ViewDimension)
        {
            case D3D12_RTV_DIMENSION_BUFFER:
                desc.Buffer.FirstElement = tests[i].first;
                desc.Buffer.NumElements = tests[i].count;
                break;
            case D3D12_RTV_DIMENSION_TEXTURE1D:
                desc.Texture1D.MipSlice = tests[i].mip;
                break;
            case D3D12_RTV_DIMENSION_TEXTURE1DARRAY:
                desc.Texture1DArray.MipSlice = tests[i].mip;
                desc.Texture1DArray.FirstArraySlice = tests[i].first;
                desc.Texture1DArray.ArraySize = tests[i].count;
                break;
            case D3D12_RTV_DIMENSION_TEXTURE2D:
                desc.Texture2D.MipSlice = tests[i].mip;
                desc.Texture2D.PlaneSlice = tests[i].plane;
                break;
            case D3D12_RTV_DIMENSION_TEXTURE2DARRAY:
                desc.Texture2DArray.MipSlice = tests[i].mip;
                desc.Texture2DArray.FirstArraySlice = tests[i].first;
                desc.Texture2DArray.ArraySize = tests[i].count;
                desc.Texture2DArray.PlaneSlice = tests[i].plane;
                break;
            case D3D12_RTV_DIMENSION_TEXTURE3D:
                desc.Texture3D.MipSlice = tests[i].mip;
                desc.Texture3D.FirstWSlice = tests[i].first;
                desc.Texture3D.WSize = tests[i].count;
                break;
            default:
                break;
        }
        if (heap)
        {
            env.device->CreateRenderTargetView(resource, tests[i].null_desc ? NULL : &desc,
                    heap->GetCPUDescriptorHandleForHeapStart());
            hr = env.device->GetDeviceRemovedReason();
            ok(hr == (tests[i].valid ? S_OK : DXGI_ERROR_INVALID_CALL), "render target view %s: removed reason %#lx\n",
                    tests[i].name, hr);
            heap->Release();
        }
        if (resource) resource->Release();
        if (FAILED(env.device->GetDeviceRemovedReason())) DestroyEnv(&env);
    }
    DestroyEnv(&env);
}

static void TestDepthStencilViews(void)
{
    static const struct
    {
        const char *name;
        enum test_resource resource;
        BOOL null_desc;
        DXGI_FORMAT format;
        UINT dimension;
        UINT flags;
        UINT first;
        UINT mip, count;
        BOOL valid;
    }
    tests[] =
    {
        { "typeless", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D12_DSV_DIMENSION_TEXTURE2D, 0, 0, 0, 0,
          TRUE },
        { "read only", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D12_DSV_DIMENSION_TEXTURE2D,
          static_cast<UINT>(D3D12_DSV_FLAG_READ_ONLY_DEPTH) | D3D12_DSV_FLAG_READ_ONLY_STENCIL, 0, 0, 0, TRUE },
        { "unknown flag", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D12_DSV_DIMENSION_TEXTURE2D, 4, 0, 0,
          0, FALSE },
        { "typeless unknown", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_DSV_DIMENSION_TEXTURE2D, 0, 0, 0, 0,
          FALSE },
        { "depth plane format", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, D3D12_DSV_DIMENSION_TEXTURE2D,
          0, 0, 0, 0, FALSE },
        { "colour format", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_R32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2D, 0, 0, 0, 0,
          FALSE },
        { "mip past end", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D12_DSV_DIMENSION_TEXTURE2D, 0, 0, 1,
          0, FALSE },
        { "typeless without description", RES_D24_TYPELESS, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, FALSE },
        { "line dimension", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D12_DSV_DIMENSION_TEXTURE1D, 0, 0,
          0, 0, FALSE },
        { "unknown dimension", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D12_DSV_DIMENSION_UNKNOWN, 0, 0,
          0, 0, FALSE },
        { "dimension seven", RES_D24_TYPELESS, FALSE, DXGI_FORMAT_D24_UNORM_S8_UINT, 7, 0, 0, 0, 0, FALSE },
        { "typed unknown", RES_D32, FALSE, DXGI_FORMAT_UNKNOWN, D3D12_DSV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, TRUE },
        { "read only depth", RES_D32, FALSE, DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2D,
          D3D12_DSV_FLAG_READ_ONLY_DEPTH, 0, 0, 0, TRUE },
        { "read only stencil without stencil", RES_D32, FALSE, DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2D,
          D3D12_DSV_FLAG_READ_ONLY_STENCIL, 0, 0, 0, FALSE },
        { "multisample dimension", RES_D32, FALSE, DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2DMS, 0, 0, 0, 0,
          TRUE },
        { "typed without description", RES_D32, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, TRUE },
        { "typed other family", RES_D32, FALSE, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D12_DSV_DIMENSION_TEXTURE2D, 0, 0, 0, 0,
          FALSE },
        { "remaining slices", RES_D32_ARRAY, FALSE, DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2DARRAY, 0, 1, 0,
          ALL, TRUE },
        { "slices past end", RES_D32_ARRAY, FALSE, DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2DARRAY, 0, 1, 0, 3,
          FALSE },
        { "empty array", RES_D32_ARRAY, FALSE, DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2DARRAY, 0, 0, 0, 0,
          FALSE },
        { "denied read only", RES_D32_DENIED, FALSE, DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2D,
          D3D12_DSV_FLAG_READ_ONLY_DEPTH, 0, 0, 0, TRUE },
        { "denied without description", RES_D32_DENIED, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, TRUE },
        { "without depth flag", RES_RGBA_UNORM_RT, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, FALSE },
        { "volume resource", RES_VOLUME, FALSE, DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, FALSE },
        { "null texture", RES_NONE, FALSE, DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, TRUE },
        { "null colour", RES_NONE, FALSE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_DSV_DIMENSION_TEXTURE2D, 0, 0, 0, 0, FALSE },
        { "null without description", RES_NONE, TRUE, DXGI_FORMAT_UNKNOWN, 0, 0, 0, 0, 0, FALSE },
    };
    D3D12_DEPTH_STENCIL_VIEW_DESC desc;
    ID3D12DescriptorHeap *heap;
    ID3D12Resource *resource;
    struct view_env env = {};
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        if (!env.device && !CreateEnv(&env)) return;
        resource = CreateTestResource(env.device, tests[i].resource);
        heap = CreateHeap(env.device, D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        memset(&desc, 0, sizeof(desc));
        desc.Format = tests[i].format;
        desc.ViewDimension = static_cast<D3D12_DSV_DIMENSION>(tests[i].dimension);
        desc.Flags = static_cast<D3D12_DSV_FLAGS>(tests[i].flags);
        switch (desc.ViewDimension)
        {
            case D3D12_DSV_DIMENSION_TEXTURE1D:
                desc.Texture1D.MipSlice = tests[i].mip;
                break;
            case D3D12_DSV_DIMENSION_TEXTURE2D:
                desc.Texture2D.MipSlice = tests[i].mip;
                break;
            case D3D12_DSV_DIMENSION_TEXTURE2DARRAY:
                desc.Texture2DArray.MipSlice = tests[i].mip;
                desc.Texture2DArray.FirstArraySlice = tests[i].first;
                desc.Texture2DArray.ArraySize = tests[i].count;
                break;
            default:
                break;
        }
        if (heap)
        {
            env.device->CreateDepthStencilView(resource, tests[i].null_desc ? NULL : &desc,
                    heap->GetCPUDescriptorHandleForHeapStart());
            hr = env.device->GetDeviceRemovedReason();
            ok(hr == (tests[i].valid ? S_OK : DXGI_ERROR_INVALID_CALL), "depth stencil view %s: removed reason %#lx\n",
                    tests[i].name, hr);
            heap->Release();
        }
        if (resource) resource->Release();
        if (FAILED(env.device->GetDeviceRemovedReason())) DestroyEnv(&env);
    }
    DestroyEnv(&env);
}

static void TestAccelerationStructureViews(void)
{
    static const struct
    {
        const char *name;
        BOOL with_resource;
        UINT offset;
        DXGI_FORMAT format;
        UINT mapping;
        BOOL valid;
    }
    tests[] =
    {
        { "aligned", FALSE, 0x100, DXGI_FORMAT_UNKNOWN, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, TRUE },
        { "misaligned", FALSE, 0x80, DXGI_FORMAT_UNKNOWN, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, FALSE },
        { "with resource", TRUE, 0x100, DXGI_FORMAT_UNKNOWN, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, FALSE },
        { "with a format", FALSE, 0x100, DXGI_FORMAT_R32_UINT, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, FALSE },
        { "with a mapping", FALSE, 0x100, DXGI_FORMAT_UNKNOWN, D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(3, 2, 1, 0), FALSE },
    };
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options = {};
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
    struct view_env env = {};
    BOOL raytracing;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        if (!env.device && !CreateEnv(&env)) return;
        raytracing = SUCCEEDED(env.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof(options)))
                && options.RaytracingTier != D3D12_RAYTRACING_TIER_NOT_SUPPORTED;
        desc.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
        desc.Format = tests[i].format;
        desc.Shader4ComponentMapping = tests[i].mapping;
        desc.RaytracingAccelerationStructure.Location = env.upload->GetGPUVirtualAddress() + tests[i].offset;
        env.device->CreateShaderResourceView(tests[i].with_resource ? env.upload : NULL, &desc,
                env.views->GetCPUDescriptorHandleForHeapStart());
        hr = env.device->GetDeviceRemovedReason();
        ok(hr == (raytracing && tests[i].valid ? S_OK : DXGI_ERROR_INVALID_CALL),
                "acceleration structure view %s (raytracing %d): removed reason %#lx\n", tests[i].name, raytracing, hr);
        if (FAILED(env.device->GetDeviceRemovedReason())) DestroyEnv(&env);
    }
    DestroyEnv(&env);
}

START_TEST(viewdesc)
{
    TestConstantBufferViews();
    TestSamplers();
}

START_TEST(viewdesc_srv)
{
    TestShaderResourceViews();
    TestAccelerationStructureViews();
}

START_TEST(viewdesc_uav)
{
    TestUnorderedAccessViews();
}

START_TEST(viewdesc_targets)
{
    TestRenderTargetViews();
    TestDepthStencilViews();
}
