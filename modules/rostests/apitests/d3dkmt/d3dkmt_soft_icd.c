/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify BasicRender software OpenGL/Vulkan ICD discovery on native and WoW64
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "precomp.h"
#include <winreg.h>
#include <stdint.h>

typedef uint32_t VK_FLAGS;
typedef int32_t VK_RESULT;
typedef void *VK_INSTANCE;
typedef void *VK_PHYSICAL_DEVICE;
typedef void *VK_DEVICE;
typedef void *VK_QUEUE;

typedef struct _VK_APPLICATION_INFO
{
    int sType;
    const void *pNext;
    const char *pApplicationName;
    uint32_t applicationVersion;
    const char *pEngineName;
    uint32_t engineVersion;
    uint32_t apiVersion;
} VK_APPLICATION_INFO;

typedef struct _VK_INSTANCE_CREATE_INFO
{
    int sType;
    const void *pNext;
    VK_FLAGS flags;
    const VK_APPLICATION_INFO *pApplicationInfo;
    uint32_t enabledLayerCount;
    const char *const *ppEnabledLayerNames;
    uint32_t enabledExtensionCount;
    const char *const *ppEnabledExtensionNames;
} VK_INSTANCE_CREATE_INFO;

typedef struct _VK_PHYSICAL_DEVICE_PROPERTIES
{
    uint32_t apiVersion;
    uint32_t driverVersion;
    uint32_t vendorID;
    uint32_t deviceID;
    uint32_t deviceType;
    char deviceName[256];
    uint8_t pipelineCacheUUID[16];
    uint8_t padding[1024];
} VK_PHYSICAL_DEVICE_PROPERTIES;

typedef struct _VK_DEVICE_QUEUE_CREATE_INFO
{
    int sType;
    const void *pNext;
    VK_FLAGS flags;
    uint32_t queueFamilyIndex;
    uint32_t queueCount;
    const float *pQueuePriorities;
} VK_DEVICE_QUEUE_CREATE_INFO;

typedef struct _VK_DEVICE_CREATE_INFO
{
    int sType;
    const void *pNext;
    VK_FLAGS flags;
    uint32_t queueCreateInfoCount;
    const VK_DEVICE_QUEUE_CREATE_INFO *pQueueCreateInfos;
    uint32_t enabledLayerCount;
    const char *const *ppEnabledLayerNames;
    uint32_t enabledExtensionCount;
    const char *const *ppEnabledExtensionNames;
    const void *pEnabledFeatures;
} VK_DEVICE_CREATE_INFO;

typedef struct _VK_QREG_BUFFER
{
    D3DDDI_QUERYREGISTRY_INFO Info;
    WCHAR Extra[2 * MAX_PATH];
} VK_QREG_BUFFER;

typedef VK_RESULT (WINAPI *PFN_VK_CREATE_INSTANCE)(const VK_INSTANCE_CREATE_INFO *, const void *, VK_INSTANCE *);
typedef void (WINAPI *PFN_VK_DESTROY_INSTANCE)(VK_INSTANCE, const void *);
typedef VK_RESULT (WINAPI *PFN_VK_ENUM_PHYS_DEVS)(VK_INSTANCE, uint32_t *, VK_PHYSICAL_DEVICE *);
typedef void (WINAPI *PFN_VK_GET_PHYS_DEV_PROPS)(VK_PHYSICAL_DEVICE, VK_PHYSICAL_DEVICE_PROPERTIES *);
typedef VK_RESULT (WINAPI *PFN_VK_CREATE_DEVICE)(VK_PHYSICAL_DEVICE, const VK_DEVICE_CREATE_INFO *, const void *, VK_DEVICE *);
typedef void (WINAPI *PFN_VK_DESTROY_DEVICE)(VK_DEVICE, const void *);
typedef void (WINAPI *PFN_VK_GET_DEVICE_QUEUE)(VK_DEVICE, uint32_t, uint32_t, VK_QUEUE *);

