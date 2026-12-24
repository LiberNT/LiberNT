/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A Vulkan driver without hardware that logs what the loader asks of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loader_parts.h"

#define MAX_DEVICES 4

PART_CONFIG PartConfig;

typedef struct
{
    VK_LOADER_DATA Loader;
    uint32_t Index;
} DRIVER_OBJECT;

static DRIVER_OBJECT Instance, Physical[MAX_DEVICES], Device, Queue, CommandBuffer;
static int Surface, Swapchain, Messenger;

static uint32_t PhysicalIndex(VkPhysicalDevice Handle)
{
    uint32_t i;

    for (i = 0; i < MAX_DEVICES; i++)
    {
        if ((void *)Handle == &Physical[i])
            return i;
    }
    PartConfig.Log("%s: physical device of somebody else", PartConfig.Name);
    return 0;
}

static VkResult VKAPI_CALL DriverCreateInstance(const VkInstanceCreateInfo *Info, const VkAllocationCallbacks *Allocator, VkInstance *Created)
{
    const uint32_t Api = Info->pApplicationInfo ? Info->pApplicationInfo->apiVersion : 0;
    const VkBaseInStructure *Next;
    char Names[512];
    uint32_t i;

    PartListNames(Names, Info->ppEnabledExtensionNames, Info->enabledExtensionCount);
    PartConfig.Log("%s: vkCreateInstance api %u.%u extensions %s layers %u flags %u", PartConfig.Name, VK_API_VERSION_MAJOR(Api),
                   VK_API_VERSION_MINOR(Api), Names, Info->enabledLayerCount, Info->flags);
    for (Next = Info->pNext; Next; Next = Next->pNext)
    {
        if (Next->sType != VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO)
            PartConfig.Log("%s: chained structure %d", PartConfig.Name, Next->sType);
    }
    if (PartConfig.CreateResult != VK_SUCCESS)
        return PartConfig.CreateResult;
    set_loader_magic_value(&Instance);
    for (i = 0; i < MAX_DEVICES; i++)
        set_loader_magic_value(&Physical[i]);
    *Created = (VkInstance)&Instance;
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverDestroyInstance(VkInstance Handle, const VkAllocationCallbacks *Allocator)
{
    PartConfig.Log("%s: vkDestroyInstance%s", PartConfig.Name, (void *)Handle == &Instance ? "" : " of somebody else");
}

static VkResult VKAPI_CALL DriverEnumeratePhysicalDevices(VkInstance Handle, uint32_t *Count, VkPhysicalDevice *Devices)
{
    uint32_t i;

    if ((void *)Handle != &Instance)
        PartConfig.Log("%s: vkEnumeratePhysicalDevices of somebody else", PartConfig.Name);
    if (PartConfig.EnumerateResult != VK_SUCCESS)
        return PartConfig.EnumerateResult;
    for (i = 0; Devices && i < *Count && i < PartConfig.DeviceCount; i++)
        Devices[i] = (VkPhysicalDevice)&Physical[i];
    *Count = Devices ? i : PartConfig.DeviceCount;
    return Devices && i < PartConfig.DeviceCount ? VK_INCOMPLETE : VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverEnumeratePhysicalDeviceGroups(VkInstance Handle, uint32_t *Count, VkPhysicalDeviceGroupProperties *Groups)
{
    uint32_t i;

    if (!Groups)
    {
        *Count = 1;
        return VK_SUCCESS;
    }
    if (!*Count)
        return VK_INCOMPLETE;
    *Count = 1;
    Groups->physicalDeviceCount = PartConfig.DeviceCount;
    for (i = 0; i < PartConfig.DeviceCount; i++)
        Groups->physicalDevices[i] = (VkPhysicalDevice)&Physical[i];
    Groups->subsetAllocation = VK_FALSE;
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverGetProperties(VkPhysicalDevice Handle, VkPhysicalDeviceProperties *Properties)
{
    memset(Properties, 0, sizeof(*Properties));
    Properties->apiVersion = PartConfig.ApiVersion;
    Properties->deviceType = PartConfig.DeviceType;
    Properties->deviceID = PartConfig.DeviceId + PhysicalIndex(Handle);
    sprintf(Properties->deviceName, "%s%u", PartConfig.Name, PhysicalIndex(Handle));
}

static void VKAPI_CALL DriverGetProperties2(VkPhysicalDevice Handle, VkPhysicalDeviceProperties2 *Properties)
{
    DriverGetProperties(Handle, &Properties->properties);
}

static void VKAPI_CALL DriverGetQueueFamilies(VkPhysicalDevice Handle, uint32_t *Count, VkQueueFamilyProperties *Families)
{
    PhysicalIndex(Handle);
    if (Families && *Count)
    {
        memset(Families, 0, sizeof(*Families));
        Families->queueFlags = VK_QUEUE_GRAPHICS_BIT;
        Families->queueCount = 1;
    }
    *Count = 1;
}

static VkResult VKAPI_CALL DriverEnumerateInstanceExtensions(const char *Layer, uint32_t *Count, VkExtensionProperties *Properties)
{
    return PartReturnNames(PartConfig.InstanceExtensions, Count, Properties);
}

static VkResult VKAPI_CALL DriverEnumerateDeviceExtensions(VkPhysicalDevice Handle, const char *Layer, uint32_t *Count, VkExtensionProperties *Properties)
{
    PhysicalIndex(Handle);
    return PartReturnNames(PartConfig.DeviceExtensions, Count, Properties);
}

static VkResult VKAPI_CALL DriverEnumerateInstanceVersion(uint32_t *Version)
{
    *Version = PartConfig.ApiVersion;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverCreateDevice(VkPhysicalDevice Handle, const VkDeviceCreateInfo *Info, const VkAllocationCallbacks *Allocator, VkDevice *Created)
{
    const VkBaseInStructure *Next;
    char Names[512];

    PartListNames(Names, Info->ppEnabledExtensionNames, Info->enabledExtensionCount);
    PartConfig.Log("%s: vkCreateDevice on %u extensions %s layers %u", PartConfig.Name, PhysicalIndex(Handle), Names, Info->enabledLayerCount);
    for (Next = Info->pNext; Next; Next = Next->pNext)
    {
        if (Next->sType == VK_STRUCTURE_TYPE_DEVICE_GROUP_DEVICE_CREATE_INFO)
        {
            const VkDeviceGroupDeviceCreateInfo *Group = (const VkDeviceGroupDeviceCreateInfo *)Next;

            PartConfig.Log("%s: device group of %u, first %u", PartConfig.Name, Group->physicalDeviceCount, PhysicalIndex(Group->pPhysicalDevices[0]));
        }
    }
    set_loader_magic_value(&Device);
    *Created = (VkDevice)&Device;
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverDestroyDevice(VkDevice Handle, const VkAllocationCallbacks *Allocator)
{
    PartConfig.Log("%s: vkDestroyDevice%s", PartConfig.Name, (void *)Handle == &Device ? "" : " of somebody else");
}

static void VKAPI_CALL DriverGetDeviceQueue(VkDevice Handle, uint32_t Family, uint32_t Index, VkQueue *Returned)
{
    set_loader_magic_value(&Queue);
    *Returned = (VkQueue)&Queue;
}

static VkResult VKAPI_CALL DriverQueueWaitIdle(VkQueue Handle)
{
    PartConfig.Log("%s: vkQueueWaitIdle%s", PartConfig.Name, (void *)Handle == &Queue ? "" : " of somebody else");
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverAllocateCommandBuffers(VkDevice Handle, const VkCommandBufferAllocateInfo *Info, VkCommandBuffer *Buffers)
{
    set_loader_magic_value(&CommandBuffer);
    *Buffers = (VkCommandBuffer)&CommandBuffer;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverEndCommandBuffer(VkCommandBuffer Handle)
{
    PartConfig.Log("%s: vkEndCommandBuffer%s", PartConfig.Name, (void *)Handle == &CommandBuffer ? "" : " of somebody else");
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverCreateWin32Surface(VkInstance Handle, const VkWin32SurfaceCreateInfoKHR *Info, const VkAllocationCallbacks *Allocator, VkSurfaceKHR *Created)
{
    PartConfig.Log("%s: vkCreateWin32SurfaceKHR%s", PartConfig.Name, (void *)Handle == &Instance ? "" : " of somebody else");
    *Created = (VkSurfaceKHR)(ULONG_PTR)&Surface;
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverDestroySurface(VkInstance Handle, VkSurfaceKHR Destroyed, const VkAllocationCallbacks *Allocator)
{
    PartConfig.Log("%s: vkDestroySurfaceKHR%s", PartConfig.Name, Destroyed == (VkSurfaceKHR)(ULONG_PTR)&Surface ? "" : " of somebody else");
}

static BOOL OwnSurface(VkSurfaceKHR Handle)
{
    return Handle == (VkSurfaceKHR)(ULONG_PTR)&Surface;
}

static VkResult VKAPI_CALL DriverGetSurfaceSupport(VkPhysicalDevice Handle, uint32_t Family, VkSurfaceKHR Asked, VkBool32 *Supported)
{
    PartConfig.Log("%s: vkGetPhysicalDeviceSurfaceSupportKHR on %u, %s surface", PartConfig.Name, PhysicalIndex(Handle), OwnSurface(Asked) ? "own" : "other");
    *Supported = VK_TRUE;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverGetSurfaceCapabilities(VkPhysicalDevice Handle, VkSurfaceKHR Asked, VkSurfaceCapabilitiesKHR *Capabilities)
{
    PartConfig.Log("%s: vkGetPhysicalDeviceSurfaceCapabilitiesKHR, %s surface", PartConfig.Name, OwnSurface(Asked) ? "own" : "other");
    memset(Capabilities, 0, sizeof(*Capabilities));
    Capabilities->minImageCount = 2;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverGetSurfaceCapabilities2(VkPhysicalDevice Handle, const VkPhysicalDeviceSurfaceInfo2KHR *Info, VkSurfaceCapabilities2KHR *Capabilities)
{
    PartConfig.Log("%s: vkGetPhysicalDeviceSurfaceCapabilities2KHR, %s surface", PartConfig.Name, OwnSurface(Info->surface) ? "own" : "other");
    Capabilities->surfaceCapabilities.minImageCount = 3;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverGetSurfaceFormats(VkPhysicalDevice Handle, VkSurfaceKHR Asked, uint32_t *Count, VkSurfaceFormatKHR *Formats)
{
    PartConfig.Log("%s: vkGetPhysicalDeviceSurfaceFormatsKHR, %s surface", PartConfig.Name, OwnSurface(Asked) ? "own" : "other");
    if (Formats && *Count)
    {
        Formats->format = VK_FORMAT_B8G8R8A8_UNORM;
        Formats->colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    }
    *Count = 1;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverGetSurfacePresentModes(VkPhysicalDevice Handle, VkSurfaceKHR Asked, uint32_t *Count, VkPresentModeKHR *Modes)
{
    PartConfig.Log("%s: vkGetPhysicalDeviceSurfacePresentModesKHR, %s surface", PartConfig.Name, OwnSurface(Asked) ? "own" : "other");
    *Count = 1;
    return VK_SUCCESS;
}

static VkBool32 VKAPI_CALL DriverGetWin32PresentationSupport(VkPhysicalDevice Handle, uint32_t Family)
{
    PartConfig.Log("%s: vkGetPhysicalDeviceWin32PresentationSupportKHR on %u", PartConfig.Name, PhysicalIndex(Handle));
    return VK_TRUE;
}

static VkResult VKAPI_CALL DriverCreateSwapchain(VkDevice Handle, const VkSwapchainCreateInfoKHR *Info, const VkAllocationCallbacks *Allocator, VkSwapchainKHR *Created)
{
    PartConfig.Log("%s: vkCreateSwapchainKHR, %s surface", PartConfig.Name, OwnSurface(Info->surface) ? "own" : "other");
    *Created = (VkSwapchainKHR)(ULONG_PTR)&Swapchain;
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverDestroySwapchain(VkDevice Handle, VkSwapchainKHR Destroyed, const VkAllocationCallbacks *Allocator)
{
    PartConfig.Log("%s: vkDestroySwapchainKHR%s", PartConfig.Name, Destroyed == (VkSwapchainKHR)(ULONG_PTR)&Swapchain ? "" : " of somebody else");
}

static VkResult VKAPI_CALL DriverCreateMessenger(VkInstance Handle, const VkDebugUtilsMessengerCreateInfoEXT *Info, const VkAllocationCallbacks *Allocator, VkDebugUtilsMessengerEXT *Created)
{
    PartConfig.Log("%s: vkCreateDebugUtilsMessengerEXT", PartConfig.Name);
    *Created = (VkDebugUtilsMessengerEXT)(ULONG_PTR)&Messenger;
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverDestroyMessenger(VkInstance Handle, VkDebugUtilsMessengerEXT Destroyed, const VkAllocationCallbacks *Allocator)
{
    PartConfig.Log("%s: vkDestroyDebugUtilsMessengerEXT%s", PartConfig.Name, Destroyed == (VkDebugUtilsMessengerEXT)(ULONG_PTR)&Messenger ? "" : " of somebody else");
}

static void VKAPI_CALL DriverSubmitMessage(VkInstance Handle, VkDebugUtilsMessageSeverityFlagBitsEXT Severity, VkDebugUtilsMessageTypeFlagsEXT Types,
                                           const VkDebugUtilsMessengerCallbackDataEXT *Data)
{
    PartConfig.Log("%s: vkSubmitDebugUtilsMessageEXT%s", PartConfig.Name, (void *)Handle == &Instance ? "" : " of somebody else");
}

static VkResult VKAPI_CALL DriverCreateReport(VkInstance Handle, const VkDebugReportCallbackCreateInfoEXT *Info, const VkAllocationCallbacks *Allocator, VkDebugReportCallbackEXT *Created)
{
    PartConfig.Log("%s: vkCreateDebugReportCallbackEXT", PartConfig.Name);
    *Created = (VkDebugReportCallbackEXT)(ULONG_PTR)&Messenger;
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverDestroyReport(VkInstance Handle, VkDebugReportCallbackEXT Destroyed, const VkAllocationCallbacks *Allocator)
{
    PartConfig.Log("%s: vkDestroyDebugReportCallbackEXT%s", PartConfig.Name, Destroyed == (VkDebugReportCallbackEXT)(ULONG_PTR)&Messenger ? "" : " of somebody else");
}

static void VKAPI_CALL DriverReportMessage(VkInstance Handle, VkDebugReportFlagsEXT Flags, VkDebugReportObjectTypeEXT Type, uint64_t Object,
                                           size_t Location, int32_t Code, const char *Prefix, const char *Message)
{
    PartConfig.Log("%s: vkDebugReportMessageEXT%s", PartConfig.Name, (void *)Handle == &Instance ? "" : " of somebody else");
}

static VkResult VKAPI_CALL DriverSetObjectName(VkDevice Handle, const VkDebugUtilsObjectNameInfoEXT *Info)
{
    const char *Object = "other";

    if (Info->objectHandle == (uint64_t)(ULONG_PTR)&Instance || Info->objectHandle == (uint64_t)(ULONG_PTR)&Surface ||
        Info->objectHandle == (uint64_t)(ULONG_PTR)&Device || Info->objectHandle == (uint64_t)(ULONG_PTR)&Physical[0])
        Object = "own";
    PartConfig.Log("%s: vkSetDebugUtilsObjectNameEXT type %d, %s object", PartConfig.Name, Info->objectType, Object);
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverGetFeatures(VkPhysicalDevice Handle, VkPhysicalDeviceFeatures *Features)
{
    PhysicalIndex(Handle);
    memset(Features, 0, sizeof(*Features));
    Features->geometryShader = VK_TRUE;
}

static void VKAPI_CALL DriverGetFormatProperties(VkPhysicalDevice Handle, VkFormat Format, VkFormatProperties *Properties)
{
    PhysicalIndex(Handle);
    memset(Properties, 0, sizeof(*Properties));
    Properties->linearTilingFeatures = Format;
}

static VkResult VKAPI_CALL DriverGetImageFormatProperties(VkPhysicalDevice Handle, VkFormat Format, VkImageType Type, VkImageTiling Tiling,
                                                          VkImageUsageFlags Usage, VkImageCreateFlags Flags, VkImageFormatProperties *Properties)
{
    PhysicalIndex(Handle);
    memset(Properties, 0, sizeof(*Properties));
    Properties->maxMipLevels = Format * 100 + Type * 10 + Tiling;
    Properties->maxArrayLayers = Usage * 10 + Flags;
    return Format == VK_FORMAT_UNDEFINED ? VK_ERROR_FORMAT_NOT_SUPPORTED : VK_SUCCESS;
}

static void VKAPI_CALL DriverGetMemoryProperties(VkPhysicalDevice Handle, VkPhysicalDeviceMemoryProperties *Properties)
{
    PhysicalIndex(Handle);
    memset(Properties, 0, sizeof(*Properties));
    Properties->memoryHeapCount = 3;
}

static void VKAPI_CALL DriverGetSparseProperties(VkPhysicalDevice Handle, VkFormat Format, VkImageType Type, VkSampleCountFlagBits Samples,
                                                 VkImageUsageFlags Usage, VkImageTiling Tiling, uint32_t *Count, VkSparseImageFormatProperties *Properties)
{
    PhysicalIndex(Handle);
    if (Properties && *Count)
    {
        memset(Properties, 0, sizeof(*Properties));
        Properties->aspectMask = Format;
    }
    *Count = 1;
}

static uint32_t VKAPI_CALL DriverPrivatePhysical(VkPhysicalDevice Handle, uint32_t Value)
{
    PartConfig.Log("%s: vkGetPhysicalDevicePrivateTEST on %u", PartConfig.Name, PhysicalIndex(Handle));
    return Value + 1;
}

static uint32_t VKAPI_CALL DriverPrivateDevice(VkDevice Handle, uint32_t Value)
{
    PartConfig.Log("%s: vkDevicePrivateTEST%s", PartConfig.Name, (void *)Handle == &Device ? "" : " of somebody else");
    return Value + 2;
}

static VkResult VKAPI_CALL DriverUnused(void)
{
    return VK_ERROR_INITIALIZATION_FAILED;
}

typedef struct
{
    const char *Name;
    PFN_vkVoidFunction Function;
} ENTRY;

static PFN_vkVoidFunction Find(const ENTRY *Entries, size_t Count, const char *Name)
{
    size_t i;

    for (i = 0; i < Count; i++)
    {
        if (!strcmp(Entries[i].Name, Name))
            return Entries[i].Function;
    }
    return NULL;
}

#define E(name, function) { name, (PFN_vkVoidFunction)function }

static const ENTRY DeviceEntries[] =
{
    E("vkDestroyDevice", DriverDestroyDevice), E("vkGetDeviceQueue", DriverGetDeviceQueue), E("vkQueueWaitIdle", DriverQueueWaitIdle),
    E("vkAllocateCommandBuffers", DriverAllocateCommandBuffers), E("vkEndCommandBuffer", DriverEndCommandBuffer),
    E("vkCreateSwapchainKHR", DriverCreateSwapchain), E("vkDestroySwapchainKHR", DriverDestroySwapchain),
    E("vkSetDebugUtilsObjectNameEXT", DriverSetObjectName), E("vkDevicePrivateTEST", DriverPrivateDevice),
};

static PFN_vkVoidFunction VKAPI_CALL DriverGetDeviceProcAddr(VkDevice Handle, const char *Name)
{
    PFN_vkVoidFunction Function;

    if (PartConfig.Missing && strstr(Name, PartConfig.Missing))
        return NULL;
    Function = Find(DeviceEntries, ARRAYSIZE(DeviceEntries), Name);
    return Function || !PartConfig.KnowsEverything ? Function : (PFN_vkVoidFunction)DriverUnused;
}

static const ENTRY PhysicalEntries[] =
{
    E("vkGetPhysicalDeviceProperties", DriverGetProperties), E("vkGetPhysicalDeviceProperties2", DriverGetProperties2),
    E("vkGetPhysicalDeviceProperties2KHR", DriverGetProperties2),
    E("vkGetPhysicalDeviceQueueFamilyProperties", DriverGetQueueFamilies),
    E("vkEnumerateDeviceExtensionProperties", DriverEnumerateDeviceExtensions), E("vkCreateDevice", DriverCreateDevice),
    E("vkGetPhysicalDeviceSurfaceSupportKHR", DriverGetSurfaceSupport),
    E("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", DriverGetSurfaceCapabilities),
    E("vkGetPhysicalDeviceSurfaceCapabilities2KHR", DriverGetSurfaceCapabilities2),
    E("vkGetPhysicalDeviceSurfaceFormatsKHR", DriverGetSurfaceFormats),
    E("vkGetPhysicalDeviceSurfacePresentModesKHR", DriverGetSurfacePresentModes),
    E("vkGetPhysicalDeviceWin32PresentationSupportKHR", DriverGetWin32PresentationSupport),
    E("vkGetPhysicalDevicePrivateTEST", DriverPrivatePhysical),
    E("vkGetPhysicalDeviceFeatures", DriverGetFeatures), E("vkGetPhysicalDeviceFormatProperties", DriverGetFormatProperties),
    E("vkGetPhysicalDeviceImageFormatProperties", DriverGetImageFormatProperties),
    E("vkGetPhysicalDeviceMemoryProperties", DriverGetMemoryProperties),
    E("vkGetPhysicalDeviceSparseImageFormatProperties", DriverGetSparseProperties),
};

static const ENTRY InstanceEntries[] =
{
    E("vkCreateInstance", DriverCreateInstance), E("vkDestroyInstance", DriverDestroyInstance),
    E("vkEnumeratePhysicalDevices", DriverEnumeratePhysicalDevices),
    E("vkEnumerateInstanceExtensionProperties", DriverEnumerateInstanceExtensions),
    E("vkGetDeviceProcAddr", DriverGetDeviceProcAddr), E("vkCreateWin32SurfaceKHR", DriverCreateWin32Surface),
    E("vkDestroySurfaceKHR", DriverDestroySurface), E("vkCreateDebugUtilsMessengerEXT", DriverCreateMessenger),
    E("vkDestroyDebugUtilsMessengerEXT", DriverDestroyMessenger), E("vkSubmitDebugUtilsMessageEXT", DriverSubmitMessage),
    E("vkCreateDebugReportCallbackEXT", DriverCreateReport), E("vkDestroyDebugReportCallbackEXT", DriverDestroyReport),
    E("vkDebugReportMessageEXT", DriverReportMessage),
};

PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance Handle, const char *Name)
{
    if (PartConfig.Missing && strstr(Name, PartConfig.Missing))
        return NULL;
    return Find(PhysicalEntries, ARRAYSIZE(PhysicalEntries), Name);
}

VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *Version)
{
    if (*Version > PartConfig.Interface)
        *Version = PartConfig.Interface;
    return VK_SUCCESS;
}

PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance Handle, const char *Name)
{
    PFN_vkVoidFunction Function;

    if (PartConfig.Missing && strstr(Name, PartConfig.Missing))
        return NULL;
    if (!strcmp(Name, "vkEnumerateInstanceVersion"))
        return PartConfig.ApiVersion >= VK_API_VERSION_1_1 ? (PFN_vkVoidFunction)DriverEnumerateInstanceVersion : NULL;
    if (!strcmp(Name, "vkEnumeratePhysicalDeviceGroups"))
        return PartConfig.ApiVersion >= VK_API_VERSION_1_1 ? (PFN_vkVoidFunction)DriverEnumeratePhysicalDeviceGroups : NULL;
    if (!strcmp(Name, "vk_icdGetPhysicalDeviceProcAddr") && !PartConfig.NoPhysicalDeviceProcAddr)
        return (PFN_vkVoidFunction)vk_icdGetPhysicalDeviceProcAddr;
    if (!strcmp(Name, "vk_icdNegotiateLoaderICDInterfaceVersion"))
        return (PFN_vkVoidFunction)vk_icdNegotiateLoaderICDInterfaceVersion;
    Function = Find(InstanceEntries, ARRAYSIZE(InstanceEntries), Name);
    if (!Function)
        Function = Find(PhysicalEntries, ARRAYSIZE(PhysicalEntries), Name);
    return Function ? Function : DriverGetDeviceProcAddr(VK_NULL_HANDLE, Name);
}
