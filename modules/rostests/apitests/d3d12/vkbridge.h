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

/* vkd3d refuses software Vulkan devices too. The stand-in has to be the first vulkan-1.dll of the process. */
static inline BOOL
UseHardwareVulkan(void)
{
    typedef void (CDECL *PFN_SET_HARDWARE_LUID)(const LUID *);
    WCHAR source[MAX_PATH], temp[MAX_PATH], folder[MAX_PATH], target[MAX_PATH];
    PFN_SET_HARDWARE_LUID set_luid = NULL;
    IDXGIFactory1 *factory = NULL;
    IDXGIAdapter1 *adapter = NULL;
    DXGI_ADAPTER_DESC1 desc = {};
    HMODULE module;
    WCHAR *name;
    UINT length;
    BOOL made;

    length = GetSystemDirectoryW(target, MAX_PATH);
    if (!length || length + sizeof("\\vulkan-1.dll") > MAX_PATH)
        return FALSE;
    lstrcatW(target, L"\\vulkan-1.dll");
    if (GetFileAttributesW(target) == INVALID_FILE_ATTRIBUTES)
        return FALSE;

    length = GetModuleFileNameW(NULL, source, MAX_PATH);
    name = length && length < MAX_PATH ? wcsrchr(source, L'\\') : NULL;
    if (!name || name - source + sizeof("\\vkhardware.dll") > MAX_PATH)
        return FALSE;
    lstrcpyW(name, L"\\vkhardware.dll");
    length = GetTempPathW(MAX_PATH, temp);
    made = length && length < MAX_PATH && GetTempFileNameW(temp, L"vkh", 0, folder) && DeleteFileW(folder)
            && CreateDirectoryW(folder, NULL);
    ok(made, "The folder for the stand-in for Vulkan could not be created: %lu\n", GetLastError());
    if (!made)
        return FALSE;
    if (lstrlenW(folder) + sizeof("\\vulkan-1.dll") > MAX_PATH)
    {
        RemoveDirectoryW(folder);
        return FALSE;
    }
    lstrcpyW(target, folder);
    lstrcatW(target, L"\\vulkan-1.dll");
    made = CopyFileW(source, target, TRUE);
    ok(made, "The stand-in for Vulkan could not be copied: %lu\n", GetLastError());
    if (!made)
    {
        RemoveDirectoryW(folder);
        return FALSE;
    }
    module = LoadLibraryW(target);
    ok(module != NULL, "The stand-in for Vulkan could not be loaded: %lu\n", GetLastError());
    if (!module)
    {
        DeleteFileW(target);
        RemoveDirectoryW(folder);
        return FALSE;
    }
    /* The shared instance keeps the stand-in loaded until the process ends */
    MoveFileExW(target, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
    MoveFileExW(folder, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
    set_luid = reinterpret_cast<PFN_SET_HARDWARE_LUID>(GetProcAddress(module, "SetHardwareLuid"));
    ok(GetModuleHandleW(L"vulkan-1.dll") == module, "Another Vulkan loader came first\n");

    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory)))
            && SUCCEEDED(factory->EnumAdapters1(0, &adapter)))
        adapter->GetDesc1(&desc);
    if (adapter)
        adapter->Release();
    if (factory)
        factory->Release();
    if (!set_luid || !adapter)
        return FALSE;
    set_luid(&desc.AdapterLuid);
    return TRUE;
}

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
