/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3D12CreateDevice takes the core feature level, refuses undefined levels and levels above the adapter
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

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
