/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the devices of the D3D12 on Vulkan bridge share one vkd3d instance
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "d3d12_apitest.h"
#include "vkbridge.h"

typedef void *(CDECL *PFN_INSTANCE_FROM_DEVICE)(ID3D12Device *);

START_TEST(vkinstance)
{
    HMODULE d3dwine = LoadLibraryW(L"d3dwine.dll");
    PFN_INSTANCE_FROM_DEVICE instance_from_device = NULL;
    ID3D12Device *devices[2] = {};
    IDXGIFactory1 *factory = NULL;
    HRESULT hr;
    UINT i;

    if (d3dwine)
        instance_from_device = reinterpret_cast<PFN_INSTANCE_FROM_DEVICE>(
                GetProcAddress(d3dwine, "vkd3d_instance_from_device"));
    if (!instance_from_device)
    {
        skip("No vkd3d\n");
        return;
    }
    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory));
    ok(hr == S_OK && factory, "CreateDXGIFactory1 %#lx\n", hr);
    if (!factory)
        return;
    hr = CreateBridgeDevice(factory, &devices[0]);
    if (hr == DXGI_ERROR_UNSUPPORTED)
        skip("No Vulkan driver\n");
    else
        ok(hr == S_OK && devices[0], "The first device failed with %#lx\n", hr);
    if (devices[0])
    {
        hr = CreateBridgeDevice(factory, &devices[1]);
        ok(hr == S_OK && devices[1], "The second device failed with %#lx\n", hr);
    }
    if (devices[1])
    {
        ok(devices[0] != devices[1], "Both calls returned the same device\n");
        ok(instance_from_device(devices[0]) == instance_from_device(devices[1]),
           "The devices use the instances %p and %p\n", instance_from_device(devices[0]),
           instance_from_device(devices[1]));
    }
    for (i = 0; i < ARRAYSIZE(devices); i++)
    {
        if (devices[i])
            devices[i]->Release();
    }
    factory->Release();
}
