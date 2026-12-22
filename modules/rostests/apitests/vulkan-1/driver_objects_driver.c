/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A Vulkan driver without hardware that notices when the loader writes into its objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <string.h>
#include <wine/vulkan.h>
#include "driver_objects.h"

#define LOADER_MAGIC 0x01CDC0DE

/* The objects start with a pointer the driver needs, as C++ objects do. */
typedef struct
{
    const void *Own;
    ULONG Index;
} DRIVER_OBJECT;

typedef struct
{
    ULONG_PTR LoaderData;
} DRIVER_DEVICE;

static const ULONG OwnData;
static DRIVER_OBJECT Instances[INSTANCE_COUNT];
static DRIVER_OBJECT Physicals[INSTANCE_COUNT][DEVICES_PER_INSTANCE];
static DRIVER_DEVICE Device;

__declspec(dllexport) DRIVER_STATE DriverState;

static DRIVER_OBJECT *CheckObject(const void *Handle, const char *Caller)
{
    DRIVER_OBJECT *Object = (DRIVER_OBJECT *)Handle;

    DriverState.Calls++;
    if (Object->Own != &OwnData)
    {
        if (!DriverState.Overwritten++)
            DriverState.FirstOverwritten = Caller;
    }
    return Object;
}

static VkResult VKAPI_CALL DriverCreateInstance(const VkInstanceCreateInfo *Info, const VkAllocationCallbacks *Allocator,
                                                VkInstance *Instance)
{
    ULONG i, j;

    for (i = 0; i < INSTANCE_COUNT && DriverState.InstanceAlive[i]; i++) ;
    if (i == INSTANCE_COUNT)
        return VK_ERROR_INITIALIZATION_FAILED;
    Instances[i].Own = &OwnData;
    Instances[i].Index = i;
    DriverState.InstanceAlive[i] = TRUE;
    for (j = 0; j < DEVICES_PER_INSTANCE; j++)
    {
        Physicals[i][j].Own = &OwnData;
        Physicals[i][j].Index = i * DEVICES_PER_INSTANCE + j;
    }
    *Instance = (VkInstance)&Instances[i];
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverDestroyInstance(VkInstance Instance, const VkAllocationCallbacks *Allocator)
{
    DriverState.InstanceAlive[CheckObject(Instance, "vkDestroyInstance")->Index] = FALSE;
}

static VkResult VKAPI_CALL DriverEnumeratePhysicalDevices(VkInstance Instance, uint32_t *Count, VkPhysicalDevice *Devices)
{
    ULONG Index = CheckObject(Instance, "vkEnumeratePhysicalDevices")->Index, i;

    for (i = 0; Devices && i < *Count && i < DEVICES_PER_INSTANCE; i++)
        Devices[i] = (VkPhysicalDevice)&Physicals[Index][i];
    *Count = Devices ? i : DEVICES_PER_INSTANCE;
    return Devices && i < DEVICES_PER_INSTANCE ? VK_INCOMPLETE : VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverEnumeratePhysicalDeviceGroups(VkInstance Instance, uint32_t *Count,
                                                               VkPhysicalDeviceGroupProperties *Groups)
{
    ULONG Index = CheckObject(Instance, "vkEnumeratePhysicalDeviceGroups")->Index, i;

    if (Groups && *Count)
    {
        Groups->physicalDeviceCount = DEVICES_PER_INSTANCE;
        for (i = 0; i < DEVICES_PER_INSTANCE; i++)
            Groups->physicalDevices[i] = (VkPhysicalDevice)&Physicals[Index][i];
        Groups->subsetAllocation = VK_FALSE;
    }
    *Count = 1;
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverGetPhysicalDeviceProperties(VkPhysicalDevice Physical, VkPhysicalDeviceProperties *Properties)
{
    memset(Properties, 0, sizeof(*Properties));
    Properties->apiVersion = VK_API_VERSION_1_1;
    Properties->deviceType = VK_PHYSICAL_DEVICE_TYPE_OTHER;
    Properties->deviceID = CheckObject(Physical, "vkGetPhysicalDeviceProperties")->Index;
    strcpy(Properties->deviceName, "test");
}

static void VKAPI_CALL DriverGetQueueFamilies(VkPhysicalDevice Physical, uint32_t *Count, VkQueueFamilyProperties *Families)
{
    CheckObject(Physical, "vkGetPhysicalDeviceQueueFamilyProperties");
    *Count = 0;
}

static VkResult VKAPI_CALL DriverEnumerateInstanceExtensions(const char *Layer, uint32_t *Count, VkExtensionProperties *Properties)
{
    *Count = 0;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverEnumerateDeviceExtensions(VkPhysicalDevice Physical, const char *Layer, uint32_t *Count,
                                                           VkExtensionProperties *Properties)
{
    CheckObject(Physical, "vkEnumerateDeviceExtensionProperties");
    *Count = 0;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverEnumerateInstanceVersion(uint32_t *Version)
{
    *Version = VK_API_VERSION_1_1;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL DriverCreateDevice(VkPhysicalDevice Physical, const VkDeviceCreateInfo *Info,
                                              const VkAllocationCallbacks *Allocator, VkDevice *Created)
{
    Device.LoaderData = LOADER_MAGIC;
    DriverState.DevicePhysicalIndex = CheckObject(Physical, "vkCreateDevice")->Index;
    DriverState.DeviceAlive = TRUE;
    *Created = (VkDevice)&Device;
    return VK_SUCCESS;
}

static void VKAPI_CALL DriverDestroyDevice(VkDevice Destroyed, const VkAllocationCallbacks *Allocator)
{
    if ((void *)Destroyed == &Device)
        DriverState.DeviceAlive = FALSE;
}

static VkResult VKAPI_CALL DriverUnused(void)
{
    return VK_ERROR_INITIALIZATION_FAILED;
}

static PFN_vkVoidFunction VKAPI_CALL DriverGetDeviceProcAddr(VkDevice Asked, const char *Name)
{
    return !strcmp(Name, "vkDestroyDevice") ? (PFN_vkVoidFunction)DriverDestroyDevice : NULL;
}

__declspec(dllexport) PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance Instance, const char *Name)
{
    static const struct
    {
        const char *Name;
        PFN_vkVoidFunction Function;
    } Functions[] =
    {
        { "vkCreateInstance", (PFN_vkVoidFunction)DriverCreateInstance },
        { "vkDestroyInstance", (PFN_vkVoidFunction)DriverDestroyInstance },
        { "vkEnumeratePhysicalDevices", (PFN_vkVoidFunction)DriverEnumeratePhysicalDevices },
        { "vkEnumeratePhysicalDeviceGroups", (PFN_vkVoidFunction)DriverEnumeratePhysicalDeviceGroups },
        { "vkGetPhysicalDeviceProperties", (PFN_vkVoidFunction)DriverGetPhysicalDeviceProperties },
        { "vkGetPhysicalDeviceQueueFamilyProperties", (PFN_vkVoidFunction)DriverGetQueueFamilies },
        { "vkEnumerateInstanceExtensionProperties", (PFN_vkVoidFunction)DriverEnumerateInstanceExtensions },
        { "vkEnumerateDeviceExtensionProperties", (PFN_vkVoidFunction)DriverEnumerateDeviceExtensions },
        { "vkEnumerateInstanceVersion", (PFN_vkVoidFunction)DriverEnumerateInstanceVersion },
        { "vkCreateDevice", (PFN_vkVoidFunction)DriverCreateDevice },
        { "vkGetDeviceProcAddr", (PFN_vkVoidFunction)DriverGetDeviceProcAddr },
        { "vkGetPhysicalDeviceFeatures", (PFN_vkVoidFunction)DriverUnused },
        { "vkGetPhysicalDeviceFormatProperties", (PFN_vkVoidFunction)DriverUnused },
        { "vkGetPhysicalDeviceImageFormatProperties", (PFN_vkVoidFunction)DriverUnused },
        { "vkGetPhysicalDeviceMemoryProperties", (PFN_vkVoidFunction)DriverUnused },
        { "vkGetPhysicalDeviceSparseImageFormatProperties", (PFN_vkVoidFunction)DriverUnused },
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Functions); i++)
    {
        if (!strcmp(Functions[i].Name, Name))
            return Functions[i].Function;
    }
    return NULL;
}

__declspec(dllexport) VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *Version)
{
    if (*Version > 5)
        *Version = 5;
    return VK_SUCCESS;
}
