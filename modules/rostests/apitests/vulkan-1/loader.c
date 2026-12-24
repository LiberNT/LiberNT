/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the Vulkan loader makes of drivers and layers, and what it hands to them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include "loader_parts.h"
#include <wine/test.h>
#include "driver_objects.h"

#define FUNCS \
    X(vkGetInstanceProcAddr) X(vkGetDeviceProcAddr) X(vkCreateInstance) X(vkDestroyInstance) X(vkEnumerateInstanceVersion) \
    X(vkEnumerateInstanceExtensionProperties) X(vkEnumerateInstanceLayerProperties) X(vkEnumeratePhysicalDevices) \
    X(vkEnumeratePhysicalDeviceGroups) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceProperties2) \
    X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkEnumerateDeviceExtensionProperties) X(vkEnumerateDeviceLayerProperties) \
    X(vkCreateDevice) X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkQueueWaitIdle) X(vkAllocateCommandBuffers) X(vkEndCommandBuffer) \
    X(vkCreateWin32SurfaceKHR) X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceSupportKHR) \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
    X(vkGetPhysicalDeviceSurfacePresentModesKHR) X(vkGetPhysicalDeviceWin32PresentationSupportKHR) \
    X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) \
    X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceFormatProperties2) X(vkGetPhysicalDeviceImageFormatProperties2) \
    X(vkGetPhysicalDeviceQueueFamilyProperties2) X(vkGetPhysicalDeviceMemoryProperties2) \
    X(vkGetPhysicalDeviceSparseImageFormatProperties2)

#define X(name) static PFN_##name p##name;
FUNCS
#undef X

static char Lines[512][384];
static ULONG LineCount;
static char Folder[MAX_PATH];
static VkInstanceCreateFlags CreateFlags;

static void __cdecl Log(const char *Format, ...)
{
    va_list Args;

    if (LineCount == ARRAYSIZE(Lines))
        return;
    va_start(Args, Format);
    _vsnprintf(Lines[LineCount], sizeof(Lines[0]) - 1, Format, Args);
    va_end(Args);
    trace("LOG %s\n", Lines[LineCount]);
    LineCount++;
}

static PART_CONFIG *Part(const char *File, const char *Name, uint32_t ApiVersion)
{
    char Path[MAX_PATH + 16];
    HMODULE Module;
    PART_CONFIG *Config;

    sprintf(Path, "%s\\%s", Folder, File);
    Module = LoadLibraryA(Path);
    Config = Module ? (PART_CONFIG *)GetProcAddress(Module, "PartConfig") : NULL;
    ok(Config != NULL, "%s: error %lu\n", Path, GetLastError());
    if (!Config)
        ExitProcess(1);
    Config->Log = Log;
    strcpy(Config->Name, Name);
    Config->Interface = 7;
    Config->ApiVersion = ApiVersion;
    Config->DeviceCount = 1;
    Config->DeviceType = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    return Config;
}

static void SetNames(const char **Names, const char *A, const char *B, const char *C, const char *D)
{
    Names[0] = A;
    Names[1] = B;
    Names[2] = C;
    Names[3] = D;
}

static PART_CONFIG *DriverA(void)
{
    PART_CONFIG *Config = Part("a.dll", "A", VK_API_VERSION_1_3);

    Config->DeviceCount = 2;
    Config->DeviceId = 0x10;
    SetNames(Config->InstanceExtensions, "VK_KHR_surface", "VK_KHR_win32_surface", "VK_TEST_private", "VK_KHR_get_physical_device_properties2");
    SetNames(Config->DeviceExtensions, "VK_KHR_swapchain", "VK_TEST_device", NULL, NULL);
    return Config;
}

static PART_CONFIG *DriverB(void)
{
    PART_CONFIG *Config = Part("b.dll", "B", VK_API_VERSION_1_2);

    Config->DeviceId = 0x20;
    SetNames(Config->InstanceExtensions, "VK_KHR_surface", "VK_KHR_win32_surface", "VK_KHR_get_surface_capabilities2", NULL);
    SetNames(Config->DeviceExtensions, "VK_KHR_swapchain", NULL, NULL, NULL);
    return Config;
}

static void ListExtensions(const char *Layer)
{
    VkExtensionProperties Properties[64];
    char Text[1024] = "";
    uint32_t Count = 0, Filled = ARRAYSIZE(Properties), i;
    VkResult Result, Second;

    Result = pvkEnumerateInstanceExtensionProperties(Layer, &Count, NULL);
    if (Result != VK_SUCCESS)
    {
        Log("instance extensions of %s: %d", Layer ? Layer : "all", Result);
        return;
    }
    Second = pvkEnumerateInstanceExtensionProperties(Layer, &Filled, Properties);
    for (i = 0; Second == VK_SUCCESS && i < Filled; i++)
        sprintf(Text + strlen(Text), " %s", Properties[i].extensionName);
    Log("instance extensions of %s: %d %d, %s,%s", Layer ? Layer : "all", Result, Second, Count == Filled ? "same count" : "other count", Text);
}

static void ListLayers(void)
{
    VkLayerProperties Properties[16];
    uint32_t Count = 0, Filled = ARRAYSIZE(Properties), i;
    VkResult Result = pvkEnumerateInstanceLayerProperties(&Count, NULL);

    Log("layers: %d, %u", Result, Count);
    if (pvkEnumerateInstanceLayerProperties(&Filled, Properties) != VK_SUCCESS)
        return;
    for (i = 0; i < Filled; i++)
    {
        Log("layer %s spec %u.%u version %u: %s", Properties[i].layerName, VK_API_VERSION_MAJOR(Properties[i].specVersion),
            VK_API_VERSION_MINOR(Properties[i].specVersion), Properties[i].implementationVersion, Properties[i].description);
    }
}

static VkInstance Create(uint32_t Api, const char *Extension, const char *Extension2, const char *Layer, const void *Next)
{
    VkApplicationInfo Application = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo Info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    const char *Extensions[2] = { Extension, Extension2 };
    VkInstance Created = VK_NULL_HANDLE;
    VkResult Result;

    Application.apiVersion = Api;
    Info.pNext = Next;
    Info.flags = CreateFlags;
    Info.pApplicationInfo = &Application;
    Info.enabledExtensionCount = Extension ? Extension2 ? 2 : 1 : 0;
    Info.ppEnabledExtensionNames = Extensions;
    Info.enabledLayerCount = Layer ? 1 : 0;
    Info.ppEnabledLayerNames = &Layer;
    Result = pvkCreateInstance(&Info, NULL, &Created);
    Log("create %u.%u %s %s: %d %s", VK_API_VERSION_MAJOR(Api), VK_API_VERSION_MINOR(Api), Extension ? Extension : "-",
        Layer ? Layer : "-", Result, Created ? "instance" : "nothing");
    return Result == VK_SUCCESS ? Created : VK_NULL_HANDLE;
}

static void Destroy(VkInstance Instance)
{
    if (!Instance)
        return;
    pvkDestroyInstance(Instance, NULL);
    Log("destroyed");
}

static uint32_t ListDevices(VkInstance Instance, VkPhysicalDevice *Devices, uint32_t Max)
{
    VkPhysicalDeviceProperties Properties;
    uint32_t Count = 0, i;
    VkResult Result = pvkEnumeratePhysicalDevices(Instance, &Count, NULL), Second;
    uint32_t Filled = Max;

    memset(Devices, 0, Max * sizeof(*Devices));
    Second = pvkEnumeratePhysicalDevices(Instance, &Filled, Devices);
    Log("devices: %d %u, %d %u", Result, Count, Second, Filled);
    if (Second < 0)
        return 0;
    for (i = 0; i < Filled; i++)
    {
        pvkGetPhysicalDeviceProperties(Devices[i], &Properties);
        Log("device %u: %s id %x api %u.%u", i, Properties.deviceName, Properties.deviceID,
            VK_API_VERSION_MAJOR(Properties.apiVersion), VK_API_VERSION_MINOR(Properties.apiVersion));
    }
    return Filled;
}

static VkDevice CreateDevice(VkPhysicalDevice Physical, const char *Extension, const char *Layer, const void *Next)
{
    static const float Priority = 1.0f;
    VkDeviceQueueCreateInfo QueueInfo = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    VkDeviceCreateInfo Info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    VkDevice Created = VK_NULL_HANDLE;
    VkResult Result;

    QueueInfo.queueCount = 1;
    QueueInfo.pQueuePriorities = &Priority;
    Info.pNext = Next;
    Info.queueCreateInfoCount = 1;
    Info.pQueueCreateInfos = &QueueInfo;
    Info.enabledExtensionCount = Extension ? 1 : 0;
    Info.ppEnabledExtensionNames = &Extension;
    Info.enabledLayerCount = Layer ? 1 : 0;
    Info.ppEnabledLayerNames = &Layer;
    Result = pvkCreateDevice(Physical, &Info, NULL, &Created);
    Log("create device %s %s: %d", Extension ? Extension : "-", Layer ? Layer : "-", Result);
    return Result == VK_SUCCESS ? Created : VK_NULL_HANDLE;
}

static void UseDevice(VkDevice Device)
{
    VkCommandBufferAllocateInfo Info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    PFN_vkQueueWaitIdle Wait;
    VkCommandBuffer Buffer;
    VkQueue Queue;

    pvkGetDeviceQueue(Device, 0, 0, &Queue);
    pvkQueueWaitIdle(Queue);
    Wait = (PFN_vkQueueWaitIdle)pvkGetDeviceProcAddr(Device, "vkQueueWaitIdle");
    Wait(Queue);
    Info.commandBufferCount = 1;
    pvkAllocateCommandBuffers(Device, &Info, &Buffer);
    pvkEndCommandBuffer(Buffer);
}

