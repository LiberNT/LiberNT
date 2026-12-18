/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Four-tier driver dispatch, software D3D12 isolation, and bridge anti-loop guards
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#include "d3d12_apitest.h"
#include <d3dkmthk.h>
#include <dll/directx/d3d12vk.h>
#include <string.h>

typedef void *VK_INSTANCE;
typedef void *VK_PHYSICAL_DEVICE;
typedef int VK_RESULT;
typedef void (WINAPI *PFN_VK_VOID)(void);
typedef PFN_VK_VOID (WINAPI *PFN_VK_GET_INSTANCE_PROC_ADDR)(VK_INSTANCE, const char *);

struct vk_app_info_min
{
    UINT sType;
    const void *pNext;
    const char *pApplicationName;
    UINT applicationVersion;
    const char *pEngineName;
    UINT engineVersion;
    UINT apiVersion;
};

struct vk_instance_create_info_min
{
    UINT sType;
    const void *pNext;
    UINT flags;
    const struct vk_app_info_min *pApplicationInfo;
    UINT enabledLayerCount;
    const char *const *ppEnabledLayerNames;
    UINT enabledExtensionCount;
    const char *const *ppEnabledExtensionNames;
};

struct vk_pdev_props_min
{
    UINT apiVersion;
    UINT driverVersion;
    UINT vendorID;
    UINT deviceID;
    UINT deviceType;
    char deviceName[256];
    BYTE pipelineCacheUUID[16];
    BYTE padding[2048];
};

typedef VK_RESULT (WINAPI *PFN_VK_CREATE_INSTANCE)(const struct vk_instance_create_info_min *, const void *, VK_INSTANCE *);
typedef void (WINAPI *PFN_VK_DESTROY_INSTANCE)(VK_INSTANCE, const void *);
typedef VK_RESULT (WINAPI *PFN_VK_ENUM_PDEVS)(VK_INSTANCE, UINT *, VK_PHYSICAL_DEVICE *);
typedef void (WINAPI *PFN_VK_GET_PDEV_PROPS)(VK_PHYSICAL_DEVICE, struct vk_pdev_props_min *);

static const WCHAR *PathBaseName(const WCHAR *path)
{
    const WCHAR *base = path;
    for (const WCHAR *p = path; *p; ++p)
    {
        if (*p == L'\\' || *p == L'/')
            base = p + 1;
    }
    return base;
}