static BOOL
QueryVulkanManifestPath(
    PFND3DKMT_QUERYADAPTERINFO pfnQueryAdapterInfo,
    D3DKMT_HANDLE hAdapter,
    PCWSTR ValueName,
    WCHAR *OutPath,
    SIZE_T OutChars)
{
    static const ULONG Types[2] = { REG_MULTI_SZ, REG_SZ };
    ULONG Index;

    OutPath[0] = UNICODE_NULL;
    for (Index = 0; Index < ARRAYSIZE(Types); ++Index)
    {
        VK_QREG_BUFFER Buffer;
        D3DKMT_QUERYADAPTERINFO Query;
        NTSTATUS Status;

        memset(&Buffer, 0, sizeof(Buffer));
        Buffer.Info.QueryType = D3DDDI_QUERYREGISTRY_ADAPTERKEY;
        Buffer.Info.QueryFlags.TranslatePath = 1;
        Buffer.Info.ValueType = Types[Index];
        wcsncpy(Buffer.Info.ValueName, ValueName, ARRAYSIZE(Buffer.Info.ValueName) - 1);

        memset(&Query, 0, sizeof(Query));
        Query.hAdapter = hAdapter;
        Query.Type = KMTQAITYPE_QUERYREGISTRY;
        Query.pPrivateDriverData = &Buffer;
        Query.PrivateDriverDataSize = sizeof(Buffer);

        Status = pfnQueryAdapterInfo(&Query);
        if (NT_SUCCESS(Status) &&
            Buffer.Info.Status == D3DDDI_QUERYREGISTRY_STATUS_SUCCESS &&
            Buffer.Info.OutputString[0] != UNICODE_NULL)
        {
            wcsncpy(OutPath, Buffer.Info.OutputString, OutChars - 1);
            OutPath[OutChars - 1] = UNICODE_NULL;
            return TRUE;
        }
    }
    return FALSE;
}