static void ListFunctions(VkInstance Instance, VkDevice Device, const char *const *Names, ULONG Count)
{
    HMODULE Loader = GetModuleHandleA("vulkan-1.dll");
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        PFN_vkVoidFunction Found = Device ? pvkGetDeviceProcAddr(Device, Names[i]) : pvkGetInstanceProcAddr(Instance, Names[i]);

        (void)Loader;
        Log("%s %s: %s", Device ? "device function" : Instance ? "instance function" : "global function", Names[i], Found ? "yes" : "no");
    }
}

static const char *const InstanceNames[] =
{
    "vkGetInstanceProcAddr", "vkCreateInstance", "vkEnumerateInstanceVersion", "vkEnumerateInstanceExtensionProperties",
    "vkEnumerateInstanceLayerProperties", "vkDestroyInstance", "vkEnumeratePhysicalDevices", "vkGetDeviceProcAddr",
    "vkEnumeratePhysicalDeviceGroups", "vkEnumeratePhysicalDeviceGroupsKHR", "vkGetPhysicalDeviceProperties2",
    "vkGetPhysicalDeviceProperties2KHR", "vkCreateDevice", "vkQueueWaitIdle", "vkCmdDraw", "vkCreateSwapchainKHR",
    "vkCreateWin32SurfaceKHR", "vkDestroySurfaceKHR", "vkGetPhysicalDeviceSurfaceSupportKHR", "vkCreateDebugUtilsMessengerEXT",
    "vkSubmitDebugUtilsMessageEXT", "vkCreateDebugReportCallbackEXT", "vkSetDebugUtilsObjectNameEXT", "vkCreateXlibSurfaceKHR",
    "vkCreateHeadlessSurfaceEXT", "vkGetPhysicalDevicePrivateTEST", "vkDevicePrivateTEST", "vkNothing", "",
};

static const char *const DeviceNames[] =
{
    "vkGetDeviceProcAddr", "vkDestroyDevice", "vkGetDeviceQueue", "vkGetDeviceQueue2", "vkQueueWaitIdle", "vkAllocateCommandBuffers",
    "vkCmdDraw", "vkCreateSwapchainKHR", "vkCreateSharedSwapchainsKHR", "vkSetDebugUtilsObjectNameEXT", "vkDebugMarkerSetObjectNameEXT",
    "vkGetInstanceProcAddr", "vkCreateInstance", "vkGetPhysicalDeviceProperties", "vkCreateDevice", "vkDevicePrivateTEST", "vkNothing", "",
};

static void CaseNone(void)
{
    ListExtensions(NULL);
    ListLayers();
    Create(VK_API_VERSION_1_0, NULL, NULL, NULL, NULL);
    Create(VK_API_VERSION_1_0, "VK_KHR_surface", NULL, NULL, NULL);
    Create(VK_API_VERSION_1_0, "VK_EXT_debug_utils", NULL, NULL, NULL);
    Create(VK_API_VERSION_1_0, NULL, NULL, "VK_LAYER_TEST_missing", NULL);
    ListFunctions(VK_NULL_HANDLE, VK_NULL_HANDLE, InstanceNames, ARRAYSIZE(InstanceNames));
}

static void CaseOne(void)
{
    VkExtensionProperties Some[2];
    VkPhysicalDevice Devices[4];
    VkInstance Instance;
    uint32_t Count, (VKAPI_CALL *Private)(void *, uint32_t);
    VkResult Result;
    VkDevice Device;

    DriverA();
    ListExtensions(NULL);
    ListExtensions("VK_LAYER_TEST_missing");
    ListExtensions("");
    Count = 1;
    Result = pvkEnumerateInstanceExtensionProperties(NULL, &Count, Some);
    Log("one extension: %d %u", Result, Count);
    Count = 0;
    Result = pvkEnumerateInstanceExtensionProperties(NULL, &Count, Some);
    Log("no extension: %d %u", Result, Count);

    Create(VK_API_VERSION_1_0, "VK_TEST_missing", NULL, NULL, NULL);
    Create(VK_API_VERSION_1_0, "VK_KHR_xlib_surface", NULL, NULL, NULL);
    Create(VK_API_VERSION_1_0, NULL, NULL, "VK_LAYER_TEST_missing", NULL);
    Destroy(Create(0, NULL, NULL, NULL, NULL));
    Destroy(Create(VK_API_VERSION_1_1, "VK_TEST_private", NULL, NULL, NULL));
    Destroy(Create(VK_MAKE_API_VERSION(0, 1, 9, 0), "VK_KHR_surface", "VK_KHR_win32_surface", NULL, NULL));
    Destroy(Create(VK_API_VERSION_1_0, "VK_EXT_debug_utils", "VK_KHR_surface", NULL, NULL));
    Destroy(Create(VK_API_VERSION_1_0, "VK_EXT_debug_report", NULL, NULL, NULL));
    Destroy(Create(VK_API_VERSION_1_0, "VK_KHR_portability_enumeration", NULL, NULL, NULL));

    for (Count = 0; Count < 5; Count++)
    {
        Instance = Create(VK_MAKE_API_VERSION(0, 1, Count, 0), NULL, NULL, NULL, NULL);
        if (!Instance)
            continue;
        ListFunctions(Instance, VK_NULL_HANDLE, InstanceNames, 5);
        Destroy(Instance);
    }

    Instance = Create(VK_API_VERSION_1_3, NULL, NULL, NULL, NULL);
    if (!Instance)
        return;
    ListFunctions(Instance, VK_NULL_HANDLE, InstanceNames, ARRAYSIZE(InstanceNames));
    Count = 1;
    Result = pvkEnumeratePhysicalDevices(Instance, &Count, Devices);
    Log("one device: %d %u", Result, Count);
    Count = 0;
    Result = pvkEnumeratePhysicalDevices(Instance, &Count, Devices);
    Log("no device: %d %u", Result, Count);
    if (ListDevices(Instance, Devices, 4) == 2)
    {
        Count = 9;
        Result = pvkEnumerateDeviceLayerProperties(Devices[0], &Count, NULL);
        Log("device layers: %d %u", Result, Count);
        Count = 9;
        Result = pvkEnumerateDeviceExtensionProperties(Devices[1], NULL, &Count, NULL);
        Log("device extensions: %d %u", Result, Count);
        Count = 9;
        Result = pvkEnumerateDeviceExtensionProperties(Devices[1], "VK_LAYER_TEST_missing", &Count, NULL);
        Log("device extensions of a missing layer: %d", Result);
        Private = (void *)pvkGetInstanceProcAddr(Instance, "vkGetPhysicalDevicePrivateTEST");
        if (Private)
            Log("private function: %u", Private(Devices[1], 5));
        CreateDevice(Devices[1], "VK_TEST_missing", NULL, NULL);
        Device = CreateDevice(Devices[1], NULL, "VK_LAYER_TEST_missing", NULL);
        if (Device)
            pvkDestroyDevice(Device, NULL);
        Device = CreateDevice(Devices[1], "VK_KHR_swapchain", NULL, NULL);
        if (Device)
        {
            UseDevice(Device);
            ListFunctions(Instance, Device, DeviceNames, ARRAYSIZE(DeviceNames));
            Private = (void *)pvkGetDeviceProcAddr(Device, "vkDevicePrivateTEST");
            if (Private)
                Log("private device function: %u", Private(Device, 5));
            Private = (void *)pvkGetInstanceProcAddr(Instance, "vkDevicePrivateTEST");
            if (Private)
                Log("private device function of the instance: %u", Private(Device, 6));
            pvkDestroyDevice(Device, NULL);
        }
    }
    Destroy(Instance);
    pvkDestroyInstance(VK_NULL_HANDLE, NULL);
    pvkDestroyDevice(VK_NULL_HANDLE, NULL);
}

static void ListGroups(VkInstance Instance)
{
    VkPhysicalDeviceGroupProperties Groups[4];
    VkPhysicalDeviceProperties Properties;
    uint32_t Count = 0, i, j;
    VkResult Result;

    Result = pvkEnumeratePhysicalDeviceGroups(Instance, &Count, NULL);
    Log("groups: %d %u", Result, Count);
    memset(Groups, 0, sizeof(Groups));
    for (i = 0; i < ARRAYSIZE(Groups); i++)
        Groups[i].sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GROUP_PROPERTIES;
    Count = ARRAYSIZE(Groups);
    Result = pvkEnumeratePhysicalDeviceGroups(Instance, &Count, Groups);
    Log("groups: %d %u", Result, Count);
    for (i = 0; Result == VK_SUCCESS && i < Count; i++)
    {
        for (j = 0; j < Groups[i].physicalDeviceCount; j++)
        {
            pvkGetPhysicalDeviceProperties(Groups[i].physicalDevices[j], &Properties);
            Log("group %u device %u: %s", i, j, Properties.deviceName);
        }
    }
    Count = 1;
    Result = pvkEnumeratePhysicalDeviceGroups(Instance, &Count, Groups);
    Log("one group: %d %u", Result, Count);
}

static void CaseOldDriver(void)
{
    PART_CONFIG *Config = DriverA();
    VkPhysicalDeviceProperties2 Properties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
    VkPhysicalDevice Devices[4];
    VkInstance Instance;

    Config->Interface = 5;
    Config->ApiVersion = VK_API_VERSION_1_0;
    Destroy(Create(VK_API_VERSION_1_0, NULL, NULL, NULL, NULL));
    Instance = Create(VK_API_VERSION_1_2, NULL, NULL, NULL, NULL);
    if (!Instance)
        return;
    if (ListDevices(Instance, Devices, 4))
    {
        pvkGetPhysicalDeviceProperties2(Devices[0], &Properties);
        Log("properties2: %s", Properties.properties.deviceName);
        ListGroups(Instance);
    }
    Destroy(Instance);
}

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return DefWindowProcA(Window, Message, WParam, LParam);
}

