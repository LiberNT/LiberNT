/*
 * PROJECT:     LiberNT Vulkan loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Functions that older drivers lack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "vulkan_private.h"

#define VK_CALL_DRIVER(Name, ...) \
    struct vk_driver_instance *Driver = vk_physical_device(physicalDevice)->Driver; \
    VkPhysicalDevice Handle = vk_physical_device(physicalDevice)->Handle; \
    if (Driver->Functions[VKI_##Name]) \
        return ((PFN_##Name)Driver->Functions[VKI_##Name])(Handle, __VA_ARGS__)

VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceFeatures2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures2 *pFeatures)
{
    VK_CALL_DRIVER(vkGetPhysicalDeviceFeatures2, pFeatures);
    ((PFN_vkGetPhysicalDeviceFeatures)Driver->Functions[VKI_vkGetPhysicalDeviceFeatures])(Handle, &pFeatures->features);
}

VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceProperties2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties2 *pProperties)
{
    VK_CALL_DRIVER(vkGetPhysicalDeviceProperties2, pProperties);
    ((PFN_vkGetPhysicalDeviceProperties)Driver->Functions[VKI_vkGetPhysicalDeviceProperties])(Handle, &pProperties->properties);
}

VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceFormatProperties2(VkPhysicalDevice physicalDevice, VkFormat format,
                                                                           VkFormatProperties2 *pFormatProperties)
{
    VK_CALL_DRIVER(vkGetPhysicalDeviceFormatProperties2, format, pFormatProperties);
    ((PFN_vkGetPhysicalDeviceFormatProperties)Driver->Functions[VKI_vkGetPhysicalDeviceFormatProperties])(
        Handle, format, &pFormatProperties->formatProperties);
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceImageFormatProperties2(VkPhysicalDevice physicalDevice,
    const VkPhysicalDeviceImageFormatInfo2 *pImageFormatInfo, VkImageFormatProperties2 *pImageFormatProperties)
{
    VK_CALL_DRIVER(vkGetPhysicalDeviceImageFormatProperties2, pImageFormatInfo, pImageFormatProperties);
    return ((PFN_vkGetPhysicalDeviceImageFormatProperties)Driver->Functions[VKI_vkGetPhysicalDeviceImageFormatProperties])(
        Handle, pImageFormatInfo->format, pImageFormatInfo->type, pImageFormatInfo->tiling, pImageFormatInfo->usage,
        pImageFormatInfo->flags, &pImageFormatProperties->imageFormatProperties);
}

VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceQueueFamilyProperties2(VkPhysicalDevice physicalDevice,
    uint32_t *pQueueFamilyPropertyCount, VkQueueFamilyProperties2 *pQueueFamilyProperties)
{
    PFN_vkGetPhysicalDeviceQueueFamilyProperties Get;
    VkQueueFamilyProperties *Families;
    uint32_t i;

    VK_CALL_DRIVER(vkGetPhysicalDeviceQueueFamilyProperties2, pQueueFamilyPropertyCount, pQueueFamilyProperties);
    Get = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)Driver->Functions[VKI_vkGetPhysicalDeviceQueueFamilyProperties];
    if (!pQueueFamilyProperties || !*pQueueFamilyPropertyCount)
    {
        Get(Handle, pQueueFamilyPropertyCount, NULL);
        return;
    }
    Families = vk_alloc(*pQueueFamilyPropertyCount * sizeof(*Families));
    if (!Families)
    {
        *pQueueFamilyPropertyCount = 0;
        return;
    }
    Get(Handle, pQueueFamilyPropertyCount, Families);
    for (i = 0; i < *pQueueFamilyPropertyCount; i++)
        pQueueFamilyProperties[i].queueFamilyProperties = Families[i];
    vk_free(Families);
}

VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceMemoryProperties2(VkPhysicalDevice physicalDevice,
                                                                           VkPhysicalDeviceMemoryProperties2 *pMemoryProperties)
{
    VK_CALL_DRIVER(vkGetPhysicalDeviceMemoryProperties2, pMemoryProperties);
    ((PFN_vkGetPhysicalDeviceMemoryProperties)Driver->Functions[VKI_vkGetPhysicalDeviceMemoryProperties])(Handle, &pMemoryProperties->memoryProperties);
}

VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceSparseImageFormatProperties2(VkPhysicalDevice physicalDevice,
    const VkPhysicalDeviceSparseImageFormatInfo2 *pFormatInfo, uint32_t *pPropertyCount, VkSparseImageFormatProperties2 *pProperties)
{
    PFN_vkGetPhysicalDeviceSparseImageFormatProperties Get;
    VkSparseImageFormatProperties *Properties = NULL;
    uint32_t i;

    VK_CALL_DRIVER(vkGetPhysicalDeviceSparseImageFormatProperties2, pFormatInfo, pPropertyCount, pProperties);
    Get = (PFN_vkGetPhysicalDeviceSparseImageFormatProperties)Driver->Functions[VKI_vkGetPhysicalDeviceSparseImageFormatProperties];
    if (pProperties && *pPropertyCount)
    {
        Properties = vk_alloc(*pPropertyCount * sizeof(*Properties));
        if (!Properties)
        {
            *pPropertyCount = 0;
            return;
        }
    }
    Get(Handle, pFormatInfo->format, pFormatInfo->type, pFormatInfo->samples, pFormatInfo->usage, pFormatInfo->tiling, pPropertyCount, Properties);
    for (i = 0; Properties && i < *pPropertyCount; i++)
        pProperties[i].properties = Properties[i];
    vk_free(Properties);
}

VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceExternalBufferProperties(VkPhysicalDevice physicalDevice,
    const VkPhysicalDeviceExternalBufferInfo *pExternalBufferInfo, VkExternalBufferProperties *pExternalBufferProperties)
{
    VK_CALL_DRIVER(vkGetPhysicalDeviceExternalBufferProperties, pExternalBufferInfo, pExternalBufferProperties);
    ZeroMemory(&pExternalBufferProperties->externalMemoryProperties, sizeof(pExternalBufferProperties->externalMemoryProperties));
}

VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceExternalSemaphoreProperties(VkPhysicalDevice physicalDevice,
    const VkPhysicalDeviceExternalSemaphoreInfo *pExternalSemaphoreInfo, VkExternalSemaphoreProperties *pExternalSemaphoreProperties)
{
    VK_CALL_DRIVER(vkGetPhysicalDeviceExternalSemaphoreProperties, pExternalSemaphoreInfo, pExternalSemaphoreProperties);
    pExternalSemaphoreProperties->exportFromImportedHandleTypes = 0;
    pExternalSemaphoreProperties->compatibleHandleTypes = 0;
    pExternalSemaphoreProperties->externalSemaphoreFeatures = 0;
}

VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceExternalFenceProperties(VkPhysicalDevice physicalDevice,
    const VkPhysicalDeviceExternalFenceInfo *pExternalFenceInfo, VkExternalFenceProperties *pExternalFenceProperties)
{
    VK_CALL_DRIVER(vkGetPhysicalDeviceExternalFenceProperties, pExternalFenceInfo, pExternalFenceProperties);
    pExternalFenceProperties->exportFromImportedHandleTypes = 0;
    pExternalFenceProperties->compatibleHandleTypes = 0;
    pExternalFenceProperties->externalFenceFeatures = 0;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceToolProperties(VkPhysicalDevice physicalDevice, uint32_t *pToolCount,
                                                                            VkPhysicalDeviceToolProperties *pToolProperties)
{
    VK_CALL_DRIVER(vkGetPhysicalDeviceToolProperties, pToolCount, pToolProperties);
    *pToolCount = 0;
    return VK_SUCCESS;
}
