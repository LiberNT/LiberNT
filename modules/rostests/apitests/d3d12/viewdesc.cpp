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
    struct view_env env;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        if (!CreateEnv(&env)) return;
        desc.BufferLocation = env.upload->GetGPUVirtualAddress() + tests[i].offset;
        desc.SizeInBytes = tests[i].size;
        env.device->CreateConstantBufferView(tests[i].null_desc ? NULL : &desc,
                env.views->GetCPUDescriptorHandleForHeapStart());
        hr = env.device->GetDeviceRemovedReason();
        ok(hr == (tests[i].valid ? S_OK : DXGI_ERROR_INVALID_CALL), "constant buffer view %s: removed reason %#lx\n",
                tests[i].name, hr);
        DestroyEnv(&env);
    }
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
    struct view_env env;
    BOOL point_mip;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        if (!CreateEnv(&env)) return;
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
        DestroyEnv(&env);
    }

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

START_TEST(viewdesc)
{
    TestConstantBufferViews();
    TestSamplers();
}
