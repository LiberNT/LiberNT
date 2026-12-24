/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A Vulkan layer that logs what passes through it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loader_parts.h"

PART_CONFIG PartConfig;

static VkInstance Instance;
static PFN_vkGetInstanceProcAddr NextInstance;
static PFN_vkGetDeviceProcAddr NextDevice;
static PFN_vkDestroyDevice NextDestroyDevice;
static PFN_vkQueueWaitIdle NextQueueWaitIdle;

static VkResult VKAPI_CALL LayerCreateInstance(const VkInstanceCreateInfo *Info, const VkAllocationCallbacks *Allocator, VkInstance *Created)
{
    VkLayerInstanceCreateInfo *Link = (VkLayerInstanceCreateInfo *)Info->pNext;
    PFN_vkCreateInstance Create;
    char Names[512], Layers[512];
    VkResult Result;

    PartListNames(Names, Info->ppEnabledExtensionNames, Info->enabledExtensionCount);
    PartListNames(Layers, Info->ppEnabledLayerNames, Info->enabledLayerCount);
    PartConfig.Log("%s: vkCreateInstance extensions %s layers %s", PartConfig.Name, Names, Layers);
    while (Link && (Link->sType != VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO || Link->function != VK_LAYER_LINK_INFO))
        Link = (VkLayerInstanceCreateInfo *)Link->pNext;
    if (!Link)
        return VK_ERROR_INITIALIZATION_FAILED;
    NextInstance = Link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    Link->u.pLayerInfo = Link->u.pLayerInfo->pNext;
    Create = (PFN_vkCreateInstance)NextInstance(NULL, "vkCreateInstance");
    Result = Create(Info, Allocator, Created);
    Instance = *Created;
    return Result;
}

static void VKAPI_CALL LayerDestroyInstance(VkInstance Handle, const VkAllocationCallbacks *Allocator)
{
    PartConfig.Log("%s: vkDestroyInstance", PartConfig.Name);
    ((PFN_vkDestroyInstance)NextInstance(Handle, "vkDestroyInstance"))(Handle, Allocator);
}

static void VKAPI_CALL LayerGetProperties(VkPhysicalDevice Handle, VkPhysicalDeviceProperties *Properties)
{
    PartConfig.Log("%s: vkGetPhysicalDeviceProperties", PartConfig.Name);
    ((PFN_vkGetPhysicalDeviceProperties)NextInstance(Instance, "vkGetPhysicalDeviceProperties"))(Handle, Properties);
}

static VkResult VKAPI_CALL LayerCreateDevice(VkPhysicalDevice Handle, const VkDeviceCreateInfo *Info, const VkAllocationCallbacks *Allocator, VkDevice *Created)
{
    VkLayerDeviceCreateInfo *Link = (VkLayerDeviceCreateInfo *)Info->pNext;
    PFN_vkCreateDevice Create;
    VkResult Result;

    PartConfig.Log("%s: vkCreateDevice", PartConfig.Name);
    while (Link && (Link->sType != VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO || Link->function != VK_LAYER_LINK_INFO))
        Link = (VkLayerDeviceCreateInfo *)Link->pNext;
    if (!Link)
        return VK_ERROR_INITIALIZATION_FAILED;
    NextDevice = Link->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    Create = (PFN_vkCreateDevice)Link->u.pLayerInfo->pfnNextGetInstanceProcAddr(Instance, "vkCreateDevice");
    Link->u.pLayerInfo = Link->u.pLayerInfo->pNext;
    Result = Create(Handle, Info, Allocator, Created);
    if (Result == VK_SUCCESS)
    {
        NextDestroyDevice = (PFN_vkDestroyDevice)NextDevice(*Created, "vkDestroyDevice");
        NextQueueWaitIdle = (PFN_vkQueueWaitIdle)NextDevice(*Created, "vkQueueWaitIdle");
    }
    return Result;
}

static void VKAPI_CALL LayerDestroyDevice(VkDevice Handle, const VkAllocationCallbacks *Allocator)
{
    PartConfig.Log("%s: vkDestroyDevice", PartConfig.Name);
    NextDestroyDevice(Handle, Allocator);
}

static VkResult VKAPI_CALL LayerQueueWaitIdle(VkQueue Handle)
{
    PartConfig.Log("%s: vkQueueWaitIdle", PartConfig.Name);
    return NextQueueWaitIdle(Handle);
}

