/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3D12CreateDevice takes the core feature level, refuses undefined levels and levels above the adapter
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

/* The capabilities that the specification of level 12_2 demands. */
static BOOL MeetsLevel122(ID3D12Device *Device)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS Options = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS1 Options1 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS2 Options2 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS3 Options3 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 Options5 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS6 Options6 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS7 Options7 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS8 Options8 = {};
    D3D12_FEATURE_DATA_SHADER_MODEL Model = { D3D_SHADER_MODEL_6_5 };
    const UINT Immediate = D3D12_COMMAND_LIST_SUPPORT_FLAG_DIRECT | D3D12_COMMAND_LIST_SUPPORT_FLAG_COMPUTE
            | D3D12_COMMAND_LIST_SUPPORT_FLAG_BUNDLE;

    const struct
    {
        D3D12_FEATURE Feature;
        void *Data;
        UINT Size;
    }
    Queries[] =
    {
        { D3D12_FEATURE_D3D12_OPTIONS, &Options, sizeof(Options) },
        { D3D12_FEATURE_D3D12_OPTIONS1, &Options1, sizeof(Options1) },
        { D3D12_FEATURE_D3D12_OPTIONS2, &Options2, sizeof(Options2) },
        { D3D12_FEATURE_D3D12_OPTIONS3, &Options3, sizeof(Options3) },
        { D3D12_FEATURE_D3D12_OPTIONS5, &Options5, sizeof(Options5) },
        { D3D12_FEATURE_D3D12_OPTIONS6, &Options6, sizeof(Options6) },
        { D3D12_FEATURE_D3D12_OPTIONS7, &Options7, sizeof(Options7) },
        { D3D12_FEATURE_D3D12_OPTIONS8, &Options8, sizeof(Options8) },
        { D3D12_FEATURE_SHADER_MODEL, &Model, sizeof(Model) },
    };
    BOOL Answered = TRUE;

    for (UINT Index = 0; Index < ARRAYSIZE(Queries); ++Index)
    {
        HRESULT Hr = Device->CheckFeatureSupport(Queries[Index].Feature, Queries[Index].Data, Queries[Index].Size);

        ok(Hr == S_OK, "feature %d: CheckFeatureSupport returned %#lx\n", Queries[Index].Feature, Hr);
        Answered &= Hr == S_OK;
    }
    if (!Answered) return FALSE;
    return Options.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_3 && Options.TiledResourcesTier >= D3D12_TILED_RESOURCES_TIER_3
            && Options.ConservativeRasterizationTier >= D3D12_CONSERVATIVE_RASTERIZATION_TIER_3 && Options.OutputMergerLogicOp
            && Options.VPAndRTArrayIndexFromAnyShaderFeedingRasterizerSupportedWithoutGSEmulation
            && Options1.WaveOps && Options1.Int64ShaderOps && Options2.DepthBoundsTestSupported
            && Options3.CopyQueueTimestampQueriesSupported && Options3.CastingFullyTypedFormatSupported
            && (Options3.WriteBufferImmediateSupportFlags & Immediate) == Immediate
            && Options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1
            && Options6.VariableShadingRateTier >= D3D12_VARIABLE_SHADING_RATE_TIER_2
            && Options7.MeshShaderTier >= D3D12_MESH_SHADER_TIER_1 && Options7.SamplerFeedbackTier >= D3D12_SAMPLER_FEEDBACK_TIER_0_9
            && Options8.UnalignedBlockTexturesSupported && Model.HighestShaderModel >= D3D_SHADER_MODEL_6_5;
}