static void RunTierDispatch(void *)
{
    IDXGIFactory4 *factory = NULL;
    IDXGIAdapter1 *warp = NULL;
    DXGI_ADAPTER_DESC1 desc = {};
    HRESULT hr;

    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory4), reinterpret_cast<void **>(&factory));
    ok(SUCCEEDED(hr), "CreateDXGIFactory1 failed: %#lx\n", hr);
    if (FAILED(hr)) return;

    hr = factory->EnumWarpAdapter(__uuidof(IDXGIAdapter1), reinterpret_cast<void **>(&warp));
    ok(SUCCEEDED(hr), "EnumWarpAdapter failed: %#lx\n", hr);
    if (FAILED(hr))
    {
        factory->Release();
        return;
    }

    hr = warp->GetDesc1(&desc);
    ok(SUCCEEDED(hr), "WARP GetDesc1 failed: %#lx\n", hr);
    ok((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0,
            "WARP adapter missing DXGI_ADAPTER_FLAG_SOFTWARE (flags=%#x)\n", desc.Flags);

    D3DKMT_OPENADAPTERFROMLUID open = {};
    open.AdapterLuid = desc.AdapterLuid;
    NTSTATUS status = D3DKMTOpenAdapterFromLuid(&open);
    ok(status >= 0, "D3DKMTOpenAdapterFromLuid(WARP) failed: %#lx\n", status);
    if (status >= 0)
    {
        D3DKMT_UMDFILENAMEINFO umd = {};
        D3DKMT_QUERYADAPTERINFO query = {};
        umd.Version = KMTUMDVERSION_DX12;
        query.hAdapter = open.hAdapter;
        query.Type = KMTQAITYPE_UMDRIVERNAME;
        query.pPrivateDriverData = &umd;
        query.PrivateDriverDataSize = sizeof(umd);
        status = D3DKMTQueryAdapterInfo(&query);
        ok(status >= 0 && umd.UmdFileName[0] != 0,
                "WARP KMTUMDVERSION_DX12 missing (status=%#lx)\n", status);
        if (status >= 0 && umd.UmdFileName[0])
        {
            const WCHAR *base = PathBaseName(umd.UmdFileName);
            ok(_wcsicmp(base, L"d3d12vk.dll") != 0,
                    "WARP DX12 UMD must not be d3d12vk.dll (got %ls)\n", base);
        }
        D3DKMT_CLOSEADAPTER close = { open.hAdapter };
        D3DKMTCloseAdapter(&close);
    }

    ID3D12Device *device = NULL;
    hr = D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device),
            reinterpret_cast<void **>(&device));
    ok(SUCCEEDED(hr) && device != NULL, "D3D12CreateDevice(WARP) failed: %#lx\n", hr);

    ok(GetModuleHandleW(L"vulkan-1.dll") == NULL,
            "d3d12.dll on WARP unexpectedly loaded vulkan-1.dll\n");
    ok(GetModuleHandleW(L"vulkan_lvp.dll") == NULL,
            "d3d12.dll on WARP unexpectedly loaded vulkan_lvp.dll\n");
    ok(GetModuleHandleW(L"d3d12vk.dll") == NULL,
            "d3d12.dll on WARP unexpectedly loaded d3d12vk.dll\n");

    if (device)
    {
        struct d3d12_test_context ctx = {};
        D3D12_COMMAND_QUEUE_DESC qdesc = {};
        qdesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        ctx.device = device;
        hr = device->CreateCommandQueue(&qdesc, __uuidof(ID3D12CommandQueue),
                reinterpret_cast<void **>(&ctx.queue));
        ok(SUCCEEDED(hr), "CreateCommandQueue failed: %#lx\n", hr);
        hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                __uuidof(ID3D12CommandAllocator), reinterpret_cast<void **>(&ctx.allocator));
        ok(SUCCEEDED(hr), "CreateCommandAllocator failed: %#lx\n", hr);
        hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, ctx.allocator, NULL,
                __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&ctx.list));
        ok(SUCCEEDED(hr), "CreateCommandList failed: %#lx\n", hr);
        hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
                reinterpret_cast<void **>(&ctx.fence));
        ok(SUCCEEDED(hr), "CreateFence failed: %#lx\n", hr);
        ctx.event = CreateEventW(NULL, FALSE, FALSE, NULL);
        ok(ctx.event != NULL, "CreateEventW failed\n");

        D3D12_DESCRIPTOR_HEAP_DESC hdesc = {};
        hdesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hdesc.NumDescriptors = 1;
        hr = device->CreateDescriptorHeap(&hdesc, __uuidof(ID3D12DescriptorHeap),
                reinterpret_cast<void **>(&ctx.rtv_heap));
        ok(SUCCEEDED(hr), "CreateDescriptorHeap(RTV) failed: %#lx\n", hr);
        ctx.rtv_increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

        ID3D12Resource *rt = d3d12_test_create_target(device, DXGI_FORMAT_R8G8B8A8_UNORM);
        ok(rt != NULL, "d3d12_test_create_target failed\n");
        if (rt && ctx.queue && ctx.allocator && ctx.list && ctx.fence && ctx.event && ctx.rtv_heap)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE rtv = d3d12_test_rtv(&ctx, 0);
            device->CreateRenderTargetView(rt, NULL, rtv);
            const float color[4] = { 0x33 / 255.0f, 0x66 / 255.0f, 0x99 / 255.0f, 1.0f };
            ctx.list->ClearRenderTargetView(rtv, color, 0, NULL);
            ok(d3d12_test_execute(&ctx, ctx.list, D3D12_TEST_WAIT), "ClearRenderTargetView execute failed\n");

            DWORD pixel = 0;
            ok(d3d12_test_read_texel(&ctx, rt, D3D12_RESOURCE_STATE_RENDER_TARGET, 4, 4, &pixel),
                    "Readback on WARP D3D12 failed\n");
            ok(pixel == 0xff996633u, "Expected cleared pixel 0xff996633, got 0x%08lx\n", pixel);
        }

        if (rt) rt->Release();
        if (ctx.rtv_heap) ctx.rtv_heap->Release();
        if (ctx.event) CloseHandle(ctx.event);
        if (ctx.fence) ctx.fence->Release();
        if (ctx.list) ctx.list->Release();
        if (ctx.allocator) ctx.allocator->Release();
        if (ctx.queue) ctx.queue->Release();
        device->Release();
    }

    HMODULE d3d12vk_mod = LoadLibraryW(D3D12VK_DLL_NAME);
    if (d3d12vk_mod)
    {
        PFN_D3D12VK_CREATE_DEVICE create_vk = reinterpret_cast<PFN_D3D12VK_CREATE_DEVICE>(
                GetProcAddress(d3d12vk_mod, D3D12VK_CREATE_DEVICE_NAME));
        ok(create_vk != NULL, "d3d12vk.dll missing D3D12VkCreateDevice export\n");
        if (create_vk)
        {
            ID3D12Device *vk_dev = NULL;
            hr = create_vk(warp, D3D_FEATURE_LEVEL_11_0, FALSE,
                    D3D12_DRED_ENABLEMENT_SYSTEM_CONTROLLED,
                    D3D12_DRED_ENABLEMENT_SYSTEM_CONTROLLED,
                    0, __uuidof(ID3D12Device), reinterpret_cast<void **>(&vk_dev));
            ok(hr == DXGI_ERROR_UNSUPPORTED && vk_dev == NULL,
                    "d3d12vk must reject software adapter with DXGI_ERROR_UNSUPPORTED, got %#lx (dev=%p)\n",
                    hr, vk_dev);
            if (vk_dev) vk_dev->Release();
        }
        FreeLibrary(d3d12vk_mod);
    }

    HMODULE dzn_mod = LoadLibraryW(L"vulkan_dzn.dll");
    if (dzn_mod)
    {
        PFN_VK_GET_INSTANCE_PROC_ADDR gipa = reinterpret_cast<PFN_VK_GET_INSTANCE_PROC_ADDR>(
                GetProcAddress(dzn_mod, "vk_icdGetInstanceProcAddr"));
        ok(gipa != NULL, "vulkan_dzn.dll missing vk_icdGetInstanceProcAddr\n");
        if (gipa)
        {
            PFN_VK_CREATE_INSTANCE create_inst = reinterpret_cast<PFN_VK_CREATE_INSTANCE>(
                    gipa(NULL, "vkCreateInstance"));
            if (create_inst)
            {
                struct vk_app_info_min app = {};
                app.sType = 0;
                app.pApplicationName = "tier_dispatch";
                app.apiVersion = (1u << 22) | (1u << 12);
                struct vk_instance_create_info_min ici = {};
                ici.sType = 1;
                ici.pApplicationInfo = &app;
                char prev_dzn_debug[128] = {};
                DWORD had_dzn_debug = GetEnvironmentVariableA("DZN_DEBUG", prev_dzn_debug, sizeof(prev_dzn_debug));
                SetEnvironmentVariableA("DZN_DEBUG", "experimental");
                VK_INSTANCE inst = NULL;
                VK_RESULT vres = create_inst(&ici, NULL, &inst);
                SetEnvironmentVariableA("DZN_DEBUG", had_dzn_debug ? prev_dzn_debug : NULL);
                ok(vres == 0 && inst != NULL, "Dozen vkCreateInstance failed: %d\n", vres);
                if (vres == 0 && inst)
                {
                    PFN_VK_ENUM_PDEVS enum_pdevs = reinterpret_cast<PFN_VK_ENUM_PDEVS>(
                            gipa(inst, "vkEnumeratePhysicalDevices"));
                    PFN_VK_GET_PDEV_PROPS get_props = reinterpret_cast<PFN_VK_GET_PDEV_PROPS>(
                            gipa(inst, "vkGetPhysicalDeviceProperties"));
                    PFN_VK_DESTROY_INSTANCE destroy_inst = reinterpret_cast<PFN_VK_DESTROY_INSTANCE>(
                            gipa(inst, "vkDestroyInstance"));
                    if (enum_pdevs && get_props)
                    {
                        UINT count = 0;
                        vres = enum_pdevs(inst, &count, NULL);
                        ok(vres == 0, "Dozen vkEnumeratePhysicalDevices(count) failed: %d\n", vres);
                        if (vres == 0 && count > 0)
                        {
                            VK_PHYSICAL_DEVICE pdevs[8] = {};
                            if (count > 8) count = 8;
                            vres = enum_pdevs(inst, &count, pdevs);
                            ok(vres == 0 || vres == 5, "Dozen vkEnumeratePhysicalDevices failed: %d\n", vres);
                            for (UINT i = 0; i < count; ++i)
                            {
                                struct vk_pdev_props_min props = {};
                                get_props(pdevs[i], &props);
                                ok(props.deviceType != 4,
                                        "Dozen must never expose a CPU/software device (%s)\n", props.deviceName);
                                ok(strstr(props.deviceName, "Basic Render") == NULL,
                                        "Dozen must never wrap BasicRender (%s)\n", props.deviceName);
                            }
                        }
                    }
                    if (destroy_inst) destroy_inst(inst, NULL);
                }
            }
        }
        FreeLibrary(dzn_mod);
    }

    HMODULE vk_mod = LoadLibraryW(L"vulkan-1.dll");
    if (vk_mod)
    {
        PFN_VK_GET_INSTANCE_PROC_ADDR gipa = reinterpret_cast<PFN_VK_GET_INSTANCE_PROC_ADDR>(
                GetProcAddress(vk_mod, "vkGetInstanceProcAddr"));
        ok(gipa != NULL, "vulkan-1.dll missing vkGetInstanceProcAddr\n");
        if (gipa)
        {
            PFN_VK_CREATE_INSTANCE create_inst = reinterpret_cast<PFN_VK_CREATE_INSTANCE>(
                    gipa(NULL, "vkCreateInstance"));
            if (create_inst)
            {
                struct vk_app_info_min app = {};
                app.sType = 0;
                app.pApplicationName = "tier_dispatch_loader";
                app.apiVersion = (1u << 22) | (1u << 12);
                struct vk_instance_create_info_min ici = {};
                ici.sType = 1;
                ici.pApplicationInfo = &app;
                VK_INSTANCE inst = NULL;
                VK_RESULT vres = create_inst(&ici, NULL, &inst);
                ok(vres == 0 && inst != NULL, "vulkan-1 vkCreateInstance failed: %d\n", vres);
                if (vres == 0 && inst)
                {
                    PFN_VK_ENUM_PDEVS enum_pdevs = reinterpret_cast<PFN_VK_ENUM_PDEVS>(
                            gipa(inst, "vkEnumeratePhysicalDevices"));
                    PFN_VK_GET_PDEV_PROPS get_props = reinterpret_cast<PFN_VK_GET_PDEV_PROPS>(
                            gipa(inst, "vkGetPhysicalDeviceProperties"));
                    PFN_VK_DESTROY_INSTANCE destroy_inst = reinterpret_cast<PFN_VK_DESTROY_INSTANCE>(
                            gipa(inst, "vkDestroyInstance"));
                    if (enum_pdevs && get_props)
                    {
                        UINT count = 0;
                        vres = enum_pdevs(inst, &count, NULL);
                        ok(vres == 0 && count >= 1,
                           "vulkan-1 vkEnumeratePhysicalDevices returned %d (count=%u)\n", vres, count);
                        if (vres == 0 && count > 0)
                        {
                            VK_PHYSICAL_DEVICE pdevs[8] = {};
                            if (count > 8) count = 8;
                            vres = enum_pdevs(inst, &count, pdevs);
                            ok((vres == 0 || vres == 5) && count >= 1,
                               "vulkan-1 vkEnumeratePhysicalDevices failed: %d\n", vres);
                            for (UINT i = 0; i < count; ++i)
                            {
                                struct vk_pdev_props_min props = {};
                                get_props(pdevs[i], &props);
                                ok(props.deviceName[0] != '\0', "vulkan-1 device %u has empty name\n", i);
                                trace("vulkan-1[%u] ptr=%u device=\"%s\" type=%u\n",
                                      i, (unsigned)(sizeof(void *) * 8), props.deviceName, props.deviceType);
                            }
                        }
                    }
                    if (destroy_inst) destroy_inst(inst, NULL);
                }
            }
        }
        FreeLibrary(vk_mod);
    }

    warp->Release();
    factory->Release();
}

START_TEST(tier_dispatch)
{
    d3d12_test_bounded("tier_dispatch", RunTierDispatch, NULL, D3D12_TEST_BUDGET);
}