static HWND TestWindow(void)
{
    WNDCLASSA Class = { 0 };

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleA(NULL);
    Class.lpszClassName = "vkloader";
    RegisterClassA(&Class);
    return CreateWindowA("vkloader", "", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
}

static void UseSurface(VkInstance Instance, const VkPhysicalDevice *Devices, uint32_t DeviceCount)
{
    VkWin32SurfaceCreateInfoKHR Info = { VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
    VkSwapchainCreateInfoKHR ChainInfo = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    VkPhysicalDeviceSurfaceInfo2KHR Info2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR };
    VkSurfaceCapabilities2KHR Capabilities2 = { VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR };
    PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR GetCapabilities2;
    PFN_vkCreateSwapchainKHR CreateChain;
    VkSurfaceCapabilitiesKHR Capabilities;
    VkSurfaceKHR Surface = VK_NULL_HANDLE;
    VkSwapchainKHR Chain;
    VkBool32 Supported;
    uint32_t i, Count;
    VkResult Result;
    VkDevice Device;

    Info.hinstance = GetModuleHandleA(NULL);
    Info.hwnd = TestWindow();
    Result = pvkCreateWin32SurfaceKHR(Instance, &Info, NULL, &Surface);
    Log("surface: %d", Result);
    if (Result != VK_SUCCESS)
        return;
    GetCapabilities2 = (PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR)pvkGetInstanceProcAddr(Instance, "vkGetPhysicalDeviceSurfaceCapabilities2KHR");
    Log("capabilities2: %s", GetCapabilities2 ? "yes" : "no");
    for (i = 0; i < DeviceCount; i++)
    {
        Supported = VK_FALSE;
        Result = pvkGetPhysicalDeviceSurfaceSupportKHR(Devices[i], 0, Surface, &Supported);
        Log("device %u support: %d %u", i, Result, Supported);
        Result = pvkGetPhysicalDeviceSurfaceCapabilitiesKHR(Devices[i], Surface, &Capabilities);
        Log("device %u capabilities: %d %u", i, Result, Capabilities.minImageCount);
        Count = 0;
        Result = pvkGetPhysicalDeviceSurfaceFormatsKHR(Devices[i], Surface, &Count, NULL);
        Log("device %u formats: %d %u", i, Result, Count);
        Count = 0;
        Result = pvkGetPhysicalDeviceSurfacePresentModesKHR(Devices[i], Surface, &Count, NULL);
        Log("device %u modes: %d %u", i, Result, Count);
        Log("device %u win32: %u", i, pvkGetPhysicalDeviceWin32PresentationSupportKHR(Devices[i], 0));
        if (GetCapabilities2)
        {
            Info2.surface = Surface;
            Capabilities2.surfaceCapabilities.minImageCount = 0;
            Result = GetCapabilities2(Devices[i], &Info2, &Capabilities2);
            Log("device %u capabilities2: %d %u", i, Result, Capabilities2.surfaceCapabilities.minImageCount);
        }
        Device = CreateDevice(Devices[i], "VK_KHR_swapchain", NULL, NULL);
        if (!Device)
            continue;
        ChainInfo.surface = Surface;
        Result = pvkCreateSwapchainKHR(Device, &ChainInfo, NULL, &Chain);
        Log("device %u swapchain: %d", i, Result);
        if (Result == VK_SUCCESS)
            pvkDestroySwapchainKHR(Device, Chain, NULL);
        CreateChain = (PFN_vkCreateSwapchainKHR)pvkGetDeviceProcAddr(Device, "vkCreateSwapchainKHR");
        if (CreateChain)
        {
            Result = CreateChain(Device, &ChainInfo, NULL, &Chain);
            Log("device %u swapchain of the device function: %d", i, Result);
            if (Result == VK_SUCCESS)
                pvkDestroySwapchainKHR(Device, Chain, NULL);
        }
        pvkDestroyDevice(Device, NULL);
    }
    pvkDestroySurfaceKHR(Instance, Surface, NULL);
    pvkDestroySurfaceKHR(Instance, VK_NULL_HANDLE, NULL);
    DestroyWindow(Info.hwnd);
}

static void CaseSurface(void)
{
    VkPhysicalDevice Devices[4];
    VkInstance Instance;

    DriverA();
    Instance = Create(VK_API_VERSION_1_1, "VK_KHR_surface", "VK_KHR_win32_surface", NULL, NULL);
    if (!Instance)
        return;
    UseSurface(Instance, Devices, min(ListDevices(Instance, Devices, 4), 1));
    Destroy(Instance);
}

static void CaseTwo(void)
{
    VkDeviceGroupDeviceCreateInfo Group = { VK_STRUCTURE_TYPE_DEVICE_GROUP_DEVICE_CREATE_INFO };
    uint32_t (VKAPI_CALL *Private)(VkPhysicalDevice, uint32_t), Count, i;
    VkPhysicalDevice Devices[4];
    VkInstance Instance;
    VkDevice Device;

    DriverA();
    DriverB();
    ListExtensions(NULL);
    Destroy(Create(VK_API_VERSION_1_0, "VK_TEST_private", NULL, NULL, NULL));
    Destroy(Create(VK_API_VERSION_1_0, "VK_KHR_get_surface_capabilities2", "VK_KHR_surface", NULL, NULL));
    Instance = Create(VK_API_VERSION_1_3, "VK_KHR_surface", "VK_KHR_win32_surface", NULL, NULL);
    if (!Instance)
        return;
    Count = 2;
    i = pvkEnumeratePhysicalDevices(Instance, &Count, Devices);
    Log("two devices: %d %u", i, Count);
    Count = ListDevices(Instance, Devices, 4);
    ListGroups(Instance);
    Private = (void *)pvkGetInstanceProcAddr(Instance, "vkGetPhysicalDevicePrivateTEST");
    for (i = 0; i < Count; i++)
    {
        if (Private)
            Log("private function on %u: %u", i, Private(Devices[i], i));
        Group.physicalDeviceCount = 1;
        Group.pPhysicalDevices = &Devices[i];
        Device = CreateDevice(Devices[i], NULL, NULL, &Group);
        if (!Device)
            continue;
        UseDevice(Device);
        pvkDestroyDevice(Device, NULL);
    }
    UseSurface(Instance, Devices, Count);
    Destroy(Instance);
}

static void CaseTwoFailing(void)
{
    PART_CONFIG *A = DriverA(), *B = DriverB();
    VkPhysicalDevice Devices[4];
    VkInstance Instance;

    B->CreateResult = VK_ERROR_INITIALIZATION_FAILED;
    Instance = Create(VK_API_VERSION_1_0, NULL, NULL, NULL, NULL);
    if (Instance)
        ListDevices(Instance, Devices, 4);
    Destroy(Instance);
    A->CreateResult = VK_ERROR_INCOMPATIBLE_DRIVER;
    B->CreateResult = VK_SUCCESS;
    Instance = Create(VK_API_VERSION_1_0, NULL, NULL, NULL, NULL);
    if (Instance)
        ListDevices(Instance, Devices, 4);
    Destroy(Instance);
    B->CreateResult = VK_ERROR_INITIALIZATION_FAILED;
    Create(VK_API_VERSION_1_0, NULL, NULL, NULL, NULL);
    A->CreateResult = VK_ERROR_OUT_OF_HOST_MEMORY;
    B->CreateResult = VK_SUCCESS;
    Create(VK_API_VERSION_1_0, NULL, NULL, NULL, NULL);
    A->CreateResult = VK_SUCCESS;
    A->EnumerateResult = VK_ERROR_INITIALIZATION_FAILED;
    Instance = Create(VK_API_VERSION_1_0, NULL, NULL, NULL, NULL);
    if (Instance)
        ListDevices(Instance, Devices, 4);
    Destroy(Instance);
    A->EnumerateResult = VK_SUCCESS;
    A->DeviceCount = B->DeviceCount = 0;
    Instance = Create(VK_API_VERSION_1_0, NULL, NULL, NULL, NULL);
    if (Instance)
        ListDevices(Instance, Devices, 4);
    Destroy(Instance);
}

static void CaseOrder(void)
{
    PART_CONFIG *A = DriverA(), *B = DriverB();
    VkPhysicalDevice Devices[4];
    VkInstance Instance;

    A->DeviceType = VK_PHYSICAL_DEVICE_TYPE_CPU;
    B->DeviceType = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    Instance = Create(VK_API_VERSION_1_0, NULL, NULL, NULL, NULL);
    if (Instance)
        ListDevices(Instance, Devices, 4);
    Destroy(Instance);
}

static VkBool32 VKAPI_CALL OnMessage(VkDebugUtilsMessageSeverityFlagBitsEXT Severity, VkDebugUtilsMessageTypeFlagsEXT Types,
                                     const VkDebugUtilsMessengerCallbackDataEXT *Data, void *User)
{
    if (Data->pMessageIdName && !strcmp(Data->pMessageIdName, "test"))
        Log("message %d for %s: %s", Severity, (const char *)User, Data->pMessage);
    return VK_FALSE;
}

static VkBool32 VKAPI_CALL OnAnyMessage(VkDebugUtilsMessageSeverityFlagBitsEXT Severity, VkDebugUtilsMessageTypeFlagsEXT Types,
                                        const VkDebugUtilsMessengerCallbackDataEXT *Data, void *User)
{
    if (Data->pMessageIdName && !strcmp(Data->pMessageIdName, "test"))
    {
        Log("converted message %d types %u number %d objects %u type %d: %s", Severity, Types, Data->messageIdNumber, Data->objectCount,
            Data->objectCount ? Data->pObjects[0].objectType : -1, Data->pMessage);
    }
    return VK_FALSE;
}

static VkBool32 VKAPI_CALL OnAnyReport(VkDebugReportFlagsEXT Flags, VkDebugReportObjectTypeEXT Type, uint64_t Object, size_t Location,
                                       int32_t Code, const char *Prefix, const char *Message, void *User)
{
    if (Prefix && !strcmp(Prefix, "test"))
        Log("converted report %u type %d object %u location %u code %d: %s", Flags, Type, (ULONG)Object, (ULONG)Location, Code, Message);
    return VK_FALSE;
}

static VkBool32 VKAPI_CALL OnReport(VkDebugReportFlagsEXT Flags, VkDebugReportObjectTypeEXT Type, uint64_t Object, size_t Location,
                                    int32_t Code, const char *Prefix, const char *Message, void *User)
{
    if (!strcmp(Prefix, "test"))
        Log("report %u for %s: %s", Flags, (const char *)User, Message);
    return VK_FALSE;
}

static void CaseDebug(void)
{
    VkDebugUtilsMessengerCreateInfoEXT Info = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
    VkDebugReportCallbackCreateInfoEXT ReportInfo = { VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT };
    VkDebugUtilsMessengerCallbackDataEXT Data = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CALLBACK_DATA_EXT };
    VkDebugUtilsObjectNameInfoEXT Name = { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT };
    PFN_vkCreateDebugUtilsMessengerEXT CreateMessenger;
    PFN_vkDestroyDebugUtilsMessengerEXT DestroyMessenger;
    PFN_vkSubmitDebugUtilsMessageEXT Submit;
    PFN_vkCreateDebugReportCallbackEXT CreateReport;
    PFN_vkDestroyDebugReportCallbackEXT DestroyReport;
    PFN_vkDebugReportMessageEXT Report;
    PFN_vkSetDebugUtilsObjectNameEXT SetName;
    VkDebugUtilsMessengerEXT First, Second;
    VkDebugReportCallbackEXT Callback;
    VkPhysicalDevice Devices[4];
    VkInstance Instance;
    VkDevice Device;
    ULONG Pass;

    PART_CONFIG *Config = DriverA();
    for (Pass = 0; Pass < 2; Pass++)
    {
        /* The second time the driver knows the extension itself. */
        if (Pass)
            SetNames(Config->InstanceExtensions, "VK_EXT_debug_utils", NULL, NULL, NULL);
        Info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
        Info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
        Info.pfnUserCallback = OnMessage;
        Info.pUserData = "creation";
        Instance = Create(VK_API_VERSION_1_1, "VK_EXT_debug_utils", "VK_EXT_debug_report", NULL, &Info);
        if (!Instance)
            return;
        CreateMessenger = (void *)pvkGetInstanceProcAddr(Instance, "vkCreateDebugUtilsMessengerEXT");
        DestroyMessenger = (void *)pvkGetInstanceProcAddr(Instance, "vkDestroyDebugUtilsMessengerEXT");
        Submit = (void *)pvkGetInstanceProcAddr(Instance, "vkSubmitDebugUtilsMessageEXT");
        CreateReport = (void *)pvkGetInstanceProcAddr(Instance, "vkCreateDebugReportCallbackEXT");
        DestroyReport = (void *)pvkGetInstanceProcAddr(Instance, "vkDestroyDebugReportCallbackEXT");
        Report = (void *)pvkGetInstanceProcAddr(Instance, "vkDebugReportMessageEXT");
        SetName = (void *)pvkGetInstanceProcAddr(Instance, "vkSetDebugUtilsObjectNameEXT");
        Log("debug functions: %d%d%d%d%d%d%d", !!CreateMessenger, !!DestroyMessenger, !!Submit, !!CreateReport, !!DestroyReport, !!Report, !!SetName);
        if (!CreateMessenger || !DestroyMessenger || !Submit || !CreateReport || !DestroyReport || !Report || !SetName)
            return;
        Data.pMessageIdName = "test";
        Data.pMessage = "hello";
        Submit(Instance, VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT, VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT, &Data);
        Info.pUserData = "first";
        Log("messenger: %d", CreateMessenger(Instance, &Info, NULL, &First));
        Info.pUserData = "second";
        Info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
        Log("messenger: %d", CreateMessenger(Instance, &Info, NULL, &Second));
        Submit(Instance, VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT, VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT, &Data);
        Submit(Instance, VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT, VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT, &Data);
        Submit(Instance, VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT, VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT, &Data);
        DestroyMessenger(Instance, First, NULL);
        Submit(Instance, VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT, VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT, &Data);
        ReportInfo.flags = VK_DEBUG_REPORT_ERROR_BIT_EXT;
        ReportInfo.pfnCallback = OnReport;
        ReportInfo.pUserData = "report";
        Log("report callback: %d", CreateReport(Instance, &ReportInfo, NULL, &Callback));
        Report(Instance, VK_DEBUG_REPORT_ERROR_BIT_EXT, VK_DEBUG_REPORT_OBJECT_TYPE_UNKNOWN_EXT, 0, 0, 0, "test", "hello");
        Report(Instance, VK_DEBUG_REPORT_WARNING_BIT_EXT, VK_DEBUG_REPORT_OBJECT_TYPE_UNKNOWN_EXT, 0, 0, 0, "test", "hello");
        DestroyReport(Instance, Callback, NULL);
        DestroyMessenger(Instance, Second, NULL);
        if (ListDevices(Instance, Devices, 4))
        {
            Device = CreateDevice(Devices[0], NULL, NULL, NULL);
            if (Device)
            {
                Name.pObjectName = "name";
                Name.objectType = VK_OBJECT_TYPE_DEVICE;
                Name.objectHandle = (uint64_t)(ULONG_PTR)Device;
                Log("name device: %d", SetName(Device, &Name));
                Name.objectType = VK_OBJECT_TYPE_INSTANCE;
                Name.objectHandle = (uint64_t)(ULONG_PTR)Instance;
                Log("name instance: %d", SetName(Device, &Name));
                Name.objectType = VK_OBJECT_TYPE_PHYSICAL_DEVICE;
                Name.objectHandle = (uint64_t)(ULONG_PTR)Devices[0];
                Log("name physical device: %d", SetName(Device, &Name));
                pvkDestroyDevice(Device, NULL);
            }
        }
        Destroy(Instance);
    }
}

