/*
 * PROJECT:     LiberNT Vulkan loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Surfaces, of which every driver has its own
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "vulkan_private.h"

struct vk_surface
{
    union
    {
        VkIcdSurfaceBase Base;
        VkIcdSurfaceWin32 Win32;
        VkIcdSurfaceDisplay Display;
        VkIcdSurfaceHeadless Headless;
    } Icd;
    ULONG DriverCount;
    VkSurfaceKHR Handles[ANYSIZE_ARRAY];
};

typedef VkResult (VKAPI_PTR *PFN_vk_create_surface)(VkInstance, const void *, const VkAllocationCallbacks *, VkSurfaceKHR *);

VkSurfaceKHR vk_driver_surface(struct vk_driver_instance *Driver, VkSurfaceKHR Handle)
{
    struct vk_surface *Surface = (struct vk_surface *)(ULONG_PTR)Handle;

    if (!Surface || Driver->Index >= Surface->DriverCount || !Surface->Handles[Driver->Index])
        return Handle;
    return Surface->Handles[Driver->Index];
}

static void vk_destroy_surface(struct vk_instance *Instance, struct vk_surface *Surface, const VkAllocationCallbacks *Allocator)
{
    struct vk_driver_instance *Driver;
    PFN_vkDestroySurfaceKHR Destroy;

    for (Driver = Instance->Drivers; Driver; Driver = Driver->Next)
    {
        Destroy = (PFN_vkDestroySurfaceKHR)Driver->Functions[VKI_vkDestroySurfaceKHR];
        if (Destroy && Driver->Index < Surface->DriverCount && Surface->Handles[Driver->Index])
            Destroy(Driver->Handle, Surface->Handles[Driver->Index], Allocator);
    }
    vk_free(Surface);
}

static VkResult vk_create_surface(struct vk_instance *Instance, enum vk_instance_function Function, enum vk_instance_extension Extension,
                                  const void *Info, const VkAllocationCallbacks *Allocator, struct vk_surface **Created)
{
    struct vk_driver_instance *Driver;
    struct vk_surface *Surface;
    PFN_vk_create_surface Create;
    VkResult Result;

    Surface = vk_alloc(FIELD_OFFSET(struct vk_surface, Handles[Instance->DriverCount]));
    if (!Surface)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    Surface->DriverCount = Instance->DriverCount;
    for (Driver = Instance->Drivers; Driver; Driver = Driver->Next)
    {
        Create = (PFN_vk_create_surface)Driver->Functions[Function];
        if (!Create || !vk_has_name(&Driver->Extensions, vk_instance_extensions[Extension]))
            continue;
        Result = Create(Driver->Handle, Info, Allocator, &Surface->Handles[Driver->Index]);
        if (Result != VK_SUCCESS)
        {
            Surface->Handles[Driver->Index] = VK_NULL_HANDLE;
            vk_destroy_surface(Instance, Surface, Allocator);
            return Result;
        }
    }
    *Created = Surface;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkCreateWin32SurfaceKHR(VkInstance instance, const VkWin32SurfaceCreateInfoKHR *pCreateInfo,
                                                                  const VkAllocationCallbacks *pAllocator, VkSurfaceKHR *pSurface)
{
    struct vk_surface *Surface;
    VkResult Result;

    Result = vk_create_surface(vk_instance(instance), VKI_vkCreateWin32SurfaceKHR, VKE_KHR_win32_surface, pCreateInfo, pAllocator, &Surface);
    if (Result != VK_SUCCESS)
        return Result;
    Surface->Icd.Win32.base.platform = VK_ICD_WSI_PLATFORM_WIN32;
    Surface->Icd.Win32.hinstance = pCreateInfo->hinstance;
    Surface->Icd.Win32.hwnd = pCreateInfo->hwnd;
    *pSurface = (VkSurfaceKHR)(ULONG_PTR)Surface;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkCreateDisplayPlaneSurfaceKHR(VkInstance instance, const VkDisplaySurfaceCreateInfoKHR *pCreateInfo,
                                                                         const VkAllocationCallbacks *pAllocator, VkSurfaceKHR *pSurface)
{
    struct vk_surface *Surface;
    VkResult Result;

    Result = vk_create_surface(vk_instance(instance), VKI_vkCreateDisplayPlaneSurfaceKHR, VKE_KHR_display, pCreateInfo, pAllocator, &Surface);
    if (Result != VK_SUCCESS)
        return Result;
    Surface->Icd.Display.base.platform = VK_ICD_WSI_PLATFORM_DISPLAY;
    Surface->Icd.Display.displayMode = pCreateInfo->displayMode;
    Surface->Icd.Display.planeIndex = pCreateInfo->planeIndex;
    Surface->Icd.Display.planeStackIndex = pCreateInfo->planeStackIndex;
    Surface->Icd.Display.transform = pCreateInfo->transform;
    Surface->Icd.Display.globalAlpha = pCreateInfo->globalAlpha;
    Surface->Icd.Display.alphaMode = pCreateInfo->alphaMode;
    Surface->Icd.Display.imageExtent = pCreateInfo->imageExtent;
    *pSurface = (VkSurfaceKHR)(ULONG_PTR)Surface;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkCreateHeadlessSurfaceEXT(VkInstance instance, const VkHeadlessSurfaceCreateInfoEXT *pCreateInfo,
                                                                     const VkAllocationCallbacks *pAllocator, VkSurfaceKHR *pSurface)
{
    struct vk_surface *Surface;
    VkResult Result;

    Result = vk_create_surface(vk_instance(instance), VKI_vkCreateHeadlessSurfaceEXT, VKE_EXT_headless_surface, pCreateInfo, pAllocator, &Surface);
    if (Result != VK_SUCCESS)
        return Result;
    Surface->Icd.Base.platform = VK_ICD_WSI_PLATFORM_HEADLESS;
    *pSurface = (VkSurfaceKHR)(ULONG_PTR)Surface;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL terminator_vkDestroySurfaceKHR(VkInstance instance, VkSurfaceKHR surface, const VkAllocationCallbacks *pAllocator)
{
    if (surface)
        vk_destroy_surface(vk_instance(instance), (struct vk_surface *)(ULONG_PTR)surface, pAllocator);
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceSurfaceCapabilities2KHR(VkPhysicalDevice physicalDevice,
    const VkPhysicalDeviceSurfaceInfo2KHR *pSurfaceInfo, VkSurfaceCapabilities2KHR *pSurfaceCapabilities)
{
    struct vk_driver_instance *Driver = vk_physical_device(physicalDevice)->Driver;
    VkPhysicalDevice Handle = vk_physical_device(physicalDevice)->Handle;
    VkPhysicalDeviceSurfaceInfo2KHR Info = *pSurfaceInfo;
    PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR Get;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR GetOld;

    Info.surface = vk_driver_surface(Driver, pSurfaceInfo->surface);
    Get = (PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR)Driver->Functions[VKI_vkGetPhysicalDeviceSurfaceCapabilities2KHR];
    if (Get)
        return Get(Handle, &Info, pSurfaceCapabilities);
    GetOld = (PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)Driver->Functions[VKI_vkGetPhysicalDeviceSurfaceCapabilitiesKHR];
    return GetOld ? GetOld(Handle, Info.surface, &pSurfaceCapabilities->surfaceCapabilities) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceSurfaceFormats2KHR(VkPhysicalDevice physicalDevice,
    const VkPhysicalDeviceSurfaceInfo2KHR *pSurfaceInfo, uint32_t *pSurfaceFormatCount, VkSurfaceFormat2KHR *pSurfaceFormats)
{
    struct vk_driver_instance *Driver = vk_physical_device(physicalDevice)->Driver;
    VkPhysicalDevice Handle = vk_physical_device(physicalDevice)->Handle;
    VkPhysicalDeviceSurfaceInfo2KHR Info = *pSurfaceInfo;
    PFN_vkGetPhysicalDeviceSurfaceFormats2KHR Get;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR GetOld;
    VkSurfaceFormatKHR *Formats;
    VkResult Result;
    uint32_t i;

    Info.surface = vk_driver_surface(Driver, pSurfaceInfo->surface);
    Get = (PFN_vkGetPhysicalDeviceSurfaceFormats2KHR)Driver->Functions[VKI_vkGetPhysicalDeviceSurfaceFormats2KHR];
    if (Get)
        return Get(Handle, &Info, pSurfaceFormatCount, pSurfaceFormats);
    GetOld = (PFN_vkGetPhysicalDeviceSurfaceFormatsKHR)Driver->Functions[VKI_vkGetPhysicalDeviceSurfaceFormatsKHR];
    if (!GetOld)
        return VK_ERROR_EXTENSION_NOT_PRESENT;
    if (!pSurfaceFormats || !*pSurfaceFormatCount)
        return GetOld(Handle, Info.surface, pSurfaceFormatCount, NULL);
    Formats = vk_alloc(*pSurfaceFormatCount * sizeof(*Formats));
    if (!Formats)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    Result = GetOld(Handle, Info.surface, pSurfaceFormatCount, Formats);
    if (Result == VK_SUCCESS || Result == VK_INCOMPLETE)
    {
        for (i = 0; i < *pSurfaceFormatCount; i++)
            pSurfaceFormats[i].surfaceFormat = Formats[i];
    }
    vk_free(Formats);
    return Result;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceSurfacePresentModes2EXT(VkPhysicalDevice physicalDevice,
    const VkPhysicalDeviceSurfaceInfo2KHR *pSurfaceInfo, uint32_t *pPresentModeCount, VkPresentModeKHR *pPresentModes)
{
    struct vk_driver_instance *Driver = vk_physical_device(physicalDevice)->Driver;
    VkPhysicalDeviceSurfaceInfo2KHR Info = *pSurfaceInfo;
    PFN_vkGetPhysicalDeviceSurfacePresentModes2EXT Get;

    Info.surface = vk_driver_surface(Driver, pSurfaceInfo->surface);
    Get = (PFN_vkGetPhysicalDeviceSurfacePresentModes2EXT)Driver->Functions[VKI_vkGetPhysicalDeviceSurfacePresentModes2EXT];
    return Get ? Get(vk_physical_device(physicalDevice)->Handle, &Info, pPresentModeCount, pPresentModes) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkCreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR *pCreateInfo,
                                                               const VkAllocationCallbacks *pAllocator, VkSwapchainKHR *pSwapchain)
{
    struct vk_device *Device = vk_device_table(device);
    VkSwapchainCreateInfoKHR Info = *pCreateInfo;

    Info.surface = vk_driver_surface(Device->Driver, pCreateInfo->surface);
    return ((PFN_vkCreateSwapchainKHR)Device->DriverFunctions[VKD_vkCreateSwapchainKHR])(device, &Info, pAllocator, pSwapchain);
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkCreateSharedSwapchainsKHR(VkDevice device, uint32_t swapchainCount,
    const VkSwapchainCreateInfoKHR *pCreateInfos, const VkAllocationCallbacks *pAllocator, VkSwapchainKHR *pSwapchains)
{
    struct vk_device *Device = vk_device_table(device);
    VkSwapchainCreateInfoKHR *Infos;
    VkResult Result;
    uint32_t i;

    Infos = vk_alloc((SIZE_T)swapchainCount * sizeof(*Infos));
    if (!Infos)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    for (i = 0; i < swapchainCount; i++)
    {
        Infos[i] = pCreateInfos[i];
        Infos[i].surface = vk_driver_surface(Device->Driver, pCreateInfos[i].surface);
    }
    Result = ((PFN_vkCreateSharedSwapchainsKHR)Device->DriverFunctions[VKD_vkCreateSharedSwapchainsKHR])(device, swapchainCount, Infos,
                                                                                                        pAllocator, pSwapchains);
    vk_free(Infos);
    return Result;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetDeviceGroupSurfacePresentModesKHR(VkDevice device, VkSurfaceKHR surface,
                                                                                 VkDeviceGroupPresentModeFlagsKHR *pModes)
{
    struct vk_device *Device = vk_device_table(device);

    return ((PFN_vkGetDeviceGroupSurfacePresentModesKHR)Device->DriverFunctions[VKD_vkGetDeviceGroupSurfacePresentModesKHR])(
        device, vk_driver_surface(Device->Driver, surface), pModes);
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetDeviceGroupSurfacePresentModes2EXT(VkDevice device,
    const VkPhysicalDeviceSurfaceInfo2KHR *pSurfaceInfo, VkDeviceGroupPresentModeFlagsKHR *pModes)
{
    struct vk_device *Device = vk_device_table(device);
    VkPhysicalDeviceSurfaceInfo2KHR Info = *pSurfaceInfo;

    Info.surface = vk_driver_surface(Device->Driver, pSurfaceInfo->surface);
    return ((PFN_vkGetDeviceGroupSurfacePresentModes2EXT)Device->DriverFunctions[VKD_vkGetDeviceGroupSurfacePresentModes2EXT])(device, &Info, pModes);
}
