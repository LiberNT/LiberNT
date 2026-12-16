/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A D3D12 device runs on its adapter, on the CPU for the Basic Render Driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

static BOOL LuidEqual(const LUID *a, const LUID *b)
{
    return a->LowPart == b->LowPart && a->HighPart == b->HighPart;
}

static void CheckCpuDevice(IDXGIAdapter1 *adapter, const DXGI_ADAPTER_DESC1 *desc)
{
    D3D12_FEATURE_DATA_ARCHITECTURE architecture = {};
    ID3D12Device *device = NULL;
    LUID luid;
    HRESULT hr;

    ok(desc->VendorId == 0x1414 && desc->DeviceId == 0x8c, "adapter %04x:%04x\n", desc->VendorId, desc->DeviceId);
    ok(!wcscmp(desc->Description, L"Microsoft Basic Render Driver"), "adapter \"%ls\"\n", desc->Description);
    hr = D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void **>(&device));
    ok(hr == S_OK && device, "D3D12CreateDevice returned %#lx\n", hr);
    if (!device)
        return;
    luid = device->GetAdapterLuid();
    ok(LuidEqual(&luid, &desc->AdapterLuid), "device LUID %08lx:%08lx, adapter %08lx:%08lx\n", luid.HighPart,
       luid.LowPart, desc->AdapterLuid.HighPart, desc->AdapterLuid.LowPart);
    hr = device->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE, &architecture, sizeof(architecture));
    ok(hr == S_OK, "ARCHITECTURE returned %#lx\n", hr);
    ok(architecture.UMA, "the device memory is not the system memory\n");
    ok(architecture.CacheCoherentUMA, "the device memory is not cache coherent with the CPU\n");
    device->Release();
}

static void CheckHardwareDevice(IDXGIAdapter1 *adapter, const DXGI_ADAPTER_DESC1 *desc)
{
    ID3D12Device *device = NULL;
    LUID luid;

    if (FAILED(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device),
            reinterpret_cast<void **>(&device))))
    {
        skip("\"%ls\" creates no D3D12 device\n", desc->Description);
        return;
    }
    luid = device->GetAdapterLuid();
    ok(LuidEqual(&luid, &desc->AdapterLuid), "device LUID %08lx:%08lx, adapter %08lx:%08lx\n", luid.HighPart,
       luid.LowPart, desc->AdapterLuid.HighPart, desc->AdapterLuid.LowPart);
    device->Release();
}

START_TEST(warp)
{
    IDXGIFactory4 *factory = NULL;
    IDXGIAdapter1 *adapter = NULL;
    DXGI_ADAPTER_DESC1 desc;
    UINT i, checked = 0;
    HRESULT hr;

    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory4), reinterpret_cast<void **>(&factory));
    ok(hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = factory->EnumWarpAdapter(__uuidof(IDXGIAdapter1), reinterpret_cast<void **>(&adapter));
    ok(hr == S_OK, "EnumWarpAdapter returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(SUCCEEDED(adapter->GetDesc1(&desc)), "GetDesc1 failed\n");
        ok(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE, "WARP adapter flags %#x\n", desc.Flags);
        winetest_push_context("WARP");
        CheckCpuDevice(adapter, &desc);
        winetest_pop_context();
        adapter->Release();
    }

    for (i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i)
    {
        if (SUCCEEDED(adapter->GetDesc1(&desc)))
        {
            winetest_push_context("adapter %u", i);
            if (desc.VendorId == 0x1414 && desc.DeviceId == 0x8c)
            {
                CheckCpuDevice(adapter, &desc);
                ++checked;
            }
            else if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
            {
                CheckHardwareDevice(adapter, &desc);
            }
            winetest_pop_context();
        }
        adapter->Release();
    }
    trace("%u enumerated Basic Render adapter(s) checked\n", checked);
    factory->Release();
}