static void CaseDebugConversion(void)
{
    VkDebugUtilsMessengerCreateInfoEXT Info = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
    VkDebugReportCallbackCreateInfoEXT ReportInfo = { VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT };
    VkDebugUtilsMessengerCallbackDataEXT Data = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CALLBACK_DATA_EXT };
    VkDebugUtilsObjectNameInfoEXT Name = { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT };
    VkDebugUtilsLabelEXT Label = { VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT };
    PFN_vkSetDebugUtilsObjectNameEXT SetName;
    PFN_vkQueueBeginDebugUtilsLabelEXT BeginLabel;
    PFN_vkQueueEndDebugUtilsLabelEXT EndLabel;
    VkPhysicalDevice Physical;
    VkDevice Device;
    VkQueue Queue;
    VkDebugUtilsObjectNameInfoEXT Object = { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT };
    PFN_vkCreateDebugUtilsMessengerEXT CreateMessenger;
    PFN_vkDestroyDebugUtilsMessengerEXT DestroyMessenger;
    PFN_vkSubmitDebugUtilsMessageEXT Submit;
    PFN_vkCreateDebugReportCallbackEXT CreateReport;
    PFN_vkDestroyDebugReportCallbackEXT DestroyReport;
    PFN_vkDebugReportMessageEXT Report;
    VkDebugUtilsMessengerEXT Messenger;
    VkDebugReportCallbackEXT Callback;
    VkInstance Instance;
    ULONG i;

    DriverA()->Missing = "Debug";
    Instance = Create(VK_API_VERSION_1_1, "VK_EXT_debug_utils", "VK_EXT_debug_report", NULL, NULL);
    if (!Instance)
        return;
    CreateMessenger = (void *)pvkGetInstanceProcAddr(Instance, "vkCreateDebugUtilsMessengerEXT");
    DestroyMessenger = (void *)pvkGetInstanceProcAddr(Instance, "vkDestroyDebugUtilsMessengerEXT");
    Submit = (void *)pvkGetInstanceProcAddr(Instance, "vkSubmitDebugUtilsMessageEXT");
    CreateReport = (void *)pvkGetInstanceProcAddr(Instance, "vkCreateDebugReportCallbackEXT");
    DestroyReport = (void *)pvkGetInstanceProcAddr(Instance, "vkDestroyDebugReportCallbackEXT");
    Report = (void *)pvkGetInstanceProcAddr(Instance, "vkDebugReportMessageEXT");
    if (!CreateMessenger || !DestroyMessenger || !Submit || !CreateReport || !DestroyReport || !Report)
        return;
    Info.messageSeverity = 0x1111;
    Info.messageType = 7;
    Info.pfnUserCallback = OnAnyMessage;
    Log("messenger: %d", CreateMessenger(Instance, &Info, NULL, &Messenger));
    ReportInfo.flags = 0x1f;
    ReportInfo.pfnCallback = OnAnyReport;
    Log("report callback: %d", CreateReport(Instance, &ReportInfo, NULL, &Callback));

    for (i = 1; i < 0x20; i <<= 1)
        Report(Instance, i, VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT, 77, 5, 6, "test", "from a report");
    Report(Instance, VK_DEBUG_REPORT_ERROR_BIT_EXT, VK_DEBUG_REPORT_OBJECT_TYPE_UNKNOWN_EXT, 0, 0, 0, "test", "without an object");

    Data.pMessageIdName = "test";
    Data.pMessage = "from a message";
    Data.messageIdNumber = 9;
    for (i = 1; i < 0x2000; i <<= 4)
    {
        Submit(Instance, i, VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT, &Data);
        Submit(Instance, i, VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT, &Data);
        Submit(Instance, i, VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT, &Data);
    }
    Object.objectType = VK_OBJECT_TYPE_BUFFER;
    Object.objectHandle = 78;
    Data.objectCount = 1;
    Data.pObjects = &Object;
    Submit(Instance, VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT, VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT, &Data);
    DestroyMessenger(Instance, Messenger, NULL);
    DestroyReport(Instance, Callback, NULL);
    DestroyMessenger(Instance, VK_NULL_HANDLE, NULL);
    DestroyReport(Instance, VK_NULL_HANDLE, NULL);
    Report(Instance, VK_DEBUG_REPORT_ERROR_BIT_EXT, VK_DEBUG_REPORT_OBJECT_TYPE_UNKNOWN_EXT, 0, 0, 0, "test", "to nobody");

    if (ListDevices(Instance, &Physical, 1) && (Device = CreateDevice(Physical, NULL, NULL, NULL)) != VK_NULL_HANDLE)
    {
        SetName = (void *)pvkGetDeviceProcAddr(Device, "vkSetDebugUtilsObjectNameEXT");
        Log("device function without the driver's: %s", SetName ? "yes" : "no");
        SetName = (void *)pvkGetInstanceProcAddr(Instance, "vkSetDebugUtilsObjectNameEXT");
        BeginLabel = (void *)pvkGetInstanceProcAddr(Instance, "vkQueueBeginDebugUtilsLabelEXT");
        EndLabel = (void *)pvkGetInstanceProcAddr(Instance, "vkQueueEndDebugUtilsLabelEXT");
        Name.objectType = VK_OBJECT_TYPE_DEVICE;
        Name.objectHandle = (uint64_t)(ULONG_PTR)Device;
        Name.pObjectName = "name";
        Log("name: %d", SetName ? SetName(Device, &Name) : -100);
        Label.pLabelName = "label";
        pvkGetDeviceQueue(Device, 0, 0, &Queue);
        if (BeginLabel && EndLabel)
        {
            BeginLabel(Queue, &Label);
            EndLabel(Queue);
            Log("labels");
        }
        pvkDestroyDevice(Device, NULL);
    }
    Destroy(Instance);
}