START_TEST(devlevel)
{
    static const struct
    {
        UINT level;
        HRESULT expected;
    }
    tests[] =
    {
        { D3D_FEATURE_LEVEL_1_0_CORE, S_OK },
        { D3D_FEATURE_LEVEL_11_0, S_OK },
        { D3D_FEATURE_LEVEL_11_1, S_OK },
        { 0, E_INVALIDARG },
        { D3D_FEATURE_LEVEL_9_3, E_INVALIDARG },
        { D3D_FEATURE_LEVEL_10_1, E_INVALIDARG },
        { D3D_FEATURE_LEVEL_11_0 + 1, E_INVALIDARG },
        { 0xd000, E_INVALIDARG },
        { 0x80000000, E_INVALIDARG },
    };
    static const D3D_FEATURE_LEVEL levels[] =
    {
        D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_12_1,
        D3D_FEATURE_LEVEL_12_2,
    };
    D3D12_FEATURE_DATA_FEATURE_LEVELS supported;
    ID3D12Device *device, *probe;
    HRESULT hr;

    if (!(probe = d3d12_test_create_device())) return;
    supported.NumFeatureLevels = ARRAYSIZE(levels);
    supported.pFeatureLevelsRequested = levels;
    supported.MaxSupportedFeatureLevel = static_cast<D3D_FEATURE_LEVEL>(0);
    supported.pFeatureLevelsRequested = NULL;
    supported.MaxSupportedFeatureLevel = static_cast<D3D_FEATURE_LEVEL>(0xcdcdcdcd);
    hr = probe->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &supported, sizeof(supported));
    ok(hr == E_INVALIDARG, "no level list: %#lx\n", hr);
    ok(supported.MaxSupportedFeatureLevel == static_cast<D3D_FEATURE_LEVEL>(0xcdcdcdcd), "no level list: level %#x\n",
            supported.MaxSupportedFeatureLevel);
    {
        static const D3D_FEATURE_LEVEL unknown = static_cast<D3D_FEATURE_LEVEL>(0xd000);
        static const D3D_FEATURE_LEVEL mixed[] = { static_cast<D3D_FEATURE_LEVEL>(0xd000), D3D_FEATURE_LEVEL_9_1 };
        static const D3D_FEATURE_LEVEL zero = static_cast<D3D_FEATURE_LEVEL>(0);
        static const D3D_FEATURE_LEVEL odd = static_cast<D3D_FEATURE_LEVEL>(0xb001);

        supported.NumFeatureLevels = 1;
        supported.pFeatureLevelsRequested = &unknown;
        supported.MaxSupportedFeatureLevel = static_cast<D3D_FEATURE_LEVEL>(0xcdcdcdcd);
        hr = probe->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &supported, sizeof(supported));
        ok(hr == DXGI_ERROR_UNSUPPORTED && !supported.MaxSupportedFeatureLevel, "only an unknown level: %#lx, %#x\n",
                hr, supported.MaxSupportedFeatureLevel);
        supported.pFeatureLevelsRequested = &zero;
        hr = probe->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &supported, sizeof(supported));
        ok(hr == DXGI_ERROR_UNSUPPORTED && !supported.MaxSupportedFeatureLevel, "only level 0: %#lx, %#x\n", hr,
                supported.MaxSupportedFeatureLevel);
        supported.pFeatureLevelsRequested = &odd;
        hr = probe->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &supported, sizeof(supported));
        ok(hr == S_OK && supported.MaxSupportedFeatureLevel == odd, "level 0xb001: %#lx, %#x\n", hr,
                supported.MaxSupportedFeatureLevel);
        supported.NumFeatureLevels = ARRAYSIZE(mixed);
        supported.pFeatureLevelsRequested = mixed;
        hr = probe->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &supported, sizeof(supported));
        ok(hr == S_OK && supported.MaxSupportedFeatureLevel == D3D_FEATURE_LEVEL_9_1, "unknown and 9_1: %#lx, %#x\n",
                hr, supported.MaxSupportedFeatureLevel);
    }
    supported.NumFeatureLevels = ARRAYSIZE(levels);
    supported.pFeatureLevelsRequested = levels;
    supported.MaxSupportedFeatureLevel = static_cast<D3D_FEATURE_LEVEL>(0);
    hr = probe->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &supported, sizeof(supported));
    ok(hr == S_OK, "CheckFeatureSupport returned %#lx\n", hr);
    if (MeetsLevel122(probe))
    {
        ok(supported.MaxSupportedFeatureLevel == D3D_FEATURE_LEVEL_12_2, "a device with all of level 12_2 reports %#x\n",
                supported.MaxSupportedFeatureLevel);
        device = NULL;
        hr = D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_12_2, __uuidof(ID3D12Device), reinterpret_cast<void **>(&device));
        ok(hr == S_OK && device, "level 12_2: D3D12CreateDevice returned %#lx\n", hr);
        if (device) device->Release();
        hr = S_OK;
    }
    else skip("the adapter does not meet level 12_2\n");
    for (UINT i = 0; SUCCEEDED(hr) && i < ARRAYSIZE(levels); ++i)
    {
        HRESULT above;

        if (levels[i] <= supported.MaxSupportedFeatureLevel) continue;
        device = NULL;
        above = D3D12CreateDevice(NULL, levels[i], __uuidof(ID3D12Device), reinterpret_cast<void **>(&device));
        ok(above == DXGI_ERROR_UNSUPPORTED, "level %#x above %#x: D3D12CreateDevice returned %#lx\n", levels[i],
                supported.MaxSupportedFeatureLevel, above);
        ok(device == NULL, "level %#x above the adapter: device %p\n", levels[i], device);
        if (device) device->Release();
        above = D3D12CreateDevice(NULL, levels[i], __uuidof(ID3D12Device), NULL);
        ok(above == DXGI_ERROR_UNSUPPORTED, "level %#x above the adapter without an output: %#lx\n", levels[i], above);
    }
    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        device = NULL;
        hr = D3D12CreateDevice(NULL, static_cast<D3D_FEATURE_LEVEL>(tests[i].level), __uuidof(ID3D12Device),
                reinterpret_cast<void **>(&device));
        ok(hr == tests[i].expected, "level %#x: D3D12CreateDevice returned %#lx\n", tests[i].level, hr);
        ok((device != NULL) == SUCCEEDED(hr), "level %#x: device %p\n", tests[i].level, device);
        if (device) device->Release();
        hr = D3D12CreateDevice(NULL, static_cast<D3D_FEATURE_LEVEL>(tests[i].level), __uuidof(ID3D12Device), NULL);
        ok(hr == (SUCCEEDED(tests[i].expected) ? S_FALSE : tests[i].expected),
                "level %#x without an output: %#lx\n", tests[i].level, hr);
    }
    probe->Release();
}
