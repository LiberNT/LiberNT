/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DISABLE_GRAPHICS_API_FALLBACK turns the Vulkan bridge off and leaves the native backend alone
 * COPYRIGHT:   Copyright 2026 Roti-Poulet <roti.poulet.cuit@gmail.com>
 */

#include "d3d12_apitest.h"

static const WCHAR bridge_name[] = L"d3d12vk.dll";

class FallbackAdapter : public IDXGIAdapter1
{
public:
    FallbackAdapter() : refcount(1)
    {
        memset(&desc, 0, sizeof(desc));
        wcscpy(desc.Description, L"fallback_gate adapter");
        desc.VendorId = 0x1234;
        desc.DeviceId = 0x5678;
        desc.AdapterLuid.LowPart = 0x7fff0001;
        desc.AdapterLuid.HighPart = 0x7ffe;
    }

    virtual ~FallbackAdapter() {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **object)
    {
        if (IsEqualGUID(riid, __uuidof(IUnknown)) || IsEqualGUID(riid, __uuidof(IDXGIObject))
                || IsEqualGUID(riid, __uuidof(IDXGIAdapter)) || IsEqualGUID(riid, __uuidof(IDXGIAdapter1)))
        {
            *object = static_cast<IDXGIAdapter1 *>(this);
            AddRef();
            return S_OK;
        }
        *object = NULL;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() { return InterlockedIncrement(&refcount); }

    ULONG STDMETHODCALLTYPE Release()
    {
        ULONG count = InterlockedDecrement(&refcount);
        if (!count) delete this;
        return count;
    }

    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void *) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown *) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT *, void *) { return DXGI_ERROR_NOT_FOUND; }
    HRESULT STDMETHODCALLTYPE GetParent(REFIID, void **parent)
    {
        *parent = NULL;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE EnumOutputs(UINT, IDXGIOutput **output)
    {
        *output = NULL;
        return DXGI_ERROR_NOT_FOUND;
    }
    HRESULT STDMETHODCALLTYPE GetDesc(DXGI_ADAPTER_DESC *out)
    {
        memcpy(out, &desc, sizeof(*out));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CheckInterfaceSupport(REFGUID, LARGE_INTEGER *) { return DXGI_ERROR_UNSUPPORTED; }
    HRESULT STDMETHODCALLTYPE GetDesc1(DXGI_ADAPTER_DESC1 *out)
    {
        *out = desc;
        return S_OK;
    }

private:
    LONG refcount;
    DXGI_ADAPTER_DESC1 desc;
};

static HRESULT CreateWithVariable(IUnknown *adapter, const WCHAR *value, ID3D12Device **device)
{
    HRESULT hr;

    *device = NULL;
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", value);
    hr = D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void **>(device));
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", NULL);
    return hr;
}

static void CheckNativeBackend(void)
{
    ID3D12Device *device;
    IDXGIFactory4 *factory = NULL;
    IDXGIAdapter *adapter = NULL;
    HRESULT hr, unset, zero, enabled;

    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory4), reinterpret_cast<void **>(&factory));
    if (FAILED(hr))
    {
        skip("no DXGI factory, hr %#lx\n", hr);
        return;
    }
    hr = factory->EnumWarpAdapter(__uuidof(IDXGIAdapter), reinterpret_cast<void **>(&adapter));
    factory->Release();
    if (FAILED(hr))
    {
        skip("no WARP adapter, hr %#lx\n", hr);
        return;
    }

    unset = CreateWithVariable(adapter, NULL, &device);
    if (device) device->Release();
    if (unset != S_OK)
    {
        skip("no native device on the WARP adapter, hr %#lx\n", unset);
        adapter->Release();
        return;
    }
    zero = CreateWithVariable(adapter, L"0", &device);
    ok(zero == S_OK && device, "variable 0 returned %#lx, device %p\n", zero, device);
    if (device) device->Release();
    enabled = CreateWithVariable(adapter, L"1", &device);
    ok(enabled == S_OK && device, "variable 1 returned %#lx, device %p\n", enabled, device);
    if (device) device->Release();
    adapter->Release();
}

static void CheckBridgeBackend(void)
{
    FallbackAdapter *adapter;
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

    adapter = new FallbackAdapter();
    enabled = CreateWithVariable(adapter, L"1", &device);
    ok(enabled == DXGI_ERROR_UNSUPPORTED, "variable 1 returned %#lx\n", enabled);
    ok(!device, "device %p with the fallback disabled\n", device);
    if (device) device->Release();
    ok(!GetModuleHandleW(bridge_name), "the Vulkan bridge was loaded with the fallback disabled\n");

    zero = CreateWithVariable(adapter, L"0", &device);
    if (device) device->Release();
    ok(GetModuleHandleW(bridge_name) != NULL, "the Vulkan bridge was not reached with variable 0\n");
    unset = CreateWithVariable(adapter, NULL, &device);
    if (device) device->Release();
    ok(unset == zero, "unset returned %#lx, variable 0 returned %#lx\n", unset, zero);
    adapter->Release();
}

START_TEST(fallback_gate)
{
    CheckNativeBackend();
    CheckBridgeBackend();
}