static void CaseEmulated(void)
{
    VkPhysicalDeviceProperties2 Properties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
    VkPhysicalDeviceFeatures2 Features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    VkFormatProperties2 Format = { VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2 };
    VkPhysicalDeviceImageFormatInfo2 ImageInfo = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2 };
    VkImageFormatProperties2 Image = { VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2 };
    VkQueueFamilyProperties2 Family = { VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2 };
    VkPhysicalDeviceMemoryProperties2 Memory = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2 };
    VkPhysicalDeviceSparseImageFormatInfo2 SparseInfo = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SPARSE_IMAGE_FORMAT_INFO_2 };
    VkSparseImageFormatProperties2 Sparse = { VK_STRUCTURE_TYPE_SPARSE_IMAGE_FORMAT_PROPERTIES_2 };
    VkWin32SurfaceCreateInfoKHR SurfaceCreateInfo = { VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
    VkPhysicalDeviceSurfaceInfo2KHR SurfaceInfo = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR };
    VkSurfaceCapabilities2KHR Capabilities = { VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR };
    VkSurfaceFormat2KHR SurfaceFormat = { VK_STRUCTURE_TYPE_SURFACE_FORMAT_2_KHR };
    PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR GetCapabilities;
    PFN_vkGetPhysicalDeviceSurfaceFormats2KHR GetFormats;
    PFN_vkGetPhysicalDeviceProperties2KHR GetProperties;
    PART_CONFIG *Config = DriverA();
    VkPhysicalDevice Devices[4];
    VkInstance Instance;
    uint32_t Count, Api;
    VkResult Result;

    Config->Missing = "2";
    Config->Interface = 5;
    Config->NoPhysicalDeviceProcAddr = TRUE;
    for (Api = 0; Api < 2; Api++)
    {
        Instance = Create(VK_MAKE_API_VERSION(0, 1, Api, 0), "VK_KHR_surface", "VK_KHR_win32_surface", NULL, NULL);
        if (!Instance || !ListDevices(Instance, Devices, 4))
            return;
        memset(&Properties.properties, 0, sizeof(Properties.properties));
        pvkGetPhysicalDeviceProperties2(Devices[1], &Properties);
        Log("properties2: %s", Properties.properties.deviceName);
        pvkGetPhysicalDeviceFeatures2(Devices[1], &Features);
        Log("features2: %u %u", Features.features.geometryShader, Features.features.alphaToOne);
        pvkGetPhysicalDeviceFormatProperties2(Devices[1], 44, &Format);
        Log("format2: %u", Format.formatProperties.linearTilingFeatures);
        ImageInfo.format = 9;
        ImageInfo.type = VK_IMAGE_TYPE_2D;
        ImageInfo.tiling = VK_IMAGE_TILING_LINEAR;
        ImageInfo.usage = 4;
        ImageInfo.flags = 8;
        Result = pvkGetPhysicalDeviceImageFormatProperties2(Devices[1], &ImageInfo, &Image);
        Log("image format2: %d %u %u", Result, Image.imageFormatProperties.maxMipLevels, Image.imageFormatProperties.maxArrayLayers);
        ImageInfo.format = VK_FORMAT_UNDEFINED;
        Log("image format2: %d", pvkGetPhysicalDeviceImageFormatProperties2(Devices[1], &ImageInfo, &Image));
        Count = 0;
        pvkGetPhysicalDeviceQueueFamilyProperties2(Devices[1], &Count, NULL);
        Log("queue families2: %u", Count);
        pvkGetPhysicalDeviceQueueFamilyProperties2(Devices[1], &Count, &Family);
        Log("queue families2: %u %u", Count, Family.queueFamilyProperties.queueFlags);
        pvkGetPhysicalDeviceMemoryProperties2(Devices[1], &Memory);
        Log("memory2: %u", Memory.memoryProperties.memoryHeapCount);
        SparseInfo.format = 5;
        Count = 0;
        pvkGetPhysicalDeviceSparseImageFormatProperties2(Devices[1], &SparseInfo, &Count, NULL);
        Log("sparse2: %u", Count);
        pvkGetPhysicalDeviceSparseImageFormatProperties2(Devices[1], &SparseInfo, &Count, &Sparse);
        Log("sparse2: %u %u", Count, Sparse.properties.aspectMask);

        SurfaceCreateInfo.hinstance = GetModuleHandleA(NULL);
        SurfaceCreateInfo.hwnd = TestWindow();
        Result = pvkCreateWin32SurfaceKHR(Instance, &SurfaceCreateInfo, NULL, &SurfaceInfo.surface);
        Log("surface: %d", Result);
        GetCapabilities = (void *)pvkGetInstanceProcAddr(Instance, "vkGetPhysicalDeviceSurfaceCapabilities2KHR");
        GetFormats = (void *)pvkGetInstanceProcAddr(Instance, "vkGetPhysicalDeviceSurfaceFormats2KHR");
        if (Result == VK_SUCCESS && GetCapabilities && GetFormats)
        {
            Capabilities.surfaceCapabilities.minImageCount = 0;
            Result = GetCapabilities(Devices[1], &SurfaceInfo, &Capabilities);
            Log("surface capabilities2: %d %u", Result, Capabilities.surfaceCapabilities.minImageCount);
            Count = 0;
            Result = GetFormats(Devices[1], &SurfaceInfo, &Count, NULL);
            Log("surface formats2: %d %u", Result, Count);
            Count = 1;
            Result = GetFormats(Devices[1], &SurfaceInfo, &Count, &SurfaceFormat);
            Log("surface formats2: %d %u %d", Result, Count, SurfaceFormat.surfaceFormat.format);
        }
        pvkDestroySurfaceKHR(Instance, SurfaceInfo.surface, NULL);
        DestroyWindow(SurfaceCreateInfo.hwnd);
        Destroy(Instance);
    }
    Instance = Create(VK_API_VERSION_1_0, "VK_KHR_get_physical_device_properties2", NULL, NULL, NULL);
    if (!Instance)
        return;
    GetProperties = (void *)pvkGetInstanceProcAddr(Instance, "vkGetPhysicalDeviceProperties2KHR");
    if (ListDevices(Instance, Devices, 4) && GetProperties)
    {
        memset(&Properties.properties, 0, sizeof(Properties.properties));
        GetProperties(Devices[1], &Properties);
        Log("properties2: %s", Properties.properties.deviceName);
    }
    Destroy(Instance);
}

static void CaseDirect(void)
{
    VkDirectDriverLoadingInfoLUNARG Info = { VK_STRUCTURE_TYPE_DIRECT_DRIVER_LOADING_INFO_LUNARG };
    VkDirectDriverLoadingListLUNARG List = { VK_STRUCTURE_TYPE_DIRECT_DRIVER_LOADING_LIST_LUNARG };
    static const VkDirectDriverLoadingModeLUNARG Modes[] = { VK_DIRECT_DRIVER_LOADING_MODE_EXCLUSIVE_LUNARG, VK_DIRECT_DRIVER_LOADING_MODE_INCLUSIVE_LUNARG };
    char Path[MAX_PATH + 16];
    VkPhysicalDevice Devices[4];
    VkInstance Instance;
    ULONG i;

    DriverA();
    DriverB();
    sprintf(Path, "%s\\b.dll", Folder);
    Info.pfnGetInstanceProcAddr = (void *)GetProcAddress(GetModuleHandleA(Path), "vk_icdGetInstanceProcAddr");
    List.driverCount = 1;
    List.pDrivers = &Info;
    for (i = 0; i < 4; i++)
    {
        List.mode = Modes[i & 1];
        Instance = Create(VK_API_VERSION_1_1, i < 2 ? "VK_LUNARG_direct_driver_loading" : NULL, NULL, NULL, &List);
        if (Instance)
            ListDevices(Instance, Devices, 4);
        Destroy(Instance);
    }
}

static void CasePortability(void)
{
    VkPhysicalDevice Devices[4];
    VkInstance Instance;
    ULONG i;

    DriverA();
    for (i = 0; i < 4; i++)
    {
        CreateFlags = i & 1 ? VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR : 0;
        Instance = Create(VK_API_VERSION_1_1, i & 2 ? "VK_KHR_portability_enumeration" : NULL, NULL, NULL, NULL);
        if (Instance)
            ListDevices(Instance, Devices, 4);
        Destroy(Instance);
    }
}

/* The machine may have a driver of its own, but the test driver logs whatever reaches it. */
static void CaseUnused(void)
{
    VkInstanceCreateInfo Info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    VkInstance Instance;

    if (pvkCreateInstance(&Info, NULL, &Instance) == VK_SUCCESS)
        pvkDestroyInstance(Instance, NULL);
    Log("the end");
}

