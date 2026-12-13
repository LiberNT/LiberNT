/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create devices of the D3D12 on Vulkan bridge on any adapter
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <dll/directx/d3d12vk.h>

/* The bridge refuses software adapters, so this one describes the real adapter as hardware */
class BridgeAdapter final : public IDXGIAdapter1
{
    LONG references = 1;
    IDXGIAdapter1 *real;

public:
    explicit BridgeAdapter(IDXGIAdapter1 *adapter) : real(adapter)
    {
        real->AddRef();
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object) override
    {
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IDXGIObject) || iid == __uuidof(IDXGIAdapter)
                || iid == __uuidof(IDXGIAdapter1))
        {
            AddRef();
            *object = static_cast<IDXGIAdapter1 *>(this);
            return S_OK;
        }
        return real->QueryInterface(iid, object);
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return InterlockedIncrement(&references);
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        ULONG left = InterlockedDecrement(&references);

        if (!left)
        {
            real->Release();
            delete this;
        }
        return left;
    }

    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID name, UINT size, const void *data) override
    {
        return real->SetPrivateData(name, size, data);
    }

    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID name, const IUnknown *object) override
    {
        return real->SetPrivateDataInterface(name, object);
    }

    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID name, UINT *size, void *data) override
    {
        return real->GetPrivateData(name, size, data);
    }

    HRESULT STDMETHODCALLTYPE GetParent(REFIID iid, void **parent) override
    {
        return real->GetParent(iid, parent);
    }

    HRESULT STDMETHODCALLTYPE EnumOutputs(UINT index, IDXGIOutput **output) override
    {
        return real->EnumOutputs(index, output);
    }

    HRESULT STDMETHODCALLTYPE GetDesc(DXGI_ADAPTER_DESC *desc) override
    {
        HRESULT hr = real->GetDesc(desc);

        if (SUCCEEDED(hr))
            desc->DeviceId = 1;
        return hr;
    }

    HRESULT STDMETHODCALLTYPE CheckInterfaceSupport(REFGUID name, LARGE_INTEGER *version) override
    {
        return real->CheckInterfaceSupport(name, version);
    }

    HRESULT STDMETHODCALLTYPE GetDesc1(DXGI_ADAPTER_DESC1 *desc) override
    {
        HRESULT hr = real->GetDesc1(desc);

        if (SUCCEEDED(hr))
        {
            desc->DeviceId = 1;
            desc->Flags &= ~DXGI_ADAPTER_FLAG_SOFTWARE;
        }
        return hr;
    }
};

static inline HRESULT
CreateBridgeDevice(IDXGIFactory1 *factory, ID3D12Device **device)
{
    HMODULE bridge = LoadLibraryW(D3D12VK_DLL_NAME);
    PFN_D3D12VK_CREATE_DEVICE create_device = NULL;
    IDXGIAdapter1 *real = NULL;
    BridgeAdapter *adapter;
    HRESULT hr;

    *device = NULL;
    if (bridge)
        create_device = reinterpret_cast<PFN_D3D12VK_CREATE_DEVICE>(GetProcAddress(bridge, D3D12VK_CREATE_DEVICE_NAME));
    if (!create_device)
        return DXGI_ERROR_UNSUPPORTED;
    if (FAILED(hr = factory->EnumAdapters1(0, &real)))
        return hr;
    adapter = new BridgeAdapter(real);
    real->Release();
    hr = create_device(adapter, D3D_FEATURE_LEVEL_11_0, TRUE, D3D12_DRED_ENABLEMENT_SYSTEM_CONTROLLED,
            D3D12_DRED_ENABLEMENT_SYSTEM_CONTROLLED, 0, __uuidof(ID3D12Device), reinterpret_cast<void **>(device));
    adapter->Release();
    return hr;
}