START_TEST(soft_icd)
{
    HMODULE Gdi32;
    HMODULE Vulkan;
    PFND3DKMT_ENUMADAPTERS2 pfnEnumAdapters2;
    PFND3DKMT_QUERYADAPTERINFO pfnQueryAdapterInfo;
    PFND3DKMT_CLOSEADAPTER pfnCloseAdapter;
    D3DKMT_ENUMADAPTERS2 EnumAdapters;
    D3DKMT_ADAPTERINFO Adapters[16];
    BOOL Wow64 = FALSE;
    BOOL FoundSoftwareRender = FALSE;
    BOOL FoundSoftwareVulkan = FALSE;
    BOOL FoundHardwareRender = FALSE;
    ULONG Index;

    IsWow64Process(GetCurrentProcess(), &Wow64);
    trace("soft_icd: ptr=%u wow64=%d\n", (unsigned)sizeof(void *), (int)Wow64);

    Gdi32 = LoadLibraryW(L"gdi32.dll");
    ok(Gdi32 != NULL, "LoadLibrary(gdi32.dll) failed: %lu\n", GetLastError());
    if (!Gdi32)
        return;

    pfnEnumAdapters2 = (PFND3DKMT_ENUMADAPTERS2)GetProcAddress(Gdi32, "D3DKMTEnumAdapters2");
    pfnQueryAdapterInfo = (PFND3DKMT_QUERYADAPTERINFO)GetProcAddress(Gdi32, "D3DKMTQueryAdapterInfo");
    pfnCloseAdapter = (PFND3DKMT_CLOSEADAPTER)GetProcAddress(Gdi32, "D3DKMTCloseAdapter");
    if (!pfnEnumAdapters2 || !pfnQueryAdapterInfo || !pfnCloseAdapter)
    {
        skip("D3DKMT adapter query entrypoints unavailable\n");
        FreeLibrary(Gdi32);
        return;
    }

    memset(&EnumAdapters, 0, sizeof(EnumAdapters));
    memset(Adapters, 0, sizeof(Adapters));
    EnumAdapters.NumAdapters = ARRAYSIZE(Adapters);
    EnumAdapters.pAdapters = Adapters;
    ok(NT_SUCCESS(pfnEnumAdapters2(&EnumAdapters)) && EnumAdapters.NumAdapters > 0,
       "D3DKMTEnumAdapters2 returned %lu adapters\n", EnumAdapters.NumAdapters);

    for (Index = 0; Index < EnumAdapters.NumAdapters && Index < ARRAYSIZE(Adapters); ++Index)
    {
        D3DKMT_ADAPTERTYPE AdapterType;
        D3DKMT_QUERYADAPTERINFO Query;
        D3DKMT_CLOSEADAPTER Close;

        memset(&AdapterType, 0, sizeof(AdapterType));
        memset(&Query, 0, sizeof(Query));
        Query.hAdapter = Adapters[Index].hAdapter;
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &AdapterType;
        Query.PrivateDriverDataSize = sizeof(AdapterType);
        if (NT_SUCCESS(pfnQueryAdapterInfo(&Query)))
        {
            if (AdapterType.RenderSupported && !AdapterType.SoftwareDevice)
            {
                FoundHardwareRender = TRUE;
            }
            else if (AdapterType.RenderSupported && AdapterType.SoftwareDevice)
            {
                WCHAR ManifestPath[MAX_PATH];
                D3DKMT_OPENGLINFO GlInfo;
                PCWSTR VkValueName = Wow64 ? L"VulkanDriverNameWow" : L"VulkanDriverName";

                FoundSoftwareRender = TRUE;
                if (QueryVulkanManifestPath(pfnQueryAdapterInfo, Adapters[Index].hAdapter,
                                            VkValueName, ManifestPath, ARRAYSIZE(ManifestPath)))
                {
                    DWORD Attrs = GetFileAttributesW(ManifestPath);
                    FoundSoftwareVulkan = TRUE;
                    trace("BasicRender %ls -> '%ls' (attrs=0x%lx)\n", VkValueName, ManifestPath, Attrs);
                    ok(wcschr(ManifestPath, L'%') == NULL,
                       "Translated VulkanDriverName still contains unexpanded env token: %ls\n",
                       ManifestPath);
                    ok(Attrs != INVALID_FILE_ATTRIBUTES,
                       "BasicRender Vulkan manifest does not exist: %ls\n", ManifestPath);
                }

                memset(&GlInfo, 0, sizeof(GlInfo));
                memset(&Query, 0, sizeof(Query));
                Query.hAdapter = Adapters[Index].hAdapter;
                Query.Type = KMTQAITYPE_UMOPENGLINFO;
                Query.pPrivateDriverData = &GlInfo;
                Query.PrivateDriverDataSize = sizeof(GlInfo);
                if (NT_SUCCESS(pfnQueryAdapterInfo(&Query)))
                {
                    trace("BasicRender UMOPENGLINFO -> '%ls' ver=%lu flags=0x%lx\n",
                          GlInfo.UmdOpenGlIcdFileName, GlInfo.Version, GlInfo.Flags);
                    if (FoundSoftwareVulkan)
                        ok(GlInfo.UmdOpenGlIcdFileName[0] != UNICODE_NULL,
                           "BasicRender UMOPENGLINFO returned empty DLL name\n");
                }
            }
        }

        Close.hAdapter = Adapters[Index].hAdapter;
        pfnCloseAdapter(&Close);
    }

    ok(FoundSoftwareRender, "Expected a software render adapter (BasicRender)\n");
    if (!FoundSoftwareVulkan)
    {
        trace("BasicRender has no VulkanDriverName (expected on stock Windows 11)\n");
    }

    SetEnvironmentVariableW(L"VK_ADD_DRIVER_FILES", NULL);
    SetEnvironmentVariableW(L"VK_DRIVER_FILES", NULL);
    SetEnvironmentVariableW(L"VK_ICD_FILENAMES", NULL);

    Vulkan = LoadLibraryW(L"vulkan-1.dll");
    if (!Vulkan)
    {
        skip("vulkan-1.dll not installed (%lu)\n", GetLastError());
        FreeLibrary(Gdi32);
        return;
    }

    {
        WCHAR LoaderPath[MAX_PATH];
        PFN_VK_CREATE_INSTANCE pCreateInstance;
        PFN_VK_DESTROY_INSTANCE pDestroyInstance;
        PFN_VK_ENUM_PHYS_DEVS pEnumPhysDevs;
        PFN_VK_GET_PHYS_DEV_PROPS pGetPhysDevProps;
        PFN_VK_CREATE_DEVICE pCreateDevice;
        PFN_VK_DESTROY_DEVICE pDestroyDevice;
        PFN_VK_GET_DEVICE_QUEUE pGetDeviceQueue;
        VK_APPLICATION_INFO AppInfo;
        VK_INSTANCE_CREATE_INFO InstanceInfo;
        VK_INSTANCE Instance = NULL;
        VK_RESULT Result;
        uint32_t Count = 0;

        LoaderPath[0] = UNICODE_NULL;
        GetModuleFileNameW(Vulkan, LoaderPath, ARRAYSIZE(LoaderPath));
        trace("vulkan-1.dll loaded from '%ls'\n", LoaderPath);

        pCreateInstance = (PFN_VK_CREATE_INSTANCE)GetProcAddress(Vulkan, "vkCreateInstance");
        pDestroyInstance = (PFN_VK_DESTROY_INSTANCE)GetProcAddress(Vulkan, "vkDestroyInstance");
        pEnumPhysDevs = (PFN_VK_ENUM_PHYS_DEVS)GetProcAddress(Vulkan, "vkEnumeratePhysicalDevices");
        pGetPhysDevProps = (PFN_VK_GET_PHYS_DEV_PROPS)GetProcAddress(Vulkan, "vkGetPhysicalDeviceProperties");
        pCreateDevice = (PFN_VK_CREATE_DEVICE)GetProcAddress(Vulkan, "vkCreateDevice");
        pDestroyDevice = (PFN_VK_DESTROY_DEVICE)GetProcAddress(Vulkan, "vkDestroyDevice");
        pGetDeviceQueue = (PFN_VK_GET_DEVICE_QUEUE)GetProcAddress(Vulkan, "vkGetDeviceQueue");

        ok(pCreateInstance && pDestroyInstance && pEnumPhysDevs && pGetPhysDevProps &&
           pCreateDevice && pDestroyDevice && pGetDeviceQueue,
           "vulkan-1.dll missing core Vulkan exports\n");

        if (pCreateInstance && pDestroyInstance && pEnumPhysDevs && pGetPhysDevProps &&
            pCreateDevice && pDestroyDevice && pGetDeviceQueue)
        {
            memset(&AppInfo, 0, sizeof(AppInfo));
            AppInfo.sType = 0;
            AppInfo.pApplicationName = "d3dkmt_soft_icd";
            AppInfo.applicationVersion = 1;
            AppInfo.pEngineName = "apitest";
            AppInfo.engineVersion = 1;
            AppInfo.apiVersion = (1u << 22) | (1u << 12);

            memset(&InstanceInfo, 0, sizeof(InstanceInfo));
            InstanceInfo.sType = 1;
            InstanceInfo.pApplicationInfo = &AppInfo;

            Result = pCreateInstance(&InstanceInfo, NULL, &Instance);
            ok(Result == 0 && Instance != NULL, "vkCreateInstance failed: %d\n", Result);
            if (Result == 0 && Instance != NULL)
            {
                Result = pEnumPhysDevs(Instance, &Count, NULL);
                ok(Result == 0, "vkEnumeratePhysicalDevices(count) failed: %d\n", Result);
                trace("vkEnumeratePhysicalDevices count=%u (hw_render=%d sw_vk=%d)\n",
                      Count, (int)FoundHardwareRender, (int)FoundSoftwareVulkan);
                if (FoundSoftwareVulkan || FoundHardwareRender)
                    ok(Count > 0, "Expected at least one Vulkan physical device\n");

                if (Count > 0)
                {
                    VK_PHYSICAL_DEVICE Devices[8];
                    uint32_t Fetch = Count > ARRAYSIZE(Devices) ? ARRAYSIZE(Devices) : Count;
                    BOOL SawCpu = FALSE;
                    uint32_t i;

                    memset(Devices, 0, sizeof(Devices));
                    Result = pEnumPhysDevs(Instance, &Fetch, Devices);
                    ok(Result == 0 || Result == 5, "vkEnumeratePhysicalDevices(list) failed: %d\n", Result);
                    for (i = 0; i < Fetch; ++i)
                    {
                        VK_PHYSICAL_DEVICE_PROPERTIES Props;
                        memset(&Props, 0, sizeof(Props));
                        pGetPhysDevProps(Devices[i], &Props);
                        trace("vk dev[%u]: '%s' type=%u api=%u.%u.%u vendor=0x%x device=0x%x\n",
                              i, Props.deviceName, Props.deviceType,
                              (Props.apiVersion >> 22) & 0x7fu,
                              (Props.apiVersion >> 12) & 0x3ffu,
                              Props.apiVersion & 0xfffu,
                              Props.vendorID, Props.deviceID);
                        if (Props.deviceType == 4)
                        {
                            SawCpu = TRUE;
                        }
                        else if (Props.deviceType == 1 || Props.deviceType == 2)
                        {
                            ok(!SawCpu, "Hardware Vulkan device '%s' appeared after CPU device\n",
                               Props.deviceName);
                        }
                    }

                    {
                        float Priority = 1.0f;
                        VK_DEVICE_QUEUE_CREATE_INFO QueueInfo;
                        VK_DEVICE_CREATE_INFO DeviceInfo;
                        VK_DEVICE Device = NULL;
                        VK_QUEUE Queue = NULL;

                        memset(&QueueInfo, 0, sizeof(QueueInfo));
                        QueueInfo.sType = 2;
                        QueueInfo.queueFamilyIndex = 0;
                        QueueInfo.queueCount = 1;
                        QueueInfo.pQueuePriorities = &Priority;

                        memset(&DeviceInfo, 0, sizeof(DeviceInfo));
                        DeviceInfo.sType = 3;
                        DeviceInfo.queueCreateInfoCount = 1;
                        DeviceInfo.pQueueCreateInfos = &QueueInfo;

                        Result = pCreateDevice(Devices[0], &DeviceInfo, NULL, &Device);
                        ok(Result == 0 && Device != NULL, "vkCreateDevice failed: %d\n", Result);
                        if (Result == 0 && Device != NULL)
                        {
                            pGetDeviceQueue(Device, 0, 0, &Queue);
                            ok(Queue != NULL, "vkGetDeviceQueue returned NULL\n");
                            pDestroyDevice(Device, NULL);
                        }
                    }
                }
                pDestroyInstance(Instance, NULL);
            }
        }
    }

    FreeLibrary(Vulkan);
    FreeLibrary(Gdi32);
}