static void CaseQuick(void)
{
    VkPhysicalDevice Devices[4];
    VkInstance Instance;

    DriverA();
    DriverB();
    Instance = Create(VK_API_VERSION_1_0, NULL, NULL, NULL, NULL);
    if (Instance)
        ListDevices(Instance, Devices, 4);
    Destroy(Instance);
}

static void CaseLayer(void)
{
    VkPhysicalDevice Devices[4];
    VkInstance Instance;
    VkDevice Device;
    uint32_t Count;
    VkResult Result;
    ULONG Pass;

    DriverA()->DeviceCount = 1;
    Part("l.dll", "L", VK_API_VERSION_1_3);
    ListLayers();
    ListExtensions(NULL);
    ListExtensions("VK_LAYER_TEST_log");
    for (Pass = 0; Pass < 5; Pass++)
    {
        Instance = Create(Pass == 4 ? VK_API_VERSION_1_4 : VK_API_VERSION_1_1, Pass == 1 ? "VK_TEST_layer" : Pass == 2 ? "VK_EXT_validation_features" : NULL,
                          NULL, Pass == 1 || Pass == 2 || Pass == 3 ? "VK_LAYER_TEST_log" : NULL, NULL);
        if (!Instance)
            continue;
        if (ListDevices(Instance, Devices, 4))
        {
            Result = pvkEnumerateDeviceLayerProperties(Devices[0], &Count, NULL);
            Log("device layers: %d %u", Result, Count);
            Result = pvkEnumerateDeviceExtensionProperties(Devices[0], NULL, &Count, NULL);
            Log("device extensions: %d %u", Result, Count);
            Result = pvkEnumerateDeviceExtensionProperties(Devices[0], "VK_LAYER_TEST_log", &Count, NULL);
            Log("device extensions of the layer: %d %u", Result, Count);
            Device = CreateDevice(Devices[0], Pass == 2 ? "VK_TEST_layer_device" : NULL, NULL, NULL);
            if (Device)
            {
                UseDevice(Device);
                pvkDestroyDevice(Device, NULL);
            }
        }
        Destroy(Instance);
    }
}

static void CaseTwoLayers(void)
{
    static const char *const Orders[][2] = { { "VK_LAYER_TEST_log", "VK_LAYER_TEST_more" }, { "VK_LAYER_TEST_more", "VK_LAYER_TEST_log" },
                                             { "VK_LAYER_TEST_more", "VK_LAYER_TEST_more" }, { NULL } };
    VkApplicationInfo Application = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo Info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    VkPhysicalDevice Physical;
    VkLayerProperties Layers[4];
    VkInstance Instance;
    VkResult Result;
    VkDevice Device;
    uint32_t Count, Api = 0, i, j;

    DriverA()->DeviceCount = 1;
    Part("l.dll", "L", VK_API_VERSION_1_3);
    Part("m.dll", "M", VK_API_VERSION_1_3);
    pvkEnumerateInstanceVersion(&Api);
    Log("version changed: %s", Api == VK_MAKE_API_VERSION(0, 1, 7, 7) ? "yes" : "no");
    ListLayers();
    ListExtensions(NULL);
    Application.apiVersion = VK_API_VERSION_1_1;
    Info.pApplicationInfo = &Application;
    for (i = 0; i < ARRAYSIZE(Orders); i++)
    {
        Info.ppEnabledLayerNames = Orders[i];
        Info.enabledLayerCount = Orders[i][0] ? 2 : 0;
        Result = pvkCreateInstance(&Info, NULL, &Instance);
        Log("create %u: %d", i, Result);
        if (Result != VK_SUCCESS)
            continue;
        Count = 1;
        pvkEnumeratePhysicalDevices(Instance, &Count, &Physical);
        Count = ARRAYSIZE(Layers);
        pvkEnumerateDeviceLayerProperties(Physical, &Count, Layers);
        for (j = 0; j < Count; j++)
            Log("device layer %s", Layers[j].layerName);
        Device = CreateDevice(Physical, NULL, NULL, NULL);
        if (Device)
        {
            UseDevice(Device);
            pvkDestroyDevice(Device, NULL);
        }
        Destroy(Instance);
    }
}

#define CASE_MACHINE  1
#define CASE_DISABLED 2

