/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DISABLE_GRAPHICS_API_FALLBACK turns the Vulkan bridge off and leaves the native backend alone
 * COPYRIGHT:   Copyright 2026 RotiPoulet <roti.poulet.cuit@gmail.com>
 */

#define COBJMACROS
#include <initguid.h>
#include "d3d12_apitest.h"

static const WCHAR bridge_name[] = L"d3d12vk.dll";

struct fallback_adapter
{
    const IDXGIAdapter1Vtbl *lpVtbl;
    DXGI_ADAPTER_DESC1 desc;
};

static HRESULT STDMETHODCALLTYPE adapter_QueryInterface(IDXGIAdapter1 *iface, REFIID riid, void **object)
{
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IDXGIObject)
            || IsEqualGUID(riid, &IID_IDXGIAdapter) || IsEqualGUID(riid, &IID_IDXGIAdapter1))
    {
        *object = iface;
        return S_OK;
    }
    *object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE adapter_AddRef(IDXGIAdapter1 *iface) { return 2; }
static ULONG STDMETHODCALLTYPE adapter_Release(IDXGIAdapter1 *iface) { return 1; }

static HRESULT STDMETHODCALLTYPE adapter_SetPrivateData(IDXGIAdapter1 *iface, REFGUID guid, UINT size, const void *data)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE adapter_SetPrivateDataInterface(IDXGIAdapter1 *iface, REFGUID guid,
        const IUnknown *object)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE adapter_GetPrivateData(IDXGIAdapter1 *iface, REFGUID guid, UINT *size, void *data)
{
    return DXGI_ERROR_NOT_FOUND;
}

static HRESULT STDMETHODCALLTYPE adapter_GetParent(IDXGIAdapter1 *iface, REFIID riid, void **parent)
{
    *parent = NULL;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE adapter_EnumOutputs(IDXGIAdapter1 *iface, UINT index, IDXGIOutput **output)
{
    *output = NULL;
    return DXGI_ERROR_NOT_FOUND;
}

static HRESULT STDMETHODCALLTYPE adapter_GetDesc(IDXGIAdapter1 *iface, DXGI_ADAPTER_DESC *desc)
{
    struct fallback_adapter *adapter = CONTAINING_RECORD(iface, struct fallback_adapter, lpVtbl);

    memcpy(desc, &adapter->desc, sizeof(*desc));
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE adapter_CheckInterfaceSupport(IDXGIAdapter1 *iface, REFGUID guid,
        LARGE_INTEGER *version)
{
    return DXGI_ERROR_UNSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE adapter_GetDesc1(IDXGIAdapter1 *iface, DXGI_ADAPTER_DESC1 *desc)
{
    struct fallback_adapter *adapter = CONTAINING_RECORD(iface, struct fallback_adapter, lpVtbl);

    *desc = adapter->desc;
    return S_OK;
}

static const IDXGIAdapter1Vtbl adapter_vtbl =
{
    adapter_QueryInterface,
    adapter_AddRef,
    adapter_Release,
    adapter_SetPrivateData,
    adapter_SetPrivateDataInterface,
    adapter_GetPrivateData,
    adapter_GetParent,
    adapter_EnumOutputs,
    adapter_GetDesc,
    adapter_CheckInterfaceSupport,
    adapter_GetDesc1,
};

static HRESULT CreateWithVariable(IUnknown *adapter, const WCHAR *value, ID3D12Device **device)
{
    HRESULT hr;

    *device = NULL;
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", value);
    hr = D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)device);
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", NULL);
    return hr;
}

static void ReleaseDevice(ID3D12Device *device)
{
    if (device)
        ID3D12Device_Release(device);
}

static void CheckNativeBackend(void)
{
    ID3D12Device *device;
    IDXGIFactory4 *factory = NULL;
    IDXGIAdapter *adapter = NULL;
    HRESULT hr, unset, zero, enabled;

    hr = CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&factory);
    if (FAILED(hr))
    {
        skip("no DXGI factory, hr %#lx\n", hr);
        return;
    }
    hr = IDXGIFactory4_EnumWarpAdapter(factory, &IID_IDXGIAdapter, (void **)&adapter);
    IDXGIFactory4_Release(factory);
    if (FAILED(hr))
    {
        skip("no WARP adapter, hr %#lx\n", hr);
        return;
    }

    unset = CreateWithVariable((IUnknown *)adapter, NULL, &device);
    ReleaseDevice(device);
    if (unset != S_OK)
    {
        skip("no native device on the WARP adapter, hr %#lx\n", unset);
        IDXGIAdapter_Release(adapter);
        return;
    }
    zero = CreateWithVariable((IUnknown *)adapter, L"0", &device);
    ok(zero == S_OK && device, "variable 0 returned %#lx, device %p\n", zero, device);
    ReleaseDevice(device);
    enabled = CreateWithVariable((IUnknown *)adapter, L"1", &device);
    ok(enabled == S_OK && device, "variable 1 returned %#lx, device %p\n", enabled, device);
    ReleaseDevice(device);
    IDXGIAdapter_Release(adapter);
}

static void CheckBridgeBackend(void)
{
    static struct fallback_adapter adapter;
    ID3D12Device *device;
    HRESULT zero, unset, enabled;

    if (!SearchPathW(NULL, bridge_name, NULL, 0, NULL, NULL))
    {
        skip("no Vulkan bridge\n");
        return;
    }
    if (GetModuleHandleW(bridge_name))
    {
        skip("the Vulkan bridge is already loaded\n");
        return;
    }

    adapter.lpVtbl = &adapter_vtbl;
    wcscpy(adapter.desc.Description, L"fallback_gate adapter");
    adapter.desc.VendorId = 0x1234;
    adapter.desc.DeviceId = 0x5678;
    adapter.desc.AdapterLuid.LowPart = 0x7fff0001;
    adapter.desc.AdapterLuid.HighPart = 0x7ffe;

    enabled = CreateWithVariable((IUnknown *)&adapter, L"1", &device);
    ok(enabled == DXGI_ERROR_UNSUPPORTED, "variable 1 returned %#lx\n", enabled);
    ok(!device, "device %p with the fallback disabled\n", device);
    ReleaseDevice(device);
    ok(!GetModuleHandleW(bridge_name), "the Vulkan bridge was loaded with the fallback disabled\n");

    zero = CreateWithVariable((IUnknown *)&adapter, L"0", &device);
    ReleaseDevice(device);
    ok(GetModuleHandleW(bridge_name) != NULL, "the Vulkan bridge was not reached with variable 0\n");
    unset = CreateWithVariable((IUnknown *)&adapter, NULL, &device);
    ReleaseDevice(device);
    ok(unset == zero, "unset returned %#lx, variable 0 returned %#lx\n", unset, zero);
}

START_TEST(fallback_gate)
{
    CheckNativeBackend();
    CheckBridgeBackend();
}
