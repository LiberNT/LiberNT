/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3D12CreateDevice takes the core feature level and refuses levels Direct3D 12 does not define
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
    ID3D12Device *device, *probe;
    HRESULT hr;

    if (!(probe = d3d12_test_create_device())) return;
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