static void CheckSoftwareEntries(UINT First)
{
    static const struct
    {
        PCWSTR Dll;
        PCSTR Entry;
    } Drivers[] = {
        { L"softgpud3d.dll", "OpenAdapter10_2" },
        { L"softgpud3d12.dll", "OpenAdapter12" },
        { L"vulkan_lvp.dll", "vk_icdNegotiateLoaderICDInterfaceVersion" },
        { L"mesa_llvmpipe.dll", "DrvCreateContext" },
    };
    HMODULE Modules[ARRAYSIZE(Drivers)] = {0}, Core = NULL;
    typedef void *(__cdecl *GET_STW_DEVICE)(void);
    typedef VK_RESULT (WINAPI *NEGOTIATE_VERSION)(uint32_t *);
    GET_STW_DEVICE GetDevice = NULL;
    NEGOTIATE_VERSION Negotiate = NULL;
    uint32_t Version = 7;
    UINT Index, Step;
    VK_RESULT Result;

    for (Step = 0; Step < ARRAYSIZE(Drivers); ++Step)
    {
        FARPROC Proc;
        HMODULE Current;

        Index = (First + Step) % ARRAYSIZE(Drivers);
        Modules[Index] = LoadLibraryExW(Drivers[Index].Dll, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        ok(Modules[Index] != NULL, "Loading %ls failed: %lu\n", Drivers[Index].Dll, GetLastError());
        if (!Modules[Index])
            goto Cleanup;
        Proc = GetProcAddress(Modules[Index], Drivers[Index].Entry);
        Current = GetModuleHandleW(L"mesa_swcore.dll");
        ok(Current && Proc && Proc == GetProcAddress(Current, Drivers[Index].Entry),
           "%s does not resolve to the shared core\n", Drivers[Index].Entry);
        if (!Proc || !Current)
            goto Cleanup;
        if (!Core)
        {
            Core = Current;
            GetDevice = (GET_STW_DEVICE)GetProcAddress(Core, "stw_get_device");
            ok(GetDevice != NULL, "Missing WGL device query\n");
            if (!GetDevice)
                goto Cleanup;
        }
        ok(Core == Current, "Core changed during load\n");
        ok(!!GetDevice() == !!Modules[3], "Wrong WGL state after loading %ls\n", Drivers[Index].Dll);
        if (Index == 2)
            Negotiate = (NEGOTIATE_VERSION)Proc;
    }

    FreeLibrary(Modules[3]);
    Modules[3] = NULL;
    if (Core != GetModuleHandleW(L"mesa_swcore.dll"))
    {
        ok(0, "WGL unload dropped the core while other drivers were live\n");
        goto Cleanup;
    }
    ok(GetDevice() == NULL, "WGL state survived unloading the ICD\n");
    FreeLibrary(Modules[First % 2]);
    Modules[First % 2] = NULL;
    if (Core == GetModuleHandleW(L"mesa_swcore.dll") && Negotiate)
    {
        Result = Negotiate(&Version);
        ok(Result == 0 && Version > 0 && Version <= 7, "ICD negotiation returned %d, version %u\n",
           Result, Version);
    }
    else
        ok(0, "Lost the Vulkan entry after D3D unload\n");

Cleanup:
    for (Index = 0; Index < ARRAYSIZE(Modules); ++Index)
        if (Modules[Index])
            FreeLibrary(Modules[Index]);
    ok(!GetModuleHandleW(L"mesa_swcore.dll"), "Shared core still loaded after last release\n");
}

START_TEST(soft_core)
{
    UINT First;

    if (!SearchPathW(NULL, L"mesa_swcore.dll", NULL, 0, NULL, NULL))
    {
        skip("No BasicRender shared core installed\n");
        return;
    }
    for (First = 0; First < 4; ++First)
        CheckSoftwareEntries(First);
}
