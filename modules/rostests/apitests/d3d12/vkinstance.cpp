/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the devices of the D3D12 on Vulkan bridge share one vkd3d instance
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "d3d12_apitest.h"
#include "vkbridge.h"

typedef void *(CDECL *PFN_INSTANCE_FROM_DEVICE)(ID3D12Device *);

struct first_use
{
    IDXGIFactory1 *factory;
    HANDLE go;
    ID3D12Device *device;
    HMODULE bridge;
    HRESULT hr;
};

static DWORD WINAPI
FirstUseThread(void *argument)
{
    struct first_use *use = static_cast<struct first_use *>(argument);

    WaitForSingleObject(use->go, INFINITE);
    use->hr = CreateBridgeDevice(use->factory, &use->device, &use->bridge);
    return 0;
}

START_TEST(vkinstance)
{
    HMODULE d3dwine = IsBridgeChild() ? LoadLibraryW(L"d3dwine.dll") : NULL;
    PFN_INSTANCE_FROM_DEVICE instance_from_device = NULL;
    struct first_use uses[4] = {};
    HANDLE threads[ARRAYSIZE(uses)] = {};
    ID3D12Device *device = NULL;
    IDXGIFactory1 *factory = NULL;
    UINT i, started = 0;
    void *shared = NULL, *instance;
    HANDLE go;
    HMODULE bridge = NULL;
    HRESULT hr;

    if (!IsBridgeChild())
    {
        RunBridgeChild("vkinstance");
        return;
    }
    if (d3dwine)
        instance_from_device = reinterpret_cast<PFN_INSTANCE_FROM_DEVICE>(
                GetProcAddress(d3dwine, "vkd3d_instance_from_device"));
    if (!instance_from_device || !UseHardwareVulkan())
    {
        skip("No vkd3d or no Vulkan\n");
        return;
    }
    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory));
    ok(hr == S_OK && factory, "CreateDXGIFactory1 %#lx\n", hr);
    go = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(go != NULL, "CreateEvent: %lu\n", GetLastError());
    if (!factory || !go)
        return;

    for (i = 0; i < ARRAYSIZE(uses); i++)
    {
        uses[i].factory = factory;
        uses[i].go = go;
        threads[started] = CreateThread(NULL, 0, FirstUseThread, &uses[i], 0, NULL);
        ok(threads[started] != NULL, "CreateThread: %lu\n", GetLastError());
        if (threads[started])
            started++;
        else
            uses[i].hr = E_FAIL;
    }
    SetEvent(go);
    for (i = 0; i < started; i++)
    {
        WaitForSingleObject(threads[i], INFINITE);
        CloseHandle(threads[i]);
    }
    CloseHandle(go);

    if (uses[0].hr == DXGI_ERROR_UNSUPPORTED)
    {
        skip("No Vulkan driver\n");
        factory->Release();
        return;
    }
    for (i = 0; i < ARRAYSIZE(uses); i++)
    {
        ok(uses[i].hr == S_OK && uses[i].device, "Device %u failed with %#lx\n", i, uses[i].hr);
        if (!uses[i].device)
            continue;
        instance = instance_from_device(uses[i].device);
        ok(instance != NULL, "Device %u has no instance\n", i);
        if (!shared)
            shared = instance;
        ok(instance == shared, "Device %u uses the instance %p instead of %p\n", i, instance, shared);
    }
    ok(uses[0].device != uses[1].device, "Two calls returned the same device\n");
    for (i = 0; i < ARRAYSIZE(uses); i++)
    {
        if (uses[i].device)
            uses[i].device->Release();
    }

    for (i = 0; i < ARRAYSIZE(uses); i++)
    {
        if (uses[i].bridge)
            FreeLibrary(uses[i].bridge);
    }
    ok(GetModuleHandleW(D3D12VK_DLL_NAME) != NULL, "The bridge was unloaded while it keeps the instance\n");
    hr = CreateBridgeDevice(factory, &device, &bridge);
    ok(hr == S_OK && device, "The device after the unload failed with %#lx\n", hr);
    if (device)
    {
        instance = instance_from_device(device);
        ok(instance == shared, "The device after the unload uses the instance %p instead of %p\n", instance, shared);
        device->Release();
    }
    if (bridge)
        FreeLibrary(bridge);
    factory->Release();
}

START_TEST(vkinstance_failed)
{
    typedef void (CDECL *PFN_SET_REFUSE_INSTANCES)(BOOL);
    PFN_SET_REFUSE_INSTANCES refuse = NULL;
    ID3D12Device *device = NULL;
    IDXGIFactory1 *factory = NULL;
    HMODULE bridge = NULL;
    HRESULT hr;

    if (!IsBridgeChild())
    {
        RunBridgeChild("vkinstance_failed");
        return;
    }
    if (!UseHardwareVulkan())
    {
        skip("No Vulkan\n");
        return;
    }
    refuse = reinterpret_cast<PFN_SET_REFUSE_INSTANCES>(
            GetProcAddress(GetModuleHandleW(L"vulkan-1.dll"), "SetRefuseInstances"));
    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory));
    ok(refuse != NULL, "The stand-in can't refuse instances\n");
    ok(hr == S_OK && factory, "CreateDXGIFactory1 %#lx\n", hr);
    if (!refuse || !factory)
    {
        if (factory)
            factory->Release();
        return;
    }

    refuse(TRUE);
    hr = CreateBridgeDevice(factory, &device, &bridge);
    if (!bridge)
    {
        skip("No D3D12 on Vulkan bridge\n");
        factory->Release();
        return;
    }
    ok(FAILED(hr) && !device, "A device without a Vulkan instance gave %#lx\n", hr);
    FreeLibrary(bridge);
    ok(GetModuleHandleW(D3D12VK_DLL_NAME) == NULL, "The bridge stays loaded without a shared instance\n");

    refuse(FALSE);
    hr = CreateBridgeDevice(factory, &device, &bridge);
    ok(hr == S_OK && device, "The device after the failure gave %#lx\n", hr);
    if (device)
        device->Release();
    if (bridge)
        FreeLibrary(bridge);
    if (device)
    {
        ok(GetModuleHandleW(D3D12VK_DLL_NAME) != NULL, "The bridge was unloaded while it keeps the instance\n");
    }
    factory->Release();
}