static const struct
{
    const char *Name;
    void (*Run)(void);
    const char *Environment[8];
    ULONG Flags;
    const char *Registry[4];
} Cases[] =
{
    { "none", CaseNone, { "VK_DRIVER_FILES", "%\\missing.json" } },
    { "one", CaseOne, { "VK_DRIVER_FILES", "%\\a.json" } },
    { "old", CaseOldDriver, { "VK_DRIVER_FILES", "%\\a.json" } },
    { "surface", CaseSurface, { "VK_DRIVER_FILES", "%\\a.json" } },
    { "two", CaseTwo, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json" } },
    { "failing", CaseTwoFailing, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json" } },
    { "order", CaseOrder, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json" } },
    { "debug", CaseDebug, { "VK_DRIVER_FILES", "%\\a.json" } },
    { "duplicate", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\a.json" } },
    { "oldname", CaseQuick, { "VK_ICD_FILENAMES", "%\\a.json" } },
    { "bothnames", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json", "VK_ICD_FILENAMES", "%\\b.json" } },
    { "added", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json", "VK_ADD_DRIVER_FILES", "%\\b.json" } },
    { "folder", CaseQuick, { "VK_DRIVER_FILES", "%" } },
    { "selectlong", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json", "VK_LOADER_DRIVERS_SELECT", "b.js*" } },
    { "selectmiddle", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json;%\\noversion.json", "VK_LOADER_DRIVERS_SELECT", "*.js*" } },
    { "selectname", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\escaped.json", "VK_LOADER_DRIVERS_SELECT", "Escaped*" } },
    { "selectend", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json", "VK_LOADER_DRIVERS_SELECT", "*b.json" } },
    { "selectexact", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json", "VK_LOADER_DRIVERS_SELECT", "b.json" } },
    { "selectfolder", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json", "VK_LOADER_DRIVERS_SELECT", "*vkl*" } },
    { "selecttwo", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json", "VK_LOADER_DRIVERS_SELECT", "*x.json,*A.json" } },
    { "selectboth", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json", "VK_LOADER_DRIVERS_SELECT", "*a.json", "VK_LOADER_DRIVERS_DISABLE", "*a.json" } },
    { "disableall", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json", "VK_LOADER_DRIVERS_DISABLE", "~all~" } },
    { "disable", CaseQuick, { "VK_DRIVER_FILES", "%\\a.json;%\\b.json", "VK_LOADER_DRIVERS_DISABLE", "*B.json" } },
    { "relative", CaseQuick, { "VK_DRIVER_FILES", "%\\relative.json" } },
    { "noversion", CaseQuick, { "VK_DRIVER_FILES", "%\\noversion.json" } },
    { "noformat", CaseQuick, { "VK_DRIVER_FILES", "%\\noformat.json" } },
    { "newformat", CaseQuick, { "VK_DRIVER_FILES", "%\\newformat.json" } },
    { "broken", CaseQuick, { "VK_DRIVER_FILES", "%\\broken.json;%\\a.json" } },
    { "comment", CaseQuick, { "VK_DRIVER_FILES", "%\\comment.json" } },
    { "misplaced", CaseQuick, { "VK_DRIVER_FILES", "%\\misplaced.json" } },
    { "otherarch", CaseQuick, { "VK_DRIVER_FILES", "%\\otherarch.json" } },
    { "escaped", CaseQuick, { "VK_DRIVER_FILES", "%\\escaped.json" } },
    { "marked", CaseQuick, { "VK_DRIVER_FILES", "%\\marked.json" } },
    { "variant", CaseQuick, { "VK_DRIVER_FILES", "%\\variant.json" } },
    { "portability", CasePortability, { "VK_DRIVER_FILES", "%\\portability.json" } },
    { "nodll", CaseQuick, { "VK_DRIVER_FILES", "%\\nodll.json;%\\b.json" } },
    { "layer", CaseLayer, { "VK_DRIVER_FILES", "%\\a.json", "VK_LAYER_PATH", "%\\layers" } },
    { "addedlayer", CaseLayer, { "VK_DRIVER_FILES", "%\\a.json", "VK_ADD_LAYER_PATH", "%\\layers" } },
    { "forcedlayer", CaseLayer, { "VK_DRIVER_FILES", "%\\a.json", "VK_LAYER_PATH", "%\\layers", "VK_INSTANCE_LAYERS", "VK_LAYER_TEST_log" } },
    { "enabledlayer", CaseLayer, { "VK_DRIVER_FILES", "%\\a.json", "VK_LAYER_PATH", "%\\layers", "VK_LOADER_LAYERS_ENABLE", "*test*" } },
    { "enabledstart", CaseTwoLayers, { "VK_DRIVER_FILES", "%\\a.json", "VK_LAYER_PATH", "%\\more;%\\layers", "VK_LOADER_LAYERS_ENABLE", "vk_layer_test_l*" } },
    { "enabledexact", CaseTwoLayers, { "VK_DRIVER_FILES", "%\\a.json", "VK_LAYER_PATH", "%\\more;%\\layers", "VK_LOADER_LAYERS_ENABLE", "VK_LAYER_TEST_log,VK_LAYER_TEST_more" } },
    { "allowedlayer", CaseTwoLayers, { "VK_LAYER_PATH", "%\\more;%\\layers", "VK_LOADER_LAYERS_DISABLE", "~all~", "VK_LOADER_LAYERS_ALLOW", "*more", "VK_DRIVER_FILES", "%\\a.json" } },
    { "disabledlayer", CaseLayer, { "VK_DRIVER_FILES", "%\\a.json", "VK_LAYER_PATH", "%\\layers", "VK_LOADER_LAYERS_DISABLE", "*" } },
    { "implicit", CaseLayer, { "VK_DRIVER_FILES", "%\\a.json" }, 0, { "ImplicitLayers", "%\\layers\\l.json" } },
    { "implicitoff", CaseLayer, { "VK_DRIVER_FILES", "%\\a.json", "VKTEST_DISABLE", "1" }, 0, { "ImplicitLayers", "%\\layers\\l.json" } },
    { "implicitmachine", CaseLayer, { "VK_DRIVER_FILES", "%\\a.json" }, CASE_MACHINE, { "ImplicitLayers", "%\\layers\\l.json" } },
    { "implicitzero", CaseLayer, { "VK_DRIVER_FILES", "%\\a.json" }, CASE_DISABLED, { "ImplicitLayers", "%\\layers\\l.json" } },
    { "implicitonly", CaseLayer, { "VK_DRIVER_FILES", "%\\a.json", "VK_LOADER_LAYERS_DISABLE", "~implicit~" }, 0, { "ImplicitLayers", "%\\layers\\l.json" } },
    { "implicitenable", CaseTwoLayers, { "VK_DRIVER_FILES", "%\\a.json" }, 0, { "ImplicitLayers", "%\\enable\\m.json" } },
    { "implicitenabled", CaseTwoLayers, { "VK_DRIVER_FILES", "%\\a.json", "VKTEST_ENABLE", "yes" }, 0, { "ImplicitLayers", "%\\enable\\m.json" } },
    { "explicit", CaseTwoLayers, { "VK_DRIVER_FILES", "%\\a.json" }, 0, { "ExplicitLayers", "%\\layers\\l.json", "ExplicitLayers", "%\\more\\m.json" } },
    { "explicitmachine", CaseTwoLayers, { "VK_DRIVER_FILES", "%\\a.json" }, CASE_MACHINE, { "ExplicitLayers", "%\\layers\\l.json", "ImplicitLayers", "%\\enable\\m.json" } },
    { "twolayers", CaseTwoLayers, { "VK_DRIVER_FILES", "%\\a.json", "VK_LAYER_PATH", "%\\more" }, 0, { "ImplicitLayers", "%\\layers\\l.json" } },
    { "twoforced", CaseTwoLayers, { "VK_DRIVER_FILES", "%\\a.json", "VK_LAYER_PATH", "%\\more;%\\layers", "VK_INSTANCE_LAYERS", "VK_LAYER_TEST_more;VK_LAYER_TEST_log" } },
    { "preinstance", CaseTwoLayers, { "VK_DRIVER_FILES", "%\\a.json" }, 0, { "ImplicitLayers", "%\\pre\\l.json" } },
    { "conversion", CaseDebugConversion, { "VK_DRIVER_FILES", "%\\a.json" } },
    { "emulated", CaseEmulated, { "VK_DRIVER_FILES", "%\\a.json" } },
    { "direct", CaseDirect, { "VK_DRIVER_FILES", "%\\a.json" } },
    { "machinedrivers", CaseQuick, { NULL }, CASE_MACHINE, { "Drivers", "%\\a.json", "Drivers", "%\\b.json" } },
    { "machinedisabled", CaseUnused, { NULL }, CASE_MACHINE | CASE_DISABLED, { "Drivers", "%\\a.json" } },
    { "userdrivers", CaseUnused, { NULL }, 0, { "Drivers", "%\\a.json" } },
};

#include "loader_expected.h"

static void RunCase(const char *Name)
{
    const char *const *Expected = NULL;
    uint32_t Version = 0;
    HMODULE Loader;
    ULONG i;

    Loader = LoadLibraryA("vulkan-1.dll");
    ok(Loader != NULL, "No Vulkan loader, error %lu\n", GetLastError());
    if (!Loader)
        return;
#define X(name) p##name = (PFN_##name)GetProcAddress(Loader, #name); ok(p##name != NULL, "no %s\n", #name); if (!p##name) return;
    FUNCS
#undef X
    ok(pvkEnumerateInstanceVersion(&Version) == VK_SUCCESS && Version >= VK_API_VERSION_1_3, "version %x\n", Version);

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        if (!strcmp(Cases[i].Name, Name))
            Cases[i].Run();
    }
    for (i = 0; i < ARRAYSIZE(ExpectedCases); i++)
    {
        if (!strcmp(ExpectedCases[i].Name, Name))
            Expected = ExpectedCases[i].Lines;
    }
    ok(Expected != NULL, "%s: nothing to compare with\n", Name);
    for (i = 0; Expected && (Expected[i] || i < LineCount); i++)
    {
        const char *Got = i < LineCount ? Lines[i] : "nothing";

        ok(Expected[i] && !strcmp(Got, Expected[i]), "%s %lu: got '%s', expected '%s'\n", Name, i, Got, Expected[i] ? Expected[i] : "nothing");
        if (!Expected[i])
            break;
    }
}

static BOOL WriteWholeFile(const char *Name, const void *Data, DWORD Size)
{
    char Path[MAX_PATH + 32];
    HANDLE File;
    DWORD Written = 0;

    sprintf(Path, "%s\\%s", Folder, Name);
    File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Data, Size, &Written, NULL);
    CloseHandle(File);
    return Written == Size;
}

static BOOL WriteText(const char *Name, const char *Text)
{
    char Buffer[2048];
    const char *From;
    ULONG Length = 0;

    for (; *Text; Text++)
    {
        if (*Text != '%')
        {
            Buffer[Length++] = *Text;
            continue;
        }
        for (From = Folder; *From; From++)
        {
            if (*From == '\\')
                Buffer[Length++] = '\\';
            Buffer[Length++] = *From;
        }
    }
    return WriteWholeFile(Name, Buffer, Length);
}

static BOOL WritePart(const char *Name, const char *Resource)
{
    HRSRC Found = FindResourceA(NULL, Resource, (LPCSTR)RT_RCDATA);

    return Found && WriteWholeFile(Name, LockResource(LoadResource(NULL, Found)), SizeofResource(NULL, Found));
}

#ifdef _WIN64
#define OWN_ARCH "64"
#define OTHER_ARCH "32"
#else
#define OWN_ARCH "32"
#define OTHER_ARCH "64"
#endif

static const struct
{
    const char *Name;
    const char *Text;
} Manifests[] =
{
    { "a.json", "{ \"file_format_version\": \"1.0.1\", \"ICD\": { \"library_path\": \"%\\\\a.dll\", \"api_version\": \"1.3.0\", \"library_arch\": \"" OWN_ARCH "\" } }" },
    { "b.json", "{ \"file_format_version\": \"1.0.0\", \"ICD\": { \"library_path\": \"%\\\\b.dll\", \"api_version\": \"1.2.0\" } }" },
    { "relative.json", "{ \"file_format_version\": \"1.0.0\", \"ICD\": { \"library_path\": \".\\\\a.dll\", \"api_version\": \"1.2.0\" } }" },
    { "noversion.json", "{ \"file_format_version\": \"1.0.0\", \"ICD\": { \"library_path\": \"%\\\\a.dll\" } }" },
    { "noformat.json", "{ \"ICD\": { \"library_path\": \"%\\\\a.dll\", \"api_version\": \"1.2.0\" } }" },
    { "newformat.json", "{ \"file_format_version\": \"9.0.0\", \"ICD\": { \"library_path\": \"%\\\\a.dll\", \"api_version\": \"1.2.0\" } }" },
    { "broken.json", "{ \"file_format_version\": \"1.0.0\", \"ICD\": { \"library_path\": \"%\\\\b.dll\", \"api_version\": \"1.2.0\" " },
    { "comment.json", "{ \"file_format_version\": \"1.0.0\", \"comment\": \"the \\\"library_path\\\": \\\"nothing.dll\\\" follows\", \"ICD\": { \"api_version\": \"1.2.0\", \"library_path\": \"%\\\\a.dll\" } }" },
    { "misplaced.json", "{ \"file_format_version\": \"1.0.0\", \"library_path\": \"%\\\\a.dll\", \"api_version\": \"1.2.0\" }" },
    { "otherarch.json", "{ \"file_format_version\": \"1.0.1\", \"ICD\": { \"library_path\": \"%\\\\a.dll\", \"api_version\": \"1.2.0\", \"library_arch\": \"" OTHER_ARCH "\" } }" },
    { "escaped.json", "{ \"file_format_version\": \"1.0.0\", \"ICD\": { \"library_path\": \"%\\\\\\u0061.dll\", \"api_version\": \"1.2.0\" } }" },
    { "marked.json", "\xEF\xBB\xBF{ \"file_format_version\": \"1.0.0\", \"ICD\": { \"library_path\": \"%\\\\a.dll\", \"api_version\": \"1.2.0\" } }" },
    { "variant.json", "{ \"file_format_version\": \"1.0.0\", \"ICD\": { \"library_path\": \"%\\\\a.dll\", \"api_version\": \"1.1.2.0\" } }" },
    { "portability.json", "{ \"file_format_version\": \"1.0.1\", \"ICD\": { \"library_path\": \"%\\\\a.dll\", \"api_version\": \"1.2.0\", \"is_portability_driver\": true } }" },
    { "nodll.json", "{ \"file_format_version\": \"1.0.0\", \"ICD\": { \"library_path\": \"%\\\\missing.dll\", \"api_version\": \"1.2.0\" } }" },
    { "layers\\l.json", "{ \"file_format_version\": \"1.1.2\", \"layer\": { \"name\": \"VK_LAYER_TEST_log\", \"type\": \"GLOBAL\", \"library_path\": \"%\\\\l.dll\","
      " \"api_version\": \"1.3.0\", \"implementation_version\": \"3\", \"description\": \"Logs\","
      " \"functions\": { \"vkNegotiateLoaderLayerInterfaceVersion\": \"TestNegotiateLayer\" },"
      " \"instance_extensions\": [ { \"name\": \"VK_TEST_layer\", \"spec_version\": \"4\" }, { \"name\": \"VK_EXT_validation_features\", \"spec_version\": \"2\" } ],"
      " \"device_extensions\": [ { \"name\": \"VK_TEST_layer_device\", \"spec_version\": \"5\" } ],"
      " \"disable_environment\": { \"VKTEST_DISABLE\": \"1\" } } }" },
    { "more\\m.json", "{ \"file_format_version\": \"1.1.2\", \"layer\": { \"name\": \"VK_LAYER_TEST_more\", \"type\": \"GLOBAL\", \"library_path\": \"%\\\\m.dll\","
      " \"api_version\": \"1.3.0\", \"implementation_version\": \"3\", \"description\": \"Logs too\","
      " \"functions\": { \"vkNegotiateLoaderLayerInterfaceVersion\": \"TestNegotiateLayer\" },"
      " \"disable_environment\": { \"VKTEST_DISABLE\": \"1\" } } }" },
    { "enable\\m.json", "{ \"file_format_version\": \"1.1.2\", \"layer\": { \"name\": \"VK_LAYER_TEST_more\", \"type\": \"GLOBAL\", \"library_path\": \"%\\\\m.dll\","
      " \"api_version\": \"1.3.0\", \"implementation_version\": \"3\", \"description\": \"Logs too\","
      " \"functions\": { \"vkNegotiateLoaderLayerInterfaceVersion\": \"TestNegotiateLayer\" },"
      " \"disable_environment\": { \"VKTEST_DISABLE\": \"1\" }, \"enable_environment\": { \"VKTEST_ENABLE\": \"yes\" } } }" },
    { "pre\\l.json", "{ \"file_format_version\": \"1.1.2\", \"layer\": { \"name\": \"VK_LAYER_TEST_log\", \"type\": \"GLOBAL\", \"library_path\": \"%\\\\l.dll\","
      " \"api_version\": \"1.3.0\", \"implementation_version\": \"3\", \"description\": \"Logs\","
      " \"functions\": { \"vkNegotiateLoaderLayerInterfaceVersion\": \"TestNegotiateLayer\" },"
      " \"disable_environment\": { \"VKTEST_DISABLE\": \"1\" }, \"pre_instance_functions\": { \"vkEnumerateInstanceVersion\": \"TestLayerEnumerateVersion\","
      " \"vkEnumerateInstanceExtensionProperties\": \"TestLayerEnumerateExtensions\","
      " \"vkEnumerateInstanceLayerProperties\": \"TestLayerEnumerateLayers\" } } }" },
};

static const char *const KeyNames[] = { "Drivers", "ImplicitLayers", "ExplicitLayers" };

static void Expand(char *Value, const char *Text)
{
    for (*Value = 0; *Text; Text++)
        Value += *Text == '%' ? sprintf(Value, "%s", Folder) : sprintf(Value, "%c", *Text);
}

static void WriteRegistry(HKEY Root, const char *const *Values, DWORD Data)
{
    char Name[MAX_PATH + 32], Path[64];
    LONG Error;
    HKEY Key;
    ULONG i;

    for (i = 0; i < 4 && Values[i]; i += 2)
    {
        sprintf(Path, "Software\\Khronos\\Vulkan\\%s", Values[i]);
        Expand(Name, Values[i + 1]);
        Error = RegOpenKeyExA(Root, Path, 0, KEY_ALL_ACCESS, &Key);
        ok(Error == ERROR_SUCCESS, "%s: error %ld\n", Path, Error);
        if (Error)
            continue;
        RegSetValueExA(Key, Name, 0, REG_DWORD, (const BYTE *)&Data, sizeof(Data));
        RegCloseKey(Key);
    }
}

static void CleanRegistry(HKEY Root, const char *const *Values)
{
    char Name[MAX_PATH + 32], Path[64];
    HKEY Key;
    ULONG i;

    for (i = 0; i < 4 && Values[i]; i += 2)
    {
        sprintf(Path, "Software\\Khronos\\Vulkan\\%s", Values[i]);
        Expand(Name, Values[i + 1]);
        if (RegOpenKeyExA(Root, Path, 0, KEY_ALL_ACCESS, &Key))
            continue;
        RegDeleteValueA(Key, Name);
        RegCloseKey(Key);
    }
}

static void StartCase(ULONG Case, HANDLE Token, const char *Program)
{
    const HKEY Root = Cases[Case].Flags & CASE_MACHINE ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    char Command[2 * MAX_PATH + 64], Value[2 * MAX_PATH + 64];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    ULONG i;
    BOOL Ok;

    for (i = 0; i < ARRAYSIZE(Cases[Case].Environment) && Cases[Case].Environment[i]; i += 2)
    {
        Expand(Value, Cases[Case].Environment[i + 1]);
        SetEnvironmentVariableA(Cases[Case].Environment[i], Value);
    }
    WriteRegistry(Root, Cases[Case].Registry, Cases[Case].Flags & CASE_DISABLED ? 1 : 0);

    sprintf(Command, "\"%s\" loader %s \"%s\"", Program, Cases[Case].Name, Folder);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    trace("CASE %s\n", Cases[Case].Name);
    fflush(stdout);
    Ok = CreateProcessAsUserA(Token, NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Ok, "%s: error %lu\n", Cases[Case].Name, GetLastError());
    if (Ok)
    {
        wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }

    CleanRegistry(Root, Cases[Case].Registry);
    for (i = 0; i < ARRAYSIZE(Cases[Case].Environment) && Cases[Case].Environment[i]; i += 2)
        SetEnvironmentVariableA(Cases[Case].Environment[i], NULL);
}

static BOOL MakeKeys(HKEY Root, BOOL *Made)
{
    static const char *const Parents[] = { "Software\\Khronos", "Software\\Khronos\\Vulkan" };
    char Path[64];
    DWORD Disposition;
    LONG Error;
    HKEY Key;
    ULONG i;

    memset(Made, 0, (2 + ARRAYSIZE(KeyNames)) * sizeof(*Made));
    for (i = 0; i < 2 + ARRAYSIZE(KeyNames); i++)
    {
        if (i < 2)
            strcpy(Path, Parents[i]);
        else
            sprintf(Path, "%s\\%s", Parents[1], KeyNames[i - 2]);
        Error = RegCreateKeyExA(Root, Path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, &Disposition);
        if (Error == ERROR_ACCESS_DENIED)
            return FALSE;
        ok(Error == ERROR_SUCCESS, "%s: error %ld\n", Path, Error);
        Made[i] = !Error && Disposition == REG_CREATED_NEW_KEY;
        if (!Error)
            RegCloseKey(Key);
    }
    return TRUE;
}

static void RemoveKeys(HKEY Root, const BOOL *Made)
{
    char Path[64];
    ULONG i;

    for (i = 0; i < ARRAYSIZE(KeyNames); i++)
    {
        sprintf(Path, "Software\\Khronos\\Vulkan\\%s", KeyNames[i]);
        if (Made[2 + i])
            RegDeleteKeyA(Root, Path);
    }
    if (Made[1])
        RegDeleteKeyA(Root, "Software\\Khronos\\Vulkan");
    if (Made[0])
        RegDeleteKeyA(Root, "Software\\Khronos");
}

START_TEST(loader)
{
    static const char *const Parts[] = { "a.dll", "b.dll", "l.dll", "m.dll" };
    static const char *const Folders[] = { "layers", "more", "enable", "pre" };
    BOOL Made[2][2 + ARRAYSIZE(KeyNames)], Machine;
    char Program[MAX_PATH], Path[MAX_PATH + 32], **Arguments;
    HANDLE Token;
    ULONG i;

    if (winetest_get_mainargs(&Arguments) >= 4)
    {
        winetest_mute_threshold = ARRAYSIZE(Lines);
        strcpy(Folder, Arguments[3]);
        RunCase(Arguments[2]);
        return;
    }

    winetest_mute_threshold = ARRAYSIZE(Lines);
    GetModuleFileNameA(NULL, Program, ARRAYSIZE(Program));
    GetTempPathA(ARRAYSIZE(Folder), Folder);
    sprintf(Folder + strlen(Folder), "vkl%lx", GetCurrentProcessId());
    ok(CreateDirectoryA(Folder, NULL), "error %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Folders); i++)
    {
        sprintf(Path, "%s\\%s", Folder, Folders[i]);
        ok(CreateDirectoryA(Path, NULL), "error %lu\n", GetLastError());
    }
    ok(WritePart("a.dll", "LOADERDRIVER") && WritePart("b.dll", "LOADERDRIVER") && WritePart("l.dll", "LOADERLAYER") &&
       WritePart("m.dll", "LOADERLAYER"), "error %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Manifests); i++)
        ok(WriteText(Manifests[i].Name, Manifests[i].Text), "%s: error %lu\n", Manifests[i].Name, GetLastError());

    Token = MediumIntegrityToken();
    ok(Token != NULL, "No medium integrity token, error %lu\n", GetLastError());
    Machine = MakeKeys(HKEY_LOCAL_MACHINE, Made[0]);
    MakeKeys(HKEY_CURRENT_USER, Made[1]);
    for (i = 0; Token && i < ARRAYSIZE(Cases); i++)
    {
        if (Machine || !(Cases[i].Flags & CASE_MACHINE))
            StartCase(i, Token, Program);
        else
            skip("%s needs an administrator\n", Cases[i].Name);
    }
    RemoveKeys(HKEY_LOCAL_MACHINE, Made[0]);
    RemoveKeys(HKEY_CURRENT_USER, Made[1]);
    CloseHandle(Token);

    for (i = 0; i < ARRAYSIZE(Manifests); i++)
    {
        sprintf(Path, "%s\\%s", Folder, Manifests[i].Name);
        DeleteFileA(Path);
    }
    for (i = 0; i < ARRAYSIZE(Parts); i++)
    {
        sprintf(Path, "%s\\%s", Folder, Parts[i]);
        ok(DeleteFileA(Path), "%s: error %lu\n", Path, GetLastError());
    }
    for (i = 0; i < ARRAYSIZE(Folders); i++)
    {
        sprintf(Path, "%s\\%s", Folder, Folders[i]);
        RemoveDirectoryA(Path);
    }
    ok(RemoveDirectoryA(Folder), "error %lu\n", GetLastError());
}