static VkResult VKAPI_CALL LayerEnumerateDeviceExtensions(VkPhysicalDevice Handle, const char *Layer, uint32_t *Count, VkExtensionProperties *Properties)
{
    PartConfig.Log("%s: vkEnumerateDeviceExtensionProperties of %s", PartConfig.Name, Layer ? Layer : "nobody");
    return ((PFN_vkEnumerateDeviceExtensionProperties)NextInstance(Instance, "vkEnumerateDeviceExtensionProperties"))(Handle, Layer, Count, Properties);
}

PFN_vkVoidFunction VKAPI_CALL TestLayerGetDeviceProcAddr(VkDevice Handle, const char *Name)
{
    if (!strcmp(Name, "vkGetDeviceProcAddr"))
        return (PFN_vkVoidFunction)TestLayerGetDeviceProcAddr;
    if (!strcmp(Name, "vkDestroyDevice"))
        return (PFN_vkVoidFunction)LayerDestroyDevice;
    if (!strcmp(Name, "vkQueueWaitIdle"))
        return (PFN_vkVoidFunction)LayerQueueWaitIdle;
    return NextDevice ? NextDevice(Handle, Name) : NULL;
}

PFN_vkVoidFunction VKAPI_CALL TestLayerGetInstanceProcAddr(VkInstance Handle, const char *Name)
{
    if (!strcmp(Name, "vkGetInstanceProcAddr"))
        return (PFN_vkVoidFunction)TestLayerGetInstanceProcAddr;
    if (!strcmp(Name, "vkCreateInstance"))
        return (PFN_vkVoidFunction)LayerCreateInstance;
    if (!strcmp(Name, "vkDestroyInstance"))
        return (PFN_vkVoidFunction)LayerDestroyInstance;
    if (!strcmp(Name, "vkGetPhysicalDeviceProperties"))
        return (PFN_vkVoidFunction)LayerGetProperties;
    if (!strcmp(Name, "vkEnumerateDeviceExtensionProperties"))
        return (PFN_vkVoidFunction)LayerEnumerateDeviceExtensions;
    if (!strcmp(Name, "vkCreateDevice"))
        return (PFN_vkVoidFunction)LayerCreateDevice;
    if (!strcmp(Name, "vkGetDeviceProcAddr") || !strcmp(Name, "vkDestroyDevice") || !strcmp(Name, "vkQueueWaitIdle"))
        return TestLayerGetDeviceProcAddr(VK_NULL_HANDLE, Name);
    return NextInstance ? NextInstance(Handle, Name) : NULL;
}

VkResult VKAPI_CALL TestLayerEnumerateVersion(const VkEnumerateInstanceVersionChain *Chain, uint32_t *Version)
{
    VkResult Result = Chain->pfnNextLayer(Chain->pNextLink, Version);

    if (PartConfig.Log)
        PartConfig.Log("%s: vkEnumerateInstanceVersion", PartConfig.Name);
    *Version = VK_MAKE_API_VERSION(0, 1, 7, 7);
    return Result;
}

VkResult VKAPI_CALL TestLayerEnumerateExtensions(const VkEnumerateInstanceExtensionPropertiesChain *Chain, const char *Layer,
                                                 uint32_t *Count, VkExtensionProperties *Properties)
{
    if (PartConfig.Log)
        PartConfig.Log("%s: vkEnumerateInstanceExtensionProperties of %s", PartConfig.Name, Layer ? Layer : "nobody");
    return Chain->pfnNextLayer(Chain->pNextLink, Layer, Count, Properties);
}

VkResult VKAPI_CALL TestLayerEnumerateLayers(const VkEnumerateInstanceLayerPropertiesChain *Chain, uint32_t *Count, VkLayerProperties *Properties)
{
    if (PartConfig.Log)
        PartConfig.Log("%s: vkEnumerateInstanceLayerProperties", PartConfig.Name);
    return Chain->pfnNextLayer(Chain->pNextLink, Count, Properties);
}

VkResult VKAPI_CALL TestNegotiateLayer(VkNegotiateLayerInterface *Version)
{
    if (Version->loaderLayerInterfaceVersion > 2)
        Version->loaderLayerInterfaceVersion = 2;
    Version->pfnGetInstanceProcAddr = TestLayerGetInstanceProcAddr;
    Version->pfnGetDeviceProcAddr = TestLayerGetDeviceProcAddr;
    Version->pfnGetPhysicalDeviceProcAddr = NULL;
    return VK_SUCCESS;
}
