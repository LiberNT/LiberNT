#include "vulkan_private.h"

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkAcquireDrmDisplayEXT(VkPhysicalDevice physicalDevice, int32_t drmFd, VkDisplayKHR display)
{
    return ((PFN_vkAcquireDrmDisplayEXT)vk_instance_table(physicalDevice)->Functions[VKI_vkAcquireDrmDisplayEXT])(physicalDevice, drmFd, display);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkAcquireWinrtDisplayNV(VkPhysicalDevice physicalDevice, VkDisplayKHR display)
{
    return ((PFN_vkAcquireWinrtDisplayNV)vk_instance_table(physicalDevice)->Functions[VKI_vkAcquireWinrtDisplayNV])(physicalDevice, display);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateDebugReportCallbackEXT(VkInstance instance, const VkDebugReportCallbackCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDebugReportCallbackEXT* pCallback)
{
    return ((PFN_vkCreateDebugReportCallbackEXT)vk_instance_table(instance)->Functions[VKI_vkCreateDebugReportCallbackEXT])(instance, pCreateInfo, pAllocator, pCallback);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateDebugUtilsMessengerEXT(VkInstance instance, const VkDebugUtilsMessengerCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDebugUtilsMessengerEXT* pMessenger)
{
    return ((PFN_vkCreateDebugUtilsMessengerEXT)vk_instance_table(instance)->Functions[VKI_vkCreateDebugUtilsMessengerEXT])(instance, pCreateInfo, pAllocator, pMessenger);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateDisplayModeKHR(VkPhysicalDevice physicalDevice, VkDisplayKHR display, const VkDisplayModeCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDisplayModeKHR* pMode)
{
    return ((PFN_vkCreateDisplayModeKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkCreateDisplayModeKHR])(physicalDevice, display, pCreateInfo, pAllocator, pMode);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateDisplayPlaneSurfaceKHR(VkInstance instance, const VkDisplaySurfaceCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSurfaceKHR* pSurface)
{
    return ((PFN_vkCreateDisplayPlaneSurfaceKHR)vk_instance_table(instance)->Functions[VKI_vkCreateDisplayPlaneSurfaceKHR])(instance, pCreateInfo, pAllocator, pSurface);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateHeadlessSurfaceEXT(VkInstance instance, const VkHeadlessSurfaceCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSurfaceKHR* pSurface)
{
    return ((PFN_vkCreateHeadlessSurfaceEXT)vk_instance_table(instance)->Functions[VKI_vkCreateHeadlessSurfaceEXT])(instance, pCreateInfo, pAllocator, pSurface);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateWin32SurfaceKHR(VkInstance instance, const VkWin32SurfaceCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSurfaceKHR* pSurface)
{
    return ((PFN_vkCreateWin32SurfaceKHR)vk_instance_table(instance)->Functions[VKI_vkCreateWin32SurfaceKHR])(instance, pCreateInfo, pAllocator, pSurface);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDebugReportMessageEXT(VkInstance instance, VkDebugReportFlagsEXT flags, VkDebugReportObjectTypeEXT objectType, uint64_t object, size_t location, int32_t messageCode, const char* pLayerPrefix, const char* pMessage)
{
    ((PFN_vkDebugReportMessageEXT)vk_instance_table(instance)->Functions[VKI_vkDebugReportMessageEXT])(instance, flags, objectType, object, location, messageCode, pLayerPrefix, pMessage);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyDebugReportCallbackEXT(VkInstance instance, VkDebugReportCallbackEXT callback, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyDebugReportCallbackEXT)vk_instance_table(instance)->Functions[VKI_vkDestroyDebugReportCallbackEXT])(instance, callback, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyDebugUtilsMessengerEXT(VkInstance instance, VkDebugUtilsMessengerEXT messenger, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyDebugUtilsMessengerEXT)vk_instance_table(instance)->Functions[VKI_vkDestroyDebugUtilsMessengerEXT])(instance, messenger, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroySurfaceKHR(VkInstance instance, VkSurfaceKHR surface, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroySurfaceKHR)vk_instance_table(instance)->Functions[VKI_vkDestroySurfaceKHR])(instance, surface, pAllocator);
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumeratePhysicalDeviceGroups(VkInstance instance, uint32_t* pPhysicalDeviceGroupCount, VkPhysicalDeviceGroupProperties* pPhysicalDeviceGroupProperties)
{
    return ((PFN_vkEnumeratePhysicalDeviceGroups)vk_instance_table(instance)->Functions[VKI_vkEnumeratePhysicalDeviceGroups])(instance, pPhysicalDeviceGroupCount, pPhysicalDeviceGroupProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkEnumeratePhysicalDeviceGroupsKHR(VkInstance instance, uint32_t* pPhysicalDeviceGroupCount, VkPhysicalDeviceGroupProperties* pPhysicalDeviceGroupProperties)
{
    return ((PFN_vkEnumeratePhysicalDeviceGroupsKHR)vk_instance_table(instance)->Functions[VKI_vkEnumeratePhysicalDeviceGroupsKHR])(instance, pPhysicalDeviceGroupCount, pPhysicalDeviceGroupProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, uint32_t* pCounterCount, VkPerformanceCounterARM* pCounters, VkPerformanceCounterDescriptionARM* pCounterDescriptions)
{
    return ((PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM)vk_instance_table(physicalDevice)->Functions[VKI_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM])(physicalDevice, queueFamilyIndex, pCounterCount, pCounters, pCounterDescriptions);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, uint32_t* pCounterCount, VkPerformanceCounterKHR* pCounters, VkPerformanceCounterDescriptionKHR* pCounterDescriptions)
{
    return ((PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR])(physicalDevice, queueFamilyIndex, pCounterCount, pCounters, pCounterDescriptions);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM(VkPhysicalDevice physicalDevice, uint32_t* pDescriptionCount, VkShaderInstrumentationMetricDescriptionARM* pDescriptions)
{
    return ((PFN_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM)vk_instance_table(physicalDevice)->Functions[VKI_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM])(physicalDevice, pDescriptionCount, pDescriptions);
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumeratePhysicalDevices(VkInstance instance, uint32_t* pPhysicalDeviceCount, VkPhysicalDevice* pPhysicalDevices)
{
    return ((PFN_vkEnumeratePhysicalDevices)vk_instance_table(instance)->Functions[VKI_vkEnumeratePhysicalDevices])(instance, pPhysicalDeviceCount, pPhysicalDevices);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetDisplayModeProperties2KHR(VkPhysicalDevice physicalDevice, VkDisplayKHR display, uint32_t* pPropertyCount, VkDisplayModeProperties2KHR* pProperties)
{
    return ((PFN_vkGetDisplayModeProperties2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetDisplayModeProperties2KHR])(physicalDevice, display, pPropertyCount, pProperties);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetDisplayModePropertiesKHR(VkPhysicalDevice physicalDevice, VkDisplayKHR display, uint32_t* pPropertyCount, VkDisplayModePropertiesKHR* pProperties)
{
    return ((PFN_vkGetDisplayModePropertiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetDisplayModePropertiesKHR])(physicalDevice, display, pPropertyCount, pProperties);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetDisplayPlaneCapabilities2KHR(VkPhysicalDevice physicalDevice, const VkDisplayPlaneInfo2KHR* pDisplayPlaneInfo, VkDisplayPlaneCapabilities2KHR* pCapabilities)
{
    return ((PFN_vkGetDisplayPlaneCapabilities2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetDisplayPlaneCapabilities2KHR])(physicalDevice, pDisplayPlaneInfo, pCapabilities);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetDisplayPlaneCapabilitiesKHR(VkPhysicalDevice physicalDevice, VkDisplayModeKHR mode, uint32_t planeIndex, VkDisplayPlaneCapabilitiesKHR* pCapabilities)
{
    return ((PFN_vkGetDisplayPlaneCapabilitiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetDisplayPlaneCapabilitiesKHR])(physicalDevice, mode, planeIndex, pCapabilities);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetDisplayPlaneSupportedDisplaysKHR(VkPhysicalDevice physicalDevice, uint32_t planeIndex, uint32_t* pDisplayCount, VkDisplayKHR* pDisplays)
{
    return ((PFN_vkGetDisplayPlaneSupportedDisplaysKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetDisplayPlaneSupportedDisplaysKHR])(physicalDevice, planeIndex, pDisplayCount, pDisplays);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDrmDisplayEXT(VkPhysicalDevice physicalDevice, int32_t drmFd, uint32_t connectorId, VkDisplayKHR* display)
{
    return ((PFN_vkGetDrmDisplayEXT)vk_instance_table(physicalDevice)->Functions[VKI_vkGetDrmDisplayEXT])(physicalDevice, drmFd, connectorId, display);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT(VkPhysicalDevice physicalDevice, uint32_t* pTimeDomainCount, VkTimeDomainKHR* pTimeDomains)
{
    return ((PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT])(physicalDevice, pTimeDomainCount, pTimeDomains);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR(VkPhysicalDevice physicalDevice, uint32_t* pTimeDomainCount, VkTimeDomainKHR* pTimeDomains)
{
    return ((PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR])(physicalDevice, pTimeDomainCount, pTimeDomains);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeMatrixFlexibleDimensionsPropertiesNV* pProperties)
{
    return ((PFN_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV])(physicalDevice, pPropertyCount, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeMatrixPropertiesKHR* pProperties)
{
    return ((PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR])(physicalDevice, pPropertyCount, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeMatrixPropertiesNV* pProperties)
{
    return ((PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV])(physicalDevice, pPropertyCount, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceCooperativeVectorPropertiesNV(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeVectorPropertiesNV* pProperties)
{
    return ((PFN_vkGetPhysicalDeviceCooperativeVectorPropertiesNV)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceCooperativeVectorPropertiesNV])(physicalDevice, pPropertyCount, pProperties);
}

static VKAPI_ATTR VkDeviceSize VKAPI_CALL trampoline_vkGetPhysicalDeviceDescriptorSizeEXT(VkPhysicalDevice physicalDevice, VkDescriptorType descriptorType)
{
    return ((PFN_vkGetPhysicalDeviceDescriptorSizeEXT)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceDescriptorSizeEXT])(physicalDevice, descriptorType);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceDisplayPlaneProperties2KHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayPlaneProperties2KHR* pProperties)
{
    return ((PFN_vkGetPhysicalDeviceDisplayPlaneProperties2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceDisplayPlaneProperties2KHR])(physicalDevice, pPropertyCount, pProperties);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceDisplayPlanePropertiesKHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayPlanePropertiesKHR* pProperties)
{
    return ((PFN_vkGetPhysicalDeviceDisplayPlanePropertiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceDisplayPlanePropertiesKHR])(physicalDevice, pPropertyCount, pProperties);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceDisplayProperties2KHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayProperties2KHR* pProperties)
{
    return ((PFN_vkGetPhysicalDeviceDisplayProperties2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceDisplayProperties2KHR])(physicalDevice, pPropertyCount, pProperties);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceDisplayPropertiesKHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayPropertiesKHR* pProperties)
{
    return ((PFN_vkGetPhysicalDeviceDisplayPropertiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceDisplayPropertiesKHR])(physicalDevice, pPropertyCount, pProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceExternalBufferProperties(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalBufferInfo* pExternalBufferInfo, VkExternalBufferProperties* pExternalBufferProperties)
{
    ((PFN_vkGetPhysicalDeviceExternalBufferProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceExternalBufferProperties])(physicalDevice, pExternalBufferInfo, pExternalBufferProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceExternalBufferPropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalBufferInfo* pExternalBufferInfo, VkExternalBufferProperties* pExternalBufferProperties)
{
    ((PFN_vkGetPhysicalDeviceExternalBufferPropertiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceExternalBufferPropertiesKHR])(physicalDevice, pExternalBufferInfo, pExternalBufferProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceExternalFenceProperties(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalFenceInfo* pExternalFenceInfo, VkExternalFenceProperties* pExternalFenceProperties)
{
    ((PFN_vkGetPhysicalDeviceExternalFenceProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceExternalFenceProperties])(physicalDevice, pExternalFenceInfo, pExternalFenceProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceExternalFencePropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalFenceInfo* pExternalFenceInfo, VkExternalFenceProperties* pExternalFenceProperties)
{
    ((PFN_vkGetPhysicalDeviceExternalFencePropertiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceExternalFencePropertiesKHR])(physicalDevice, pExternalFenceInfo, pExternalFenceProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceExternalImageFormatPropertiesNV(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags, VkExternalMemoryHandleTypeFlagsNV externalHandleType, VkExternalImageFormatPropertiesNV* pExternalImageFormatProperties)
{
    return ((PFN_vkGetPhysicalDeviceExternalImageFormatPropertiesNV)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceExternalImageFormatPropertiesNV])(physicalDevice, format, type, tiling, usage, flags, externalHandleType, pExternalImageFormatProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceExternalSemaphoreProperties(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalSemaphoreInfo* pExternalSemaphoreInfo, VkExternalSemaphoreProperties* pExternalSemaphoreProperties)
{
    ((PFN_vkGetPhysicalDeviceExternalSemaphoreProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceExternalSemaphoreProperties])(physicalDevice, pExternalSemaphoreInfo, pExternalSemaphoreProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceExternalSemaphorePropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalSemaphoreInfo* pExternalSemaphoreInfo, VkExternalSemaphoreProperties* pExternalSemaphoreProperties)
{
    ((PFN_vkGetPhysicalDeviceExternalSemaphorePropertiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceExternalSemaphorePropertiesKHR])(physicalDevice, pExternalSemaphoreInfo, pExternalSemaphoreProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceExternalTensorPropertiesARM(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalTensorInfoARM* pExternalTensorInfo, VkExternalTensorPropertiesARM* pExternalTensorProperties)
{
    ((PFN_vkGetPhysicalDeviceExternalTensorPropertiesARM)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceExternalTensorPropertiesARM])(physicalDevice, pExternalTensorInfo, pExternalTensorProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFeatures(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures* pFeatures)
{
    ((PFN_vkGetPhysicalDeviceFeatures)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceFeatures])(physicalDevice, pFeatures);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFeatures2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures2* pFeatures)
{
    ((PFN_vkGetPhysicalDeviceFeatures2)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceFeatures2])(physicalDevice, pFeatures);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceFeatures2KHR(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures2* pFeatures)
{
    ((PFN_vkGetPhysicalDeviceFeatures2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceFeatures2KHR])(physicalDevice, pFeatures);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties* pFormatProperties)
{
    ((PFN_vkGetPhysicalDeviceFormatProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceFormatProperties])(physicalDevice, format, pFormatProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFormatProperties2(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties2* pFormatProperties)
{
    ((PFN_vkGetPhysicalDeviceFormatProperties2)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceFormatProperties2])(physicalDevice, format, pFormatProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceFormatProperties2KHR(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties2* pFormatProperties)
{
    ((PFN_vkGetPhysicalDeviceFormatProperties2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceFormatProperties2KHR])(physicalDevice, format, pFormatProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceFragmentShadingRatesKHR(VkPhysicalDevice physicalDevice, uint32_t* pFragmentShadingRateCount, VkPhysicalDeviceFragmentShadingRateKHR* pFragmentShadingRates)
{
    return ((PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceFragmentShadingRatesKHR])(physicalDevice, pFragmentShadingRateCount, pFragmentShadingRates);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceImageFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties* pImageFormatProperties)
{
    return ((PFN_vkGetPhysicalDeviceImageFormatProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceImageFormatProperties])(physicalDevice, format, type, tiling, usage, flags, pImageFormatProperties);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceImageFormatProperties2(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceImageFormatInfo2* pImageFormatInfo, VkImageFormatProperties2* pImageFormatProperties)
{
    return ((PFN_vkGetPhysicalDeviceImageFormatProperties2)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceImageFormatProperties2])(physicalDevice, pImageFormatInfo, pImageFormatProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceImageFormatProperties2KHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceImageFormatInfo2* pImageFormatInfo, VkImageFormatProperties2* pImageFormatProperties)
{
    return ((PFN_vkGetPhysicalDeviceImageFormatProperties2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceImageFormatProperties2KHR])(physicalDevice, pImageFormatInfo, pImageFormatProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties* pMemoryProperties)
{
    ((PFN_vkGetPhysicalDeviceMemoryProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceMemoryProperties])(physicalDevice, pMemoryProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceMemoryProperties2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties2* pMemoryProperties)
{
    ((PFN_vkGetPhysicalDeviceMemoryProperties2)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceMemoryProperties2])(physicalDevice, pMemoryProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceMemoryProperties2KHR(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties2* pMemoryProperties)
{
    ((PFN_vkGetPhysicalDeviceMemoryProperties2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceMemoryProperties2KHR])(physicalDevice, pMemoryProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceMultisamplePropertiesEXT(VkPhysicalDevice physicalDevice, VkSampleCountFlagBits samples, VkMultisamplePropertiesEXT* pMultisampleProperties)
{
    ((PFN_vkGetPhysicalDeviceMultisamplePropertiesEXT)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceMultisamplePropertiesEXT])(physicalDevice, samples, pMultisampleProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceOpticalFlowImageFormatsNV(VkPhysicalDevice physicalDevice, const VkOpticalFlowImageFormatInfoNV* pOpticalFlowImageFormatInfo, uint32_t* pFormatCount, VkOpticalFlowImageFormatPropertiesNV* pImageFormatProperties)
{
    return ((PFN_vkGetPhysicalDeviceOpticalFlowImageFormatsNV)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceOpticalFlowImageFormatsNV])(physicalDevice, pOpticalFlowImageFormatInfo, pFormatCount, pImageFormatProperties);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDevicePresentRectanglesKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pRectCount, VkRect2D* pRects)
{
    return ((PFN_vkGetPhysicalDevicePresentRectanglesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDevicePresentRectanglesKHR])(physicalDevice, surface, pRectCount, pRects);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties* pProperties)
{
    ((PFN_vkGetPhysicalDeviceProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceProperties])(physicalDevice, pProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceProperties2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties2* pProperties)
{
    ((PFN_vkGetPhysicalDeviceProperties2)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceProperties2])(physicalDevice, pProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceProperties2KHR(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties2* pProperties)
{
    ((PFN_vkGetPhysicalDeviceProperties2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceProperties2KHR])(physicalDevice, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, const VkQueueFamilyDataGraphPropertiesARM* pQueueFamilyDataGraphProperties, VkBaseOutStructure* pProperties)
{
    return ((PFN_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM])(physicalDevice, queueFamilyIndex, pQueueFamilyDataGraphProperties, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, const VkQueueFamilyDataGraphPropertiesARM* pQueueFamilyDataGraphProperties, const VkDataGraphOpticalFlowImageFormatInfoARM* pOpticalFlowImageFormatInfo, uint32_t* pFormatCount, VkDataGraphOpticalFlowImageFormatPropertiesARM* pImageFormatProperties)
{
    return ((PFN_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM])(physicalDevice, queueFamilyIndex, pQueueFamilyDataGraphProperties, pOpticalFlowImageFormatInfo, pFormatCount, pImageFormatProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceQueueFamilyDataGraphProcessingEngineInfoARM* pQueueFamilyDataGraphProcessingEngineInfo, VkQueueFamilyDataGraphProcessingEnginePropertiesARM* pQueueFamilyDataGraphProcessingEngineProperties)
{
    ((PFN_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM])(physicalDevice, pQueueFamilyDataGraphProcessingEngineInfo, pQueueFamilyDataGraphProcessingEngineProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, uint32_t* pQueueFamilyDataGraphPropertyCount, VkQueueFamilyDataGraphPropertiesARM* pQueueFamilyDataGraphProperties)
{
    return ((PFN_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM])(physicalDevice, queueFamilyIndex, pQueueFamilyDataGraphPropertyCount, pQueueFamilyDataGraphProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR(VkPhysicalDevice physicalDevice, const VkQueryPoolPerformanceCreateInfoKHR* pPerformanceQueryCreateInfo, uint32_t* pNumPasses)
{
    ((PFN_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR])(physicalDevice, pPerformanceQueryCreateInfo, pNumPasses);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties* pQueueFamilyProperties)
{
    ((PFN_vkGetPhysicalDeviceQueueFamilyProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceQueueFamilyProperties])(physicalDevice, pQueueFamilyPropertyCount, pQueueFamilyProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyProperties2(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties2* pQueueFamilyProperties)
{
    ((PFN_vkGetPhysicalDeviceQueueFamilyProperties2)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceQueueFamilyProperties2])(physicalDevice, pQueueFamilyPropertyCount, pQueueFamilyProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceQueueFamilyProperties2KHR(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties2* pQueueFamilyProperties)
{
    ((PFN_vkGetPhysicalDeviceQueueFamilyProperties2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceQueueFamilyProperties2KHR])(physicalDevice, pQueueFamilyPropertyCount, pQueueFamilyProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceSparseImageFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkSampleCountFlagBits samples, VkImageUsageFlags usage, VkImageTiling tiling, uint32_t* pPropertyCount, VkSparseImageFormatProperties* pProperties)
{
    ((PFN_vkGetPhysicalDeviceSparseImageFormatProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSparseImageFormatProperties])(physicalDevice, format, type, samples, usage, tiling, pPropertyCount, pProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceSparseImageFormatProperties2(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSparseImageFormatInfo2* pFormatInfo, uint32_t* pPropertyCount, VkSparseImageFormatProperties2* pProperties)
{
    ((PFN_vkGetPhysicalDeviceSparseImageFormatProperties2)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSparseImageFormatProperties2])(physicalDevice, pFormatInfo, pPropertyCount, pProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPhysicalDeviceSparseImageFormatProperties2KHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSparseImageFormatInfo2* pFormatInfo, uint32_t* pPropertyCount, VkSparseImageFormatProperties2* pProperties)
{
    ((PFN_vkGetPhysicalDeviceSparseImageFormatProperties2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSparseImageFormatProperties2KHR])(physicalDevice, pFormatInfo, pPropertyCount, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV(VkPhysicalDevice physicalDevice, uint32_t* pCombinationCount, VkFramebufferMixedSamplesCombinationNV* pCombinations)
{
    return ((PFN_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV])(physicalDevice, pCombinationCount, pCombinations);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceSurfaceCapabilities2EXT(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilities2EXT* pSurfaceCapabilities)
{
    return ((PFN_vkGetPhysicalDeviceSurfaceCapabilities2EXT)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSurfaceCapabilities2EXT])(physicalDevice, surface, pSurfaceCapabilities);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceCapabilities2KHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR* pSurfaceInfo, VkSurfaceCapabilities2KHR* pSurfaceCapabilities)
{
    return ((PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSurfaceCapabilities2KHR])(physicalDevice, pSurfaceInfo, pSurfaceCapabilities);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceCapabilitiesKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR* pSurfaceCapabilities)
{
    return ((PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSurfaceCapabilitiesKHR])(physicalDevice, surface, pSurfaceCapabilities);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceFormats2KHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR* pSurfaceInfo, uint32_t* pSurfaceFormatCount, VkSurfaceFormat2KHR* pSurfaceFormats)
{
    return ((PFN_vkGetPhysicalDeviceSurfaceFormats2KHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSurfaceFormats2KHR])(physicalDevice, pSurfaceInfo, pSurfaceFormatCount, pSurfaceFormats);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceFormatsKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pSurfaceFormatCount, VkSurfaceFormatKHR* pSurfaceFormats)
{
    return ((PFN_vkGetPhysicalDeviceSurfaceFormatsKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSurfaceFormatsKHR])(physicalDevice, surface, pSurfaceFormatCount, pSurfaceFormats);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceSurfacePresentModes2EXT(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR* pSurfaceInfo, uint32_t* pPresentModeCount, VkPresentModeKHR* pPresentModes)
{
    return ((PFN_vkGetPhysicalDeviceSurfacePresentModes2EXT)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSurfacePresentModes2EXT])(physicalDevice, pSurfaceInfo, pPresentModeCount, pPresentModes);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfacePresentModesKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pPresentModeCount, VkPresentModeKHR* pPresentModes)
{
    return ((PFN_vkGetPhysicalDeviceSurfacePresentModesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSurfacePresentModesKHR])(physicalDevice, surface, pPresentModeCount, pPresentModes);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, VkSurfaceKHR surface, VkBool32* pSupported)
{
    return ((PFN_vkGetPhysicalDeviceSurfaceSupportKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceSurfaceSupportKHR])(physicalDevice, queueFamilyIndex, surface, pSupported);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceToolProperties(VkPhysicalDevice physicalDevice, uint32_t* pToolCount, VkPhysicalDeviceToolProperties* pToolProperties)
{
    return ((PFN_vkGetPhysicalDeviceToolProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceToolProperties])(physicalDevice, pToolCount, pToolProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceToolPropertiesEXT(VkPhysicalDevice physicalDevice, uint32_t* pToolCount, VkPhysicalDeviceToolProperties* pToolProperties)
{
    return ((PFN_vkGetPhysicalDeviceToolPropertiesEXT)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceToolPropertiesEXT])(physicalDevice, pToolCount, pToolProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceVideoCapabilitiesKHR(VkPhysicalDevice physicalDevice, const VkVideoProfileInfoKHR* pVideoProfile, VkVideoCapabilitiesKHR* pCapabilities)
{
    return ((PFN_vkGetPhysicalDeviceVideoCapabilitiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceVideoCapabilitiesKHR])(physicalDevice, pVideoProfile, pCapabilities);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceVideoEncodeQualityLevelInfoKHR* pQualityLevelInfo, VkVideoEncodeQualityLevelPropertiesKHR* pQualityLevelProperties)
{
    return ((PFN_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR])(physicalDevice, pQualityLevelInfo, pQualityLevelProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPhysicalDeviceVideoFormatPropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceVideoFormatInfoKHR* pVideoFormatInfo, uint32_t* pVideoFormatPropertyCount, VkVideoFormatPropertiesKHR* pVideoFormatProperties)
{
    return ((PFN_vkGetPhysicalDeviceVideoFormatPropertiesKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceVideoFormatPropertiesKHR])(physicalDevice, pVideoFormatInfo, pVideoFormatPropertyCount, pVideoFormatProperties);
}

VKAPI_ATTR VkBool32 VKAPI_CALL vkGetPhysicalDeviceWin32PresentationSupportKHR(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex)
{
    return ((PFN_vkGetPhysicalDeviceWin32PresentationSupportKHR)vk_instance_table(physicalDevice)->Functions[VKI_vkGetPhysicalDeviceWin32PresentationSupportKHR])(physicalDevice, queueFamilyIndex);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetWinrtDisplayNV(VkPhysicalDevice physicalDevice, uint32_t deviceRelativeId, VkDisplayKHR* pDisplay)
{
    return ((PFN_vkGetWinrtDisplayNV)vk_instance_table(physicalDevice)->Functions[VKI_vkGetWinrtDisplayNV])(physicalDevice, deviceRelativeId, pDisplay);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkReleaseDisplayEXT(VkPhysicalDevice physicalDevice, VkDisplayKHR display)
{
    return ((PFN_vkReleaseDisplayEXT)vk_instance_table(physicalDevice)->Functions[VKI_vkReleaseDisplayEXT])(physicalDevice, display);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkSubmitDebugUtilsMessageEXT(VkInstance instance, VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity, VkDebugUtilsMessageTypeFlagsEXT messageTypes, const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData)
{
    ((PFN_vkSubmitDebugUtilsMessageEXT)vk_instance_table(instance)->Functions[VKI_vkSubmitDebugUtilsMessageEXT])(instance, messageSeverity, messageTypes, pCallbackData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkAcquireFullScreenExclusiveModeEXT(VkDevice device, VkSwapchainKHR swapchain)
{
    return ((PFN_vkAcquireFullScreenExclusiveModeEXT)vk_device_table(device)->Functions[VKD_vkAcquireFullScreenExclusiveModeEXT])(device, swapchain);
}

VKAPI_ATTR VkResult VKAPI_CALL vkAcquireNextImage2KHR(VkDevice device, const VkAcquireNextImageInfoKHR* pAcquireInfo, uint32_t* pImageIndex)
{
    return ((PFN_vkAcquireNextImage2KHR)vk_device_table(device)->Functions[VKD_vkAcquireNextImage2KHR])(device, pAcquireInfo, pImageIndex);
}

VKAPI_ATTR VkResult VKAPI_CALL vkAcquireNextImageKHR(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* pImageIndex)
{
    return ((PFN_vkAcquireNextImageKHR)vk_device_table(device)->Functions[VKD_vkAcquireNextImageKHR])(device, swapchain, timeout, semaphore, fence, pImageIndex);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkAcquirePerformanceConfigurationINTEL(VkDevice device, const VkPerformanceConfigurationAcquireInfoINTEL* pAcquireInfo, VkPerformanceConfigurationINTEL* pConfiguration)
{
    return ((PFN_vkAcquirePerformanceConfigurationINTEL)vk_device_table(device)->Functions[VKD_vkAcquirePerformanceConfigurationINTEL])(device, pAcquireInfo, pConfiguration);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkAcquireProfilingLockKHR(VkDevice device, const VkAcquireProfilingLockInfoKHR* pInfo)
{
    return ((PFN_vkAcquireProfilingLockKHR)vk_device_table(device)->Functions[VKD_vkAcquireProfilingLockKHR])(device, pInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkAllocateDescriptorSets(VkDevice device, const VkDescriptorSetAllocateInfo* pAllocateInfo, VkDescriptorSet* pDescriptorSets)
{
    return ((PFN_vkAllocateDescriptorSets)vk_device_table(device)->Functions[VKD_vkAllocateDescriptorSets])(device, pAllocateInfo, pDescriptorSets);
}

VKAPI_ATTR VkResult VKAPI_CALL vkAllocateMemory(VkDevice device, const VkMemoryAllocateInfo* pAllocateInfo, const VkAllocationCallbacks* pAllocator, VkDeviceMemory* pMemory)
{
    return ((PFN_vkAllocateMemory)vk_device_table(device)->Functions[VKD_vkAllocateMemory])(device, pAllocateInfo, pAllocator, pMemory);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkAntiLagUpdateAMD(VkDevice device, const VkAntiLagDataAMD* pData)
{
    ((PFN_vkAntiLagUpdateAMD)vk_device_table(device)->Functions[VKD_vkAntiLagUpdateAMD])(device, pData);
}

VKAPI_ATTR VkResult VKAPI_CALL vkBeginCommandBuffer(VkCommandBuffer commandBuffer, const VkCommandBufferBeginInfo* pBeginInfo)
{
    return ((PFN_vkBeginCommandBuffer)vk_device_table(commandBuffer)->Functions[VKD_vkBeginCommandBuffer])(commandBuffer, pBeginInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkBindAccelerationStructureMemoryNV(VkDevice device, uint32_t bindInfoCount, const VkBindAccelerationStructureMemoryInfoNV* pBindInfos)
{
    return ((PFN_vkBindAccelerationStructureMemoryNV)vk_device_table(device)->Functions[VKD_vkBindAccelerationStructureMemoryNV])(device, bindInfoCount, pBindInfos);
}

VKAPI_ATTR VkResult VKAPI_CALL vkBindBufferMemory(VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize memoryOffset)
{
    return ((PFN_vkBindBufferMemory)vk_device_table(device)->Functions[VKD_vkBindBufferMemory])(device, buffer, memory, memoryOffset);
}

VKAPI_ATTR VkResult VKAPI_CALL vkBindBufferMemory2(VkDevice device, uint32_t bindInfoCount, const VkBindBufferMemoryInfo* pBindInfos)
{
    return ((PFN_vkBindBufferMemory2)vk_device_table(device)->Functions[VKD_vkBindBufferMemory2])(device, bindInfoCount, pBindInfos);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkBindBufferMemory2KHR(VkDevice device, uint32_t bindInfoCount, const VkBindBufferMemoryInfo* pBindInfos)
{
    return ((PFN_vkBindBufferMemory2KHR)vk_device_table(device)->Functions[VKD_vkBindBufferMemory2KHR])(device, bindInfoCount, pBindInfos);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkBindDataGraphPipelineSessionMemoryARM(VkDevice device, uint32_t bindInfoCount, const VkBindDataGraphPipelineSessionMemoryInfoARM* pBindInfos)
{
    return ((PFN_vkBindDataGraphPipelineSessionMemoryARM)vk_device_table(device)->Functions[VKD_vkBindDataGraphPipelineSessionMemoryARM])(device, bindInfoCount, pBindInfos);
}

VKAPI_ATTR VkResult VKAPI_CALL vkBindImageMemory(VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize memoryOffset)
{
    return ((PFN_vkBindImageMemory)vk_device_table(device)->Functions[VKD_vkBindImageMemory])(device, image, memory, memoryOffset);
}

VKAPI_ATTR VkResult VKAPI_CALL vkBindImageMemory2(VkDevice device, uint32_t bindInfoCount, const VkBindImageMemoryInfo* pBindInfos)
{
    return ((PFN_vkBindImageMemory2)vk_device_table(device)->Functions[VKD_vkBindImageMemory2])(device, bindInfoCount, pBindInfos);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkBindImageMemory2KHR(VkDevice device, uint32_t bindInfoCount, const VkBindImageMemoryInfo* pBindInfos)
{
    return ((PFN_vkBindImageMemory2KHR)vk_device_table(device)->Functions[VKD_vkBindImageMemory2KHR])(device, bindInfoCount, pBindInfos);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkBindOpticalFlowSessionImageNV(VkDevice device, VkOpticalFlowSessionNV session, VkOpticalFlowSessionBindingPointNV bindingPoint, VkImageView view, VkImageLayout layout)
{
    return ((PFN_vkBindOpticalFlowSessionImageNV)vk_device_table(device)->Functions[VKD_vkBindOpticalFlowSessionImageNV])(device, session, bindingPoint, view, layout);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkBindTensorMemoryARM(VkDevice device, uint32_t bindInfoCount, const VkBindTensorMemoryInfoARM* pBindInfos)
{
    return ((PFN_vkBindTensorMemoryARM)vk_device_table(device)->Functions[VKD_vkBindTensorMemoryARM])(device, bindInfoCount, pBindInfos);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkBindVideoSessionMemoryKHR(VkDevice device, VkVideoSessionKHR videoSession, uint32_t bindSessionMemoryInfoCount, const VkBindVideoSessionMemoryInfoKHR* pBindSessionMemoryInfos)
{
    return ((PFN_vkBindVideoSessionMemoryKHR)vk_device_table(device)->Functions[VKD_vkBindVideoSessionMemoryKHR])(device, videoSession, bindSessionMemoryInfoCount, pBindSessionMemoryInfos);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkBuildAccelerationStructuresKHR(VkDevice device, VkDeferredOperationKHR deferredOperation, uint32_t infoCount, const VkAccelerationStructureBuildGeometryInfoKHR* pInfos, const VkAccelerationStructureBuildRangeInfoKHR* const* ppBuildRangeInfos)
{
    return ((PFN_vkBuildAccelerationStructuresKHR)vk_device_table(device)->Functions[VKD_vkBuildAccelerationStructuresKHR])(device, deferredOperation, infoCount, pInfos, ppBuildRangeInfos);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkBuildMicromapsEXT(VkDevice device, VkDeferredOperationKHR deferredOperation, uint32_t infoCount, const VkMicromapBuildInfoEXT* pInfos)
{
    return ((PFN_vkBuildMicromapsEXT)vk_device_table(device)->Functions[VKD_vkBuildMicromapsEXT])(device, deferredOperation, infoCount, pInfos);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkClearShaderInstrumentationMetricsARM(VkDevice device, VkShaderInstrumentationARM instrumentation)
{
    ((PFN_vkClearShaderInstrumentationMetricsARM)vk_device_table(device)->Functions[VKD_vkClearShaderInstrumentationMetricsARM])(device, instrumentation);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginConditionalRendering2EXT(VkCommandBuffer commandBuffer, const VkConditionalRenderingBeginInfo2EXT* pConditionalRenderingBegin)
{
    ((PFN_vkCmdBeginConditionalRendering2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginConditionalRendering2EXT])(commandBuffer, pConditionalRenderingBegin);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginConditionalRenderingEXT(VkCommandBuffer commandBuffer, const VkConditionalRenderingBeginInfoEXT* pConditionalRenderingBegin)
{
    ((PFN_vkCmdBeginConditionalRenderingEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginConditionalRenderingEXT])(commandBuffer, pConditionalRenderingBegin);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginCustomResolveEXT(VkCommandBuffer commandBuffer, const VkBeginCustomResolveInfoEXT* pBeginCustomResolveInfo)
{
    ((PFN_vkCmdBeginCustomResolveEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginCustomResolveEXT])(commandBuffer, pBeginCustomResolveInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginDebugUtilsLabelEXT(VkCommandBuffer commandBuffer, const VkDebugUtilsLabelEXT* pLabelInfo)
{
    ((PFN_vkCmdBeginDebugUtilsLabelEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginDebugUtilsLabelEXT])(commandBuffer, pLabelInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCmdBeginGpaSampleAMD(VkCommandBuffer commandBuffer, VkGpaSessionAMD gpaSession, const VkGpaSampleBeginInfoAMD* pGpaSampleBeginInfo, uint32_t* pSampleID)
{
    return ((PFN_vkCmdBeginGpaSampleAMD)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginGpaSampleAMD])(commandBuffer, gpaSession, pGpaSampleBeginInfo, pSampleID);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCmdBeginGpaSessionAMD(VkCommandBuffer commandBuffer, VkGpaSessionAMD gpaSession)
{
    return ((PFN_vkCmdBeginGpaSessionAMD)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginGpaSessionAMD])(commandBuffer, gpaSession);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginPerTileExecutionQCOM(VkCommandBuffer commandBuffer, const VkPerTileBeginInfoQCOM* pPerTileBeginInfo)
{
    ((PFN_vkCmdBeginPerTileExecutionQCOM)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginPerTileExecutionQCOM])(commandBuffer, pPerTileBeginInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBeginQuery(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, VkQueryControlFlags flags)
{
    ((PFN_vkCmdBeginQuery)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginQuery])(commandBuffer, queryPool, query, flags);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginQueryIndexedEXT(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, VkQueryControlFlags flags, uint32_t index)
{
    ((PFN_vkCmdBeginQueryIndexedEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginQueryIndexedEXT])(commandBuffer, queryPool, query, flags, index);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBeginRenderPass(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, VkSubpassContents contents)
{
    ((PFN_vkCmdBeginRenderPass)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginRenderPass])(commandBuffer, pRenderPassBegin, contents);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBeginRenderPass2(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, const VkSubpassBeginInfo* pSubpassBeginInfo)
{
    ((PFN_vkCmdBeginRenderPass2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginRenderPass2])(commandBuffer, pRenderPassBegin, pSubpassBeginInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginRenderPass2KHR(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, const VkSubpassBeginInfo* pSubpassBeginInfo)
{
    ((PFN_vkCmdBeginRenderPass2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginRenderPass2KHR])(commandBuffer, pRenderPassBegin, pSubpassBeginInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBeginRendering(VkCommandBuffer commandBuffer, const VkRenderingInfo* pRenderingInfo)
{
    ((PFN_vkCmdBeginRendering)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginRendering])(commandBuffer, pRenderingInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginRenderingKHR(VkCommandBuffer commandBuffer, const VkRenderingInfo* pRenderingInfo)
{
    ((PFN_vkCmdBeginRenderingKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginRenderingKHR])(commandBuffer, pRenderingInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginShaderInstrumentationARM(VkCommandBuffer commandBuffer, VkShaderInstrumentationARM instrumentation)
{
    ((PFN_vkCmdBeginShaderInstrumentationARM)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginShaderInstrumentationARM])(commandBuffer, instrumentation);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginTransformFeedback2EXT(VkCommandBuffer commandBuffer, uint32_t firstCounterRange, uint32_t counterRangeCount, const VkBindTransformFeedbackBuffer2InfoEXT* pCounterInfos)
{
    ((PFN_vkCmdBeginTransformFeedback2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginTransformFeedback2EXT])(commandBuffer, firstCounterRange, counterRangeCount, pCounterInfos);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginTransformFeedbackEXT(VkCommandBuffer commandBuffer, uint32_t firstCounterBuffer, uint32_t counterBufferCount, const VkBuffer* pCounterBuffers, const VkDeviceSize* pCounterBufferOffsets)
{
    ((PFN_vkCmdBeginTransformFeedbackEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginTransformFeedbackEXT])(commandBuffer, firstCounterBuffer, counterBufferCount, pCounterBuffers, pCounterBufferOffsets);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBeginVideoCodingKHR(VkCommandBuffer commandBuffer, const VkVideoBeginCodingInfoKHR* pBeginInfo)
{
    ((PFN_vkCmdBeginVideoCodingKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBeginVideoCodingKHR])(commandBuffer, pBeginInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindDescriptorBufferEmbeddedSamplers2EXT(VkCommandBuffer commandBuffer, const VkBindDescriptorBufferEmbeddedSamplersInfoEXT* pBindDescriptorBufferEmbeddedSamplersInfo)
{
    ((PFN_vkCmdBindDescriptorBufferEmbeddedSamplers2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindDescriptorBufferEmbeddedSamplers2EXT])(commandBuffer, pBindDescriptorBufferEmbeddedSamplersInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindDescriptorBufferEmbeddedSamplersEXT(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t set)
{
    ((PFN_vkCmdBindDescriptorBufferEmbeddedSamplersEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindDescriptorBufferEmbeddedSamplersEXT])(commandBuffer, pipelineBindPoint, layout, set);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindDescriptorBuffersEXT(VkCommandBuffer commandBuffer, uint32_t bufferCount, const VkDescriptorBufferBindingInfoEXT* pBindingInfos)
{
    ((PFN_vkCmdBindDescriptorBuffersEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindDescriptorBuffersEXT])(commandBuffer, bufferCount, pBindingInfos);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBindDescriptorSets(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t firstSet, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets, uint32_t dynamicOffsetCount, const uint32_t* pDynamicOffsets)
{
    ((PFN_vkCmdBindDescriptorSets)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindDescriptorSets])(commandBuffer, pipelineBindPoint, layout, firstSet, descriptorSetCount, pDescriptorSets, dynamicOffsetCount, pDynamicOffsets);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBindDescriptorSets2(VkCommandBuffer commandBuffer, const VkBindDescriptorSetsInfo* pBindDescriptorSetsInfo)
{
    ((PFN_vkCmdBindDescriptorSets2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindDescriptorSets2])(commandBuffer, pBindDescriptorSetsInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindDescriptorSets2KHR(VkCommandBuffer commandBuffer, const VkBindDescriptorSetsInfo* pBindDescriptorSetsInfo)
{
    ((PFN_vkCmdBindDescriptorSets2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindDescriptorSets2KHR])(commandBuffer, pBindDescriptorSetsInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBindIndexBuffer(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkIndexType indexType)
{
    ((PFN_vkCmdBindIndexBuffer)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindIndexBuffer])(commandBuffer, buffer, offset, indexType);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBindIndexBuffer2(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size, VkIndexType indexType)
{
    ((PFN_vkCmdBindIndexBuffer2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindIndexBuffer2])(commandBuffer, buffer, offset, size, indexType);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindIndexBuffer2KHR(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size, VkIndexType indexType)
{
    ((PFN_vkCmdBindIndexBuffer2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindIndexBuffer2KHR])(commandBuffer, buffer, offset, size, indexType);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindIndexBuffer3KHR(VkCommandBuffer commandBuffer, const VkBindIndexBuffer3InfoKHR* pInfo)
{
    ((PFN_vkCmdBindIndexBuffer3KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindIndexBuffer3KHR])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindInvocationMaskHUAWEI(VkCommandBuffer commandBuffer, VkImageView imageView, VkImageLayout imageLayout)
{
    ((PFN_vkCmdBindInvocationMaskHUAWEI)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindInvocationMaskHUAWEI])(commandBuffer, imageView, imageLayout);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBindPipeline(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipeline pipeline)
{
    ((PFN_vkCmdBindPipeline)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindPipeline])(commandBuffer, pipelineBindPoint, pipeline);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindPipelineShaderGroupNV(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipeline pipeline, uint32_t groupIndex)
{
    ((PFN_vkCmdBindPipelineShaderGroupNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindPipelineShaderGroupNV])(commandBuffer, pipelineBindPoint, pipeline, groupIndex);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindResourceHeapEXT(VkCommandBuffer commandBuffer, const VkBindHeapInfoEXT* pBindInfo)
{
    ((PFN_vkCmdBindResourceHeapEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindResourceHeapEXT])(commandBuffer, pBindInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindSamplerHeapEXT(VkCommandBuffer commandBuffer, const VkBindHeapInfoEXT* pBindInfo)
{
    ((PFN_vkCmdBindSamplerHeapEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindSamplerHeapEXT])(commandBuffer, pBindInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindShadersEXT(VkCommandBuffer commandBuffer, uint32_t stageCount, const VkShaderStageFlagBits* pStages, const VkShaderEXT* pShaders)
{
    ((PFN_vkCmdBindShadersEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindShadersEXT])(commandBuffer, stageCount, pStages, pShaders);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindShadingRateImageNV(VkCommandBuffer commandBuffer, VkImageView imageView, VkImageLayout imageLayout)
{
    ((PFN_vkCmdBindShadingRateImageNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindShadingRateImageNV])(commandBuffer, imageView, imageLayout);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindTileMemoryQCOM(VkCommandBuffer commandBuffer, const VkTileMemoryBindInfoQCOM* pTileMemoryBindInfo)
{
    ((PFN_vkCmdBindTileMemoryQCOM)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindTileMemoryQCOM])(commandBuffer, pTileMemoryBindInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindTransformFeedbackBuffers2EXT(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBindTransformFeedbackBuffer2InfoEXT* pBindingInfos)
{
    ((PFN_vkCmdBindTransformFeedbackBuffers2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindTransformFeedbackBuffers2EXT])(commandBuffer, firstBinding, bindingCount, pBindingInfos);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindTransformFeedbackBuffersEXT(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets, const VkDeviceSize* pSizes)
{
    ((PFN_vkCmdBindTransformFeedbackBuffersEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindTransformFeedbackBuffersEXT])(commandBuffer, firstBinding, bindingCount, pBuffers, pOffsets, pSizes);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBindVertexBuffers(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets)
{
    ((PFN_vkCmdBindVertexBuffers)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindVertexBuffers])(commandBuffer, firstBinding, bindingCount, pBuffers, pOffsets);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBindVertexBuffers2(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets, const VkDeviceSize* pSizes, const VkDeviceSize* pStrides)
{
    ((PFN_vkCmdBindVertexBuffers2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindVertexBuffers2])(commandBuffer, firstBinding, bindingCount, pBuffers, pOffsets, pSizes, pStrides);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindVertexBuffers2EXT(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets, const VkDeviceSize* pSizes, const VkDeviceSize* pStrides)
{
    ((PFN_vkCmdBindVertexBuffers2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindVertexBuffers2EXT])(commandBuffer, firstBinding, bindingCount, pBuffers, pOffsets, pSizes, pStrides);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBindVertexBuffers3KHR(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBindVertexBuffer3InfoKHR* pBindingInfos)
{
    ((PFN_vkCmdBindVertexBuffers3KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBindVertexBuffers3KHR])(commandBuffer, firstBinding, bindingCount, pBindingInfos);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBlitImage(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageBlit* pRegions, VkFilter filter)
{
    ((PFN_vkCmdBlitImage)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBlitImage])(commandBuffer, srcImage, srcImageLayout, dstImage, dstImageLayout, regionCount, pRegions, filter);
}

VKAPI_ATTR void VKAPI_CALL vkCmdBlitImage2(VkCommandBuffer commandBuffer, const VkBlitImageInfo2* pBlitImageInfo)
{
    ((PFN_vkCmdBlitImage2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBlitImage2])(commandBuffer, pBlitImageInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBlitImage2KHR(VkCommandBuffer commandBuffer, const VkBlitImageInfo2* pBlitImageInfo)
{
    ((PFN_vkCmdBlitImage2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBlitImage2KHR])(commandBuffer, pBlitImageInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBuildAccelerationStructureNV(VkCommandBuffer commandBuffer, const VkAccelerationStructureInfoNV* pInfo, VkBuffer instanceData, VkDeviceSize instanceOffset, VkBool32 update, VkAccelerationStructureNV dst, VkAccelerationStructureNV src, VkBuffer scratch, VkDeviceSize scratchOffset)
{
    ((PFN_vkCmdBuildAccelerationStructureNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBuildAccelerationStructureNV])(commandBuffer, pInfo, instanceData, instanceOffset, update, dst, src, scratch, scratchOffset);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBuildAccelerationStructuresIndirectKHR(VkCommandBuffer commandBuffer, uint32_t infoCount, const VkAccelerationStructureBuildGeometryInfoKHR* pInfos, const VkDeviceAddress* pIndirectDeviceAddresses, const uint32_t* pIndirectStrides, const uint32_t* const* ppMaxPrimitiveCounts)
{
    ((PFN_vkCmdBuildAccelerationStructuresIndirectKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBuildAccelerationStructuresIndirectKHR])(commandBuffer, infoCount, pInfos, pIndirectDeviceAddresses, pIndirectStrides, ppMaxPrimitiveCounts);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBuildAccelerationStructuresKHR(VkCommandBuffer commandBuffer, uint32_t infoCount, const VkAccelerationStructureBuildGeometryInfoKHR* pInfos, const VkAccelerationStructureBuildRangeInfoKHR* const* ppBuildRangeInfos)
{
    ((PFN_vkCmdBuildAccelerationStructuresKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBuildAccelerationStructuresKHR])(commandBuffer, infoCount, pInfos, ppBuildRangeInfos);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBuildClusterAccelerationStructureIndirectNV(VkCommandBuffer commandBuffer, const VkClusterAccelerationStructureCommandsInfoNV* pCommandInfos)
{
    ((PFN_vkCmdBuildClusterAccelerationStructureIndirectNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBuildClusterAccelerationStructureIndirectNV])(commandBuffer, pCommandInfos);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBuildMicromapsEXT(VkCommandBuffer commandBuffer, uint32_t infoCount, const VkMicromapBuildInfoEXT* pInfos)
{
    ((PFN_vkCmdBuildMicromapsEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBuildMicromapsEXT])(commandBuffer, infoCount, pInfos);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdBuildPartitionedAccelerationStructuresNV(VkCommandBuffer commandBuffer, const VkBuildPartitionedAccelerationStructureInfoNV* pBuildInfo)
{
    ((PFN_vkCmdBuildPartitionedAccelerationStructuresNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdBuildPartitionedAccelerationStructuresNV])(commandBuffer, pBuildInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdClearAttachments(VkCommandBuffer commandBuffer, uint32_t attachmentCount, const VkClearAttachment* pAttachments, uint32_t rectCount, const VkClearRect* pRects)
{
    ((PFN_vkCmdClearAttachments)vk_device_table(commandBuffer)->Functions[VKD_vkCmdClearAttachments])(commandBuffer, attachmentCount, pAttachments, rectCount, pRects);
}

VKAPI_ATTR void VKAPI_CALL vkCmdClearColorImage(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout imageLayout, const VkClearColorValue* pColor, uint32_t rangeCount, const VkImageSubresourceRange* pRanges)
{
    ((PFN_vkCmdClearColorImage)vk_device_table(commandBuffer)->Functions[VKD_vkCmdClearColorImage])(commandBuffer, image, imageLayout, pColor, rangeCount, pRanges);
}

VKAPI_ATTR void VKAPI_CALL vkCmdClearDepthStencilImage(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout imageLayout, const VkClearDepthStencilValue* pDepthStencil, uint32_t rangeCount, const VkImageSubresourceRange* pRanges)
{
    ((PFN_vkCmdClearDepthStencilImage)vk_device_table(commandBuffer)->Functions[VKD_vkCmdClearDepthStencilImage])(commandBuffer, image, imageLayout, pDepthStencil, rangeCount, pRanges);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdControlVideoCodingKHR(VkCommandBuffer commandBuffer, const VkVideoCodingControlInfoKHR* pCodingControlInfo)
{
    ((PFN_vkCmdControlVideoCodingKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdControlVideoCodingKHR])(commandBuffer, pCodingControlInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdConvertCooperativeVectorMatrixNV(VkCommandBuffer commandBuffer, uint32_t infoCount, const VkConvertCooperativeVectorMatrixInfoNV* pInfos)
{
    ((PFN_vkCmdConvertCooperativeVectorMatrixNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdConvertCooperativeVectorMatrixNV])(commandBuffer, infoCount, pInfos);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyAccelerationStructureKHR(VkCommandBuffer commandBuffer, const VkCopyAccelerationStructureInfoKHR* pInfo)
{
    ((PFN_vkCmdCopyAccelerationStructureKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyAccelerationStructureKHR])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyAccelerationStructureNV(VkCommandBuffer commandBuffer, VkAccelerationStructureNV dst, VkAccelerationStructureNV src, VkCopyAccelerationStructureModeKHR mode)
{
    ((PFN_vkCmdCopyAccelerationStructureNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyAccelerationStructureNV])(commandBuffer, dst, src, mode);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyAccelerationStructureToMemoryKHR(VkCommandBuffer commandBuffer, const VkCopyAccelerationStructureToMemoryInfoKHR* pInfo)
{
    ((PFN_vkCmdCopyAccelerationStructureToMemoryKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyAccelerationStructureToMemoryKHR])(commandBuffer, pInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdCopyBuffer(VkCommandBuffer commandBuffer, VkBuffer srcBuffer, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferCopy* pRegions)
{
    ((PFN_vkCmdCopyBuffer)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyBuffer])(commandBuffer, srcBuffer, dstBuffer, regionCount, pRegions);
}

VKAPI_ATTR void VKAPI_CALL vkCmdCopyBuffer2(VkCommandBuffer commandBuffer, const VkCopyBufferInfo2* pCopyBufferInfo)
{
    ((PFN_vkCmdCopyBuffer2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyBuffer2])(commandBuffer, pCopyBufferInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyBuffer2KHR(VkCommandBuffer commandBuffer, const VkCopyBufferInfo2* pCopyBufferInfo)
{
    ((PFN_vkCmdCopyBuffer2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyBuffer2KHR])(commandBuffer, pCopyBufferInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdCopyBufferToImage(VkCommandBuffer commandBuffer, VkBuffer srcBuffer, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkBufferImageCopy* pRegions)
{
    ((PFN_vkCmdCopyBufferToImage)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyBufferToImage])(commandBuffer, srcBuffer, dstImage, dstImageLayout, regionCount, pRegions);
}

VKAPI_ATTR void VKAPI_CALL vkCmdCopyBufferToImage2(VkCommandBuffer commandBuffer, const VkCopyBufferToImageInfo2* pCopyBufferToImageInfo)
{
    ((PFN_vkCmdCopyBufferToImage2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyBufferToImage2])(commandBuffer, pCopyBufferToImageInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyBufferToImage2KHR(VkCommandBuffer commandBuffer, const VkCopyBufferToImageInfo2* pCopyBufferToImageInfo)
{
    ((PFN_vkCmdCopyBufferToImage2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyBufferToImage2KHR])(commandBuffer, pCopyBufferToImageInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyGpaSessionResultsAMD(VkCommandBuffer commandBuffer, VkGpaSessionAMD gpaSession)
{
    ((PFN_vkCmdCopyGpaSessionResultsAMD)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyGpaSessionResultsAMD])(commandBuffer, gpaSession);
}

VKAPI_ATTR void VKAPI_CALL vkCmdCopyImage(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageCopy* pRegions)
{
    ((PFN_vkCmdCopyImage)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyImage])(commandBuffer, srcImage, srcImageLayout, dstImage, dstImageLayout, regionCount, pRegions);
}

VKAPI_ATTR void VKAPI_CALL vkCmdCopyImage2(VkCommandBuffer commandBuffer, const VkCopyImageInfo2* pCopyImageInfo)
{
    ((PFN_vkCmdCopyImage2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyImage2])(commandBuffer, pCopyImageInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyImage2KHR(VkCommandBuffer commandBuffer, const VkCopyImageInfo2* pCopyImageInfo)
{
    ((PFN_vkCmdCopyImage2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyImage2KHR])(commandBuffer, pCopyImageInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdCopyImageToBuffer(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferImageCopy* pRegions)
{
    ((PFN_vkCmdCopyImageToBuffer)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyImageToBuffer])(commandBuffer, srcImage, srcImageLayout, dstBuffer, regionCount, pRegions);
}

VKAPI_ATTR void VKAPI_CALL vkCmdCopyImageToBuffer2(VkCommandBuffer commandBuffer, const VkCopyImageToBufferInfo2* pCopyImageToBufferInfo)
{
    ((PFN_vkCmdCopyImageToBuffer2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyImageToBuffer2])(commandBuffer, pCopyImageToBufferInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyImageToBuffer2KHR(VkCommandBuffer commandBuffer, const VkCopyImageToBufferInfo2* pCopyImageToBufferInfo)
{
    ((PFN_vkCmdCopyImageToBuffer2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyImageToBuffer2KHR])(commandBuffer, pCopyImageToBufferInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyImageToMemoryKHR(VkCommandBuffer commandBuffer, const VkCopyDeviceMemoryImageInfoKHR* pCopyMemoryInfo)
{
    ((PFN_vkCmdCopyImageToMemoryKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyImageToMemoryKHR])(commandBuffer, pCopyMemoryInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyMemoryIndirectKHR(VkCommandBuffer commandBuffer, const VkCopyMemoryIndirectInfoKHR* pCopyMemoryIndirectInfo)
{
    ((PFN_vkCmdCopyMemoryIndirectKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyMemoryIndirectKHR])(commandBuffer, pCopyMemoryIndirectInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyMemoryIndirectNV(VkCommandBuffer commandBuffer, VkDeviceAddress copyBufferAddress, uint32_t copyCount, uint32_t stride)
{
    ((PFN_vkCmdCopyMemoryIndirectNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyMemoryIndirectNV])(commandBuffer, copyBufferAddress, copyCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyMemoryKHR(VkCommandBuffer commandBuffer, const VkCopyDeviceMemoryInfoKHR* pCopyMemoryInfo)
{
    ((PFN_vkCmdCopyMemoryKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyMemoryKHR])(commandBuffer, pCopyMemoryInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyMemoryToAccelerationStructureKHR(VkCommandBuffer commandBuffer, const VkCopyMemoryToAccelerationStructureInfoKHR* pInfo)
{
    ((PFN_vkCmdCopyMemoryToAccelerationStructureKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyMemoryToAccelerationStructureKHR])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyMemoryToImageIndirectKHR(VkCommandBuffer commandBuffer, const VkCopyMemoryToImageIndirectInfoKHR* pCopyMemoryToImageIndirectInfo)
{
    ((PFN_vkCmdCopyMemoryToImageIndirectKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyMemoryToImageIndirectKHR])(commandBuffer, pCopyMemoryToImageIndirectInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyMemoryToImageIndirectNV(VkCommandBuffer commandBuffer, VkDeviceAddress copyBufferAddress, uint32_t copyCount, uint32_t stride, VkImage dstImage, VkImageLayout dstImageLayout, const VkImageSubresourceLayers* pImageSubresources)
{
    ((PFN_vkCmdCopyMemoryToImageIndirectNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyMemoryToImageIndirectNV])(commandBuffer, copyBufferAddress, copyCount, stride, dstImage, dstImageLayout, pImageSubresources);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyMemoryToImageKHR(VkCommandBuffer commandBuffer, const VkCopyDeviceMemoryImageInfoKHR* pCopyMemoryInfo)
{
    ((PFN_vkCmdCopyMemoryToImageKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyMemoryToImageKHR])(commandBuffer, pCopyMemoryInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyMemoryToMicromapEXT(VkCommandBuffer commandBuffer, const VkCopyMemoryToMicromapInfoEXT* pInfo)
{
    ((PFN_vkCmdCopyMemoryToMicromapEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyMemoryToMicromapEXT])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyMicromapEXT(VkCommandBuffer commandBuffer, const VkCopyMicromapInfoEXT* pInfo)
{
    ((PFN_vkCmdCopyMicromapEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyMicromapEXT])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyMicromapToMemoryEXT(VkCommandBuffer commandBuffer, const VkCopyMicromapToMemoryInfoEXT* pInfo)
{
    ((PFN_vkCmdCopyMicromapToMemoryEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyMicromapToMemoryEXT])(commandBuffer, pInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdCopyQueryPoolResults(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize stride, VkQueryResultFlags flags)
{
    ((PFN_vkCmdCopyQueryPoolResults)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyQueryPoolResults])(commandBuffer, queryPool, firstQuery, queryCount, dstBuffer, dstOffset, stride, flags);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyQueryPoolResultsToMemoryKHR(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, const VkStridedDeviceAddressRangeKHR* pDstRange, VkAddressCommandFlagsKHR dstFlags, VkQueryResultFlags queryResultFlags)
{
    ((PFN_vkCmdCopyQueryPoolResultsToMemoryKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyQueryPoolResultsToMemoryKHR])(commandBuffer, queryPool, firstQuery, queryCount, pDstRange, dstFlags, queryResultFlags);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCopyTensorARM(VkCommandBuffer commandBuffer, const VkCopyTensorInfoARM* pCopyTensorInfo)
{
    ((PFN_vkCmdCopyTensorARM)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCopyTensorARM])(commandBuffer, pCopyTensorInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdCuLaunchKernelNVX(VkCommandBuffer commandBuffer, const VkCuLaunchInfoNVX* pLaunchInfo)
{
    ((PFN_vkCmdCuLaunchKernelNVX)vk_device_table(commandBuffer)->Functions[VKD_vkCmdCuLaunchKernelNVX])(commandBuffer, pLaunchInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDebugMarkerBeginEXT(VkCommandBuffer commandBuffer, const VkDebugMarkerMarkerInfoEXT* pMarkerInfo)
{
    ((PFN_vkCmdDebugMarkerBeginEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDebugMarkerBeginEXT])(commandBuffer, pMarkerInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDebugMarkerEndEXT(VkCommandBuffer commandBuffer)
{
    ((PFN_vkCmdDebugMarkerEndEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDebugMarkerEndEXT])(commandBuffer);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDebugMarkerInsertEXT(VkCommandBuffer commandBuffer, const VkDebugMarkerMarkerInfoEXT* pMarkerInfo)
{
    ((PFN_vkCmdDebugMarkerInsertEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDebugMarkerInsertEXT])(commandBuffer, pMarkerInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDecodeVideoKHR(VkCommandBuffer commandBuffer, const VkVideoDecodeInfoKHR* pDecodeInfo)
{
    ((PFN_vkCmdDecodeVideoKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDecodeVideoKHR])(commandBuffer, pDecodeInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDecompressMemoryEXT(VkCommandBuffer commandBuffer, const VkDecompressMemoryInfoEXT* pDecompressMemoryInfoEXT)
{
    ((PFN_vkCmdDecompressMemoryEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDecompressMemoryEXT])(commandBuffer, pDecompressMemoryInfoEXT);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDecompressMemoryIndirectCountEXT(VkCommandBuffer commandBuffer, VkMemoryDecompressionMethodFlagsEXT decompressionMethod, VkDeviceAddress indirectCommandsAddress, VkDeviceAddress indirectCommandsCountAddress, uint32_t maxDecompressionCount, uint32_t stride)
{
    ((PFN_vkCmdDecompressMemoryIndirectCountEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDecompressMemoryIndirectCountEXT])(commandBuffer, decompressionMethod, indirectCommandsAddress, indirectCommandsCountAddress, maxDecompressionCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDecompressMemoryIndirectCountNV(VkCommandBuffer commandBuffer, VkDeviceAddress indirectCommandsAddress, VkDeviceAddress indirectCommandsCountAddress, uint32_t stride)
{
    ((PFN_vkCmdDecompressMemoryIndirectCountNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDecompressMemoryIndirectCountNV])(commandBuffer, indirectCommandsAddress, indirectCommandsCountAddress, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDecompressMemoryNV(VkCommandBuffer commandBuffer, uint32_t decompressRegionCount, const VkDecompressMemoryRegionNV* pDecompressMemoryRegions)
{
    ((PFN_vkCmdDecompressMemoryNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDecompressMemoryNV])(commandBuffer, decompressRegionCount, pDecompressMemoryRegions);
}

VKAPI_ATTR void VKAPI_CALL vkCmdDispatch(VkCommandBuffer commandBuffer, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ)
{
    ((PFN_vkCmdDispatch)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDispatch])(commandBuffer, groupCountX, groupCountY, groupCountZ);
}

VKAPI_ATTR void VKAPI_CALL vkCmdDispatchBase(VkCommandBuffer commandBuffer, uint32_t baseGroupX, uint32_t baseGroupY, uint32_t baseGroupZ, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ)
{
    ((PFN_vkCmdDispatchBase)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDispatchBase])(commandBuffer, baseGroupX, baseGroupY, baseGroupZ, groupCountX, groupCountY, groupCountZ);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDispatchBaseKHR(VkCommandBuffer commandBuffer, uint32_t baseGroupX, uint32_t baseGroupY, uint32_t baseGroupZ, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ)
{
    ((PFN_vkCmdDispatchBaseKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDispatchBaseKHR])(commandBuffer, baseGroupX, baseGroupY, baseGroupZ, groupCountX, groupCountY, groupCountZ);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDispatchDataGraphARM(VkCommandBuffer commandBuffer, VkDataGraphPipelineSessionARM session, const VkDataGraphPipelineDispatchInfoARM* pInfo)
{
    ((PFN_vkCmdDispatchDataGraphARM)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDispatchDataGraphARM])(commandBuffer, session, pInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdDispatchIndirect(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset)
{
    ((PFN_vkCmdDispatchIndirect)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDispatchIndirect])(commandBuffer, buffer, offset);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDispatchIndirect2KHR(VkCommandBuffer commandBuffer, const VkDispatchIndirect2InfoKHR* pInfo)
{
    ((PFN_vkCmdDispatchIndirect2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDispatchIndirect2KHR])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDispatchTileQCOM(VkCommandBuffer commandBuffer, const VkDispatchTileInfoQCOM* pDispatchTileInfo)
{
    ((PFN_vkCmdDispatchTileQCOM)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDispatchTileQCOM])(commandBuffer, pDispatchTileInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdDraw(VkCommandBuffer commandBuffer, uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance)
{
    ((PFN_vkCmdDraw)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDraw])(commandBuffer, vertexCount, instanceCount, firstVertex, firstInstance);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawClusterHUAWEI(VkCommandBuffer commandBuffer, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ)
{
    ((PFN_vkCmdDrawClusterHUAWEI)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawClusterHUAWEI])(commandBuffer, groupCountX, groupCountY, groupCountZ);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawClusterIndirectHUAWEI(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset)
{
    ((PFN_vkCmdDrawClusterIndirectHUAWEI)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawClusterIndirectHUAWEI])(commandBuffer, buffer, offset);
}

VKAPI_ATTR void VKAPI_CALL vkCmdDrawIndexed(VkCommandBuffer commandBuffer, uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t vertexOffset, uint32_t firstInstance)
{
    ((PFN_vkCmdDrawIndexed)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndexed])(commandBuffer, indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
}

VKAPI_ATTR void VKAPI_CALL vkCmdDrawIndexedIndirect(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawIndexedIndirect)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndexedIndirect])(commandBuffer, buffer, offset, drawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawIndexedIndirect2KHR(VkCommandBuffer commandBuffer, const VkDrawIndirect2InfoKHR* pInfo)
{
    ((PFN_vkCmdDrawIndexedIndirect2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndexedIndirect2KHR])(commandBuffer, pInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdDrawIndexedIndirectCount(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawIndexedIndirectCount)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndexedIndirectCount])(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawIndexedIndirectCount2KHR(VkCommandBuffer commandBuffer, const VkDrawIndirectCount2InfoKHR* pInfo)
{
    ((PFN_vkCmdDrawIndexedIndirectCount2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndexedIndirectCount2KHR])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawIndexedIndirectCountAMD(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawIndexedIndirectCountAMD)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndexedIndirectCountAMD])(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawIndexedIndirectCountKHR(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawIndexedIndirectCountKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndexedIndirectCountKHR])(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}

VKAPI_ATTR void VKAPI_CALL vkCmdDrawIndirect(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawIndirect)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndirect])(commandBuffer, buffer, offset, drawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawIndirect2KHR(VkCommandBuffer commandBuffer, const VkDrawIndirect2InfoKHR* pInfo)
{
    ((PFN_vkCmdDrawIndirect2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndirect2KHR])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawIndirectByteCount2EXT(VkCommandBuffer commandBuffer, uint32_t instanceCount, uint32_t firstInstance, const VkBindTransformFeedbackBuffer2InfoEXT* pCounterInfo, uint32_t counterOffset, uint32_t vertexStride)
{
    ((PFN_vkCmdDrawIndirectByteCount2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndirectByteCount2EXT])(commandBuffer, instanceCount, firstInstance, pCounterInfo, counterOffset, vertexStride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawIndirectByteCountEXT(VkCommandBuffer commandBuffer, uint32_t instanceCount, uint32_t firstInstance, VkBuffer counterBuffer, VkDeviceSize counterBufferOffset, uint32_t counterOffset, uint32_t vertexStride)
{
    ((PFN_vkCmdDrawIndirectByteCountEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndirectByteCountEXT])(commandBuffer, instanceCount, firstInstance, counterBuffer, counterBufferOffset, counterOffset, vertexStride);
}

VKAPI_ATTR void VKAPI_CALL vkCmdDrawIndirectCount(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawIndirectCount)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndirectCount])(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawIndirectCount2KHR(VkCommandBuffer commandBuffer, const VkDrawIndirectCount2InfoKHR* pInfo)
{
    ((PFN_vkCmdDrawIndirectCount2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndirectCount2KHR])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawIndirectCountAMD(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawIndirectCountAMD)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndirectCountAMD])(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawIndirectCountKHR(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawIndirectCountKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawIndirectCountKHR])(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawMeshTasksEXT(VkCommandBuffer commandBuffer, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ)
{
    ((PFN_vkCmdDrawMeshTasksEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawMeshTasksEXT])(commandBuffer, groupCountX, groupCountY, groupCountZ);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawMeshTasksIndirect2EXT(VkCommandBuffer commandBuffer, const VkDrawIndirect2InfoKHR* pInfo)
{
    ((PFN_vkCmdDrawMeshTasksIndirect2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawMeshTasksIndirect2EXT])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawMeshTasksIndirectCount2EXT(VkCommandBuffer commandBuffer, const VkDrawIndirectCount2InfoKHR* pInfo)
{
    ((PFN_vkCmdDrawMeshTasksIndirectCount2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawMeshTasksIndirectCount2EXT])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawMeshTasksIndirectCountEXT(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawMeshTasksIndirectCountEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawMeshTasksIndirectCountEXT])(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawMeshTasksIndirectCountNV(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawMeshTasksIndirectCountNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawMeshTasksIndirectCountNV])(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawMeshTasksIndirectEXT(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawMeshTasksIndirectEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawMeshTasksIndirectEXT])(commandBuffer, buffer, offset, drawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawMeshTasksIndirectNV(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride)
{
    ((PFN_vkCmdDrawMeshTasksIndirectNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawMeshTasksIndirectNV])(commandBuffer, buffer, offset, drawCount, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawMeshTasksNV(VkCommandBuffer commandBuffer, uint32_t taskCount, uint32_t firstTask)
{
    ((PFN_vkCmdDrawMeshTasksNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawMeshTasksNV])(commandBuffer, taskCount, firstTask);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawMultiEXT(VkCommandBuffer commandBuffer, uint32_t drawCount, const VkMultiDrawInfoEXT* pVertexInfo, uint32_t instanceCount, uint32_t firstInstance, uint32_t stride)
{
    ((PFN_vkCmdDrawMultiEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawMultiEXT])(commandBuffer, drawCount, pVertexInfo, instanceCount, firstInstance, stride);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdDrawMultiIndexedEXT(VkCommandBuffer commandBuffer, uint32_t drawCount, const VkMultiDrawIndexedInfoEXT* pIndexInfo, uint32_t instanceCount, uint32_t firstInstance, uint32_t stride, const int32_t* pVertexOffset)
{
    ((PFN_vkCmdDrawMultiIndexedEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdDrawMultiIndexedEXT])(commandBuffer, drawCount, pIndexInfo, instanceCount, firstInstance, stride, pVertexOffset);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEncodeVideoKHR(VkCommandBuffer commandBuffer, const VkVideoEncodeInfoKHR* pEncodeInfo)
{
    ((PFN_vkCmdEncodeVideoKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEncodeVideoKHR])(commandBuffer, pEncodeInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndConditionalRenderingEXT(VkCommandBuffer commandBuffer)
{
    ((PFN_vkCmdEndConditionalRenderingEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndConditionalRenderingEXT])(commandBuffer);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndDebugUtilsLabelEXT(VkCommandBuffer commandBuffer)
{
    ((PFN_vkCmdEndDebugUtilsLabelEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndDebugUtilsLabelEXT])(commandBuffer);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndGpaSampleAMD(VkCommandBuffer commandBuffer, VkGpaSessionAMD gpaSession, uint32_t sampleID)
{
    ((PFN_vkCmdEndGpaSampleAMD)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndGpaSampleAMD])(commandBuffer, gpaSession, sampleID);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCmdEndGpaSessionAMD(VkCommandBuffer commandBuffer, VkGpaSessionAMD gpaSession)
{
    return ((PFN_vkCmdEndGpaSessionAMD)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndGpaSessionAMD])(commandBuffer, gpaSession);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndPerTileExecutionQCOM(VkCommandBuffer commandBuffer, const VkPerTileEndInfoQCOM* pPerTileEndInfo)
{
    ((PFN_vkCmdEndPerTileExecutionQCOM)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndPerTileExecutionQCOM])(commandBuffer, pPerTileEndInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdEndQuery(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query)
{
    ((PFN_vkCmdEndQuery)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndQuery])(commandBuffer, queryPool, query);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndQueryIndexedEXT(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, uint32_t index)
{
    ((PFN_vkCmdEndQueryIndexedEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndQueryIndexedEXT])(commandBuffer, queryPool, query, index);
}

VKAPI_ATTR void VKAPI_CALL vkCmdEndRenderPass(VkCommandBuffer commandBuffer)
{
    ((PFN_vkCmdEndRenderPass)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndRenderPass])(commandBuffer);
}

VKAPI_ATTR void VKAPI_CALL vkCmdEndRenderPass2(VkCommandBuffer commandBuffer, const VkSubpassEndInfo* pSubpassEndInfo)
{
    ((PFN_vkCmdEndRenderPass2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndRenderPass2])(commandBuffer, pSubpassEndInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndRenderPass2KHR(VkCommandBuffer commandBuffer, const VkSubpassEndInfo* pSubpassEndInfo)
{
    ((PFN_vkCmdEndRenderPass2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndRenderPass2KHR])(commandBuffer, pSubpassEndInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdEndRendering(VkCommandBuffer commandBuffer)
{
    ((PFN_vkCmdEndRendering)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndRendering])(commandBuffer);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndRendering2EXT(VkCommandBuffer commandBuffer, const VkRenderingEndInfoKHR* pRenderingEndInfo)
{
    ((PFN_vkCmdEndRendering2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndRendering2EXT])(commandBuffer, pRenderingEndInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndRendering2KHR(VkCommandBuffer commandBuffer, const VkRenderingEndInfoKHR* pRenderingEndInfo)
{
    ((PFN_vkCmdEndRendering2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndRendering2KHR])(commandBuffer, pRenderingEndInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndRenderingKHR(VkCommandBuffer commandBuffer)
{
    ((PFN_vkCmdEndRenderingKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndRenderingKHR])(commandBuffer);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndShaderInstrumentationARM(VkCommandBuffer commandBuffer)
{
    ((PFN_vkCmdEndShaderInstrumentationARM)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndShaderInstrumentationARM])(commandBuffer);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndTransformFeedback2EXT(VkCommandBuffer commandBuffer, uint32_t firstCounterRange, uint32_t counterRangeCount, const VkBindTransformFeedbackBuffer2InfoEXT* pCounterInfos)
{
    ((PFN_vkCmdEndTransformFeedback2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndTransformFeedback2EXT])(commandBuffer, firstCounterRange, counterRangeCount, pCounterInfos);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndTransformFeedbackEXT(VkCommandBuffer commandBuffer, uint32_t firstCounterBuffer, uint32_t counterBufferCount, const VkBuffer* pCounterBuffers, const VkDeviceSize* pCounterBufferOffsets)
{
    ((PFN_vkCmdEndTransformFeedbackEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndTransformFeedbackEXT])(commandBuffer, firstCounterBuffer, counterBufferCount, pCounterBuffers, pCounterBufferOffsets);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdEndVideoCodingKHR(VkCommandBuffer commandBuffer, const VkVideoEndCodingInfoKHR* pEndCodingInfo)
{
    ((PFN_vkCmdEndVideoCodingKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdEndVideoCodingKHR])(commandBuffer, pEndCodingInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdExecuteCommands(VkCommandBuffer commandBuffer, uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers)
{
    ((PFN_vkCmdExecuteCommands)vk_device_table(commandBuffer)->Functions[VKD_vkCmdExecuteCommands])(commandBuffer, commandBufferCount, pCommandBuffers);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdExecuteGeneratedCommandsEXT(VkCommandBuffer commandBuffer, VkBool32 isPreprocessed, const VkGeneratedCommandsInfoEXT* pGeneratedCommandsInfo)
{
    ((PFN_vkCmdExecuteGeneratedCommandsEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdExecuteGeneratedCommandsEXT])(commandBuffer, isPreprocessed, pGeneratedCommandsInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdExecuteGeneratedCommandsNV(VkCommandBuffer commandBuffer, VkBool32 isPreprocessed, const VkGeneratedCommandsInfoNV* pGeneratedCommandsInfo)
{
    ((PFN_vkCmdExecuteGeneratedCommandsNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdExecuteGeneratedCommandsNV])(commandBuffer, isPreprocessed, pGeneratedCommandsInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdFillBuffer(VkCommandBuffer commandBuffer, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize size, uint32_t data)
{
    ((PFN_vkCmdFillBuffer)vk_device_table(commandBuffer)->Functions[VKD_vkCmdFillBuffer])(commandBuffer, dstBuffer, dstOffset, size, data);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdFillMemoryKHR(VkCommandBuffer commandBuffer, const VkDeviceAddressRangeKHR* pDstRange, VkAddressCommandFlagsKHR dstFlags, uint32_t data)
{
    ((PFN_vkCmdFillMemoryKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdFillMemoryKHR])(commandBuffer, pDstRange, dstFlags, data);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdInsertDebugUtilsLabelEXT(VkCommandBuffer commandBuffer, const VkDebugUtilsLabelEXT* pLabelInfo)
{
    ((PFN_vkCmdInsertDebugUtilsLabelEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdInsertDebugUtilsLabelEXT])(commandBuffer, pLabelInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdNextSubpass(VkCommandBuffer commandBuffer, VkSubpassContents contents)
{
    ((PFN_vkCmdNextSubpass)vk_device_table(commandBuffer)->Functions[VKD_vkCmdNextSubpass])(commandBuffer, contents);
}

VKAPI_ATTR void VKAPI_CALL vkCmdNextSubpass2(VkCommandBuffer commandBuffer, const VkSubpassBeginInfo* pSubpassBeginInfo, const VkSubpassEndInfo* pSubpassEndInfo)
{
    ((PFN_vkCmdNextSubpass2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdNextSubpass2])(commandBuffer, pSubpassBeginInfo, pSubpassEndInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdNextSubpass2KHR(VkCommandBuffer commandBuffer, const VkSubpassBeginInfo* pSubpassBeginInfo, const VkSubpassEndInfo* pSubpassEndInfo)
{
    ((PFN_vkCmdNextSubpass2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdNextSubpass2KHR])(commandBuffer, pSubpassBeginInfo, pSubpassEndInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdOpticalFlowExecuteNV(VkCommandBuffer commandBuffer, VkOpticalFlowSessionNV session, const VkOpticalFlowExecuteInfoNV* pExecuteInfo)
{
    ((PFN_vkCmdOpticalFlowExecuteNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdOpticalFlowExecuteNV])(commandBuffer, session, pExecuteInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdPipelineBarrier(VkCommandBuffer commandBuffer, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, VkDependencyFlags dependencyFlags, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers)
{
    ((PFN_vkCmdPipelineBarrier)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPipelineBarrier])(commandBuffer, srcStageMask, dstStageMask, dependencyFlags, memoryBarrierCount, pMemoryBarriers, bufferMemoryBarrierCount, pBufferMemoryBarriers, imageMemoryBarrierCount, pImageMemoryBarriers);
}

VKAPI_ATTR void VKAPI_CALL vkCmdPipelineBarrier2(VkCommandBuffer commandBuffer, const VkDependencyInfo* pDependencyInfo)
{
    ((PFN_vkCmdPipelineBarrier2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPipelineBarrier2])(commandBuffer, pDependencyInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdPipelineBarrier2KHR(VkCommandBuffer commandBuffer, const VkDependencyInfo* pDependencyInfo)
{
    ((PFN_vkCmdPipelineBarrier2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPipelineBarrier2KHR])(commandBuffer, pDependencyInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdPreprocessGeneratedCommandsEXT(VkCommandBuffer commandBuffer, const VkGeneratedCommandsInfoEXT* pGeneratedCommandsInfo, VkCommandBuffer stateCommandBuffer)
{
    ((PFN_vkCmdPreprocessGeneratedCommandsEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPreprocessGeneratedCommandsEXT])(commandBuffer, pGeneratedCommandsInfo, stateCommandBuffer);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdPreprocessGeneratedCommandsNV(VkCommandBuffer commandBuffer, const VkGeneratedCommandsInfoNV* pGeneratedCommandsInfo)
{
    ((PFN_vkCmdPreprocessGeneratedCommandsNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPreprocessGeneratedCommandsNV])(commandBuffer, pGeneratedCommandsInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdPushConstants(VkCommandBuffer commandBuffer, VkPipelineLayout layout, VkShaderStageFlags stageFlags, uint32_t offset, uint32_t size, const void* pValues)
{
    ((PFN_vkCmdPushConstants)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushConstants])(commandBuffer, layout, stageFlags, offset, size, pValues);
}

VKAPI_ATTR void VKAPI_CALL vkCmdPushConstants2(VkCommandBuffer commandBuffer, const VkPushConstantsInfo* pPushConstantsInfo)
{
    ((PFN_vkCmdPushConstants2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushConstants2])(commandBuffer, pPushConstantsInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdPushConstants2KHR(VkCommandBuffer commandBuffer, const VkPushConstantsInfo* pPushConstantsInfo)
{
    ((PFN_vkCmdPushConstants2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushConstants2KHR])(commandBuffer, pPushConstantsInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdPushDataEXT(VkCommandBuffer commandBuffer, const VkPushDataInfoEXT* pPushDataInfo)
{
    ((PFN_vkCmdPushDataEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushDataEXT])(commandBuffer, pPushDataInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdPushDescriptorSet(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t set, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites)
{
    ((PFN_vkCmdPushDescriptorSet)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushDescriptorSet])(commandBuffer, pipelineBindPoint, layout, set, descriptorWriteCount, pDescriptorWrites);
}

VKAPI_ATTR void VKAPI_CALL vkCmdPushDescriptorSet2(VkCommandBuffer commandBuffer, const VkPushDescriptorSetInfo* pPushDescriptorSetInfo)
{
    ((PFN_vkCmdPushDescriptorSet2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushDescriptorSet2])(commandBuffer, pPushDescriptorSetInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdPushDescriptorSet2KHR(VkCommandBuffer commandBuffer, const VkPushDescriptorSetInfo* pPushDescriptorSetInfo)
{
    ((PFN_vkCmdPushDescriptorSet2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushDescriptorSet2KHR])(commandBuffer, pPushDescriptorSetInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdPushDescriptorSetKHR(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t set, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites)
{
    ((PFN_vkCmdPushDescriptorSetKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushDescriptorSetKHR])(commandBuffer, pipelineBindPoint, layout, set, descriptorWriteCount, pDescriptorWrites);
}

VKAPI_ATTR void VKAPI_CALL vkCmdPushDescriptorSetWithTemplate(VkCommandBuffer commandBuffer, VkDescriptorUpdateTemplate descriptorUpdateTemplate, VkPipelineLayout layout, uint32_t set, const void* pData)
{
    ((PFN_vkCmdPushDescriptorSetWithTemplate)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushDescriptorSetWithTemplate])(commandBuffer, descriptorUpdateTemplate, layout, set, pData);
}

VKAPI_ATTR void VKAPI_CALL vkCmdPushDescriptorSetWithTemplate2(VkCommandBuffer commandBuffer, const VkPushDescriptorSetWithTemplateInfo* pPushDescriptorSetWithTemplateInfo)
{
    ((PFN_vkCmdPushDescriptorSetWithTemplate2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushDescriptorSetWithTemplate2])(commandBuffer, pPushDescriptorSetWithTemplateInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdPushDescriptorSetWithTemplate2KHR(VkCommandBuffer commandBuffer, const VkPushDescriptorSetWithTemplateInfo* pPushDescriptorSetWithTemplateInfo)
{
    ((PFN_vkCmdPushDescriptorSetWithTemplate2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushDescriptorSetWithTemplate2KHR])(commandBuffer, pPushDescriptorSetWithTemplateInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdPushDescriptorSetWithTemplateKHR(VkCommandBuffer commandBuffer, VkDescriptorUpdateTemplate descriptorUpdateTemplate, VkPipelineLayout layout, uint32_t set, const void* pData)
{
    ((PFN_vkCmdPushDescriptorSetWithTemplateKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdPushDescriptorSetWithTemplateKHR])(commandBuffer, descriptorUpdateTemplate, layout, set, pData);
}

VKAPI_ATTR void VKAPI_CALL vkCmdResetEvent(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags stageMask)
{
    ((PFN_vkCmdResetEvent)vk_device_table(commandBuffer)->Functions[VKD_vkCmdResetEvent])(commandBuffer, event, stageMask);
}

VKAPI_ATTR void VKAPI_CALL vkCmdResetEvent2(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags2 stageMask)
{
    ((PFN_vkCmdResetEvent2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdResetEvent2])(commandBuffer, event, stageMask);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdResetEvent2KHR(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags2 stageMask)
{
    ((PFN_vkCmdResetEvent2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdResetEvent2KHR])(commandBuffer, event, stageMask);
}

VKAPI_ATTR void VKAPI_CALL vkCmdResetQueryPool(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount)
{
    ((PFN_vkCmdResetQueryPool)vk_device_table(commandBuffer)->Functions[VKD_vkCmdResetQueryPool])(commandBuffer, queryPool, firstQuery, queryCount);
}

VKAPI_ATTR void VKAPI_CALL vkCmdResolveImage(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageResolve* pRegions)
{
    ((PFN_vkCmdResolveImage)vk_device_table(commandBuffer)->Functions[VKD_vkCmdResolveImage])(commandBuffer, srcImage, srcImageLayout, dstImage, dstImageLayout, regionCount, pRegions);
}

VKAPI_ATTR void VKAPI_CALL vkCmdResolveImage2(VkCommandBuffer commandBuffer, const VkResolveImageInfo2* pResolveImageInfo)
{
    ((PFN_vkCmdResolveImage2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdResolveImage2])(commandBuffer, pResolveImageInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdResolveImage2KHR(VkCommandBuffer commandBuffer, const VkResolveImageInfo2* pResolveImageInfo)
{
    ((PFN_vkCmdResolveImage2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdResolveImage2KHR])(commandBuffer, pResolveImageInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetAlphaToCoverageEnableEXT(VkCommandBuffer commandBuffer, VkBool32 alphaToCoverageEnable)
{
    ((PFN_vkCmdSetAlphaToCoverageEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetAlphaToCoverageEnableEXT])(commandBuffer, alphaToCoverageEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetAlphaToOneEnableEXT(VkCommandBuffer commandBuffer, VkBool32 alphaToOneEnable)
{
    ((PFN_vkCmdSetAlphaToOneEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetAlphaToOneEnableEXT])(commandBuffer, alphaToOneEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetAttachmentFeedbackLoopEnableEXT(VkCommandBuffer commandBuffer, VkImageAspectFlags aspectMask)
{
    ((PFN_vkCmdSetAttachmentFeedbackLoopEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetAttachmentFeedbackLoopEnableEXT])(commandBuffer, aspectMask);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetBlendConstants(VkCommandBuffer commandBuffer, const float blendConstants[4])
{
    ((PFN_vkCmdSetBlendConstants)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetBlendConstants])(commandBuffer, blendConstants);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetCheckpointNV(VkCommandBuffer commandBuffer, const void* pCheckpointMarker)
{
    ((PFN_vkCmdSetCheckpointNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetCheckpointNV])(commandBuffer, pCheckpointMarker);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetCoarseSampleOrderNV(VkCommandBuffer commandBuffer, VkCoarseSampleOrderTypeNV sampleOrderType, uint32_t customSampleOrderCount, const VkCoarseSampleOrderCustomNV* pCustomSampleOrders)
{
    ((PFN_vkCmdSetCoarseSampleOrderNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetCoarseSampleOrderNV])(commandBuffer, sampleOrderType, customSampleOrderCount, pCustomSampleOrders);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetColorBlendAdvancedEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkColorBlendAdvancedEXT* pColorBlendAdvanced)
{
    ((PFN_vkCmdSetColorBlendAdvancedEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetColorBlendAdvancedEXT])(commandBuffer, firstAttachment, attachmentCount, pColorBlendAdvanced);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetColorBlendEnableEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkBool32* pColorBlendEnables)
{
    ((PFN_vkCmdSetColorBlendEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetColorBlendEnableEXT])(commandBuffer, firstAttachment, attachmentCount, pColorBlendEnables);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetColorBlendEquationEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkColorBlendEquationEXT* pColorBlendEquations)
{
    ((PFN_vkCmdSetColorBlendEquationEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetColorBlendEquationEXT])(commandBuffer, firstAttachment, attachmentCount, pColorBlendEquations);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetColorWriteEnableEXT(VkCommandBuffer commandBuffer, uint32_t attachmentCount, const VkBool32* pColorWriteEnables)
{
    ((PFN_vkCmdSetColorWriteEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetColorWriteEnableEXT])(commandBuffer, attachmentCount, pColorWriteEnables);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetColorWriteMaskEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkColorComponentFlags* pColorWriteMasks)
{
    ((PFN_vkCmdSetColorWriteMaskEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetColorWriteMaskEXT])(commandBuffer, firstAttachment, attachmentCount, pColorWriteMasks);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetComputeOccupancyPriorityNV(VkCommandBuffer commandBuffer, const VkComputeOccupancyPriorityParametersNV* pParameters)
{
    ((PFN_vkCmdSetComputeOccupancyPriorityNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetComputeOccupancyPriorityNV])(commandBuffer, pParameters);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetConservativeRasterizationModeEXT(VkCommandBuffer commandBuffer, VkConservativeRasterizationModeEXT conservativeRasterizationMode)
{
    ((PFN_vkCmdSetConservativeRasterizationModeEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetConservativeRasterizationModeEXT])(commandBuffer, conservativeRasterizationMode);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetCoverageModulationModeNV(VkCommandBuffer commandBuffer, VkCoverageModulationModeNV coverageModulationMode)
{
    ((PFN_vkCmdSetCoverageModulationModeNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetCoverageModulationModeNV])(commandBuffer, coverageModulationMode);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetCoverageModulationTableEnableNV(VkCommandBuffer commandBuffer, VkBool32 coverageModulationTableEnable)
{
    ((PFN_vkCmdSetCoverageModulationTableEnableNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetCoverageModulationTableEnableNV])(commandBuffer, coverageModulationTableEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetCoverageModulationTableNV(VkCommandBuffer commandBuffer, uint32_t coverageModulationTableCount, const float* pCoverageModulationTable)
{
    ((PFN_vkCmdSetCoverageModulationTableNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetCoverageModulationTableNV])(commandBuffer, coverageModulationTableCount, pCoverageModulationTable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetCoverageReductionModeNV(VkCommandBuffer commandBuffer, VkCoverageReductionModeNV coverageReductionMode)
{
    ((PFN_vkCmdSetCoverageReductionModeNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetCoverageReductionModeNV])(commandBuffer, coverageReductionMode);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetCoverageToColorEnableNV(VkCommandBuffer commandBuffer, VkBool32 coverageToColorEnable)
{
    ((PFN_vkCmdSetCoverageToColorEnableNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetCoverageToColorEnableNV])(commandBuffer, coverageToColorEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetCoverageToColorLocationNV(VkCommandBuffer commandBuffer, uint32_t coverageToColorLocation)
{
    ((PFN_vkCmdSetCoverageToColorLocationNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetCoverageToColorLocationNV])(commandBuffer, coverageToColorLocation);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetCullMode(VkCommandBuffer commandBuffer, VkCullModeFlags cullMode)
{
    ((PFN_vkCmdSetCullMode)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetCullMode])(commandBuffer, cullMode);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetCullModeEXT(VkCommandBuffer commandBuffer, VkCullModeFlags cullMode)
{
    ((PFN_vkCmdSetCullModeEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetCullModeEXT])(commandBuffer, cullMode);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetDepthBias(VkCommandBuffer commandBuffer, float depthBiasConstantFactor, float depthBiasClamp, float depthBiasSlopeFactor)
{
    ((PFN_vkCmdSetDepthBias)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthBias])(commandBuffer, depthBiasConstantFactor, depthBiasClamp, depthBiasSlopeFactor);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDepthBias2EXT(VkCommandBuffer commandBuffer, const VkDepthBiasInfoEXT* pDepthBiasInfo)
{
    ((PFN_vkCmdSetDepthBias2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthBias2EXT])(commandBuffer, pDepthBiasInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetDepthBiasEnable(VkCommandBuffer commandBuffer, VkBool32 depthBiasEnable)
{
    ((PFN_vkCmdSetDepthBiasEnable)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthBiasEnable])(commandBuffer, depthBiasEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDepthBiasEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthBiasEnable)
{
    ((PFN_vkCmdSetDepthBiasEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthBiasEnableEXT])(commandBuffer, depthBiasEnable);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetDepthBounds(VkCommandBuffer commandBuffer, float minDepthBounds, float maxDepthBounds)
{
    ((PFN_vkCmdSetDepthBounds)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthBounds])(commandBuffer, minDepthBounds, maxDepthBounds);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetDepthBoundsTestEnable(VkCommandBuffer commandBuffer, VkBool32 depthBoundsTestEnable)
{
    ((PFN_vkCmdSetDepthBoundsTestEnable)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthBoundsTestEnable])(commandBuffer, depthBoundsTestEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDepthBoundsTestEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthBoundsTestEnable)
{
    ((PFN_vkCmdSetDepthBoundsTestEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthBoundsTestEnableEXT])(commandBuffer, depthBoundsTestEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDepthClampEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthClampEnable)
{
    ((PFN_vkCmdSetDepthClampEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthClampEnableEXT])(commandBuffer, depthClampEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDepthClampRangeEXT(VkCommandBuffer commandBuffer, VkDepthClampModeEXT depthClampMode, const VkDepthClampRangeEXT* pDepthClampRange)
{
    ((PFN_vkCmdSetDepthClampRangeEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthClampRangeEXT])(commandBuffer, depthClampMode, pDepthClampRange);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDepthClipEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthClipEnable)
{
    ((PFN_vkCmdSetDepthClipEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthClipEnableEXT])(commandBuffer, depthClipEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDepthClipNegativeOneToOneEXT(VkCommandBuffer commandBuffer, VkBool32 negativeOneToOne)
{
    ((PFN_vkCmdSetDepthClipNegativeOneToOneEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthClipNegativeOneToOneEXT])(commandBuffer, negativeOneToOne);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetDepthCompareOp(VkCommandBuffer commandBuffer, VkCompareOp depthCompareOp)
{
    ((PFN_vkCmdSetDepthCompareOp)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthCompareOp])(commandBuffer, depthCompareOp);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDepthCompareOpEXT(VkCommandBuffer commandBuffer, VkCompareOp depthCompareOp)
{
    ((PFN_vkCmdSetDepthCompareOpEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthCompareOpEXT])(commandBuffer, depthCompareOp);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetDepthTestEnable(VkCommandBuffer commandBuffer, VkBool32 depthTestEnable)
{
    ((PFN_vkCmdSetDepthTestEnable)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthTestEnable])(commandBuffer, depthTestEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDepthTestEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthTestEnable)
{
    ((PFN_vkCmdSetDepthTestEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthTestEnableEXT])(commandBuffer, depthTestEnable);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetDepthWriteEnable(VkCommandBuffer commandBuffer, VkBool32 depthWriteEnable)
{
    ((PFN_vkCmdSetDepthWriteEnable)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthWriteEnable])(commandBuffer, depthWriteEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDepthWriteEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthWriteEnable)
{
    ((PFN_vkCmdSetDepthWriteEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDepthWriteEnableEXT])(commandBuffer, depthWriteEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDescriptorBufferOffsets2EXT(VkCommandBuffer commandBuffer, const VkSetDescriptorBufferOffsetsInfoEXT* pSetDescriptorBufferOffsetsInfo)
{
    ((PFN_vkCmdSetDescriptorBufferOffsets2EXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDescriptorBufferOffsets2EXT])(commandBuffer, pSetDescriptorBufferOffsetsInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDescriptorBufferOffsetsEXT(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t firstSet, uint32_t setCount, const uint32_t* pBufferIndices, const VkDeviceSize* pOffsets)
{
    ((PFN_vkCmdSetDescriptorBufferOffsetsEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDescriptorBufferOffsetsEXT])(commandBuffer, pipelineBindPoint, layout, firstSet, setCount, pBufferIndices, pOffsets);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetDeviceMask(VkCommandBuffer commandBuffer, uint32_t deviceMask)
{
    ((PFN_vkCmdSetDeviceMask)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDeviceMask])(commandBuffer, deviceMask);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDeviceMaskKHR(VkCommandBuffer commandBuffer, uint32_t deviceMask)
{
    ((PFN_vkCmdSetDeviceMaskKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDeviceMaskKHR])(commandBuffer, deviceMask);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDiscardRectangleEXT(VkCommandBuffer commandBuffer, uint32_t firstDiscardRectangle, uint32_t discardRectangleCount, const VkRect2D* pDiscardRectangles)
{
    ((PFN_vkCmdSetDiscardRectangleEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDiscardRectangleEXT])(commandBuffer, firstDiscardRectangle, discardRectangleCount, pDiscardRectangles);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDiscardRectangleEnableEXT(VkCommandBuffer commandBuffer, VkBool32 discardRectangleEnable)
{
    ((PFN_vkCmdSetDiscardRectangleEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDiscardRectangleEnableEXT])(commandBuffer, discardRectangleEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDiscardRectangleModeEXT(VkCommandBuffer commandBuffer, VkDiscardRectangleModeEXT discardRectangleMode)
{
    ((PFN_vkCmdSetDiscardRectangleModeEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDiscardRectangleModeEXT])(commandBuffer, discardRectangleMode);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetDispatchParametersARM(VkCommandBuffer commandBuffer, const VkDispatchParametersARM* pDispatchParameters)
{
    ((PFN_vkCmdSetDispatchParametersARM)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetDispatchParametersARM])(commandBuffer, pDispatchParameters);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetEvent(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags stageMask)
{
    ((PFN_vkCmdSetEvent)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetEvent])(commandBuffer, event, stageMask);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetEvent2(VkCommandBuffer commandBuffer, VkEvent event, const VkDependencyInfo* pDependencyInfo)
{
    ((PFN_vkCmdSetEvent2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetEvent2])(commandBuffer, event, pDependencyInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetEvent2KHR(VkCommandBuffer commandBuffer, VkEvent event, const VkDependencyInfo* pDependencyInfo)
{
    ((PFN_vkCmdSetEvent2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetEvent2KHR])(commandBuffer, event, pDependencyInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetExclusiveScissorEnableNV(VkCommandBuffer commandBuffer, uint32_t firstExclusiveScissor, uint32_t exclusiveScissorCount, const VkBool32* pExclusiveScissorEnables)
{
    ((PFN_vkCmdSetExclusiveScissorEnableNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetExclusiveScissorEnableNV])(commandBuffer, firstExclusiveScissor, exclusiveScissorCount, pExclusiveScissorEnables);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetExclusiveScissorNV(VkCommandBuffer commandBuffer, uint32_t firstExclusiveScissor, uint32_t exclusiveScissorCount, const VkRect2D* pExclusiveScissors)
{
    ((PFN_vkCmdSetExclusiveScissorNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetExclusiveScissorNV])(commandBuffer, firstExclusiveScissor, exclusiveScissorCount, pExclusiveScissors);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetExtraPrimitiveOverestimationSizeEXT(VkCommandBuffer commandBuffer, float extraPrimitiveOverestimationSize)
{
    ((PFN_vkCmdSetExtraPrimitiveOverestimationSizeEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetExtraPrimitiveOverestimationSizeEXT])(commandBuffer, extraPrimitiveOverestimationSize);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetFragmentShadingRateEnumNV(VkCommandBuffer commandBuffer, VkFragmentShadingRateNV shadingRate, const VkFragmentShadingRateCombinerOpKHR combinerOps[2])
{
    ((PFN_vkCmdSetFragmentShadingRateEnumNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetFragmentShadingRateEnumNV])(commandBuffer, shadingRate, combinerOps);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetFragmentShadingRateKHR(VkCommandBuffer commandBuffer, const VkExtent2D* pFragmentSize, const VkFragmentShadingRateCombinerOpKHR combinerOps[2])
{
    ((PFN_vkCmdSetFragmentShadingRateKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetFragmentShadingRateKHR])(commandBuffer, pFragmentSize, combinerOps);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetFrontFace(VkCommandBuffer commandBuffer, VkFrontFace frontFace)
{
    ((PFN_vkCmdSetFrontFace)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetFrontFace])(commandBuffer, frontFace);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetFrontFaceEXT(VkCommandBuffer commandBuffer, VkFrontFace frontFace)
{
    ((PFN_vkCmdSetFrontFaceEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetFrontFaceEXT])(commandBuffer, frontFace);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetLineRasterizationModeEXT(VkCommandBuffer commandBuffer, VkLineRasterizationModeEXT lineRasterizationMode)
{
    ((PFN_vkCmdSetLineRasterizationModeEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetLineRasterizationModeEXT])(commandBuffer, lineRasterizationMode);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetLineStipple(VkCommandBuffer commandBuffer, uint32_t lineStippleFactor, uint16_t lineStipplePattern)
{
    ((PFN_vkCmdSetLineStipple)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetLineStipple])(commandBuffer, lineStippleFactor, lineStipplePattern);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetLineStippleEXT(VkCommandBuffer commandBuffer, uint32_t lineStippleFactor, uint16_t lineStipplePattern)
{
    ((PFN_vkCmdSetLineStippleEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetLineStippleEXT])(commandBuffer, lineStippleFactor, lineStipplePattern);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetLineStippleEnableEXT(VkCommandBuffer commandBuffer, VkBool32 stippledLineEnable)
{
    ((PFN_vkCmdSetLineStippleEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetLineStippleEnableEXT])(commandBuffer, stippledLineEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetLineStippleKHR(VkCommandBuffer commandBuffer, uint32_t lineStippleFactor, uint16_t lineStipplePattern)
{
    ((PFN_vkCmdSetLineStippleKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetLineStippleKHR])(commandBuffer, lineStippleFactor, lineStipplePattern);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetLineWidth(VkCommandBuffer commandBuffer, float lineWidth)
{
    ((PFN_vkCmdSetLineWidth)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetLineWidth])(commandBuffer, lineWidth);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetLogicOpEXT(VkCommandBuffer commandBuffer, VkLogicOp logicOp)
{
    ((PFN_vkCmdSetLogicOpEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetLogicOpEXT])(commandBuffer, logicOp);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetLogicOpEnableEXT(VkCommandBuffer commandBuffer, VkBool32 logicOpEnable)
{
    ((PFN_vkCmdSetLogicOpEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetLogicOpEnableEXT])(commandBuffer, logicOpEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetPatchControlPointsEXT(VkCommandBuffer commandBuffer, uint32_t patchControlPoints)
{
    ((PFN_vkCmdSetPatchControlPointsEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetPatchControlPointsEXT])(commandBuffer, patchControlPoints);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCmdSetPerformanceMarkerINTEL(VkCommandBuffer commandBuffer, const VkPerformanceMarkerInfoINTEL* pMarkerInfo)
{
    return ((PFN_vkCmdSetPerformanceMarkerINTEL)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetPerformanceMarkerINTEL])(commandBuffer, pMarkerInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCmdSetPerformanceOverrideINTEL(VkCommandBuffer commandBuffer, const VkPerformanceOverrideInfoINTEL* pOverrideInfo)
{
    return ((PFN_vkCmdSetPerformanceOverrideINTEL)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetPerformanceOverrideINTEL])(commandBuffer, pOverrideInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCmdSetPerformanceStreamMarkerINTEL(VkCommandBuffer commandBuffer, const VkPerformanceStreamMarkerInfoINTEL* pMarkerInfo)
{
    return ((PFN_vkCmdSetPerformanceStreamMarkerINTEL)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetPerformanceStreamMarkerINTEL])(commandBuffer, pMarkerInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetPolygonModeEXT(VkCommandBuffer commandBuffer, VkPolygonMode polygonMode)
{
    ((PFN_vkCmdSetPolygonModeEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetPolygonModeEXT])(commandBuffer, polygonMode);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetPrimitiveRestartEnable(VkCommandBuffer commandBuffer, VkBool32 primitiveRestartEnable)
{
    ((PFN_vkCmdSetPrimitiveRestartEnable)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetPrimitiveRestartEnable])(commandBuffer, primitiveRestartEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetPrimitiveRestartEnableEXT(VkCommandBuffer commandBuffer, VkBool32 primitiveRestartEnable)
{
    ((PFN_vkCmdSetPrimitiveRestartEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetPrimitiveRestartEnableEXT])(commandBuffer, primitiveRestartEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetPrimitiveRestartIndexEXT(VkCommandBuffer commandBuffer, uint32_t primitiveRestartIndex)
{
    ((PFN_vkCmdSetPrimitiveRestartIndexEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetPrimitiveRestartIndexEXT])(commandBuffer, primitiveRestartIndex);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetPrimitiveTopology(VkCommandBuffer commandBuffer, VkPrimitiveTopology primitiveTopology)
{
    ((PFN_vkCmdSetPrimitiveTopology)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetPrimitiveTopology])(commandBuffer, primitiveTopology);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetPrimitiveTopologyEXT(VkCommandBuffer commandBuffer, VkPrimitiveTopology primitiveTopology)
{
    ((PFN_vkCmdSetPrimitiveTopologyEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetPrimitiveTopologyEXT])(commandBuffer, primitiveTopology);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetProvokingVertexModeEXT(VkCommandBuffer commandBuffer, VkProvokingVertexModeEXT provokingVertexMode)
{
    ((PFN_vkCmdSetProvokingVertexModeEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetProvokingVertexModeEXT])(commandBuffer, provokingVertexMode);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetRasterizationSamplesEXT(VkCommandBuffer commandBuffer, VkSampleCountFlagBits rasterizationSamples)
{
    ((PFN_vkCmdSetRasterizationSamplesEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetRasterizationSamplesEXT])(commandBuffer, rasterizationSamples);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetRasterizationStreamEXT(VkCommandBuffer commandBuffer, uint32_t rasterizationStream)
{
    ((PFN_vkCmdSetRasterizationStreamEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetRasterizationStreamEXT])(commandBuffer, rasterizationStream);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetRasterizerDiscardEnable(VkCommandBuffer commandBuffer, VkBool32 rasterizerDiscardEnable)
{
    ((PFN_vkCmdSetRasterizerDiscardEnable)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetRasterizerDiscardEnable])(commandBuffer, rasterizerDiscardEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetRasterizerDiscardEnableEXT(VkCommandBuffer commandBuffer, VkBool32 rasterizerDiscardEnable)
{
    ((PFN_vkCmdSetRasterizerDiscardEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetRasterizerDiscardEnableEXT])(commandBuffer, rasterizerDiscardEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetRayTracingPipelineStackSizeKHR(VkCommandBuffer commandBuffer, uint32_t pipelineStackSize)
{
    ((PFN_vkCmdSetRayTracingPipelineStackSizeKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetRayTracingPipelineStackSizeKHR])(commandBuffer, pipelineStackSize);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetRenderingAttachmentLocations(VkCommandBuffer commandBuffer, const VkRenderingAttachmentLocationInfo* pLocationInfo)
{
    ((PFN_vkCmdSetRenderingAttachmentLocations)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetRenderingAttachmentLocations])(commandBuffer, pLocationInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetRenderingAttachmentLocationsKHR(VkCommandBuffer commandBuffer, const VkRenderingAttachmentLocationInfo* pLocationInfo)
{
    ((PFN_vkCmdSetRenderingAttachmentLocationsKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetRenderingAttachmentLocationsKHR])(commandBuffer, pLocationInfo);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetRenderingInputAttachmentIndices(VkCommandBuffer commandBuffer, const VkRenderingInputAttachmentIndexInfo* pInputAttachmentIndexInfo)
{
    ((PFN_vkCmdSetRenderingInputAttachmentIndices)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetRenderingInputAttachmentIndices])(commandBuffer, pInputAttachmentIndexInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetRenderingInputAttachmentIndicesKHR(VkCommandBuffer commandBuffer, const VkRenderingInputAttachmentIndexInfo* pInputAttachmentIndexInfo)
{
    ((PFN_vkCmdSetRenderingInputAttachmentIndicesKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetRenderingInputAttachmentIndicesKHR])(commandBuffer, pInputAttachmentIndexInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetRepresentativeFragmentTestEnableNV(VkCommandBuffer commandBuffer, VkBool32 representativeFragmentTestEnable)
{
    ((PFN_vkCmdSetRepresentativeFragmentTestEnableNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetRepresentativeFragmentTestEnableNV])(commandBuffer, representativeFragmentTestEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetSampleLocationsEXT(VkCommandBuffer commandBuffer, const VkSampleLocationsInfoEXT* pSampleLocationsInfo)
{
    ((PFN_vkCmdSetSampleLocationsEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetSampleLocationsEXT])(commandBuffer, pSampleLocationsInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetSampleLocationsEnableEXT(VkCommandBuffer commandBuffer, VkBool32 sampleLocationsEnable)
{
    ((PFN_vkCmdSetSampleLocationsEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetSampleLocationsEnableEXT])(commandBuffer, sampleLocationsEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetSampleMaskEXT(VkCommandBuffer commandBuffer, VkSampleCountFlagBits samples, const VkSampleMask* pSampleMask)
{
    ((PFN_vkCmdSetSampleMaskEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetSampleMaskEXT])(commandBuffer, samples, pSampleMask);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetScissor(VkCommandBuffer commandBuffer, uint32_t firstScissor, uint32_t scissorCount, const VkRect2D* pScissors)
{
    ((PFN_vkCmdSetScissor)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetScissor])(commandBuffer, firstScissor, scissorCount, pScissors);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetScissorWithCount(VkCommandBuffer commandBuffer, uint32_t scissorCount, const VkRect2D* pScissors)
{
    ((PFN_vkCmdSetScissorWithCount)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetScissorWithCount])(commandBuffer, scissorCount, pScissors);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetScissorWithCountEXT(VkCommandBuffer commandBuffer, uint32_t scissorCount, const VkRect2D* pScissors)
{
    ((PFN_vkCmdSetScissorWithCountEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetScissorWithCountEXT])(commandBuffer, scissorCount, pScissors);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetShadingRateImageEnableNV(VkCommandBuffer commandBuffer, VkBool32 shadingRateImageEnable)
{
    ((PFN_vkCmdSetShadingRateImageEnableNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetShadingRateImageEnableNV])(commandBuffer, shadingRateImageEnable);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetStencilCompareMask(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t compareMask)
{
    ((PFN_vkCmdSetStencilCompareMask)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetStencilCompareMask])(commandBuffer, faceMask, compareMask);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetStencilOp(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, VkStencilOp failOp, VkStencilOp passOp, VkStencilOp depthFailOp, VkCompareOp compareOp)
{
    ((PFN_vkCmdSetStencilOp)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetStencilOp])(commandBuffer, faceMask, failOp, passOp, depthFailOp, compareOp);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetStencilOpEXT(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, VkStencilOp failOp, VkStencilOp passOp, VkStencilOp depthFailOp, VkCompareOp compareOp)
{
    ((PFN_vkCmdSetStencilOpEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetStencilOpEXT])(commandBuffer, faceMask, failOp, passOp, depthFailOp, compareOp);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetStencilReference(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t reference)
{
    ((PFN_vkCmdSetStencilReference)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetStencilReference])(commandBuffer, faceMask, reference);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetStencilTestEnable(VkCommandBuffer commandBuffer, VkBool32 stencilTestEnable)
{
    ((PFN_vkCmdSetStencilTestEnable)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetStencilTestEnable])(commandBuffer, stencilTestEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetStencilTestEnableEXT(VkCommandBuffer commandBuffer, VkBool32 stencilTestEnable)
{
    ((PFN_vkCmdSetStencilTestEnableEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetStencilTestEnableEXT])(commandBuffer, stencilTestEnable);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetStencilWriteMask(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t writeMask)
{
    ((PFN_vkCmdSetStencilWriteMask)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetStencilWriteMask])(commandBuffer, faceMask, writeMask);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetTessellationDomainOriginEXT(VkCommandBuffer commandBuffer, VkTessellationDomainOrigin domainOrigin)
{
    ((PFN_vkCmdSetTessellationDomainOriginEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetTessellationDomainOriginEXT])(commandBuffer, domainOrigin);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetVertexInputEXT(VkCommandBuffer commandBuffer, uint32_t vertexBindingDescriptionCount, const VkVertexInputBindingDescription2EXT* pVertexBindingDescriptions, uint32_t vertexAttributeDescriptionCount, const VkVertexInputAttributeDescription2EXT* pVertexAttributeDescriptions)
{
    ((PFN_vkCmdSetVertexInputEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetVertexInputEXT])(commandBuffer, vertexBindingDescriptionCount, pVertexBindingDescriptions, vertexAttributeDescriptionCount, pVertexAttributeDescriptions);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetViewport(VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkViewport* pViewports)
{
    ((PFN_vkCmdSetViewport)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetViewport])(commandBuffer, firstViewport, viewportCount, pViewports);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetViewportShadingRatePaletteNV(VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkShadingRatePaletteNV* pShadingRatePalettes)
{
    ((PFN_vkCmdSetViewportShadingRatePaletteNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetViewportShadingRatePaletteNV])(commandBuffer, firstViewport, viewportCount, pShadingRatePalettes);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetViewportSwizzleNV(VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkViewportSwizzleNV* pViewportSwizzles)
{
    ((PFN_vkCmdSetViewportSwizzleNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetViewportSwizzleNV])(commandBuffer, firstViewport, viewportCount, pViewportSwizzles);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetViewportWScalingEnableNV(VkCommandBuffer commandBuffer, VkBool32 viewportWScalingEnable)
{
    ((PFN_vkCmdSetViewportWScalingEnableNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetViewportWScalingEnableNV])(commandBuffer, viewportWScalingEnable);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetViewportWScalingNV(VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkViewportWScalingNV* pViewportWScalings)
{
    ((PFN_vkCmdSetViewportWScalingNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetViewportWScalingNV])(commandBuffer, firstViewport, viewportCount, pViewportWScalings);
}

VKAPI_ATTR void VKAPI_CALL vkCmdSetViewportWithCount(VkCommandBuffer commandBuffer, uint32_t viewportCount, const VkViewport* pViewports)
{
    ((PFN_vkCmdSetViewportWithCount)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetViewportWithCount])(commandBuffer, viewportCount, pViewports);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSetViewportWithCountEXT(VkCommandBuffer commandBuffer, uint32_t viewportCount, const VkViewport* pViewports)
{
    ((PFN_vkCmdSetViewportWithCountEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSetViewportWithCountEXT])(commandBuffer, viewportCount, pViewports);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdSubpassShadingHUAWEI(VkCommandBuffer commandBuffer)
{
    ((PFN_vkCmdSubpassShadingHUAWEI)vk_device_table(commandBuffer)->Functions[VKD_vkCmdSubpassShadingHUAWEI])(commandBuffer);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdTraceRaysIndirect2KHR(VkCommandBuffer commandBuffer, VkDeviceAddress indirectDeviceAddress)
{
    ((PFN_vkCmdTraceRaysIndirect2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdTraceRaysIndirect2KHR])(commandBuffer, indirectDeviceAddress);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdTraceRaysIndirectKHR(VkCommandBuffer commandBuffer, const VkStridedDeviceAddressRegionKHR* pRaygenShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pMissShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pHitShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pCallableShaderBindingTable, VkDeviceAddress indirectDeviceAddress)
{
    ((PFN_vkCmdTraceRaysIndirectKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdTraceRaysIndirectKHR])(commandBuffer, pRaygenShaderBindingTable, pMissShaderBindingTable, pHitShaderBindingTable, pCallableShaderBindingTable, indirectDeviceAddress);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdTraceRaysKHR(VkCommandBuffer commandBuffer, const VkStridedDeviceAddressRegionKHR* pRaygenShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pMissShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pHitShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pCallableShaderBindingTable, uint32_t width, uint32_t height, uint32_t depth)
{
    ((PFN_vkCmdTraceRaysKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdTraceRaysKHR])(commandBuffer, pRaygenShaderBindingTable, pMissShaderBindingTable, pHitShaderBindingTable, pCallableShaderBindingTable, width, height, depth);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdTraceRaysNV(VkCommandBuffer commandBuffer, VkBuffer raygenShaderBindingTableBuffer, VkDeviceSize raygenShaderBindingOffset, VkBuffer missShaderBindingTableBuffer, VkDeviceSize missShaderBindingOffset, VkDeviceSize missShaderBindingStride, VkBuffer hitShaderBindingTableBuffer, VkDeviceSize hitShaderBindingOffset, VkDeviceSize hitShaderBindingStride, VkBuffer callableShaderBindingTableBuffer, VkDeviceSize callableShaderBindingOffset, VkDeviceSize callableShaderBindingStride, uint32_t width, uint32_t height, uint32_t depth)
{
    ((PFN_vkCmdTraceRaysNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdTraceRaysNV])(commandBuffer, raygenShaderBindingTableBuffer, raygenShaderBindingOffset, missShaderBindingTableBuffer, missShaderBindingOffset, missShaderBindingStride, hitShaderBindingTableBuffer, hitShaderBindingOffset, hitShaderBindingStride, callableShaderBindingTableBuffer, callableShaderBindingOffset, callableShaderBindingStride, width, height, depth);
}

VKAPI_ATTR void VKAPI_CALL vkCmdUpdateBuffer(VkCommandBuffer commandBuffer, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize dataSize, const void* pData)
{
    ((PFN_vkCmdUpdateBuffer)vk_device_table(commandBuffer)->Functions[VKD_vkCmdUpdateBuffer])(commandBuffer, dstBuffer, dstOffset, dataSize, pData);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdUpdateMemoryKHR(VkCommandBuffer commandBuffer, const VkDeviceAddressRangeKHR* pDstRange, VkAddressCommandFlagsKHR dstFlags, VkDeviceSize dataSize, const void* pData)
{
    ((PFN_vkCmdUpdateMemoryKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdUpdateMemoryKHR])(commandBuffer, pDstRange, dstFlags, dataSize, pData);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdUpdatePipelineIndirectBufferNV(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipeline pipeline)
{
    ((PFN_vkCmdUpdatePipelineIndirectBufferNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdUpdatePipelineIndirectBufferNV])(commandBuffer, pipelineBindPoint, pipeline);
}

VKAPI_ATTR void VKAPI_CALL vkCmdWaitEvents(VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers)
{
    ((PFN_vkCmdWaitEvents)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWaitEvents])(commandBuffer, eventCount, pEvents, srcStageMask, dstStageMask, memoryBarrierCount, pMemoryBarriers, bufferMemoryBarrierCount, pBufferMemoryBarriers, imageMemoryBarrierCount, pImageMemoryBarriers);
}

VKAPI_ATTR void VKAPI_CALL vkCmdWaitEvents2(VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, const VkDependencyInfo* pDependencyInfos)
{
    ((PFN_vkCmdWaitEvents2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWaitEvents2])(commandBuffer, eventCount, pEvents, pDependencyInfos);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdWaitEvents2KHR(VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, const VkDependencyInfo* pDependencyInfos)
{
    ((PFN_vkCmdWaitEvents2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWaitEvents2KHR])(commandBuffer, eventCount, pEvents, pDependencyInfos);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdWriteAccelerationStructuresPropertiesKHR(VkCommandBuffer commandBuffer, uint32_t accelerationStructureCount, const VkAccelerationStructureKHR* pAccelerationStructures, VkQueryType queryType, VkQueryPool queryPool, uint32_t firstQuery)
{
    ((PFN_vkCmdWriteAccelerationStructuresPropertiesKHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWriteAccelerationStructuresPropertiesKHR])(commandBuffer, accelerationStructureCount, pAccelerationStructures, queryType, queryPool, firstQuery);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdWriteAccelerationStructuresPropertiesNV(VkCommandBuffer commandBuffer, uint32_t accelerationStructureCount, const VkAccelerationStructureNV* pAccelerationStructures, VkQueryType queryType, VkQueryPool queryPool, uint32_t firstQuery)
{
    ((PFN_vkCmdWriteAccelerationStructuresPropertiesNV)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWriteAccelerationStructuresPropertiesNV])(commandBuffer, accelerationStructureCount, pAccelerationStructures, queryType, queryPool, firstQuery);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdWriteBufferMarker2AMD(VkCommandBuffer commandBuffer, VkPipelineStageFlags2 stage, VkBuffer dstBuffer, VkDeviceSize dstOffset, uint32_t marker)
{
    ((PFN_vkCmdWriteBufferMarker2AMD)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWriteBufferMarker2AMD])(commandBuffer, stage, dstBuffer, dstOffset, marker);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdWriteBufferMarkerAMD(VkCommandBuffer commandBuffer, VkPipelineStageFlagBits pipelineStage, VkBuffer dstBuffer, VkDeviceSize dstOffset, uint32_t marker)
{
    ((PFN_vkCmdWriteBufferMarkerAMD)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWriteBufferMarkerAMD])(commandBuffer, pipelineStage, dstBuffer, dstOffset, marker);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdWriteMarkerToMemoryAMD(VkCommandBuffer commandBuffer, const VkMemoryMarkerInfoAMD* pInfo)
{
    ((PFN_vkCmdWriteMarkerToMemoryAMD)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWriteMarkerToMemoryAMD])(commandBuffer, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdWriteMicromapsPropertiesEXT(VkCommandBuffer commandBuffer, uint32_t micromapCount, const VkMicromapEXT* pMicromaps, VkQueryType queryType, VkQueryPool queryPool, uint32_t firstQuery)
{
    ((PFN_vkCmdWriteMicromapsPropertiesEXT)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWriteMicromapsPropertiesEXT])(commandBuffer, micromapCount, pMicromaps, queryType, queryPool, firstQuery);
}

VKAPI_ATTR void VKAPI_CALL vkCmdWriteTimestamp(VkCommandBuffer commandBuffer, VkPipelineStageFlagBits pipelineStage, VkQueryPool queryPool, uint32_t query)
{
    ((PFN_vkCmdWriteTimestamp)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWriteTimestamp])(commandBuffer, pipelineStage, queryPool, query);
}

VKAPI_ATTR void VKAPI_CALL vkCmdWriteTimestamp2(VkCommandBuffer commandBuffer, VkPipelineStageFlags2 stage, VkQueryPool queryPool, uint32_t query)
{
    ((PFN_vkCmdWriteTimestamp2)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWriteTimestamp2])(commandBuffer, stage, queryPool, query);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkCmdWriteTimestamp2KHR(VkCommandBuffer commandBuffer, VkPipelineStageFlags2 stage, VkQueryPool queryPool, uint32_t query)
{
    ((PFN_vkCmdWriteTimestamp2KHR)vk_device_table(commandBuffer)->Functions[VKD_vkCmdWriteTimestamp2KHR])(commandBuffer, stage, queryPool, query);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCompileDeferredNV(VkDevice device, VkPipeline pipeline, uint32_t shader)
{
    return ((PFN_vkCompileDeferredNV)vk_device_table(device)->Functions[VKD_vkCompileDeferredNV])(device, pipeline, shader);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkConvertCooperativeVectorMatrixNV(VkDevice device, const VkConvertCooperativeVectorMatrixInfoNV* pInfo)
{
    return ((PFN_vkConvertCooperativeVectorMatrixNV)vk_device_table(device)->Functions[VKD_vkConvertCooperativeVectorMatrixNV])(device, pInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCopyAccelerationStructureKHR(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyAccelerationStructureInfoKHR* pInfo)
{
    return ((PFN_vkCopyAccelerationStructureKHR)vk_device_table(device)->Functions[VKD_vkCopyAccelerationStructureKHR])(device, deferredOperation, pInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCopyAccelerationStructureToMemoryKHR(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyAccelerationStructureToMemoryInfoKHR* pInfo)
{
    return ((PFN_vkCopyAccelerationStructureToMemoryKHR)vk_device_table(device)->Functions[VKD_vkCopyAccelerationStructureToMemoryKHR])(device, deferredOperation, pInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCopyImageToImage(VkDevice device, const VkCopyImageToImageInfo* pCopyImageToImageInfo)
{
    return ((PFN_vkCopyImageToImage)vk_device_table(device)->Functions[VKD_vkCopyImageToImage])(device, pCopyImageToImageInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCopyImageToImageEXT(VkDevice device, const VkCopyImageToImageInfo* pCopyImageToImageInfo)
{
    return ((PFN_vkCopyImageToImageEXT)vk_device_table(device)->Functions[VKD_vkCopyImageToImageEXT])(device, pCopyImageToImageInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCopyImageToMemory(VkDevice device, const VkCopyImageToMemoryInfo* pCopyImageToMemoryInfo)
{
    return ((PFN_vkCopyImageToMemory)vk_device_table(device)->Functions[VKD_vkCopyImageToMemory])(device, pCopyImageToMemoryInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCopyImageToMemoryEXT(VkDevice device, const VkCopyImageToMemoryInfo* pCopyImageToMemoryInfo)
{
    return ((PFN_vkCopyImageToMemoryEXT)vk_device_table(device)->Functions[VKD_vkCopyImageToMemoryEXT])(device, pCopyImageToMemoryInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCopyMemoryToAccelerationStructureKHR(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyMemoryToAccelerationStructureInfoKHR* pInfo)
{
    return ((PFN_vkCopyMemoryToAccelerationStructureKHR)vk_device_table(device)->Functions[VKD_vkCopyMemoryToAccelerationStructureKHR])(device, deferredOperation, pInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCopyMemoryToImage(VkDevice device, const VkCopyMemoryToImageInfo* pCopyMemoryToImageInfo)
{
    return ((PFN_vkCopyMemoryToImage)vk_device_table(device)->Functions[VKD_vkCopyMemoryToImage])(device, pCopyMemoryToImageInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCopyMemoryToImageEXT(VkDevice device, const VkCopyMemoryToImageInfo* pCopyMemoryToImageInfo)
{
    return ((PFN_vkCopyMemoryToImageEXT)vk_device_table(device)->Functions[VKD_vkCopyMemoryToImageEXT])(device, pCopyMemoryToImageInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCopyMemoryToMicromapEXT(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyMemoryToMicromapInfoEXT* pInfo)
{
    return ((PFN_vkCopyMemoryToMicromapEXT)vk_device_table(device)->Functions[VKD_vkCopyMemoryToMicromapEXT])(device, deferredOperation, pInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCopyMicromapEXT(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyMicromapInfoEXT* pInfo)
{
    return ((PFN_vkCopyMicromapEXT)vk_device_table(device)->Functions[VKD_vkCopyMicromapEXT])(device, deferredOperation, pInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCopyMicromapToMemoryEXT(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyMicromapToMemoryInfoEXT* pInfo)
{
    return ((PFN_vkCopyMicromapToMemoryEXT)vk_device_table(device)->Functions[VKD_vkCopyMicromapToMemoryEXT])(device, deferredOperation, pInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateAccelerationStructure2KHR(VkDevice device, const VkAccelerationStructureCreateInfo2KHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkAccelerationStructureKHR* pAccelerationStructure)
{
    return ((PFN_vkCreateAccelerationStructure2KHR)vk_device_table(device)->Functions[VKD_vkCreateAccelerationStructure2KHR])(device, pCreateInfo, pAllocator, pAccelerationStructure);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateAccelerationStructureKHR(VkDevice device, const VkAccelerationStructureCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkAccelerationStructureKHR* pAccelerationStructure)
{
    return ((PFN_vkCreateAccelerationStructureKHR)vk_device_table(device)->Functions[VKD_vkCreateAccelerationStructureKHR])(device, pCreateInfo, pAllocator, pAccelerationStructure);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateAccelerationStructureNV(VkDevice device, const VkAccelerationStructureCreateInfoNV* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkAccelerationStructureNV* pAccelerationStructure)
{
    return ((PFN_vkCreateAccelerationStructureNV)vk_device_table(device)->Functions[VKD_vkCreateAccelerationStructureNV])(device, pCreateInfo, pAllocator, pAccelerationStructure);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateBuffer(VkDevice device, const VkBufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBuffer* pBuffer)
{
    return ((PFN_vkCreateBuffer)vk_device_table(device)->Functions[VKD_vkCreateBuffer])(device, pCreateInfo, pAllocator, pBuffer);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateBufferView(VkDevice device, const VkBufferViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBufferView* pView)
{
    return ((PFN_vkCreateBufferView)vk_device_table(device)->Functions[VKD_vkCreateBufferView])(device, pCreateInfo, pAllocator, pView);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateCommandPool(VkDevice device, const VkCommandPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkCommandPool* pCommandPool)
{
    return ((PFN_vkCreateCommandPool)vk_device_table(device)->Functions[VKD_vkCreateCommandPool])(device, pCreateInfo, pAllocator, pCommandPool);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateComputePipelines(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkComputePipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
    return ((PFN_vkCreateComputePipelines)vk_device_table(device)->Functions[VKD_vkCreateComputePipelines])(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateCuFunctionNVX(VkDevice device, const VkCuFunctionCreateInfoNVX* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkCuFunctionNVX* pFunction)
{
    return ((PFN_vkCreateCuFunctionNVX)vk_device_table(device)->Functions[VKD_vkCreateCuFunctionNVX])(device, pCreateInfo, pAllocator, pFunction);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateCuModuleNVX(VkDevice device, const VkCuModuleCreateInfoNVX* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkCuModuleNVX* pModule)
{
    return ((PFN_vkCreateCuModuleNVX)vk_device_table(device)->Functions[VKD_vkCreateCuModuleNVX])(device, pCreateInfo, pAllocator, pModule);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateDataGraphPipelineSessionARM(VkDevice device, const VkDataGraphPipelineSessionCreateInfoARM* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDataGraphPipelineSessionARM* pSession)
{
    return ((PFN_vkCreateDataGraphPipelineSessionARM)vk_device_table(device)->Functions[VKD_vkCreateDataGraphPipelineSessionARM])(device, pCreateInfo, pAllocator, pSession);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateDataGraphPipelinesARM(VkDevice device, VkDeferredOperationKHR deferredOperation, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkDataGraphPipelineCreateInfoARM* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
    return ((PFN_vkCreateDataGraphPipelinesARM)vk_device_table(device)->Functions[VKD_vkCreateDataGraphPipelinesARM])(device, deferredOperation, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateDeferredOperationKHR(VkDevice device, const VkAllocationCallbacks* pAllocator, VkDeferredOperationKHR* pDeferredOperation)
{
    return ((PFN_vkCreateDeferredOperationKHR)vk_device_table(device)->Functions[VKD_vkCreateDeferredOperationKHR])(device, pAllocator, pDeferredOperation);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateDescriptorPool(VkDevice device, const VkDescriptorPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorPool* pDescriptorPool)
{
    return ((PFN_vkCreateDescriptorPool)vk_device_table(device)->Functions[VKD_vkCreateDescriptorPool])(device, pCreateInfo, pAllocator, pDescriptorPool);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateDescriptorSetLayout(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorSetLayout* pSetLayout)
{
    return ((PFN_vkCreateDescriptorSetLayout)vk_device_table(device)->Functions[VKD_vkCreateDescriptorSetLayout])(device, pCreateInfo, pAllocator, pSetLayout);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateDescriptorUpdateTemplate(VkDevice device, const VkDescriptorUpdateTemplateCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorUpdateTemplate* pDescriptorUpdateTemplate)
{
    return ((PFN_vkCreateDescriptorUpdateTemplate)vk_device_table(device)->Functions[VKD_vkCreateDescriptorUpdateTemplate])(device, pCreateInfo, pAllocator, pDescriptorUpdateTemplate);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateDescriptorUpdateTemplateKHR(VkDevice device, const VkDescriptorUpdateTemplateCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorUpdateTemplate* pDescriptorUpdateTemplate)
{
    return ((PFN_vkCreateDescriptorUpdateTemplateKHR)vk_device_table(device)->Functions[VKD_vkCreateDescriptorUpdateTemplateKHR])(device, pCreateInfo, pAllocator, pDescriptorUpdateTemplate);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateEvent(VkDevice device, const VkEventCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkEvent* pEvent)
{
    return ((PFN_vkCreateEvent)vk_device_table(device)->Functions[VKD_vkCreateEvent])(device, pCreateInfo, pAllocator, pEvent);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateExternalComputeQueueNV(VkDevice device, const VkExternalComputeQueueCreateInfoNV* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkExternalComputeQueueNV* pExternalQueue)
{
    return ((PFN_vkCreateExternalComputeQueueNV)vk_device_table(device)->Functions[VKD_vkCreateExternalComputeQueueNV])(device, pCreateInfo, pAllocator, pExternalQueue);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateFence(VkDevice device, const VkFenceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkFence* pFence)
{
    return ((PFN_vkCreateFence)vk_device_table(device)->Functions[VKD_vkCreateFence])(device, pCreateInfo, pAllocator, pFence);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateFramebuffer(VkDevice device, const VkFramebufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkFramebuffer* pFramebuffer)
{
    return ((PFN_vkCreateFramebuffer)vk_device_table(device)->Functions[VKD_vkCreateFramebuffer])(device, pCreateInfo, pAllocator, pFramebuffer);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateGpaSessionAMD(VkDevice device, const VkGpaSessionCreateInfoAMD* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkGpaSessionAMD* pGpaSession)
{
    return ((PFN_vkCreateGpaSessionAMD)vk_device_table(device)->Functions[VKD_vkCreateGpaSessionAMD])(device, pCreateInfo, pAllocator, pGpaSession);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateGraphicsPipelines(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkGraphicsPipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
    return ((PFN_vkCreateGraphicsPipelines)vk_device_table(device)->Functions[VKD_vkCreateGraphicsPipelines])(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateImage(VkDevice device, const VkImageCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImage* pImage)
{
    return ((PFN_vkCreateImage)vk_device_table(device)->Functions[VKD_vkCreateImage])(device, pCreateInfo, pAllocator, pImage);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateImageView(VkDevice device, const VkImageViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImageView* pView)
{
    return ((PFN_vkCreateImageView)vk_device_table(device)->Functions[VKD_vkCreateImageView])(device, pCreateInfo, pAllocator, pView);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateIndirectCommandsLayoutEXT(VkDevice device, const VkIndirectCommandsLayoutCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkIndirectCommandsLayoutEXT* pIndirectCommandsLayout)
{
    return ((PFN_vkCreateIndirectCommandsLayoutEXT)vk_device_table(device)->Functions[VKD_vkCreateIndirectCommandsLayoutEXT])(device, pCreateInfo, pAllocator, pIndirectCommandsLayout);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateIndirectCommandsLayoutNV(VkDevice device, const VkIndirectCommandsLayoutCreateInfoNV* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkIndirectCommandsLayoutNV* pIndirectCommandsLayout)
{
    return ((PFN_vkCreateIndirectCommandsLayoutNV)vk_device_table(device)->Functions[VKD_vkCreateIndirectCommandsLayoutNV])(device, pCreateInfo, pAllocator, pIndirectCommandsLayout);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateIndirectExecutionSetEXT(VkDevice device, const VkIndirectExecutionSetCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkIndirectExecutionSetEXT* pIndirectExecutionSet)
{
    return ((PFN_vkCreateIndirectExecutionSetEXT)vk_device_table(device)->Functions[VKD_vkCreateIndirectExecutionSetEXT])(device, pCreateInfo, pAllocator, pIndirectExecutionSet);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateMicromapEXT(VkDevice device, const VkMicromapCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkMicromapEXT* pMicromap)
{
    return ((PFN_vkCreateMicromapEXT)vk_device_table(device)->Functions[VKD_vkCreateMicromapEXT])(device, pCreateInfo, pAllocator, pMicromap);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateOpticalFlowSessionNV(VkDevice device, const VkOpticalFlowSessionCreateInfoNV* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkOpticalFlowSessionNV* pSession)
{
    return ((PFN_vkCreateOpticalFlowSessionNV)vk_device_table(device)->Functions[VKD_vkCreateOpticalFlowSessionNV])(device, pCreateInfo, pAllocator, pSession);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreatePipelineBinariesKHR(VkDevice device, const VkPipelineBinaryCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineBinaryHandlesInfoKHR* pBinaries)
{
    return ((PFN_vkCreatePipelineBinariesKHR)vk_device_table(device)->Functions[VKD_vkCreatePipelineBinariesKHR])(device, pCreateInfo, pAllocator, pBinaries);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreatePipelineCache(VkDevice device, const VkPipelineCacheCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineCache* pPipelineCache)
{
    return ((PFN_vkCreatePipelineCache)vk_device_table(device)->Functions[VKD_vkCreatePipelineCache])(device, pCreateInfo, pAllocator, pPipelineCache);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreatePipelineLayout(VkDevice device, const VkPipelineLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineLayout* pPipelineLayout)
{
    return ((PFN_vkCreatePipelineLayout)vk_device_table(device)->Functions[VKD_vkCreatePipelineLayout])(device, pCreateInfo, pAllocator, pPipelineLayout);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreatePrivateDataSlot(VkDevice device, const VkPrivateDataSlotCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPrivateDataSlot* pPrivateDataSlot)
{
    return ((PFN_vkCreatePrivateDataSlot)vk_device_table(device)->Functions[VKD_vkCreatePrivateDataSlot])(device, pCreateInfo, pAllocator, pPrivateDataSlot);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreatePrivateDataSlotEXT(VkDevice device, const VkPrivateDataSlotCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPrivateDataSlot* pPrivateDataSlot)
{
    return ((PFN_vkCreatePrivateDataSlotEXT)vk_device_table(device)->Functions[VKD_vkCreatePrivateDataSlotEXT])(device, pCreateInfo, pAllocator, pPrivateDataSlot);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateQueryPool(VkDevice device, const VkQueryPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkQueryPool* pQueryPool)
{
    return ((PFN_vkCreateQueryPool)vk_device_table(device)->Functions[VKD_vkCreateQueryPool])(device, pCreateInfo, pAllocator, pQueryPool);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateRayTracingPipelinesKHR(VkDevice device, VkDeferredOperationKHR deferredOperation, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkRayTracingPipelineCreateInfoKHR* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
    return ((PFN_vkCreateRayTracingPipelinesKHR)vk_device_table(device)->Functions[VKD_vkCreateRayTracingPipelinesKHR])(device, deferredOperation, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateRayTracingPipelinesNV(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkRayTracingPipelineCreateInfoNV* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
    return ((PFN_vkCreateRayTracingPipelinesNV)vk_device_table(device)->Functions[VKD_vkCreateRayTracingPipelinesNV])(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateRenderPass(VkDevice device, const VkRenderPassCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass)
{
    return ((PFN_vkCreateRenderPass)vk_device_table(device)->Functions[VKD_vkCreateRenderPass])(device, pCreateInfo, pAllocator, pRenderPass);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateRenderPass2(VkDevice device, const VkRenderPassCreateInfo2* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass)
{
    return ((PFN_vkCreateRenderPass2)vk_device_table(device)->Functions[VKD_vkCreateRenderPass2])(device, pCreateInfo, pAllocator, pRenderPass);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateRenderPass2KHR(VkDevice device, const VkRenderPassCreateInfo2* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass)
{
    return ((PFN_vkCreateRenderPass2KHR)vk_device_table(device)->Functions[VKD_vkCreateRenderPass2KHR])(device, pCreateInfo, pAllocator, pRenderPass);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateSampler(VkDevice device, const VkSamplerCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSampler* pSampler)
{
    return ((PFN_vkCreateSampler)vk_device_table(device)->Functions[VKD_vkCreateSampler])(device, pCreateInfo, pAllocator, pSampler);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateSamplerYcbcrConversion(VkDevice device, const VkSamplerYcbcrConversionCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSamplerYcbcrConversion* pYcbcrConversion)
{
    return ((PFN_vkCreateSamplerYcbcrConversion)vk_device_table(device)->Functions[VKD_vkCreateSamplerYcbcrConversion])(device, pCreateInfo, pAllocator, pYcbcrConversion);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateSamplerYcbcrConversionKHR(VkDevice device, const VkSamplerYcbcrConversionCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSamplerYcbcrConversion* pYcbcrConversion)
{
    return ((PFN_vkCreateSamplerYcbcrConversionKHR)vk_device_table(device)->Functions[VKD_vkCreateSamplerYcbcrConversionKHR])(device, pCreateInfo, pAllocator, pYcbcrConversion);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateSemaphore(VkDevice device, const VkSemaphoreCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSemaphore* pSemaphore)
{
    return ((PFN_vkCreateSemaphore)vk_device_table(device)->Functions[VKD_vkCreateSemaphore])(device, pCreateInfo, pAllocator, pSemaphore);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateShaderInstrumentationARM(VkDevice device, const VkShaderInstrumentationCreateInfoARM* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkShaderInstrumentationARM* pInstrumentation)
{
    return ((PFN_vkCreateShaderInstrumentationARM)vk_device_table(device)->Functions[VKD_vkCreateShaderInstrumentationARM])(device, pCreateInfo, pAllocator, pInstrumentation);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateShaderModule(VkDevice device, const VkShaderModuleCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkShaderModule* pShaderModule)
{
    return ((PFN_vkCreateShaderModule)vk_device_table(device)->Functions[VKD_vkCreateShaderModule])(device, pCreateInfo, pAllocator, pShaderModule);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateShadersEXT(VkDevice device, uint32_t createInfoCount, const VkShaderCreateInfoEXT* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkShaderEXT* pShaders)
{
    return ((PFN_vkCreateShadersEXT)vk_device_table(device)->Functions[VKD_vkCreateShadersEXT])(device, createInfoCount, pCreateInfos, pAllocator, pShaders);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateSharedSwapchainsKHR(VkDevice device, uint32_t swapchainCount, const VkSwapchainCreateInfoKHR* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkSwapchainKHR* pSwapchains)
{
    return ((PFN_vkCreateSharedSwapchainsKHR)vk_device_table(device)->Functions[VKD_vkCreateSharedSwapchainsKHR])(device, swapchainCount, pCreateInfos, pAllocator, pSwapchains);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSwapchainKHR* pSwapchain)
{
    return ((PFN_vkCreateSwapchainKHR)vk_device_table(device)->Functions[VKD_vkCreateSwapchainKHR])(device, pCreateInfo, pAllocator, pSwapchain);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateTensorARM(VkDevice device, const VkTensorCreateInfoARM* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkTensorARM* pTensor)
{
    return ((PFN_vkCreateTensorARM)vk_device_table(device)->Functions[VKD_vkCreateTensorARM])(device, pCreateInfo, pAllocator, pTensor);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateTensorViewARM(VkDevice device, const VkTensorViewCreateInfoARM* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkTensorViewARM* pView)
{
    return ((PFN_vkCreateTensorViewARM)vk_device_table(device)->Functions[VKD_vkCreateTensorViewARM])(device, pCreateInfo, pAllocator, pView);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateValidationCacheEXT(VkDevice device, const VkValidationCacheCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkValidationCacheEXT* pValidationCache)
{
    return ((PFN_vkCreateValidationCacheEXT)vk_device_table(device)->Functions[VKD_vkCreateValidationCacheEXT])(device, pCreateInfo, pAllocator, pValidationCache);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateVideoSessionKHR(VkDevice device, const VkVideoSessionCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkVideoSessionKHR* pVideoSession)
{
    return ((PFN_vkCreateVideoSessionKHR)vk_device_table(device)->Functions[VKD_vkCreateVideoSessionKHR])(device, pCreateInfo, pAllocator, pVideoSession);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkCreateVideoSessionParametersKHR(VkDevice device, const VkVideoSessionParametersCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkVideoSessionParametersKHR* pVideoSessionParameters)
{
    return ((PFN_vkCreateVideoSessionParametersKHR)vk_device_table(device)->Functions[VKD_vkCreateVideoSessionParametersKHR])(device, pCreateInfo, pAllocator, pVideoSessionParameters);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkDebugMarkerSetObjectNameEXT(VkDevice device, const VkDebugMarkerObjectNameInfoEXT* pNameInfo)
{
    return ((PFN_vkDebugMarkerSetObjectNameEXT)vk_device_table(device)->Functions[VKD_vkDebugMarkerSetObjectNameEXT])(device, pNameInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkDebugMarkerSetObjectTagEXT(VkDevice device, const VkDebugMarkerObjectTagInfoEXT* pTagInfo)
{
    return ((PFN_vkDebugMarkerSetObjectTagEXT)vk_device_table(device)->Functions[VKD_vkDebugMarkerSetObjectTagEXT])(device, pTagInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkDeferredOperationJoinKHR(VkDevice device, VkDeferredOperationKHR operation)
{
    return ((PFN_vkDeferredOperationJoinKHR)vk_device_table(device)->Functions[VKD_vkDeferredOperationJoinKHR])(device, operation);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyAccelerationStructureKHR(VkDevice device, VkAccelerationStructureKHR accelerationStructure, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyAccelerationStructureKHR)vk_device_table(device)->Functions[VKD_vkDestroyAccelerationStructureKHR])(device, accelerationStructure, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyAccelerationStructureNV(VkDevice device, VkAccelerationStructureNV accelerationStructure, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyAccelerationStructureNV)vk_device_table(device)->Functions[VKD_vkDestroyAccelerationStructureNV])(device, accelerationStructure, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyBuffer(VkDevice device, VkBuffer buffer, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyBuffer)vk_device_table(device)->Functions[VKD_vkDestroyBuffer])(device, buffer, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyBufferView(VkDevice device, VkBufferView bufferView, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyBufferView)vk_device_table(device)->Functions[VKD_vkDestroyBufferView])(device, bufferView, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyCommandPool(VkDevice device, VkCommandPool commandPool, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyCommandPool)vk_device_table(device)->Functions[VKD_vkDestroyCommandPool])(device, commandPool, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyCuFunctionNVX(VkDevice device, VkCuFunctionNVX function, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyCuFunctionNVX)vk_device_table(device)->Functions[VKD_vkDestroyCuFunctionNVX])(device, function, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyCuModuleNVX(VkDevice device, VkCuModuleNVX module, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyCuModuleNVX)vk_device_table(device)->Functions[VKD_vkDestroyCuModuleNVX])(device, module, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyDataGraphPipelineSessionARM(VkDevice device, VkDataGraphPipelineSessionARM session, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyDataGraphPipelineSessionARM)vk_device_table(device)->Functions[VKD_vkDestroyDataGraphPipelineSessionARM])(device, session, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyDeferredOperationKHR(VkDevice device, VkDeferredOperationKHR operation, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyDeferredOperationKHR)vk_device_table(device)->Functions[VKD_vkDestroyDeferredOperationKHR])(device, operation, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyDescriptorPool(VkDevice device, VkDescriptorPool descriptorPool, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyDescriptorPool)vk_device_table(device)->Functions[VKD_vkDestroyDescriptorPool])(device, descriptorPool, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyDescriptorSetLayout(VkDevice device, VkDescriptorSetLayout descriptorSetLayout, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyDescriptorSetLayout)vk_device_table(device)->Functions[VKD_vkDestroyDescriptorSetLayout])(device, descriptorSetLayout, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyDescriptorUpdateTemplate(VkDevice device, VkDescriptorUpdateTemplate descriptorUpdateTemplate, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyDescriptorUpdateTemplate)vk_device_table(device)->Functions[VKD_vkDestroyDescriptorUpdateTemplate])(device, descriptorUpdateTemplate, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyDescriptorUpdateTemplateKHR(VkDevice device, VkDescriptorUpdateTemplate descriptorUpdateTemplate, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyDescriptorUpdateTemplateKHR)vk_device_table(device)->Functions[VKD_vkDestroyDescriptorUpdateTemplateKHR])(device, descriptorUpdateTemplate, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyEvent(VkDevice device, VkEvent event, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyEvent)vk_device_table(device)->Functions[VKD_vkDestroyEvent])(device, event, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyExternalComputeQueueNV(VkDevice device, VkExternalComputeQueueNV externalQueue, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyExternalComputeQueueNV)vk_device_table(device)->Functions[VKD_vkDestroyExternalComputeQueueNV])(device, externalQueue, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyFence(VkDevice device, VkFence fence, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyFence)vk_device_table(device)->Functions[VKD_vkDestroyFence])(device, fence, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyFramebuffer(VkDevice device, VkFramebuffer framebuffer, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyFramebuffer)vk_device_table(device)->Functions[VKD_vkDestroyFramebuffer])(device, framebuffer, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyGpaSessionAMD(VkDevice device, VkGpaSessionAMD gpaSession, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyGpaSessionAMD)vk_device_table(device)->Functions[VKD_vkDestroyGpaSessionAMD])(device, gpaSession, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyImage(VkDevice device, VkImage image, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyImage)vk_device_table(device)->Functions[VKD_vkDestroyImage])(device, image, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyImageView(VkDevice device, VkImageView imageView, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyImageView)vk_device_table(device)->Functions[VKD_vkDestroyImageView])(device, imageView, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyIndirectCommandsLayoutEXT(VkDevice device, VkIndirectCommandsLayoutEXT indirectCommandsLayout, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyIndirectCommandsLayoutEXT)vk_device_table(device)->Functions[VKD_vkDestroyIndirectCommandsLayoutEXT])(device, indirectCommandsLayout, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyIndirectCommandsLayoutNV(VkDevice device, VkIndirectCommandsLayoutNV indirectCommandsLayout, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyIndirectCommandsLayoutNV)vk_device_table(device)->Functions[VKD_vkDestroyIndirectCommandsLayoutNV])(device, indirectCommandsLayout, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyIndirectExecutionSetEXT(VkDevice device, VkIndirectExecutionSetEXT indirectExecutionSet, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyIndirectExecutionSetEXT)vk_device_table(device)->Functions[VKD_vkDestroyIndirectExecutionSetEXT])(device, indirectExecutionSet, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyMicromapEXT(VkDevice device, VkMicromapEXT micromap, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyMicromapEXT)vk_device_table(device)->Functions[VKD_vkDestroyMicromapEXT])(device, micromap, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyOpticalFlowSessionNV(VkDevice device, VkOpticalFlowSessionNV session, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyOpticalFlowSessionNV)vk_device_table(device)->Functions[VKD_vkDestroyOpticalFlowSessionNV])(device, session, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyPipeline(VkDevice device, VkPipeline pipeline, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyPipeline)vk_device_table(device)->Functions[VKD_vkDestroyPipeline])(device, pipeline, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyPipelineBinaryKHR(VkDevice device, VkPipelineBinaryKHR pipelineBinary, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyPipelineBinaryKHR)vk_device_table(device)->Functions[VKD_vkDestroyPipelineBinaryKHR])(device, pipelineBinary, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyPipelineCache(VkDevice device, VkPipelineCache pipelineCache, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyPipelineCache)vk_device_table(device)->Functions[VKD_vkDestroyPipelineCache])(device, pipelineCache, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyPipelineLayout(VkDevice device, VkPipelineLayout pipelineLayout, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyPipelineLayout)vk_device_table(device)->Functions[VKD_vkDestroyPipelineLayout])(device, pipelineLayout, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyPrivateDataSlot(VkDevice device, VkPrivateDataSlot privateDataSlot, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyPrivateDataSlot)vk_device_table(device)->Functions[VKD_vkDestroyPrivateDataSlot])(device, privateDataSlot, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyPrivateDataSlotEXT(VkDevice device, VkPrivateDataSlot privateDataSlot, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyPrivateDataSlotEXT)vk_device_table(device)->Functions[VKD_vkDestroyPrivateDataSlotEXT])(device, privateDataSlot, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyQueryPool(VkDevice device, VkQueryPool queryPool, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyQueryPool)vk_device_table(device)->Functions[VKD_vkDestroyQueryPool])(device, queryPool, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyRenderPass(VkDevice device, VkRenderPass renderPass, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyRenderPass)vk_device_table(device)->Functions[VKD_vkDestroyRenderPass])(device, renderPass, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroySampler(VkDevice device, VkSampler sampler, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroySampler)vk_device_table(device)->Functions[VKD_vkDestroySampler])(device, sampler, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroySamplerYcbcrConversion(VkDevice device, VkSamplerYcbcrConversion ycbcrConversion, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroySamplerYcbcrConversion)vk_device_table(device)->Functions[VKD_vkDestroySamplerYcbcrConversion])(device, ycbcrConversion, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroySamplerYcbcrConversionKHR(VkDevice device, VkSamplerYcbcrConversion ycbcrConversion, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroySamplerYcbcrConversionKHR)vk_device_table(device)->Functions[VKD_vkDestroySamplerYcbcrConversionKHR])(device, ycbcrConversion, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroySemaphore(VkDevice device, VkSemaphore semaphore, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroySemaphore)vk_device_table(device)->Functions[VKD_vkDestroySemaphore])(device, semaphore, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyShaderEXT(VkDevice device, VkShaderEXT shader, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyShaderEXT)vk_device_table(device)->Functions[VKD_vkDestroyShaderEXT])(device, shader, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyShaderInstrumentationARM(VkDevice device, VkShaderInstrumentationARM instrumentation, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyShaderInstrumentationARM)vk_device_table(device)->Functions[VKD_vkDestroyShaderInstrumentationARM])(device, instrumentation, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyShaderModule(VkDevice device, VkShaderModule shaderModule, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyShaderModule)vk_device_table(device)->Functions[VKD_vkDestroyShaderModule])(device, shaderModule, pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroySwapchainKHR(VkDevice device, VkSwapchainKHR swapchain, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroySwapchainKHR)vk_device_table(device)->Functions[VKD_vkDestroySwapchainKHR])(device, swapchain, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyTensorARM(VkDevice device, VkTensorARM tensor, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyTensorARM)vk_device_table(device)->Functions[VKD_vkDestroyTensorARM])(device, tensor, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyTensorViewARM(VkDevice device, VkTensorViewARM tensorView, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyTensorViewARM)vk_device_table(device)->Functions[VKD_vkDestroyTensorViewARM])(device, tensorView, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyValidationCacheEXT(VkDevice device, VkValidationCacheEXT validationCache, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyValidationCacheEXT)vk_device_table(device)->Functions[VKD_vkDestroyValidationCacheEXT])(device, validationCache, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyVideoSessionKHR(VkDevice device, VkVideoSessionKHR videoSession, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyVideoSessionKHR)vk_device_table(device)->Functions[VKD_vkDestroyVideoSessionKHR])(device, videoSession, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkDestroyVideoSessionParametersKHR(VkDevice device, VkVideoSessionParametersKHR videoSessionParameters, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkDestroyVideoSessionParametersKHR)vk_device_table(device)->Functions[VKD_vkDestroyVideoSessionParametersKHR])(device, videoSessionParameters, pAllocator);
}

VKAPI_ATTR VkResult VKAPI_CALL vkDeviceWaitIdle(VkDevice device)
{
    return ((PFN_vkDeviceWaitIdle)vk_device_table(device)->Functions[VKD_vkDeviceWaitIdle])(device);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkDisplayPowerControlEXT(VkDevice device, VkDisplayKHR display, const VkDisplayPowerInfoEXT* pDisplayPowerInfo)
{
    return ((PFN_vkDisplayPowerControlEXT)vk_device_table(device)->Functions[VKD_vkDisplayPowerControlEXT])(device, display, pDisplayPowerInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkEndCommandBuffer(VkCommandBuffer commandBuffer)
{
    return ((PFN_vkEndCommandBuffer)vk_device_table(commandBuffer)->Functions[VKD_vkEndCommandBuffer])(commandBuffer);
}

VKAPI_ATTR VkResult VKAPI_CALL vkFlushMappedMemoryRanges(VkDevice device, uint32_t memoryRangeCount, const VkMappedMemoryRange* pMemoryRanges)
{
    return ((PFN_vkFlushMappedMemoryRanges)vk_device_table(device)->Functions[VKD_vkFlushMappedMemoryRanges])(device, memoryRangeCount, pMemoryRanges);
}

VKAPI_ATTR void VKAPI_CALL vkFreeCommandBuffers(VkDevice device, VkCommandPool commandPool, uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers)
{
    ((PFN_vkFreeCommandBuffers)vk_device_table(device)->Functions[VKD_vkFreeCommandBuffers])(device, commandPool, commandBufferCount, pCommandBuffers);
}

VKAPI_ATTR VkResult VKAPI_CALL vkFreeDescriptorSets(VkDevice device, VkDescriptorPool descriptorPool, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets)
{
    return ((PFN_vkFreeDescriptorSets)vk_device_table(device)->Functions[VKD_vkFreeDescriptorSets])(device, descriptorPool, descriptorSetCount, pDescriptorSets);
}

VKAPI_ATTR void VKAPI_CALL vkFreeMemory(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks* pAllocator)
{
    ((PFN_vkFreeMemory)vk_device_table(device)->Functions[VKD_vkFreeMemory])(device, memory, pAllocator);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetAccelerationStructureBuildSizesKHR(VkDevice device, VkAccelerationStructureBuildTypeKHR buildType, const VkAccelerationStructureBuildGeometryInfoKHR* pBuildInfo, const uint32_t* pMaxPrimitiveCounts, VkAccelerationStructureBuildSizesInfoKHR* pSizeInfo)
{
    ((PFN_vkGetAccelerationStructureBuildSizesKHR)vk_device_table(device)->Functions[VKD_vkGetAccelerationStructureBuildSizesKHR])(device, buildType, pBuildInfo, pMaxPrimitiveCounts, pSizeInfo);
}

static VKAPI_ATTR VkDeviceAddress VKAPI_CALL trampoline_vkGetAccelerationStructureDeviceAddressKHR(VkDevice device, const VkAccelerationStructureDeviceAddressInfoKHR* pInfo)
{
    return ((PFN_vkGetAccelerationStructureDeviceAddressKHR)vk_device_table(device)->Functions[VKD_vkGetAccelerationStructureDeviceAddressKHR])(device, pInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetAccelerationStructureHandleNV(VkDevice device, VkAccelerationStructureNV accelerationStructure, size_t dataSize, void* pData)
{
    return ((PFN_vkGetAccelerationStructureHandleNV)vk_device_table(device)->Functions[VKD_vkGetAccelerationStructureHandleNV])(device, accelerationStructure, dataSize, pData);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetAccelerationStructureMemoryRequirementsNV(VkDevice device, const VkAccelerationStructureMemoryRequirementsInfoNV* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetAccelerationStructureMemoryRequirementsNV)vk_device_table(device)->Functions[VKD_vkGetAccelerationStructureMemoryRequirementsNV])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT(VkDevice device, const VkAccelerationStructureCaptureDescriptorDataInfoEXT* pInfo, void* pData)
{
    return ((PFN_vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT)vk_device_table(device)->Functions[VKD_vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT])(device, pInfo, pData);
}

VKAPI_ATTR VkDeviceAddress VKAPI_CALL vkGetBufferDeviceAddress(VkDevice device, const VkBufferDeviceAddressInfo* pInfo)
{
    return ((PFN_vkGetBufferDeviceAddress)vk_device_table(device)->Functions[VKD_vkGetBufferDeviceAddress])(device, pInfo);
}

static VKAPI_ATTR VkDeviceAddress VKAPI_CALL trampoline_vkGetBufferDeviceAddressEXT(VkDevice device, const VkBufferDeviceAddressInfo* pInfo)
{
    return ((PFN_vkGetBufferDeviceAddressEXT)vk_device_table(device)->Functions[VKD_vkGetBufferDeviceAddressEXT])(device, pInfo);
}

static VKAPI_ATTR VkDeviceAddress VKAPI_CALL trampoline_vkGetBufferDeviceAddressKHR(VkDevice device, const VkBufferDeviceAddressInfo* pInfo)
{
    return ((PFN_vkGetBufferDeviceAddressKHR)vk_device_table(device)->Functions[VKD_vkGetBufferDeviceAddressKHR])(device, pInfo);
}

VKAPI_ATTR void VKAPI_CALL vkGetBufferMemoryRequirements(VkDevice device, VkBuffer buffer, VkMemoryRequirements* pMemoryRequirements)
{
    ((PFN_vkGetBufferMemoryRequirements)vk_device_table(device)->Functions[VKD_vkGetBufferMemoryRequirements])(device, buffer, pMemoryRequirements);
}

VKAPI_ATTR void VKAPI_CALL vkGetBufferMemoryRequirements2(VkDevice device, const VkBufferMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetBufferMemoryRequirements2)vk_device_table(device)->Functions[VKD_vkGetBufferMemoryRequirements2])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetBufferMemoryRequirements2KHR(VkDevice device, const VkBufferMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetBufferMemoryRequirements2KHR)vk_device_table(device)->Functions[VKD_vkGetBufferMemoryRequirements2KHR])(device, pInfo, pMemoryRequirements);
}

VKAPI_ATTR uint64_t VKAPI_CALL vkGetBufferOpaqueCaptureAddress(VkDevice device, const VkBufferDeviceAddressInfo* pInfo)
{
    return ((PFN_vkGetBufferOpaqueCaptureAddress)vk_device_table(device)->Functions[VKD_vkGetBufferOpaqueCaptureAddress])(device, pInfo);
}

static VKAPI_ATTR uint64_t VKAPI_CALL trampoline_vkGetBufferOpaqueCaptureAddressKHR(VkDevice device, const VkBufferDeviceAddressInfo* pInfo)
{
    return ((PFN_vkGetBufferOpaqueCaptureAddressKHR)vk_device_table(device)->Functions[VKD_vkGetBufferOpaqueCaptureAddressKHR])(device, pInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetBufferOpaqueCaptureDescriptorDataEXT(VkDevice device, const VkBufferCaptureDescriptorDataInfoEXT* pInfo, void* pData)
{
    return ((PFN_vkGetBufferOpaqueCaptureDescriptorDataEXT)vk_device_table(device)->Functions[VKD_vkGetBufferOpaqueCaptureDescriptorDataEXT])(device, pInfo, pData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetCalibratedTimestampsEXT(VkDevice device, uint32_t timestampCount, const VkCalibratedTimestampInfoKHR* pTimestampInfos, uint64_t* pTimestamps, uint64_t* pMaxDeviation)
{
    return ((PFN_vkGetCalibratedTimestampsEXT)vk_device_table(device)->Functions[VKD_vkGetCalibratedTimestampsEXT])(device, timestampCount, pTimestampInfos, pTimestamps, pMaxDeviation);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetCalibratedTimestampsKHR(VkDevice device, uint32_t timestampCount, const VkCalibratedTimestampInfoKHR* pTimestampInfos, uint64_t* pTimestamps, uint64_t* pMaxDeviation)
{
    return ((PFN_vkGetCalibratedTimestampsKHR)vk_device_table(device)->Functions[VKD_vkGetCalibratedTimestampsKHR])(device, timestampCount, pTimestampInfos, pTimestamps, pMaxDeviation);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetClusterAccelerationStructureBuildSizesNV(VkDevice device, const VkClusterAccelerationStructureInputInfoNV* pInfo, VkAccelerationStructureBuildSizesInfoKHR* pSizeInfo)
{
    ((PFN_vkGetClusterAccelerationStructureBuildSizesNV)vk_device_table(device)->Functions[VKD_vkGetClusterAccelerationStructureBuildSizesNV])(device, pInfo, pSizeInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDataGraphPipelineAvailablePropertiesARM(VkDevice device, const VkDataGraphPipelineInfoARM* pPipelineInfo, uint32_t* pPropertiesCount, VkDataGraphPipelinePropertyARM* pProperties)
{
    return ((PFN_vkGetDataGraphPipelineAvailablePropertiesARM)vk_device_table(device)->Functions[VKD_vkGetDataGraphPipelineAvailablePropertiesARM])(device, pPipelineInfo, pPropertiesCount, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDataGraphPipelinePropertiesARM(VkDevice device, const VkDataGraphPipelineInfoARM* pPipelineInfo, uint32_t propertiesCount, VkDataGraphPipelinePropertyQueryResultARM* pProperties)
{
    return ((PFN_vkGetDataGraphPipelinePropertiesARM)vk_device_table(device)->Functions[VKD_vkGetDataGraphPipelinePropertiesARM])(device, pPipelineInfo, propertiesCount, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDataGraphPipelineSessionBindPointRequirementsARM(VkDevice device, const VkDataGraphPipelineSessionBindPointRequirementsInfoARM* pInfo, uint32_t* pBindPointRequirementCount, VkDataGraphPipelineSessionBindPointRequirementARM* pBindPointRequirements)
{
    return ((PFN_vkGetDataGraphPipelineSessionBindPointRequirementsARM)vk_device_table(device)->Functions[VKD_vkGetDataGraphPipelineSessionBindPointRequirementsARM])(device, pInfo, pBindPointRequirementCount, pBindPointRequirements);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDataGraphPipelineSessionMemoryRequirementsARM(VkDevice device, const VkDataGraphPipelineSessionMemoryRequirementsInfoARM* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetDataGraphPipelineSessionMemoryRequirementsARM)vk_device_table(device)->Functions[VKD_vkGetDataGraphPipelineSessionMemoryRequirementsARM])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR uint32_t VKAPI_CALL trampoline_vkGetDeferredOperationMaxConcurrencyKHR(VkDevice device, VkDeferredOperationKHR operation)
{
    return ((PFN_vkGetDeferredOperationMaxConcurrencyKHR)vk_device_table(device)->Functions[VKD_vkGetDeferredOperationMaxConcurrencyKHR])(device, operation);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDeferredOperationResultKHR(VkDevice device, VkDeferredOperationKHR operation)
{
    return ((PFN_vkGetDeferredOperationResultKHR)vk_device_table(device)->Functions[VKD_vkGetDeferredOperationResultKHR])(device, operation);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDescriptorEXT(VkDevice device, const VkDescriptorGetInfoEXT* pDescriptorInfo, size_t dataSize, void* pDescriptor)
{
    ((PFN_vkGetDescriptorEXT)vk_device_table(device)->Functions[VKD_vkGetDescriptorEXT])(device, pDescriptorInfo, dataSize, pDescriptor);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDescriptorSetHostMappingVALVE(VkDevice device, VkDescriptorSet descriptorSet, void** ppData)
{
    ((PFN_vkGetDescriptorSetHostMappingVALVE)vk_device_table(device)->Functions[VKD_vkGetDescriptorSetHostMappingVALVE])(device, descriptorSet, ppData);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDescriptorSetLayoutBindingOffsetEXT(VkDevice device, VkDescriptorSetLayout layout, uint32_t binding, VkDeviceSize* pOffset)
{
    ((PFN_vkGetDescriptorSetLayoutBindingOffsetEXT)vk_device_table(device)->Functions[VKD_vkGetDescriptorSetLayoutBindingOffsetEXT])(device, layout, binding, pOffset);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDescriptorSetLayoutHostMappingInfoVALVE(VkDevice device, const VkDescriptorSetBindingReferenceVALVE* pBindingReference, VkDescriptorSetLayoutHostMappingInfoVALVE* pHostMapping)
{
    ((PFN_vkGetDescriptorSetLayoutHostMappingInfoVALVE)vk_device_table(device)->Functions[VKD_vkGetDescriptorSetLayoutHostMappingInfoVALVE])(device, pBindingReference, pHostMapping);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDescriptorSetLayoutSizeEXT(VkDevice device, VkDescriptorSetLayout layout, VkDeviceSize* pLayoutSizeInBytes)
{
    ((PFN_vkGetDescriptorSetLayoutSizeEXT)vk_device_table(device)->Functions[VKD_vkGetDescriptorSetLayoutSizeEXT])(device, layout, pLayoutSizeInBytes);
}

VKAPI_ATTR void VKAPI_CALL vkGetDescriptorSetLayoutSupport(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, VkDescriptorSetLayoutSupport* pSupport)
{
    ((PFN_vkGetDescriptorSetLayoutSupport)vk_device_table(device)->Functions[VKD_vkGetDescriptorSetLayoutSupport])(device, pCreateInfo, pSupport);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDescriptorSetLayoutSupportKHR(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, VkDescriptorSetLayoutSupport* pSupport)
{
    ((PFN_vkGetDescriptorSetLayoutSupportKHR)vk_device_table(device)->Functions[VKD_vkGetDescriptorSetLayoutSupportKHR])(device, pCreateInfo, pSupport);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDeviceAccelerationStructureCompatibilityKHR(VkDevice device, const VkAccelerationStructureVersionInfoKHR* pVersionInfo, VkAccelerationStructureCompatibilityKHR* pCompatibility)
{
    ((PFN_vkGetDeviceAccelerationStructureCompatibilityKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceAccelerationStructureCompatibilityKHR])(device, pVersionInfo, pCompatibility);
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceBufferMemoryRequirements(VkDevice device, const VkDeviceBufferMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetDeviceBufferMemoryRequirements)vk_device_table(device)->Functions[VKD_vkGetDeviceBufferMemoryRequirements])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDeviceBufferMemoryRequirementsKHR(VkDevice device, const VkDeviceBufferMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetDeviceBufferMemoryRequirementsKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceBufferMemoryRequirementsKHR])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR uint64_t VKAPI_CALL trampoline_vkGetDeviceCombinedImageSamplerIndexNVX(VkDevice device, uint64_t imageViewIndex, uint64_t samplerIndex)
{
    return ((PFN_vkGetDeviceCombinedImageSamplerIndexNVX)vk_device_table(device)->Functions[VKD_vkGetDeviceCombinedImageSamplerIndexNVX])(device, imageViewIndex, samplerIndex);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDeviceFaultDebugInfoKHR(VkDevice device, VkDeviceFaultDebugInfoKHR* pDebugInfo)
{
    return ((PFN_vkGetDeviceFaultDebugInfoKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceFaultDebugInfoKHR])(device, pDebugInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDeviceFaultInfoEXT(VkDevice device, VkDeviceFaultCountsEXT* pFaultCounts, VkDeviceFaultInfoEXT* pFaultInfo)
{
    return ((PFN_vkGetDeviceFaultInfoEXT)vk_device_table(device)->Functions[VKD_vkGetDeviceFaultInfoEXT])(device, pFaultCounts, pFaultInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDeviceFaultReportsKHR(VkDevice device, uint64_t timeout, uint32_t* pFaultCounts, VkDeviceFaultInfoKHR* pFaultInfo)
{
    return ((PFN_vkGetDeviceFaultReportsKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceFaultReportsKHR])(device, timeout, pFaultCounts, pFaultInfo);
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceGroupPeerMemoryFeatures(VkDevice device, uint32_t heapIndex, uint32_t localDeviceIndex, uint32_t remoteDeviceIndex, VkPeerMemoryFeatureFlags* pPeerMemoryFeatures)
{
    ((PFN_vkGetDeviceGroupPeerMemoryFeatures)vk_device_table(device)->Functions[VKD_vkGetDeviceGroupPeerMemoryFeatures])(device, heapIndex, localDeviceIndex, remoteDeviceIndex, pPeerMemoryFeatures);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDeviceGroupPeerMemoryFeaturesKHR(VkDevice device, uint32_t heapIndex, uint32_t localDeviceIndex, uint32_t remoteDeviceIndex, VkPeerMemoryFeatureFlags* pPeerMemoryFeatures)
{
    ((PFN_vkGetDeviceGroupPeerMemoryFeaturesKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceGroupPeerMemoryFeaturesKHR])(device, heapIndex, localDeviceIndex, remoteDeviceIndex, pPeerMemoryFeatures);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetDeviceGroupPresentCapabilitiesKHR(VkDevice device, VkDeviceGroupPresentCapabilitiesKHR* pDeviceGroupPresentCapabilities)
{
    return ((PFN_vkGetDeviceGroupPresentCapabilitiesKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceGroupPresentCapabilitiesKHR])(device, pDeviceGroupPresentCapabilities);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDeviceGroupSurfacePresentModes2EXT(VkDevice device, const VkPhysicalDeviceSurfaceInfo2KHR* pSurfaceInfo, VkDeviceGroupPresentModeFlagsKHR* pModes)
{
    return ((PFN_vkGetDeviceGroupSurfacePresentModes2EXT)vk_device_table(device)->Functions[VKD_vkGetDeviceGroupSurfacePresentModes2EXT])(device, pSurfaceInfo, pModes);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetDeviceGroupSurfacePresentModesKHR(VkDevice device, VkSurfaceKHR surface, VkDeviceGroupPresentModeFlagsKHR* pModes)
{
    return ((PFN_vkGetDeviceGroupSurfacePresentModesKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceGroupSurfacePresentModesKHR])(device, surface, pModes);
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceImageMemoryRequirements(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetDeviceImageMemoryRequirements)vk_device_table(device)->Functions[VKD_vkGetDeviceImageMemoryRequirements])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDeviceImageMemoryRequirementsKHR(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetDeviceImageMemoryRequirementsKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceImageMemoryRequirementsKHR])(device, pInfo, pMemoryRequirements);
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceImageSparseMemoryRequirements(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements)
{
    ((PFN_vkGetDeviceImageSparseMemoryRequirements)vk_device_table(device)->Functions[VKD_vkGetDeviceImageSparseMemoryRequirements])(device, pInfo, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDeviceImageSparseMemoryRequirementsKHR(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements)
{
    ((PFN_vkGetDeviceImageSparseMemoryRequirementsKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceImageSparseMemoryRequirementsKHR])(device, pInfo, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceImageSubresourceLayout(VkDevice device, const VkDeviceImageSubresourceInfo* pInfo, VkSubresourceLayout2* pLayout)
{
    ((PFN_vkGetDeviceImageSubresourceLayout)vk_device_table(device)->Functions[VKD_vkGetDeviceImageSubresourceLayout])(device, pInfo, pLayout);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDeviceImageSubresourceLayoutKHR(VkDevice device, const VkDeviceImageSubresourceInfo* pInfo, VkSubresourceLayout2* pLayout)
{
    ((PFN_vkGetDeviceImageSubresourceLayoutKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceImageSubresourceLayoutKHR])(device, pInfo, pLayout);
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceMemoryCommitment(VkDevice device, VkDeviceMemory memory, VkDeviceSize* pCommittedMemoryInBytes)
{
    ((PFN_vkGetDeviceMemoryCommitment)vk_device_table(device)->Functions[VKD_vkGetDeviceMemoryCommitment])(device, memory, pCommittedMemoryInBytes);
}

VKAPI_ATTR uint64_t VKAPI_CALL vkGetDeviceMemoryOpaqueCaptureAddress(VkDevice device, const VkDeviceMemoryOpaqueCaptureAddressInfo* pInfo)
{
    return ((PFN_vkGetDeviceMemoryOpaqueCaptureAddress)vk_device_table(device)->Functions[VKD_vkGetDeviceMemoryOpaqueCaptureAddress])(device, pInfo);
}

static VKAPI_ATTR uint64_t VKAPI_CALL trampoline_vkGetDeviceMemoryOpaqueCaptureAddressKHR(VkDevice device, const VkDeviceMemoryOpaqueCaptureAddressInfo* pInfo)
{
    return ((PFN_vkGetDeviceMemoryOpaqueCaptureAddressKHR)vk_device_table(device)->Functions[VKD_vkGetDeviceMemoryOpaqueCaptureAddressKHR])(device, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDeviceMicromapCompatibilityEXT(VkDevice device, const VkMicromapVersionInfoEXT* pVersionInfo, VkAccelerationStructureCompatibilityKHR* pCompatibility)
{
    ((PFN_vkGetDeviceMicromapCompatibilityEXT)vk_device_table(device)->Functions[VKD_vkGetDeviceMicromapCompatibilityEXT])(device, pVersionInfo, pCompatibility);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI(VkDevice device, VkRenderPass renderpass, VkExtent2D* pMaxWorkgroupSize)
{
    return ((PFN_vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI)vk_device_table(device)->Functions[VKD_vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI])(device, renderpass, pMaxWorkgroupSize);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetDeviceTensorMemoryRequirementsARM(VkDevice device, const VkDeviceTensorMemoryRequirementsARM* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetDeviceTensorMemoryRequirementsARM)vk_device_table(device)->Functions[VKD_vkGetDeviceTensorMemoryRequirementsARM])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetDynamicRenderingTilePropertiesQCOM(VkDevice device, const VkRenderingInfo* pRenderingInfo, VkTilePropertiesQCOM* pProperties)
{
    return ((PFN_vkGetDynamicRenderingTilePropertiesQCOM)vk_device_table(device)->Functions[VKD_vkGetDynamicRenderingTilePropertiesQCOM])(device, pRenderingInfo, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetEncodedVideoSessionParametersKHR(VkDevice device, const VkVideoEncodeSessionParametersGetInfoKHR* pVideoSessionParametersInfo, VkVideoEncodeSessionParametersFeedbackInfoKHR* pFeedbackInfo, size_t* pDataSize, void* pData)
{
    return ((PFN_vkGetEncodedVideoSessionParametersKHR)vk_device_table(device)->Functions[VKD_vkGetEncodedVideoSessionParametersKHR])(device, pVideoSessionParametersInfo, pFeedbackInfo, pDataSize, pData);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetEventStatus(VkDevice device, VkEvent event)
{
    return ((PFN_vkGetEventStatus)vk_device_table(device)->Functions[VKD_vkGetEventStatus])(device, event);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetExternalComputeQueueDataNV(VkExternalComputeQueueNV externalQueue, VkExternalComputeQueueDataParamsNV* params, void* pData)
{
    ((PFN_vkGetExternalComputeQueueDataNV)vk_device_table(externalQueue)->Functions[VKD_vkGetExternalComputeQueueDataNV])(externalQueue, params, pData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetFenceFdKHR(VkDevice device, const VkFenceGetFdInfoKHR* pGetFdInfo, int* pFd)
{
    return ((PFN_vkGetFenceFdKHR)vk_device_table(device)->Functions[VKD_vkGetFenceFdKHR])(device, pGetFdInfo, pFd);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetFenceStatus(VkDevice device, VkFence fence)
{
    return ((PFN_vkGetFenceStatus)vk_device_table(device)->Functions[VKD_vkGetFenceStatus])(device, fence);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetFenceWin32HandleKHR(VkDevice device, const VkFenceGetWin32HandleInfoKHR* pGetWin32HandleInfo, HANDLE* pHandle)
{
    return ((PFN_vkGetFenceWin32HandleKHR)vk_device_table(device)->Functions[VKD_vkGetFenceWin32HandleKHR])(device, pGetWin32HandleInfo, pHandle);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetFramebufferTilePropertiesQCOM(VkDevice device, VkFramebuffer framebuffer, uint32_t* pPropertiesCount, VkTilePropertiesQCOM* pProperties)
{
    return ((PFN_vkGetFramebufferTilePropertiesQCOM)vk_device_table(device)->Functions[VKD_vkGetFramebufferTilePropertiesQCOM])(device, framebuffer, pPropertiesCount, pProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetGeneratedCommandsMemoryRequirementsEXT(VkDevice device, const VkGeneratedCommandsMemoryRequirementsInfoEXT* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetGeneratedCommandsMemoryRequirementsEXT)vk_device_table(device)->Functions[VKD_vkGetGeneratedCommandsMemoryRequirementsEXT])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetGeneratedCommandsMemoryRequirementsNV(VkDevice device, const VkGeneratedCommandsMemoryRequirementsInfoNV* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetGeneratedCommandsMemoryRequirementsNV)vk_device_table(device)->Functions[VKD_vkGetGeneratedCommandsMemoryRequirementsNV])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetGpaDeviceClockInfoAMD(VkDevice device, VkGpaDeviceGetClockInfoAMD* pInfo)
{
    return ((PFN_vkGetGpaDeviceClockInfoAMD)vk_device_table(device)->Functions[VKD_vkGetGpaDeviceClockInfoAMD])(device, pInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetGpaSessionResultsAMD(VkDevice device, VkGpaSessionAMD gpaSession, uint32_t sampleID, size_t* pSizeInBytes, void* pData)
{
    return ((PFN_vkGetGpaSessionResultsAMD)vk_device_table(device)->Functions[VKD_vkGetGpaSessionResultsAMD])(device, gpaSession, sampleID, pSizeInBytes, pData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetGpaSessionStatusAMD(VkDevice device, VkGpaSessionAMD gpaSession)
{
    return ((PFN_vkGetGpaSessionStatusAMD)vk_device_table(device)->Functions[VKD_vkGetGpaSessionStatusAMD])(device, gpaSession);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetImageDrmFormatModifierPropertiesEXT(VkDevice device, VkImage image, VkImageDrmFormatModifierPropertiesEXT* pProperties)
{
    return ((PFN_vkGetImageDrmFormatModifierPropertiesEXT)vk_device_table(device)->Functions[VKD_vkGetImageDrmFormatModifierPropertiesEXT])(device, image, pProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetImageMemoryRequirements(VkDevice device, VkImage image, VkMemoryRequirements* pMemoryRequirements)
{
    ((PFN_vkGetImageMemoryRequirements)vk_device_table(device)->Functions[VKD_vkGetImageMemoryRequirements])(device, image, pMemoryRequirements);
}

VKAPI_ATTR void VKAPI_CALL vkGetImageMemoryRequirements2(VkDevice device, const VkImageMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetImageMemoryRequirements2)vk_device_table(device)->Functions[VKD_vkGetImageMemoryRequirements2])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetImageMemoryRequirements2KHR(VkDevice device, const VkImageMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetImageMemoryRequirements2KHR)vk_device_table(device)->Functions[VKD_vkGetImageMemoryRequirements2KHR])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetImageOpaqueCaptureDataEXT(VkDevice device, uint32_t imageCount, const VkImage* pImages, VkHostAddressRangeEXT* pDatas)
{
    return ((PFN_vkGetImageOpaqueCaptureDataEXT)vk_device_table(device)->Functions[VKD_vkGetImageOpaqueCaptureDataEXT])(device, imageCount, pImages, pDatas);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetImageOpaqueCaptureDescriptorDataEXT(VkDevice device, const VkImageCaptureDescriptorDataInfoEXT* pInfo, void* pData)
{
    return ((PFN_vkGetImageOpaqueCaptureDescriptorDataEXT)vk_device_table(device)->Functions[VKD_vkGetImageOpaqueCaptureDescriptorDataEXT])(device, pInfo, pData);
}

VKAPI_ATTR void VKAPI_CALL vkGetImageSparseMemoryRequirements(VkDevice device, VkImage image, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements* pSparseMemoryRequirements)
{
    ((PFN_vkGetImageSparseMemoryRequirements)vk_device_table(device)->Functions[VKD_vkGetImageSparseMemoryRequirements])(device, image, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
}

VKAPI_ATTR void VKAPI_CALL vkGetImageSparseMemoryRequirements2(VkDevice device, const VkImageSparseMemoryRequirementsInfo2* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements)
{
    ((PFN_vkGetImageSparseMemoryRequirements2)vk_device_table(device)->Functions[VKD_vkGetImageSparseMemoryRequirements2])(device, pInfo, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetImageSparseMemoryRequirements2KHR(VkDevice device, const VkImageSparseMemoryRequirementsInfo2* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements)
{
    ((PFN_vkGetImageSparseMemoryRequirements2KHR)vk_device_table(device)->Functions[VKD_vkGetImageSparseMemoryRequirements2KHR])(device, pInfo, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
}

VKAPI_ATTR void VKAPI_CALL vkGetImageSubresourceLayout(VkDevice device, VkImage image, const VkImageSubresource* pSubresource, VkSubresourceLayout* pLayout)
{
    ((PFN_vkGetImageSubresourceLayout)vk_device_table(device)->Functions[VKD_vkGetImageSubresourceLayout])(device, image, pSubresource, pLayout);
}

VKAPI_ATTR void VKAPI_CALL vkGetImageSubresourceLayout2(VkDevice device, VkImage image, const VkImageSubresource2* pSubresource, VkSubresourceLayout2* pLayout)
{
    ((PFN_vkGetImageSubresourceLayout2)vk_device_table(device)->Functions[VKD_vkGetImageSubresourceLayout2])(device, image, pSubresource, pLayout);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetImageSubresourceLayout2EXT(VkDevice device, VkImage image, const VkImageSubresource2* pSubresource, VkSubresourceLayout2* pLayout)
{
    ((PFN_vkGetImageSubresourceLayout2EXT)vk_device_table(device)->Functions[VKD_vkGetImageSubresourceLayout2EXT])(device, image, pSubresource, pLayout);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetImageSubresourceLayout2KHR(VkDevice device, VkImage image, const VkImageSubresource2* pSubresource, VkSubresourceLayout2* pLayout)
{
    ((PFN_vkGetImageSubresourceLayout2KHR)vk_device_table(device)->Functions[VKD_vkGetImageSubresourceLayout2KHR])(device, image, pSubresource, pLayout);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetImageViewAddressNVX(VkDevice device, VkImageView imageView, VkImageViewAddressPropertiesNVX* pProperties)
{
    return ((PFN_vkGetImageViewAddressNVX)vk_device_table(device)->Functions[VKD_vkGetImageViewAddressNVX])(device, imageView, pProperties);
}

static VKAPI_ATTR uint64_t VKAPI_CALL trampoline_vkGetImageViewHandle64NVX(VkDevice device, const VkImageViewHandleInfoNVX* pInfo)
{
    return ((PFN_vkGetImageViewHandle64NVX)vk_device_table(device)->Functions[VKD_vkGetImageViewHandle64NVX])(device, pInfo);
}

static VKAPI_ATTR uint32_t VKAPI_CALL trampoline_vkGetImageViewHandleNVX(VkDevice device, const VkImageViewHandleInfoNVX* pInfo)
{
    return ((PFN_vkGetImageViewHandleNVX)vk_device_table(device)->Functions[VKD_vkGetImageViewHandleNVX])(device, pInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetImageViewOpaqueCaptureDescriptorDataEXT(VkDevice device, const VkImageViewCaptureDescriptorDataInfoEXT* pInfo, void* pData)
{
    return ((PFN_vkGetImageViewOpaqueCaptureDescriptorDataEXT)vk_device_table(device)->Functions[VKD_vkGetImageViewOpaqueCaptureDescriptorDataEXT])(device, pInfo, pData);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetLatencyTimingsNV(VkDevice device, VkSwapchainKHR swapchain, VkGetLatencyMarkerInfoNV* pLatencyMarkerInfo)
{
    ((PFN_vkGetLatencyTimingsNV)vk_device_table(device)->Functions[VKD_vkGetLatencyTimingsNV])(device, swapchain, pLatencyMarkerInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetMemoryFdKHR(VkDevice device, const VkMemoryGetFdInfoKHR* pGetFdInfo, int* pFd)
{
    return ((PFN_vkGetMemoryFdKHR)vk_device_table(device)->Functions[VKD_vkGetMemoryFdKHR])(device, pGetFdInfo, pFd);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetMemoryFdPropertiesKHR(VkDevice device, VkExternalMemoryHandleTypeFlagBits handleType, int fd, VkMemoryFdPropertiesKHR* pMemoryFdProperties)
{
    return ((PFN_vkGetMemoryFdPropertiesKHR)vk_device_table(device)->Functions[VKD_vkGetMemoryFdPropertiesKHR])(device, handleType, fd, pMemoryFdProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetMemoryHostPointerPropertiesEXT(VkDevice device, VkExternalMemoryHandleTypeFlagBits handleType, const void* pHostPointer, VkMemoryHostPointerPropertiesEXT* pMemoryHostPointerProperties)
{
    return ((PFN_vkGetMemoryHostPointerPropertiesEXT)vk_device_table(device)->Functions[VKD_vkGetMemoryHostPointerPropertiesEXT])(device, handleType, pHostPointer, pMemoryHostPointerProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetMemoryRemoteAddressNV(VkDevice device, const VkMemoryGetRemoteAddressInfoNV* pMemoryGetRemoteAddressInfo, VkRemoteAddressNV* pAddress)
{
    return ((PFN_vkGetMemoryRemoteAddressNV)vk_device_table(device)->Functions[VKD_vkGetMemoryRemoteAddressNV])(device, pMemoryGetRemoteAddressInfo, pAddress);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetMemoryWin32HandleKHR(VkDevice device, const VkMemoryGetWin32HandleInfoKHR* pGetWin32HandleInfo, HANDLE* pHandle)
{
    return ((PFN_vkGetMemoryWin32HandleKHR)vk_device_table(device)->Functions[VKD_vkGetMemoryWin32HandleKHR])(device, pGetWin32HandleInfo, pHandle);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetMemoryWin32HandleNV(VkDevice device, VkDeviceMemory memory, VkExternalMemoryHandleTypeFlagsNV handleType, HANDLE* pHandle)
{
    return ((PFN_vkGetMemoryWin32HandleNV)vk_device_table(device)->Functions[VKD_vkGetMemoryWin32HandleNV])(device, memory, handleType, pHandle);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetMemoryWin32HandlePropertiesKHR(VkDevice device, VkExternalMemoryHandleTypeFlagBits handleType, HANDLE handle, VkMemoryWin32HandlePropertiesKHR* pMemoryWin32HandleProperties)
{
    return ((PFN_vkGetMemoryWin32HandlePropertiesKHR)vk_device_table(device)->Functions[VKD_vkGetMemoryWin32HandlePropertiesKHR])(device, handleType, handle, pMemoryWin32HandleProperties);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetMicromapBuildSizesEXT(VkDevice device, VkAccelerationStructureBuildTypeKHR buildType, const VkMicromapBuildInfoEXT* pBuildInfo, VkMicromapBuildSizesInfoEXT* pSizeInfo)
{
    ((PFN_vkGetMicromapBuildSizesEXT)vk_device_table(device)->Functions[VKD_vkGetMicromapBuildSizesEXT])(device, buildType, pBuildInfo, pSizeInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPartitionedAccelerationStructuresBuildSizesNV(VkDevice device, const VkPartitionedAccelerationStructureInstancesInputNV* pInfo, VkAccelerationStructureBuildSizesInfoKHR* pSizeInfo)
{
    ((PFN_vkGetPartitionedAccelerationStructuresBuildSizesNV)vk_device_table(device)->Functions[VKD_vkGetPartitionedAccelerationStructuresBuildSizesNV])(device, pInfo, pSizeInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPastPresentationTimingEXT(VkDevice device, const VkPastPresentationTimingInfoEXT* pPastPresentationTimingInfo, VkPastPresentationTimingPropertiesEXT* pPastPresentationTimingProperties)
{
    return ((PFN_vkGetPastPresentationTimingEXT)vk_device_table(device)->Functions[VKD_vkGetPastPresentationTimingEXT])(device, pPastPresentationTimingInfo, pPastPresentationTimingProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPastPresentationTimingGOOGLE(VkDevice device, VkSwapchainKHR swapchain, uint32_t* pPresentationTimingCount, VkPastPresentationTimingGOOGLE* pPresentationTimings)
{
    return ((PFN_vkGetPastPresentationTimingGOOGLE)vk_device_table(device)->Functions[VKD_vkGetPastPresentationTimingGOOGLE])(device, swapchain, pPresentationTimingCount, pPresentationTimings);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPerformanceParameterINTEL(VkDevice device, VkPerformanceParameterTypeINTEL parameter, VkPerformanceValueINTEL* pValue)
{
    return ((PFN_vkGetPerformanceParameterINTEL)vk_device_table(device)->Functions[VKD_vkGetPerformanceParameterINTEL])(device, parameter, pValue);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPipelineBinaryDataKHR(VkDevice device, const VkPipelineBinaryDataInfoKHR* pInfo, VkPipelineBinaryKeyKHR* pPipelineBinaryKey, size_t* pPipelineBinaryDataSize, void* pPipelineBinaryData)
{
    return ((PFN_vkGetPipelineBinaryDataKHR)vk_device_table(device)->Functions[VKD_vkGetPipelineBinaryDataKHR])(device, pInfo, pPipelineBinaryKey, pPipelineBinaryDataSize, pPipelineBinaryData);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPipelineCacheData(VkDevice device, VkPipelineCache pipelineCache, size_t* pDataSize, void* pData)
{
    return ((PFN_vkGetPipelineCacheData)vk_device_table(device)->Functions[VKD_vkGetPipelineCacheData])(device, pipelineCache, pDataSize, pData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPipelineExecutableInternalRepresentationsKHR(VkDevice device, const VkPipelineExecutableInfoKHR* pExecutableInfo, uint32_t* pInternalRepresentationCount, VkPipelineExecutableInternalRepresentationKHR* pInternalRepresentations)
{
    return ((PFN_vkGetPipelineExecutableInternalRepresentationsKHR)vk_device_table(device)->Functions[VKD_vkGetPipelineExecutableInternalRepresentationsKHR])(device, pExecutableInfo, pInternalRepresentationCount, pInternalRepresentations);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPipelineExecutablePropertiesKHR(VkDevice device, const VkPipelineInfoKHR* pPipelineInfo, uint32_t* pExecutableCount, VkPipelineExecutablePropertiesKHR* pProperties)
{
    return ((PFN_vkGetPipelineExecutablePropertiesKHR)vk_device_table(device)->Functions[VKD_vkGetPipelineExecutablePropertiesKHR])(device, pPipelineInfo, pExecutableCount, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPipelineExecutableStatisticsKHR(VkDevice device, const VkPipelineExecutableInfoKHR* pExecutableInfo, uint32_t* pStatisticCount, VkPipelineExecutableStatisticKHR* pStatistics)
{
    return ((PFN_vkGetPipelineExecutableStatisticsKHR)vk_device_table(device)->Functions[VKD_vkGetPipelineExecutableStatisticsKHR])(device, pExecutableInfo, pStatisticCount, pStatistics);
}

static VKAPI_ATTR VkDeviceAddress VKAPI_CALL trampoline_vkGetPipelineIndirectDeviceAddressNV(VkDevice device, const VkPipelineIndirectDeviceAddressInfoNV* pInfo)
{
    return ((PFN_vkGetPipelineIndirectDeviceAddressNV)vk_device_table(device)->Functions[VKD_vkGetPipelineIndirectDeviceAddressNV])(device, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPipelineIndirectMemoryRequirementsNV(VkDevice device, const VkComputePipelineCreateInfo* pCreateInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetPipelineIndirectMemoryRequirementsNV)vk_device_table(device)->Functions[VKD_vkGetPipelineIndirectMemoryRequirementsNV])(device, pCreateInfo, pMemoryRequirements);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPipelineKeyKHR(VkDevice device, const VkPipelineCreateInfoKHR* pPipelineCreateInfo, VkPipelineBinaryKeyKHR* pPipelineKey)
{
    return ((PFN_vkGetPipelineKeyKHR)vk_device_table(device)->Functions[VKD_vkGetPipelineKeyKHR])(device, pPipelineCreateInfo, pPipelineKey);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetPipelinePropertiesEXT(VkDevice device, const VkPipelineInfoKHR* pPipelineInfo, VkBaseOutStructure* pPipelineProperties)
{
    return ((PFN_vkGetPipelinePropertiesEXT)vk_device_table(device)->Functions[VKD_vkGetPipelinePropertiesEXT])(device, pPipelineInfo, pPipelineProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetPrivateData(VkDevice device, VkObjectType objectType, uint64_t objectHandle, VkPrivateDataSlot privateDataSlot, uint64_t* pData)
{
    ((PFN_vkGetPrivateData)vk_device_table(device)->Functions[VKD_vkGetPrivateData])(device, objectType, objectHandle, privateDataSlot, pData);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetPrivateDataEXT(VkDevice device, VkObjectType objectType, uint64_t objectHandle, VkPrivateDataSlot privateDataSlot, uint64_t* pData)
{
    ((PFN_vkGetPrivateDataEXT)vk_device_table(device)->Functions[VKD_vkGetPrivateDataEXT])(device, objectType, objectHandle, privateDataSlot, pData);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetQueryPoolResults(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, size_t dataSize, void* pData, VkDeviceSize stride, VkQueryResultFlags flags)
{
    return ((PFN_vkGetQueryPoolResults)vk_device_table(device)->Functions[VKD_vkGetQueryPoolResults])(device, queryPool, firstQuery, queryCount, dataSize, pData, stride, flags);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetQueueCheckpointData2NV(VkQueue queue, uint32_t* pCheckpointDataCount, VkCheckpointData2NV* pCheckpointData)
{
    ((PFN_vkGetQueueCheckpointData2NV)vk_device_table(queue)->Functions[VKD_vkGetQueueCheckpointData2NV])(queue, pCheckpointDataCount, pCheckpointData);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetQueueCheckpointDataNV(VkQueue queue, uint32_t* pCheckpointDataCount, VkCheckpointDataNV* pCheckpointData)
{
    ((PFN_vkGetQueueCheckpointDataNV)vk_device_table(queue)->Functions[VKD_vkGetQueueCheckpointDataNV])(queue, pCheckpointDataCount, pCheckpointData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR(VkDevice device, VkPipeline pipeline, uint32_t firstGroup, uint32_t groupCount, size_t dataSize, void* pData)
{
    return ((PFN_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR)vk_device_table(device)->Functions[VKD_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR])(device, pipeline, firstGroup, groupCount, dataSize, pData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetRayTracingShaderGroupHandlesKHR(VkDevice device, VkPipeline pipeline, uint32_t firstGroup, uint32_t groupCount, size_t dataSize, void* pData)
{
    return ((PFN_vkGetRayTracingShaderGroupHandlesKHR)vk_device_table(device)->Functions[VKD_vkGetRayTracingShaderGroupHandlesKHR])(device, pipeline, firstGroup, groupCount, dataSize, pData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetRayTracingShaderGroupHandlesNV(VkDevice device, VkPipeline pipeline, uint32_t firstGroup, uint32_t groupCount, size_t dataSize, void* pData)
{
    return ((PFN_vkGetRayTracingShaderGroupHandlesNV)vk_device_table(device)->Functions[VKD_vkGetRayTracingShaderGroupHandlesNV])(device, pipeline, firstGroup, groupCount, dataSize, pData);
}

static VKAPI_ATTR VkDeviceSize VKAPI_CALL trampoline_vkGetRayTracingShaderGroupStackSizeKHR(VkDevice device, VkPipeline pipeline, uint32_t group, VkShaderGroupShaderKHR groupShader)
{
    return ((PFN_vkGetRayTracingShaderGroupStackSizeKHR)vk_device_table(device)->Functions[VKD_vkGetRayTracingShaderGroupStackSizeKHR])(device, pipeline, group, groupShader);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetRefreshCycleDurationGOOGLE(VkDevice device, VkSwapchainKHR swapchain, VkRefreshCycleDurationGOOGLE* pDisplayTimingProperties)
{
    return ((PFN_vkGetRefreshCycleDurationGOOGLE)vk_device_table(device)->Functions[VKD_vkGetRefreshCycleDurationGOOGLE])(device, swapchain, pDisplayTimingProperties);
}

VKAPI_ATTR void VKAPI_CALL vkGetRenderAreaGranularity(VkDevice device, VkRenderPass renderPass, VkExtent2D* pGranularity)
{
    ((PFN_vkGetRenderAreaGranularity)vk_device_table(device)->Functions[VKD_vkGetRenderAreaGranularity])(device, renderPass, pGranularity);
}

VKAPI_ATTR void VKAPI_CALL vkGetRenderingAreaGranularity(VkDevice device, const VkRenderingAreaInfo* pRenderingAreaInfo, VkExtent2D* pGranularity)
{
    ((PFN_vkGetRenderingAreaGranularity)vk_device_table(device)->Functions[VKD_vkGetRenderingAreaGranularity])(device, pRenderingAreaInfo, pGranularity);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetRenderingAreaGranularityKHR(VkDevice device, const VkRenderingAreaInfo* pRenderingAreaInfo, VkExtent2D* pGranularity)
{
    ((PFN_vkGetRenderingAreaGranularityKHR)vk_device_table(device)->Functions[VKD_vkGetRenderingAreaGranularityKHR])(device, pRenderingAreaInfo, pGranularity);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetSamplerOpaqueCaptureDescriptorDataEXT(VkDevice device, const VkSamplerCaptureDescriptorDataInfoEXT* pInfo, void* pData)
{
    return ((PFN_vkGetSamplerOpaqueCaptureDescriptorDataEXT)vk_device_table(device)->Functions[VKD_vkGetSamplerOpaqueCaptureDescriptorDataEXT])(device, pInfo, pData);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetSemaphoreCounterValue(VkDevice device, VkSemaphore semaphore, uint64_t* pValue)
{
    return ((PFN_vkGetSemaphoreCounterValue)vk_device_table(device)->Functions[VKD_vkGetSemaphoreCounterValue])(device, semaphore, pValue);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetSemaphoreCounterValueKHR(VkDevice device, VkSemaphore semaphore, uint64_t* pValue)
{
    return ((PFN_vkGetSemaphoreCounterValueKHR)vk_device_table(device)->Functions[VKD_vkGetSemaphoreCounterValueKHR])(device, semaphore, pValue);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetSemaphoreFdKHR(VkDevice device, const VkSemaphoreGetFdInfoKHR* pGetFdInfo, int* pFd)
{
    return ((PFN_vkGetSemaphoreFdKHR)vk_device_table(device)->Functions[VKD_vkGetSemaphoreFdKHR])(device, pGetFdInfo, pFd);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetSemaphoreWin32HandleKHR(VkDevice device, const VkSemaphoreGetWin32HandleInfoKHR* pGetWin32HandleInfo, HANDLE* pHandle)
{
    return ((PFN_vkGetSemaphoreWin32HandleKHR)vk_device_table(device)->Functions[VKD_vkGetSemaphoreWin32HandleKHR])(device, pGetWin32HandleInfo, pHandle);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetShaderBinaryDataEXT(VkDevice device, VkShaderEXT shader, size_t* pDataSize, void* pData)
{
    return ((PFN_vkGetShaderBinaryDataEXT)vk_device_table(device)->Functions[VKD_vkGetShaderBinaryDataEXT])(device, shader, pDataSize, pData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetShaderInfoAMD(VkDevice device, VkPipeline pipeline, VkShaderStageFlagBits shaderStage, VkShaderInfoTypeAMD infoType, size_t* pInfoSize, void* pInfo)
{
    return ((PFN_vkGetShaderInfoAMD)vk_device_table(device)->Functions[VKD_vkGetShaderInfoAMD])(device, pipeline, shaderStage, infoType, pInfoSize, pInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetShaderInstrumentationValuesARM(VkDevice device, VkShaderInstrumentationARM instrumentation, uint32_t* pMetricBlockCount, void* pMetricValues, VkShaderInstrumentationValuesFlagsARM flags)
{
    return ((PFN_vkGetShaderInstrumentationValuesARM)vk_device_table(device)->Functions[VKD_vkGetShaderInstrumentationValuesARM])(device, instrumentation, pMetricBlockCount, pMetricValues, flags);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetShaderModuleCreateInfoIdentifierEXT(VkDevice device, const VkShaderModuleCreateInfo* pCreateInfo, VkShaderModuleIdentifierEXT* pIdentifier)
{
    ((PFN_vkGetShaderModuleCreateInfoIdentifierEXT)vk_device_table(device)->Functions[VKD_vkGetShaderModuleCreateInfoIdentifierEXT])(device, pCreateInfo, pIdentifier);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetShaderModuleIdentifierEXT(VkDevice device, VkShaderModule shaderModule, VkShaderModuleIdentifierEXT* pIdentifier)
{
    ((PFN_vkGetShaderModuleIdentifierEXT)vk_device_table(device)->Functions[VKD_vkGetShaderModuleIdentifierEXT])(device, shaderModule, pIdentifier);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetSwapchainCounterEXT(VkDevice device, VkSwapchainKHR swapchain, VkSurfaceCounterFlagBitsEXT counter, uint64_t* pCounterValue)
{
    return ((PFN_vkGetSwapchainCounterEXT)vk_device_table(device)->Functions[VKD_vkGetSwapchainCounterEXT])(device, swapchain, counter, pCounterValue);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetSwapchainImagesKHR(VkDevice device, VkSwapchainKHR swapchain, uint32_t* pSwapchainImageCount, VkImage* pSwapchainImages)
{
    return ((PFN_vkGetSwapchainImagesKHR)vk_device_table(device)->Functions[VKD_vkGetSwapchainImagesKHR])(device, swapchain, pSwapchainImageCount, pSwapchainImages);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetSwapchainStatusKHR(VkDevice device, VkSwapchainKHR swapchain)
{
    return ((PFN_vkGetSwapchainStatusKHR)vk_device_table(device)->Functions[VKD_vkGetSwapchainStatusKHR])(device, swapchain);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetSwapchainTimeDomainPropertiesEXT(VkDevice device, VkSwapchainKHR swapchain, VkSwapchainTimeDomainPropertiesEXT* pSwapchainTimeDomainProperties, uint64_t* pTimeDomainsCounter)
{
    return ((PFN_vkGetSwapchainTimeDomainPropertiesEXT)vk_device_table(device)->Functions[VKD_vkGetSwapchainTimeDomainPropertiesEXT])(device, swapchain, pSwapchainTimeDomainProperties, pTimeDomainsCounter);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetSwapchainTimingPropertiesEXT(VkDevice device, VkSwapchainKHR swapchain, VkSwapchainTimingPropertiesEXT* pSwapchainTimingProperties, uint64_t* pSwapchainTimingPropertiesCounter)
{
    return ((PFN_vkGetSwapchainTimingPropertiesEXT)vk_device_table(device)->Functions[VKD_vkGetSwapchainTimingPropertiesEXT])(device, swapchain, pSwapchainTimingProperties, pSwapchainTimingPropertiesCounter);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkGetTensorMemoryRequirementsARM(VkDevice device, const VkTensorMemoryRequirementsInfoARM* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    ((PFN_vkGetTensorMemoryRequirementsARM)vk_device_table(device)->Functions[VKD_vkGetTensorMemoryRequirementsARM])(device, pInfo, pMemoryRequirements);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetTensorOpaqueCaptureDataARM(VkDevice device, uint32_t tensorCount, const VkTensorARM* pTensors, VkHostAddressRangeEXT* pDatas)
{
    return ((PFN_vkGetTensorOpaqueCaptureDataARM)vk_device_table(device)->Functions[VKD_vkGetTensorOpaqueCaptureDataARM])(device, tensorCount, pTensors, pDatas);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetTensorOpaqueCaptureDescriptorDataARM(VkDevice device, const VkTensorCaptureDescriptorDataInfoARM* pInfo, void* pData)
{
    return ((PFN_vkGetTensorOpaqueCaptureDescriptorDataARM)vk_device_table(device)->Functions[VKD_vkGetTensorOpaqueCaptureDescriptorDataARM])(device, pInfo, pData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetTensorViewOpaqueCaptureDescriptorDataARM(VkDevice device, const VkTensorViewCaptureDescriptorDataInfoARM* pInfo, void* pData)
{
    return ((PFN_vkGetTensorViewOpaqueCaptureDescriptorDataARM)vk_device_table(device)->Functions[VKD_vkGetTensorViewOpaqueCaptureDescriptorDataARM])(device, pInfo, pData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetValidationCacheDataEXT(VkDevice device, VkValidationCacheEXT validationCache, size_t* pDataSize, void* pData)
{
    return ((PFN_vkGetValidationCacheDataEXT)vk_device_table(device)->Functions[VKD_vkGetValidationCacheDataEXT])(device, validationCache, pDataSize, pData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkGetVideoSessionMemoryRequirementsKHR(VkDevice device, VkVideoSessionKHR videoSession, uint32_t* pMemoryRequirementsCount, VkVideoSessionMemoryRequirementsKHR* pMemoryRequirements)
{
    return ((PFN_vkGetVideoSessionMemoryRequirementsKHR)vk_device_table(device)->Functions[VKD_vkGetVideoSessionMemoryRequirementsKHR])(device, videoSession, pMemoryRequirementsCount, pMemoryRequirements);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkImportFenceFdKHR(VkDevice device, const VkImportFenceFdInfoKHR* pImportFenceFdInfo)
{
    return ((PFN_vkImportFenceFdKHR)vk_device_table(device)->Functions[VKD_vkImportFenceFdKHR])(device, pImportFenceFdInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkImportFenceWin32HandleKHR(VkDevice device, const VkImportFenceWin32HandleInfoKHR* pImportFenceWin32HandleInfo)
{
    return ((PFN_vkImportFenceWin32HandleKHR)vk_device_table(device)->Functions[VKD_vkImportFenceWin32HandleKHR])(device, pImportFenceWin32HandleInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkImportSemaphoreFdKHR(VkDevice device, const VkImportSemaphoreFdInfoKHR* pImportSemaphoreFdInfo)
{
    return ((PFN_vkImportSemaphoreFdKHR)vk_device_table(device)->Functions[VKD_vkImportSemaphoreFdKHR])(device, pImportSemaphoreFdInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkImportSemaphoreWin32HandleKHR(VkDevice device, const VkImportSemaphoreWin32HandleInfoKHR* pImportSemaphoreWin32HandleInfo)
{
    return ((PFN_vkImportSemaphoreWin32HandleKHR)vk_device_table(device)->Functions[VKD_vkImportSemaphoreWin32HandleKHR])(device, pImportSemaphoreWin32HandleInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkInitializePerformanceApiINTEL(VkDevice device, const VkInitializePerformanceApiInfoINTEL* pInitializeInfo)
{
    return ((PFN_vkInitializePerformanceApiINTEL)vk_device_table(device)->Functions[VKD_vkInitializePerformanceApiINTEL])(device, pInitializeInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkInvalidateMappedMemoryRanges(VkDevice device, uint32_t memoryRangeCount, const VkMappedMemoryRange* pMemoryRanges)
{
    return ((PFN_vkInvalidateMappedMemoryRanges)vk_device_table(device)->Functions[VKD_vkInvalidateMappedMemoryRanges])(device, memoryRangeCount, pMemoryRanges);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkLatencySleepNV(VkDevice device, VkSwapchainKHR swapchain, const VkLatencySleepInfoNV* pSleepInfo)
{
    return ((PFN_vkLatencySleepNV)vk_device_table(device)->Functions[VKD_vkLatencySleepNV])(device, swapchain, pSleepInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkMapMemory(VkDevice device, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags, void** ppData)
{
    return ((PFN_vkMapMemory)vk_device_table(device)->Functions[VKD_vkMapMemory])(device, memory, offset, size, flags, ppData);
}

VKAPI_ATTR VkResult VKAPI_CALL vkMapMemory2(VkDevice device, const VkMemoryMapInfo* pMemoryMapInfo, void** ppData)
{
    return ((PFN_vkMapMemory2)vk_device_table(device)->Functions[VKD_vkMapMemory2])(device, pMemoryMapInfo, ppData);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkMapMemory2KHR(VkDevice device, const VkMemoryMapInfo* pMemoryMapInfo, void** ppData)
{
    return ((PFN_vkMapMemory2KHR)vk_device_table(device)->Functions[VKD_vkMapMemory2KHR])(device, pMemoryMapInfo, ppData);
}

VKAPI_ATTR VkResult VKAPI_CALL vkMergePipelineCaches(VkDevice device, VkPipelineCache dstCache, uint32_t srcCacheCount, const VkPipelineCache* pSrcCaches)
{
    return ((PFN_vkMergePipelineCaches)vk_device_table(device)->Functions[VKD_vkMergePipelineCaches])(device, dstCache, srcCacheCount, pSrcCaches);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkMergeValidationCachesEXT(VkDevice device, VkValidationCacheEXT dstCache, uint32_t srcCacheCount, const VkValidationCacheEXT* pSrcCaches)
{
    return ((PFN_vkMergeValidationCachesEXT)vk_device_table(device)->Functions[VKD_vkMergeValidationCachesEXT])(device, dstCache, srcCacheCount, pSrcCaches);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkQueueBeginDebugUtilsLabelEXT(VkQueue queue, const VkDebugUtilsLabelEXT* pLabelInfo)
{
    ((PFN_vkQueueBeginDebugUtilsLabelEXT)vk_device_table(queue)->Functions[VKD_vkQueueBeginDebugUtilsLabelEXT])(queue, pLabelInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkQueueBindSparse(VkQueue queue, uint32_t bindInfoCount, const VkBindSparseInfo* pBindInfo, VkFence fence)
{
    return ((PFN_vkQueueBindSparse)vk_device_table(queue)->Functions[VKD_vkQueueBindSparse])(queue, bindInfoCount, pBindInfo, fence);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkQueueEndDebugUtilsLabelEXT(VkQueue queue)
{
    ((PFN_vkQueueEndDebugUtilsLabelEXT)vk_device_table(queue)->Functions[VKD_vkQueueEndDebugUtilsLabelEXT])(queue);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkQueueInsertDebugUtilsLabelEXT(VkQueue queue, const VkDebugUtilsLabelEXT* pLabelInfo)
{
    ((PFN_vkQueueInsertDebugUtilsLabelEXT)vk_device_table(queue)->Functions[VKD_vkQueueInsertDebugUtilsLabelEXT])(queue, pLabelInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkQueueNotifyOutOfBandNV(VkQueue queue, const VkOutOfBandQueueTypeInfoNV* pQueueTypeInfo)
{
    ((PFN_vkQueueNotifyOutOfBandNV)vk_device_table(queue)->Functions[VKD_vkQueueNotifyOutOfBandNV])(queue, pQueueTypeInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkQueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* pPresentInfo)
{
    return ((PFN_vkQueuePresentKHR)vk_device_table(queue)->Functions[VKD_vkQueuePresentKHR])(queue, pPresentInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkQueueSetPerfHintQCOM(VkQueue queue, const VkPerfHintInfoQCOM* pPerfHintInfo)
{
    return ((PFN_vkQueueSetPerfHintQCOM)vk_device_table(queue)->Functions[VKD_vkQueueSetPerfHintQCOM])(queue, pPerfHintInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkQueueSetPerformanceConfigurationINTEL(VkQueue queue, VkPerformanceConfigurationINTEL configuration)
{
    return ((PFN_vkQueueSetPerformanceConfigurationINTEL)vk_device_table(queue)->Functions[VKD_vkQueueSetPerformanceConfigurationINTEL])(queue, configuration);
}

VKAPI_ATTR VkResult VKAPI_CALL vkQueueSubmit(VkQueue queue, uint32_t submitCount, const VkSubmitInfo* pSubmits, VkFence fence)
{
    return ((PFN_vkQueueSubmit)vk_device_table(queue)->Functions[VKD_vkQueueSubmit])(queue, submitCount, pSubmits, fence);
}

VKAPI_ATTR VkResult VKAPI_CALL vkQueueSubmit2(VkQueue queue, uint32_t submitCount, const VkSubmitInfo2* pSubmits, VkFence fence)
{
    return ((PFN_vkQueueSubmit2)vk_device_table(queue)->Functions[VKD_vkQueueSubmit2])(queue, submitCount, pSubmits, fence);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkQueueSubmit2KHR(VkQueue queue, uint32_t submitCount, const VkSubmitInfo2* pSubmits, VkFence fence)
{
    return ((PFN_vkQueueSubmit2KHR)vk_device_table(queue)->Functions[VKD_vkQueueSubmit2KHR])(queue, submitCount, pSubmits, fence);
}

VKAPI_ATTR VkResult VKAPI_CALL vkQueueWaitIdle(VkQueue queue)
{
    return ((PFN_vkQueueWaitIdle)vk_device_table(queue)->Functions[VKD_vkQueueWaitIdle])(queue);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkRegisterCustomBorderColorEXT(VkDevice device, const VkSamplerCustomBorderColorCreateInfoEXT* pBorderColor, VkBool32 requestIndex, uint32_t* pIndex)
{
    return ((PFN_vkRegisterCustomBorderColorEXT)vk_device_table(device)->Functions[VKD_vkRegisterCustomBorderColorEXT])(device, pBorderColor, requestIndex, pIndex);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkRegisterDeviceEventEXT(VkDevice device, const VkDeviceEventInfoEXT* pDeviceEventInfo, const VkAllocationCallbacks* pAllocator, VkFence* pFence)
{
    return ((PFN_vkRegisterDeviceEventEXT)vk_device_table(device)->Functions[VKD_vkRegisterDeviceEventEXT])(device, pDeviceEventInfo, pAllocator, pFence);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkRegisterDisplayEventEXT(VkDevice device, VkDisplayKHR display, const VkDisplayEventInfoEXT* pDisplayEventInfo, const VkAllocationCallbacks* pAllocator, VkFence* pFence)
{
    return ((PFN_vkRegisterDisplayEventEXT)vk_device_table(device)->Functions[VKD_vkRegisterDisplayEventEXT])(device, display, pDisplayEventInfo, pAllocator, pFence);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkReleaseCapturedPipelineDataKHR(VkDevice device, const VkReleaseCapturedPipelineDataInfoKHR* pInfo, const VkAllocationCallbacks* pAllocator)
{
    return ((PFN_vkReleaseCapturedPipelineDataKHR)vk_device_table(device)->Functions[VKD_vkReleaseCapturedPipelineDataKHR])(device, pInfo, pAllocator);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkReleaseFullScreenExclusiveModeEXT(VkDevice device, VkSwapchainKHR swapchain)
{
    return ((PFN_vkReleaseFullScreenExclusiveModeEXT)vk_device_table(device)->Functions[VKD_vkReleaseFullScreenExclusiveModeEXT])(device, swapchain);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkReleasePerformanceConfigurationINTEL(VkDevice device, VkPerformanceConfigurationINTEL configuration)
{
    return ((PFN_vkReleasePerformanceConfigurationINTEL)vk_device_table(device)->Functions[VKD_vkReleasePerformanceConfigurationINTEL])(device, configuration);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkReleaseProfilingLockKHR(VkDevice device)
{
    ((PFN_vkReleaseProfilingLockKHR)vk_device_table(device)->Functions[VKD_vkReleaseProfilingLockKHR])(device);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkReleaseSwapchainImagesEXT(VkDevice device, const VkReleaseSwapchainImagesInfoKHR* pReleaseInfo)
{
    return ((PFN_vkReleaseSwapchainImagesEXT)vk_device_table(device)->Functions[VKD_vkReleaseSwapchainImagesEXT])(device, pReleaseInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkReleaseSwapchainImagesKHR(VkDevice device, const VkReleaseSwapchainImagesInfoKHR* pReleaseInfo)
{
    return ((PFN_vkReleaseSwapchainImagesKHR)vk_device_table(device)->Functions[VKD_vkReleaseSwapchainImagesKHR])(device, pReleaseInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkResetCommandBuffer(VkCommandBuffer commandBuffer, VkCommandBufferResetFlags flags)
{
    return ((PFN_vkResetCommandBuffer)vk_device_table(commandBuffer)->Functions[VKD_vkResetCommandBuffer])(commandBuffer, flags);
}

VKAPI_ATTR VkResult VKAPI_CALL vkResetCommandPool(VkDevice device, VkCommandPool commandPool, VkCommandPoolResetFlags flags)
{
    return ((PFN_vkResetCommandPool)vk_device_table(device)->Functions[VKD_vkResetCommandPool])(device, commandPool, flags);
}

VKAPI_ATTR VkResult VKAPI_CALL vkResetDescriptorPool(VkDevice device, VkDescriptorPool descriptorPool, VkDescriptorPoolResetFlags flags)
{
    return ((PFN_vkResetDescriptorPool)vk_device_table(device)->Functions[VKD_vkResetDescriptorPool])(device, descriptorPool, flags);
}

VKAPI_ATTR VkResult VKAPI_CALL vkResetEvent(VkDevice device, VkEvent event)
{
    return ((PFN_vkResetEvent)vk_device_table(device)->Functions[VKD_vkResetEvent])(device, event);
}

VKAPI_ATTR VkResult VKAPI_CALL vkResetFences(VkDevice device, uint32_t fenceCount, const VkFence* pFences)
{
    return ((PFN_vkResetFences)vk_device_table(device)->Functions[VKD_vkResetFences])(device, fenceCount, pFences);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkResetGpaSessionAMD(VkDevice device, VkGpaSessionAMD gpaSession)
{
    return ((PFN_vkResetGpaSessionAMD)vk_device_table(device)->Functions[VKD_vkResetGpaSessionAMD])(device, gpaSession);
}

VKAPI_ATTR void VKAPI_CALL vkResetQueryPool(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount)
{
    ((PFN_vkResetQueryPool)vk_device_table(device)->Functions[VKD_vkResetQueryPool])(device, queryPool, firstQuery, queryCount);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkResetQueryPoolEXT(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount)
{
    ((PFN_vkResetQueryPoolEXT)vk_device_table(device)->Functions[VKD_vkResetQueryPoolEXT])(device, queryPool, firstQuery, queryCount);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkSetDebugUtilsObjectNameEXT(VkDevice device, const VkDebugUtilsObjectNameInfoEXT* pNameInfo)
{
    return ((PFN_vkSetDebugUtilsObjectNameEXT)vk_device_table(device)->Functions[VKD_vkSetDebugUtilsObjectNameEXT])(device, pNameInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkSetDebugUtilsObjectTagEXT(VkDevice device, const VkDebugUtilsObjectTagInfoEXT* pTagInfo)
{
    return ((PFN_vkSetDebugUtilsObjectTagEXT)vk_device_table(device)->Functions[VKD_vkSetDebugUtilsObjectTagEXT])(device, pTagInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkSetDeviceMemoryPriorityEXT(VkDevice device, VkDeviceMemory memory, float priority)
{
    ((PFN_vkSetDeviceMemoryPriorityEXT)vk_device_table(device)->Functions[VKD_vkSetDeviceMemoryPriorityEXT])(device, memory, priority);
}

VKAPI_ATTR VkResult VKAPI_CALL vkSetEvent(VkDevice device, VkEvent event)
{
    return ((PFN_vkSetEvent)vk_device_table(device)->Functions[VKD_vkSetEvent])(device, event);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkSetGpaDeviceClockModeAMD(VkDevice device, VkGpaDeviceClockModeInfoAMD* pInfo)
{
    return ((PFN_vkSetGpaDeviceClockModeAMD)vk_device_table(device)->Functions[VKD_vkSetGpaDeviceClockModeAMD])(device, pInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkSetHdrMetadataEXT(VkDevice device, uint32_t swapchainCount, const VkSwapchainKHR* pSwapchains, const VkHdrMetadataEXT* pMetadata)
{
    ((PFN_vkSetHdrMetadataEXT)vk_device_table(device)->Functions[VKD_vkSetHdrMetadataEXT])(device, swapchainCount, pSwapchains, pMetadata);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkSetLatencyMarkerNV(VkDevice device, VkSwapchainKHR swapchain, const VkSetLatencyMarkerInfoNV* pLatencyMarkerInfo)
{
    ((PFN_vkSetLatencyMarkerNV)vk_device_table(device)->Functions[VKD_vkSetLatencyMarkerNV])(device, swapchain, pLatencyMarkerInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkSetLatencySleepModeNV(VkDevice device, VkSwapchainKHR swapchain, const VkLatencySleepModeInfoNV* pSleepModeInfo)
{
    return ((PFN_vkSetLatencySleepModeNV)vk_device_table(device)->Functions[VKD_vkSetLatencySleepModeNV])(device, swapchain, pSleepModeInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkSetLocalDimmingAMD(VkDevice device, VkSwapchainKHR swapChain, VkBool32 localDimmingEnable)
{
    ((PFN_vkSetLocalDimmingAMD)vk_device_table(device)->Functions[VKD_vkSetLocalDimmingAMD])(device, swapChain, localDimmingEnable);
}

VKAPI_ATTR VkResult VKAPI_CALL vkSetPrivateData(VkDevice device, VkObjectType objectType, uint64_t objectHandle, VkPrivateDataSlot privateDataSlot, uint64_t data)
{
    return ((PFN_vkSetPrivateData)vk_device_table(device)->Functions[VKD_vkSetPrivateData])(device, objectType, objectHandle, privateDataSlot, data);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkSetPrivateDataEXT(VkDevice device, VkObjectType objectType, uint64_t objectHandle, VkPrivateDataSlot privateDataSlot, uint64_t data)
{
    return ((PFN_vkSetPrivateDataEXT)vk_device_table(device)->Functions[VKD_vkSetPrivateDataEXT])(device, objectType, objectHandle, privateDataSlot, data);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkSetSwapchainPresentTimingQueueSizeEXT(VkDevice device, VkSwapchainKHR swapchain, uint32_t size)
{
    return ((PFN_vkSetSwapchainPresentTimingQueueSizeEXT)vk_device_table(device)->Functions[VKD_vkSetSwapchainPresentTimingQueueSizeEXT])(device, swapchain, size);
}

VKAPI_ATTR VkResult VKAPI_CALL vkSignalSemaphore(VkDevice device, const VkSemaphoreSignalInfo* pSignalInfo)
{
    return ((PFN_vkSignalSemaphore)vk_device_table(device)->Functions[VKD_vkSignalSemaphore])(device, pSignalInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkSignalSemaphoreKHR(VkDevice device, const VkSemaphoreSignalInfo* pSignalInfo)
{
    return ((PFN_vkSignalSemaphoreKHR)vk_device_table(device)->Functions[VKD_vkSignalSemaphoreKHR])(device, pSignalInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkTransitionImageLayout(VkDevice device, uint32_t transitionCount, const VkHostImageLayoutTransitionInfo* pTransitions)
{
    return ((PFN_vkTransitionImageLayout)vk_device_table(device)->Functions[VKD_vkTransitionImageLayout])(device, transitionCount, pTransitions);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkTransitionImageLayoutEXT(VkDevice device, uint32_t transitionCount, const VkHostImageLayoutTransitionInfo* pTransitions)
{
    return ((PFN_vkTransitionImageLayoutEXT)vk_device_table(device)->Functions[VKD_vkTransitionImageLayoutEXT])(device, transitionCount, pTransitions);
}

VKAPI_ATTR void VKAPI_CALL vkTrimCommandPool(VkDevice device, VkCommandPool commandPool, VkCommandPoolTrimFlags flags)
{
    ((PFN_vkTrimCommandPool)vk_device_table(device)->Functions[VKD_vkTrimCommandPool])(device, commandPool, flags);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkTrimCommandPoolKHR(VkDevice device, VkCommandPool commandPool, VkCommandPoolTrimFlags flags)
{
    ((PFN_vkTrimCommandPoolKHR)vk_device_table(device)->Functions[VKD_vkTrimCommandPoolKHR])(device, commandPool, flags);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkUninitializePerformanceApiINTEL(VkDevice device)
{
    ((PFN_vkUninitializePerformanceApiINTEL)vk_device_table(device)->Functions[VKD_vkUninitializePerformanceApiINTEL])(device);
}

VKAPI_ATTR void VKAPI_CALL vkUnmapMemory(VkDevice device, VkDeviceMemory memory)
{
    ((PFN_vkUnmapMemory)vk_device_table(device)->Functions[VKD_vkUnmapMemory])(device, memory);
}

VKAPI_ATTR VkResult VKAPI_CALL vkUnmapMemory2(VkDevice device, const VkMemoryUnmapInfo* pMemoryUnmapInfo)
{
    return ((PFN_vkUnmapMemory2)vk_device_table(device)->Functions[VKD_vkUnmapMemory2])(device, pMemoryUnmapInfo);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkUnmapMemory2KHR(VkDevice device, const VkMemoryUnmapInfo* pMemoryUnmapInfo)
{
    return ((PFN_vkUnmapMemory2KHR)vk_device_table(device)->Functions[VKD_vkUnmapMemory2KHR])(device, pMemoryUnmapInfo);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkUnregisterCustomBorderColorEXT(VkDevice device, uint32_t index)
{
    ((PFN_vkUnregisterCustomBorderColorEXT)vk_device_table(device)->Functions[VKD_vkUnregisterCustomBorderColorEXT])(device, index);
}

VKAPI_ATTR void VKAPI_CALL vkUpdateDescriptorSetWithTemplate(VkDevice device, VkDescriptorSet descriptorSet, VkDescriptorUpdateTemplate descriptorUpdateTemplate, const void* pData)
{
    ((PFN_vkUpdateDescriptorSetWithTemplate)vk_device_table(device)->Functions[VKD_vkUpdateDescriptorSetWithTemplate])(device, descriptorSet, descriptorUpdateTemplate, pData);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkUpdateDescriptorSetWithTemplateKHR(VkDevice device, VkDescriptorSet descriptorSet, VkDescriptorUpdateTemplate descriptorUpdateTemplate, const void* pData)
{
    ((PFN_vkUpdateDescriptorSetWithTemplateKHR)vk_device_table(device)->Functions[VKD_vkUpdateDescriptorSetWithTemplateKHR])(device, descriptorSet, descriptorUpdateTemplate, pData);
}

VKAPI_ATTR void VKAPI_CALL vkUpdateDescriptorSets(VkDevice device, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites, uint32_t descriptorCopyCount, const VkCopyDescriptorSet* pDescriptorCopies)
{
    ((PFN_vkUpdateDescriptorSets)vk_device_table(device)->Functions[VKD_vkUpdateDescriptorSets])(device, descriptorWriteCount, pDescriptorWrites, descriptorCopyCount, pDescriptorCopies);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkUpdateIndirectExecutionSetPipelineEXT(VkDevice device, VkIndirectExecutionSetEXT indirectExecutionSet, uint32_t executionSetWriteCount, const VkWriteIndirectExecutionSetPipelineEXT* pExecutionSetWrites)
{
    ((PFN_vkUpdateIndirectExecutionSetPipelineEXT)vk_device_table(device)->Functions[VKD_vkUpdateIndirectExecutionSetPipelineEXT])(device, indirectExecutionSet, executionSetWriteCount, pExecutionSetWrites);
}

static VKAPI_ATTR void VKAPI_CALL trampoline_vkUpdateIndirectExecutionSetShaderEXT(VkDevice device, VkIndirectExecutionSetEXT indirectExecutionSet, uint32_t executionSetWriteCount, const VkWriteIndirectExecutionSetShaderEXT* pExecutionSetWrites)
{
    ((PFN_vkUpdateIndirectExecutionSetShaderEXT)vk_device_table(device)->Functions[VKD_vkUpdateIndirectExecutionSetShaderEXT])(device, indirectExecutionSet, executionSetWriteCount, pExecutionSetWrites);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkUpdateVideoSessionParametersKHR(VkDevice device, VkVideoSessionParametersKHR videoSessionParameters, const VkVideoSessionParametersUpdateInfoKHR* pUpdateInfo)
{
    return ((PFN_vkUpdateVideoSessionParametersKHR)vk_device_table(device)->Functions[VKD_vkUpdateVideoSessionParametersKHR])(device, videoSessionParameters, pUpdateInfo);
}

VKAPI_ATTR VkResult VKAPI_CALL vkWaitForFences(VkDevice device, uint32_t fenceCount, const VkFence* pFences, VkBool32 waitAll, uint64_t timeout)
{
    return ((PFN_vkWaitForFences)vk_device_table(device)->Functions[VKD_vkWaitForFences])(device, fenceCount, pFences, waitAll, timeout);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkWaitForPresent2KHR(VkDevice device, VkSwapchainKHR swapchain, const VkPresentWait2InfoKHR* pPresentWait2Info)
{
    return ((PFN_vkWaitForPresent2KHR)vk_device_table(device)->Functions[VKD_vkWaitForPresent2KHR])(device, swapchain, pPresentWait2Info);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkWaitForPresentKHR(VkDevice device, VkSwapchainKHR swapchain, uint64_t presentId, uint64_t timeout)
{
    return ((PFN_vkWaitForPresentKHR)vk_device_table(device)->Functions[VKD_vkWaitForPresentKHR])(device, swapchain, presentId, timeout);
}

VKAPI_ATTR VkResult VKAPI_CALL vkWaitSemaphores(VkDevice device, const VkSemaphoreWaitInfo* pWaitInfo, uint64_t timeout)
{
    return ((PFN_vkWaitSemaphores)vk_device_table(device)->Functions[VKD_vkWaitSemaphores])(device, pWaitInfo, timeout);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkWaitSemaphoresKHR(VkDevice device, const VkSemaphoreWaitInfo* pWaitInfo, uint64_t timeout)
{
    return ((PFN_vkWaitSemaphoresKHR)vk_device_table(device)->Functions[VKD_vkWaitSemaphoresKHR])(device, pWaitInfo, timeout);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkWriteAccelerationStructuresPropertiesKHR(VkDevice device, uint32_t accelerationStructureCount, const VkAccelerationStructureKHR* pAccelerationStructures, VkQueryType queryType, size_t dataSize, void* pData, size_t stride)
{
    return ((PFN_vkWriteAccelerationStructuresPropertiesKHR)vk_device_table(device)->Functions[VKD_vkWriteAccelerationStructuresPropertiesKHR])(device, accelerationStructureCount, pAccelerationStructures, queryType, dataSize, pData, stride);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkWriteMicromapsPropertiesEXT(VkDevice device, uint32_t micromapCount, const VkMicromapEXT* pMicromaps, VkQueryType queryType, size_t dataSize, void* pData, size_t stride)
{
    return ((PFN_vkWriteMicromapsPropertiesEXT)vk_device_table(device)->Functions[VKD_vkWriteMicromapsPropertiesEXT])(device, micromapCount, pMicromaps, queryType, dataSize, pData, stride);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkWriteResourceDescriptorsEXT(VkDevice device, uint32_t resourceCount, const VkResourceDescriptorInfoEXT* pResources, const VkHostAddressRangeEXT* pDescriptors)
{
    return ((PFN_vkWriteResourceDescriptorsEXT)vk_device_table(device)->Functions[VKD_vkWriteResourceDescriptorsEXT])(device, resourceCount, pResources, pDescriptors);
}

static VKAPI_ATTR VkResult VKAPI_CALL trampoline_vkWriteSamplerDescriptorsEXT(VkDevice device, uint32_t samplerCount, const VkSamplerCreateInfo* pSamplers, const VkHostAddressRangeEXT* pDescriptors)
{
    return ((PFN_vkWriteSamplerDescriptorsEXT)vk_device_table(device)->Functions[VKD_vkWriteSamplerDescriptorsEXT])(device, samplerCount, pSamplers, pDescriptors);
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkAcquireDrmDisplayEXT(VkPhysicalDevice physicalDevice, int32_t drmFd, VkDisplayKHR display)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkAcquireDrmDisplayEXT Function = (PFN_vkAcquireDrmDisplayEXT)Object->Driver->Functions[VKI_vkAcquireDrmDisplayEXT];

    return Function ? Function(Object->Handle, drmFd, display) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkAcquireWinrtDisplayNV(VkPhysicalDevice physicalDevice, VkDisplayKHR display)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkAcquireWinrtDisplayNV Function = (PFN_vkAcquireWinrtDisplayNV)Object->Driver->Functions[VKI_vkAcquireWinrtDisplayNV];

    return Function ? Function(Object->Handle, display) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkCreateDisplayModeKHR(VkPhysicalDevice physicalDevice, VkDisplayKHR display, const VkDisplayModeCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDisplayModeKHR* pMode)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkCreateDisplayModeKHR Function = (PFN_vkCreateDisplayModeKHR)Object->Driver->Functions[VKI_vkCreateDisplayModeKHR];

    return Function ? Function(Object->Handle, display, pCreateInfo, pAllocator, pMode) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, uint32_t* pCounterCount, VkPerformanceCounterARM* pCounters, VkPerformanceCounterDescriptionARM* pCounterDescriptions)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM Function = (PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM)Object->Driver->Functions[VKI_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM];

    return Function ? Function(Object->Handle, queueFamilyIndex, pCounterCount, pCounters, pCounterDescriptions) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, uint32_t* pCounterCount, VkPerformanceCounterKHR* pCounters, VkPerformanceCounterDescriptionKHR* pCounterDescriptions)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR Function = (PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR)Object->Driver->Functions[VKI_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR];

    return Function ? Function(Object->Handle, queueFamilyIndex, pCounterCount, pCounters, pCounterDescriptions) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM(VkPhysicalDevice physicalDevice, uint32_t* pDescriptionCount, VkShaderInstrumentationMetricDescriptionARM* pDescriptions)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM Function = (PFN_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM)Object->Driver->Functions[VKI_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM];

    return Function ? Function(Object->Handle, pDescriptionCount, pDescriptions) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetDisplayModeProperties2KHR(VkPhysicalDevice physicalDevice, VkDisplayKHR display, uint32_t* pPropertyCount, VkDisplayModeProperties2KHR* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetDisplayModeProperties2KHR Function = (PFN_vkGetDisplayModeProperties2KHR)Object->Driver->Functions[VKI_vkGetDisplayModeProperties2KHR];

    return Function ? Function(Object->Handle, display, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetDisplayModePropertiesKHR(VkPhysicalDevice physicalDevice, VkDisplayKHR display, uint32_t* pPropertyCount, VkDisplayModePropertiesKHR* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetDisplayModePropertiesKHR Function = (PFN_vkGetDisplayModePropertiesKHR)Object->Driver->Functions[VKI_vkGetDisplayModePropertiesKHR];

    return Function ? Function(Object->Handle, display, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetDisplayPlaneCapabilities2KHR(VkPhysicalDevice physicalDevice, const VkDisplayPlaneInfo2KHR* pDisplayPlaneInfo, VkDisplayPlaneCapabilities2KHR* pCapabilities)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetDisplayPlaneCapabilities2KHR Function = (PFN_vkGetDisplayPlaneCapabilities2KHR)Object->Driver->Functions[VKI_vkGetDisplayPlaneCapabilities2KHR];

    return Function ? Function(Object->Handle, pDisplayPlaneInfo, pCapabilities) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetDisplayPlaneCapabilitiesKHR(VkPhysicalDevice physicalDevice, VkDisplayModeKHR mode, uint32_t planeIndex, VkDisplayPlaneCapabilitiesKHR* pCapabilities)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetDisplayPlaneCapabilitiesKHR Function = (PFN_vkGetDisplayPlaneCapabilitiesKHR)Object->Driver->Functions[VKI_vkGetDisplayPlaneCapabilitiesKHR];

    return Function ? Function(Object->Handle, mode, planeIndex, pCapabilities) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetDisplayPlaneSupportedDisplaysKHR(VkPhysicalDevice physicalDevice, uint32_t planeIndex, uint32_t* pDisplayCount, VkDisplayKHR* pDisplays)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetDisplayPlaneSupportedDisplaysKHR Function = (PFN_vkGetDisplayPlaneSupportedDisplaysKHR)Object->Driver->Functions[VKI_vkGetDisplayPlaneSupportedDisplaysKHR];

    return Function ? Function(Object->Handle, planeIndex, pDisplayCount, pDisplays) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetDrmDisplayEXT(VkPhysicalDevice physicalDevice, int32_t drmFd, uint32_t connectorId, VkDisplayKHR* display)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetDrmDisplayEXT Function = (PFN_vkGetDrmDisplayEXT)Object->Driver->Functions[VKI_vkGetDrmDisplayEXT];

    return Function ? Function(Object->Handle, drmFd, connectorId, display) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT(VkPhysicalDevice physicalDevice, uint32_t* pTimeDomainCount, VkTimeDomainKHR* pTimeDomains)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT Function = (PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT)Object->Driver->Functions[VKI_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT];

    return Function ? Function(Object->Handle, pTimeDomainCount, pTimeDomains) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR(VkPhysicalDevice physicalDevice, uint32_t* pTimeDomainCount, VkTimeDomainKHR* pTimeDomains)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR Function = (PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR];

    return Function ? Function(Object->Handle, pTimeDomainCount, pTimeDomains) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeMatrixFlexibleDimensionsPropertiesNV* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV Function = (PFN_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV)Object->Driver->Functions[VKI_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV];

    return Function ? Function(Object->Handle, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeMatrixPropertiesKHR* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR Function = (PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR];

    return Function ? Function(Object->Handle, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeMatrixPropertiesNV* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV Function = (PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV)Object->Driver->Functions[VKI_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV];

    return Function ? Function(Object->Handle, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceCooperativeVectorPropertiesNV(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeVectorPropertiesNV* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceCooperativeVectorPropertiesNV Function = (PFN_vkGetPhysicalDeviceCooperativeVectorPropertiesNV)Object->Driver->Functions[VKI_vkGetPhysicalDeviceCooperativeVectorPropertiesNV];

    return Function ? Function(Object->Handle, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkDeviceSize VKAPI_CALL terminator_vkGetPhysicalDeviceDescriptorSizeEXT(VkPhysicalDevice physicalDevice, VkDescriptorType descriptorType)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceDescriptorSizeEXT Function = (PFN_vkGetPhysicalDeviceDescriptorSizeEXT)Object->Driver->Functions[VKI_vkGetPhysicalDeviceDescriptorSizeEXT];

    return Function ? Function(Object->Handle, descriptorType) : 0;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceDisplayPlaneProperties2KHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayPlaneProperties2KHR* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceDisplayPlaneProperties2KHR Function = (PFN_vkGetPhysicalDeviceDisplayPlaneProperties2KHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceDisplayPlaneProperties2KHR];

    return Function ? Function(Object->Handle, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceDisplayPlanePropertiesKHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayPlanePropertiesKHR* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceDisplayPlanePropertiesKHR Function = (PFN_vkGetPhysicalDeviceDisplayPlanePropertiesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceDisplayPlanePropertiesKHR];

    return Function ? Function(Object->Handle, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceDisplayProperties2KHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayProperties2KHR* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceDisplayProperties2KHR Function = (PFN_vkGetPhysicalDeviceDisplayProperties2KHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceDisplayProperties2KHR];

    return Function ? Function(Object->Handle, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceDisplayPropertiesKHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayPropertiesKHR* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceDisplayPropertiesKHR Function = (PFN_vkGetPhysicalDeviceDisplayPropertiesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceDisplayPropertiesKHR];

    return Function ? Function(Object->Handle, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceExternalImageFormatPropertiesNV(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags, VkExternalMemoryHandleTypeFlagsNV externalHandleType, VkExternalImageFormatPropertiesNV* pExternalImageFormatProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceExternalImageFormatPropertiesNV Function = (PFN_vkGetPhysicalDeviceExternalImageFormatPropertiesNV)Object->Driver->Functions[VKI_vkGetPhysicalDeviceExternalImageFormatPropertiesNV];

    return Function ? Function(Object->Handle, format, type, tiling, usage, flags, externalHandleType, pExternalImageFormatProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceExternalTensorPropertiesARM(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalTensorInfoARM* pExternalTensorInfo, VkExternalTensorPropertiesARM* pExternalTensorProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceExternalTensorPropertiesARM Function = (PFN_vkGetPhysicalDeviceExternalTensorPropertiesARM)Object->Driver->Functions[VKI_vkGetPhysicalDeviceExternalTensorPropertiesARM];

    if (Function)
        Function(Object->Handle, pExternalTensorInfo, pExternalTensorProperties);
}

static VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceFeatures(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures* pFeatures)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceFeatures Function = (PFN_vkGetPhysicalDeviceFeatures)Object->Driver->Functions[VKI_vkGetPhysicalDeviceFeatures];

    if (Function)
        Function(Object->Handle, pFeatures);
}

static VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties* pFormatProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceFormatProperties Function = (PFN_vkGetPhysicalDeviceFormatProperties)Object->Driver->Functions[VKI_vkGetPhysicalDeviceFormatProperties];

    if (Function)
        Function(Object->Handle, format, pFormatProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceFragmentShadingRatesKHR(VkPhysicalDevice physicalDevice, uint32_t* pFragmentShadingRateCount, VkPhysicalDeviceFragmentShadingRateKHR* pFragmentShadingRates)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR Function = (PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceFragmentShadingRatesKHR];

    return Function ? Function(Object->Handle, pFragmentShadingRateCount, pFragmentShadingRates) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceImageFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties* pImageFormatProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceImageFormatProperties Function = (PFN_vkGetPhysicalDeviceImageFormatProperties)Object->Driver->Functions[VKI_vkGetPhysicalDeviceImageFormatProperties];

    return Function ? Function(Object->Handle, format, type, tiling, usage, flags, pImageFormatProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties* pMemoryProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceMemoryProperties Function = (PFN_vkGetPhysicalDeviceMemoryProperties)Object->Driver->Functions[VKI_vkGetPhysicalDeviceMemoryProperties];

    if (Function)
        Function(Object->Handle, pMemoryProperties);
}

static VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceMultisamplePropertiesEXT(VkPhysicalDevice physicalDevice, VkSampleCountFlagBits samples, VkMultisamplePropertiesEXT* pMultisampleProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceMultisamplePropertiesEXT Function = (PFN_vkGetPhysicalDeviceMultisamplePropertiesEXT)Object->Driver->Functions[VKI_vkGetPhysicalDeviceMultisamplePropertiesEXT];

    if (Function)
        Function(Object->Handle, samples, pMultisampleProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceOpticalFlowImageFormatsNV(VkPhysicalDevice physicalDevice, const VkOpticalFlowImageFormatInfoNV* pOpticalFlowImageFormatInfo, uint32_t* pFormatCount, VkOpticalFlowImageFormatPropertiesNV* pImageFormatProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceOpticalFlowImageFormatsNV Function = (PFN_vkGetPhysicalDeviceOpticalFlowImageFormatsNV)Object->Driver->Functions[VKI_vkGetPhysicalDeviceOpticalFlowImageFormatsNV];

    return Function ? Function(Object->Handle, pOpticalFlowImageFormatInfo, pFormatCount, pImageFormatProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDevicePresentRectanglesKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pRectCount, VkRect2D* pRects)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDevicePresentRectanglesKHR Function = (PFN_vkGetPhysicalDevicePresentRectanglesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDevicePresentRectanglesKHR];

    return Function ? Function(Object->Handle, vk_driver_surface(Object->Driver, surface), pRectCount, pRects) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceProperties Function = (PFN_vkGetPhysicalDeviceProperties)Object->Driver->Functions[VKI_vkGetPhysicalDeviceProperties];

    if (Function)
        Function(Object->Handle, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, const VkQueueFamilyDataGraphPropertiesARM* pQueueFamilyDataGraphProperties, VkBaseOutStructure* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM Function = (PFN_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM)Object->Driver->Functions[VKI_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM];

    return Function ? Function(Object->Handle, queueFamilyIndex, pQueueFamilyDataGraphProperties, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, const VkQueueFamilyDataGraphPropertiesARM* pQueueFamilyDataGraphProperties, const VkDataGraphOpticalFlowImageFormatInfoARM* pOpticalFlowImageFormatInfo, uint32_t* pFormatCount, VkDataGraphOpticalFlowImageFormatPropertiesARM* pImageFormatProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM Function = (PFN_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM)Object->Driver->Functions[VKI_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM];

    return Function ? Function(Object->Handle, queueFamilyIndex, pQueueFamilyDataGraphProperties, pOpticalFlowImageFormatInfo, pFormatCount, pImageFormatProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceQueueFamilyDataGraphProcessingEngineInfoARM* pQueueFamilyDataGraphProcessingEngineInfo, VkQueueFamilyDataGraphProcessingEnginePropertiesARM* pQueueFamilyDataGraphProcessingEngineProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM Function = (PFN_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM)Object->Driver->Functions[VKI_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM];

    if (Function)
        Function(Object->Handle, pQueueFamilyDataGraphProcessingEngineInfo, pQueueFamilyDataGraphProcessingEngineProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, uint32_t* pQueueFamilyDataGraphPropertyCount, VkQueueFamilyDataGraphPropertiesARM* pQueueFamilyDataGraphProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM Function = (PFN_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM)Object->Driver->Functions[VKI_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM];

    return Function ? Function(Object->Handle, queueFamilyIndex, pQueueFamilyDataGraphPropertyCount, pQueueFamilyDataGraphProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR(VkPhysicalDevice physicalDevice, const VkQueryPoolPerformanceCreateInfoKHR* pPerformanceQueryCreateInfo, uint32_t* pNumPasses)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR Function = (PFN_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR];

    if (Function)
        Function(Object->Handle, pPerformanceQueryCreateInfo, pNumPasses);
}

static VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties* pQueueFamilyProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceQueueFamilyProperties Function = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)Object->Driver->Functions[VKI_vkGetPhysicalDeviceQueueFamilyProperties];

    if (Function)
        Function(Object->Handle, pQueueFamilyPropertyCount, pQueueFamilyProperties);
}

static VKAPI_ATTR void VKAPI_CALL terminator_vkGetPhysicalDeviceSparseImageFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkSampleCountFlagBits samples, VkImageUsageFlags usage, VkImageTiling tiling, uint32_t* pPropertyCount, VkSparseImageFormatProperties* pProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceSparseImageFormatProperties Function = (PFN_vkGetPhysicalDeviceSparseImageFormatProperties)Object->Driver->Functions[VKI_vkGetPhysicalDeviceSparseImageFormatProperties];

    if (Function)
        Function(Object->Handle, format, type, samples, usage, tiling, pPropertyCount, pProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV(VkPhysicalDevice physicalDevice, uint32_t* pCombinationCount, VkFramebufferMixedSamplesCombinationNV* pCombinations)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV Function = (PFN_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV)Object->Driver->Functions[VKI_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV];

    return Function ? Function(Object->Handle, pCombinationCount, pCombinations) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceSurfaceCapabilities2EXT(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilities2EXT* pSurfaceCapabilities)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceSurfaceCapabilities2EXT Function = (PFN_vkGetPhysicalDeviceSurfaceCapabilities2EXT)Object->Driver->Functions[VKI_vkGetPhysicalDeviceSurfaceCapabilities2EXT];

    return Function ? Function(Object->Handle, vk_driver_surface(Object->Driver, surface), pSurfaceCapabilities) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceSurfaceCapabilitiesKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR* pSurfaceCapabilities)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR Function = (PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceSurfaceCapabilitiesKHR];

    return Function ? Function(Object->Handle, vk_driver_surface(Object->Driver, surface), pSurfaceCapabilities) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceSurfaceFormatsKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pSurfaceFormatCount, VkSurfaceFormatKHR* pSurfaceFormats)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR Function = (PFN_vkGetPhysicalDeviceSurfaceFormatsKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceSurfaceFormatsKHR];

    return Function ? Function(Object->Handle, vk_driver_surface(Object->Driver, surface), pSurfaceFormatCount, pSurfaceFormats) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceSurfacePresentModesKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pPresentModeCount, VkPresentModeKHR* pPresentModes)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR Function = (PFN_vkGetPhysicalDeviceSurfacePresentModesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceSurfacePresentModesKHR];

    return Function ? Function(Object->Handle, vk_driver_surface(Object->Driver, surface), pPresentModeCount, pPresentModes) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, VkSurfaceKHR surface, VkBool32* pSupported)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR Function = (PFN_vkGetPhysicalDeviceSurfaceSupportKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceSurfaceSupportKHR];

    return Function ? Function(Object->Handle, queueFamilyIndex, vk_driver_surface(Object->Driver, surface), pSupported) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceVideoCapabilitiesKHR(VkPhysicalDevice physicalDevice, const VkVideoProfileInfoKHR* pVideoProfile, VkVideoCapabilitiesKHR* pCapabilities)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceVideoCapabilitiesKHR Function = (PFN_vkGetPhysicalDeviceVideoCapabilitiesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceVideoCapabilitiesKHR];

    return Function ? Function(Object->Handle, pVideoProfile, pCapabilities) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceVideoEncodeQualityLevelInfoKHR* pQualityLevelInfo, VkVideoEncodeQualityLevelPropertiesKHR* pQualityLevelProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR Function = (PFN_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR];

    return Function ? Function(Object->Handle, pQualityLevelInfo, pQualityLevelProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetPhysicalDeviceVideoFormatPropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceVideoFormatInfoKHR* pVideoFormatInfo, uint32_t* pVideoFormatPropertyCount, VkVideoFormatPropertiesKHR* pVideoFormatProperties)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceVideoFormatPropertiesKHR Function = (PFN_vkGetPhysicalDeviceVideoFormatPropertiesKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceVideoFormatPropertiesKHR];

    return Function ? Function(Object->Handle, pVideoFormatInfo, pVideoFormatPropertyCount, pVideoFormatProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkBool32 VKAPI_CALL terminator_vkGetPhysicalDeviceWin32PresentationSupportKHR(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetPhysicalDeviceWin32PresentationSupportKHR Function = (PFN_vkGetPhysicalDeviceWin32PresentationSupportKHR)Object->Driver->Functions[VKI_vkGetPhysicalDeviceWin32PresentationSupportKHR];

    return Function ? Function(Object->Handle, queueFamilyIndex) : VK_FALSE;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkGetWinrtDisplayNV(VkPhysicalDevice physicalDevice, uint32_t deviceRelativeId, VkDisplayKHR* pDisplay)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkGetWinrtDisplayNV Function = (PFN_vkGetWinrtDisplayNV)Object->Driver->Functions[VKI_vkGetWinrtDisplayNV];

    return Function ? Function(Object->Handle, deviceRelativeId, pDisplay) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VKAPI_ATTR VkResult VKAPI_CALL terminator_vkReleaseDisplayEXT(VkPhysicalDevice physicalDevice, VkDisplayKHR display)
{
    struct vk_physical_device *Object = vk_physical_device(physicalDevice);
    PFN_vkReleaseDisplayEXT Function = (PFN_vkReleaseDisplayEXT)Object->Driver->Functions[VKI_vkReleaseDisplayEXT];

    return Function ? Function(Object->Handle, display) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

const struct vk_function vk_instance_functions[VKI_COUNT] =
{
    { "vkAcquireDrmDisplayEXT", (PFN_vkVoidFunction)trampoline_vkAcquireDrmDisplayEXT, (PFN_vkVoidFunction)terminator_vkAcquireDrmDisplayEXT, VKI_vkAcquireDrmDisplayEXT, VKE_EXT_acquire_drm_display },
    { "vkAcquireWinrtDisplayNV", (PFN_vkVoidFunction)trampoline_vkAcquireWinrtDisplayNV, (PFN_vkVoidFunction)terminator_vkAcquireWinrtDisplayNV, VKI_vkAcquireWinrtDisplayNV, VKE_NONE },
    { "vkCreateDebugReportCallbackEXT", (PFN_vkVoidFunction)trampoline_vkCreateDebugReportCallbackEXT, (PFN_vkVoidFunction)terminator_vkCreateDebugReportCallbackEXT, VKI_vkCreateDebugReportCallbackEXT, VKE_EXT_debug_report },
    { "vkCreateDebugUtilsMessengerEXT", (PFN_vkVoidFunction)trampoline_vkCreateDebugUtilsMessengerEXT, (PFN_vkVoidFunction)terminator_vkCreateDebugUtilsMessengerEXT, VKI_vkCreateDebugUtilsMessengerEXT, VKE_EXT_debug_utils },
    { "vkCreateDevice", (PFN_vkVoidFunction)vkCreateDevice, (PFN_vkVoidFunction)terminator_vkCreateDevice, VKI_vkCreateDevice, VKE_NONE },
    { "vkCreateDisplayModeKHR", (PFN_vkVoidFunction)vkCreateDisplayModeKHR, (PFN_vkVoidFunction)terminator_vkCreateDisplayModeKHR, VKI_vkCreateDisplayModeKHR, VKE_KHR_display },
    { "vkCreateDisplayPlaneSurfaceKHR", (PFN_vkVoidFunction)vkCreateDisplayPlaneSurfaceKHR, (PFN_vkVoidFunction)terminator_vkCreateDisplayPlaneSurfaceKHR, VKI_vkCreateDisplayPlaneSurfaceKHR, VKE_KHR_display },
    { "vkCreateHeadlessSurfaceEXT", (PFN_vkVoidFunction)vkCreateHeadlessSurfaceEXT, (PFN_vkVoidFunction)terminator_vkCreateHeadlessSurfaceEXT, VKI_vkCreateHeadlessSurfaceEXT, VKE_EXT_headless_surface },
    { "vkCreateWin32SurfaceKHR", (PFN_vkVoidFunction)vkCreateWin32SurfaceKHR, (PFN_vkVoidFunction)terminator_vkCreateWin32SurfaceKHR, VKI_vkCreateWin32SurfaceKHR, VKE_KHR_win32_surface },
    { "vkDebugReportMessageEXT", (PFN_vkVoidFunction)trampoline_vkDebugReportMessageEXT, (PFN_vkVoidFunction)terminator_vkDebugReportMessageEXT, VKI_vkDebugReportMessageEXT, VKE_EXT_debug_report },
    { "vkDestroyDebugReportCallbackEXT", (PFN_vkVoidFunction)trampoline_vkDestroyDebugReportCallbackEXT, (PFN_vkVoidFunction)terminator_vkDestroyDebugReportCallbackEXT, VKI_vkDestroyDebugReportCallbackEXT, VKE_EXT_debug_report },
    { "vkDestroyDebugUtilsMessengerEXT", (PFN_vkVoidFunction)trampoline_vkDestroyDebugUtilsMessengerEXT, (PFN_vkVoidFunction)terminator_vkDestroyDebugUtilsMessengerEXT, VKI_vkDestroyDebugUtilsMessengerEXT, VKE_EXT_debug_utils },
    { "vkDestroyInstance", (PFN_vkVoidFunction)vkDestroyInstance, (PFN_vkVoidFunction)terminator_vkDestroyInstance, VKI_vkDestroyInstance, VKE_NONE },
    { "vkDestroySurfaceKHR", (PFN_vkVoidFunction)vkDestroySurfaceKHR, (PFN_vkVoidFunction)terminator_vkDestroySurfaceKHR, VKI_vkDestroySurfaceKHR, VKE_KHR_surface },
    { "vkEnumerateDeviceExtensionProperties", (PFN_vkVoidFunction)vkEnumerateDeviceExtensionProperties, (PFN_vkVoidFunction)terminator_vkEnumerateDeviceExtensionProperties, VKI_vkEnumerateDeviceExtensionProperties, VKE_NONE },
    { "vkEnumerateDeviceLayerProperties", (PFN_vkVoidFunction)vkEnumerateDeviceLayerProperties, (PFN_vkVoidFunction)terminator_vkEnumerateDeviceLayerProperties, VKI_vkEnumerateDeviceLayerProperties, VKE_NONE },
    { "vkEnumeratePhysicalDeviceGroups", (PFN_vkVoidFunction)vkEnumeratePhysicalDeviceGroups, (PFN_vkVoidFunction)terminator_vkEnumeratePhysicalDeviceGroups, VKI_vkEnumeratePhysicalDeviceGroupsKHR, VKE_NONE },
    { "vkEnumeratePhysicalDeviceGroupsKHR", (PFN_vkVoidFunction)trampoline_vkEnumeratePhysicalDeviceGroupsKHR, (PFN_vkVoidFunction)terminator_vkEnumeratePhysicalDeviceGroups, VKI_vkEnumeratePhysicalDeviceGroups, VKE_KHR_device_group_creation },
    { "vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM", (PFN_vkVoidFunction)trampoline_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM, (PFN_vkVoidFunction)terminator_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM, VKI_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM, VKE_NONE },
    { "vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR", (PFN_vkVoidFunction)trampoline_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR, (PFN_vkVoidFunction)terminator_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR, VKI_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR, VKE_NONE },
    { "vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM", (PFN_vkVoidFunction)trampoline_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM, (PFN_vkVoidFunction)terminator_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM, VKI_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM, VKE_NONE },
    { "vkEnumeratePhysicalDevices", (PFN_vkVoidFunction)vkEnumeratePhysicalDevices, (PFN_vkVoidFunction)terminator_vkEnumeratePhysicalDevices, VKI_vkEnumeratePhysicalDevices, VKE_NONE },
    { "vkGetDisplayModeProperties2KHR", (PFN_vkVoidFunction)vkGetDisplayModeProperties2KHR, (PFN_vkVoidFunction)terminator_vkGetDisplayModeProperties2KHR, VKI_vkGetDisplayModeProperties2KHR, VKE_KHR_get_display_properties2 },
    { "vkGetDisplayModePropertiesKHR", (PFN_vkVoidFunction)vkGetDisplayModePropertiesKHR, (PFN_vkVoidFunction)terminator_vkGetDisplayModePropertiesKHR, VKI_vkGetDisplayModePropertiesKHR, VKE_KHR_display },
    { "vkGetDisplayPlaneCapabilities2KHR", (PFN_vkVoidFunction)vkGetDisplayPlaneCapabilities2KHR, (PFN_vkVoidFunction)terminator_vkGetDisplayPlaneCapabilities2KHR, VKI_vkGetDisplayPlaneCapabilities2KHR, VKE_KHR_get_display_properties2 },
    { "vkGetDisplayPlaneCapabilitiesKHR", (PFN_vkVoidFunction)vkGetDisplayPlaneCapabilitiesKHR, (PFN_vkVoidFunction)terminator_vkGetDisplayPlaneCapabilitiesKHR, VKI_vkGetDisplayPlaneCapabilitiesKHR, VKE_KHR_display },
    { "vkGetDisplayPlaneSupportedDisplaysKHR", (PFN_vkVoidFunction)vkGetDisplayPlaneSupportedDisplaysKHR, (PFN_vkVoidFunction)terminator_vkGetDisplayPlaneSupportedDisplaysKHR, VKI_vkGetDisplayPlaneSupportedDisplaysKHR, VKE_KHR_display },
    { "vkGetDrmDisplayEXT", (PFN_vkVoidFunction)trampoline_vkGetDrmDisplayEXT, (PFN_vkVoidFunction)terminator_vkGetDrmDisplayEXT, VKI_vkGetDrmDisplayEXT, VKE_EXT_acquire_drm_display },
    { "vkGetPhysicalDeviceCalibrateableTimeDomainsEXT", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT, VKI_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT, VKE_NONE },
    { "vkGetPhysicalDeviceCalibrateableTimeDomainsKHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR, VKI_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR, VKE_NONE },
    { "vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV, VKI_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV, VKE_NONE },
    { "vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR, VKI_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR, VKE_NONE },
    { "vkGetPhysicalDeviceCooperativeMatrixPropertiesNV", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV, VKI_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV, VKE_NONE },
    { "vkGetPhysicalDeviceCooperativeVectorPropertiesNV", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceCooperativeVectorPropertiesNV, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceCooperativeVectorPropertiesNV, VKI_vkGetPhysicalDeviceCooperativeVectorPropertiesNV, VKE_NONE },
    { "vkGetPhysicalDeviceDescriptorSizeEXT", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceDescriptorSizeEXT, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceDescriptorSizeEXT, VKI_vkGetPhysicalDeviceDescriptorSizeEXT, VKE_NONE },
    { "vkGetPhysicalDeviceDisplayPlaneProperties2KHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceDisplayPlaneProperties2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceDisplayPlaneProperties2KHR, VKI_vkGetPhysicalDeviceDisplayPlaneProperties2KHR, VKE_KHR_get_display_properties2 },
    { "vkGetPhysicalDeviceDisplayPlanePropertiesKHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceDisplayPlanePropertiesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceDisplayPlanePropertiesKHR, VKI_vkGetPhysicalDeviceDisplayPlanePropertiesKHR, VKE_KHR_display },
    { "vkGetPhysicalDeviceDisplayProperties2KHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceDisplayProperties2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceDisplayProperties2KHR, VKI_vkGetPhysicalDeviceDisplayProperties2KHR, VKE_KHR_get_display_properties2 },
    { "vkGetPhysicalDeviceDisplayPropertiesKHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceDisplayPropertiesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceDisplayPropertiesKHR, VKI_vkGetPhysicalDeviceDisplayPropertiesKHR, VKE_KHR_display },
    { "vkGetPhysicalDeviceExternalBufferProperties", (PFN_vkVoidFunction)vkGetPhysicalDeviceExternalBufferProperties, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceExternalBufferProperties, VKI_vkGetPhysicalDeviceExternalBufferPropertiesKHR, VKE_NONE },
    { "vkGetPhysicalDeviceExternalBufferPropertiesKHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceExternalBufferPropertiesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceExternalBufferProperties, VKI_vkGetPhysicalDeviceExternalBufferProperties, VKE_KHR_external_memory_capabilities },
    { "vkGetPhysicalDeviceExternalFenceProperties", (PFN_vkVoidFunction)vkGetPhysicalDeviceExternalFenceProperties, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceExternalFenceProperties, VKI_vkGetPhysicalDeviceExternalFencePropertiesKHR, VKE_NONE },
    { "vkGetPhysicalDeviceExternalFencePropertiesKHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceExternalFencePropertiesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceExternalFenceProperties, VKI_vkGetPhysicalDeviceExternalFenceProperties, VKE_KHR_external_fence_capabilities },
    { "vkGetPhysicalDeviceExternalImageFormatPropertiesNV", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceExternalImageFormatPropertiesNV, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceExternalImageFormatPropertiesNV, VKI_vkGetPhysicalDeviceExternalImageFormatPropertiesNV, VKE_NV_external_memory_capabilities },
    { "vkGetPhysicalDeviceExternalSemaphoreProperties", (PFN_vkVoidFunction)vkGetPhysicalDeviceExternalSemaphoreProperties, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceExternalSemaphoreProperties, VKI_vkGetPhysicalDeviceExternalSemaphorePropertiesKHR, VKE_NONE },
    { "vkGetPhysicalDeviceExternalSemaphorePropertiesKHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceExternalSemaphorePropertiesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceExternalSemaphoreProperties, VKI_vkGetPhysicalDeviceExternalSemaphoreProperties, VKE_KHR_external_semaphore_capabilities },
    { "vkGetPhysicalDeviceExternalTensorPropertiesARM", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceExternalTensorPropertiesARM, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceExternalTensorPropertiesARM, VKI_vkGetPhysicalDeviceExternalTensorPropertiesARM, VKE_NONE },
    { "vkGetPhysicalDeviceFeatures", (PFN_vkVoidFunction)vkGetPhysicalDeviceFeatures, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceFeatures, VKI_vkGetPhysicalDeviceFeatures, VKE_NONE },
    { "vkGetPhysicalDeviceFeatures2", (PFN_vkVoidFunction)vkGetPhysicalDeviceFeatures2, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceFeatures2, VKI_vkGetPhysicalDeviceFeatures2KHR, VKE_NONE },
    { "vkGetPhysicalDeviceFeatures2KHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceFeatures2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceFeatures2, VKI_vkGetPhysicalDeviceFeatures2, VKE_KHR_get_physical_device_properties2 },
    { "vkGetPhysicalDeviceFormatProperties", (PFN_vkVoidFunction)vkGetPhysicalDeviceFormatProperties, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceFormatProperties, VKI_vkGetPhysicalDeviceFormatProperties, VKE_NONE },
    { "vkGetPhysicalDeviceFormatProperties2", (PFN_vkVoidFunction)vkGetPhysicalDeviceFormatProperties2, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceFormatProperties2, VKI_vkGetPhysicalDeviceFormatProperties2KHR, VKE_NONE },
    { "vkGetPhysicalDeviceFormatProperties2KHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceFormatProperties2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceFormatProperties2, VKI_vkGetPhysicalDeviceFormatProperties2, VKE_KHR_get_physical_device_properties2 },
    { "vkGetPhysicalDeviceFragmentShadingRatesKHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceFragmentShadingRatesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceFragmentShadingRatesKHR, VKI_vkGetPhysicalDeviceFragmentShadingRatesKHR, VKE_NONE },
    { "vkGetPhysicalDeviceImageFormatProperties", (PFN_vkVoidFunction)vkGetPhysicalDeviceImageFormatProperties, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceImageFormatProperties, VKI_vkGetPhysicalDeviceImageFormatProperties, VKE_NONE },
    { "vkGetPhysicalDeviceImageFormatProperties2", (PFN_vkVoidFunction)vkGetPhysicalDeviceImageFormatProperties2, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceImageFormatProperties2, VKI_vkGetPhysicalDeviceImageFormatProperties2KHR, VKE_NONE },
    { "vkGetPhysicalDeviceImageFormatProperties2KHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceImageFormatProperties2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceImageFormatProperties2, VKI_vkGetPhysicalDeviceImageFormatProperties2, VKE_KHR_get_physical_device_properties2 },
    { "vkGetPhysicalDeviceMemoryProperties", (PFN_vkVoidFunction)vkGetPhysicalDeviceMemoryProperties, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceMemoryProperties, VKI_vkGetPhysicalDeviceMemoryProperties, VKE_NONE },
    { "vkGetPhysicalDeviceMemoryProperties2", (PFN_vkVoidFunction)vkGetPhysicalDeviceMemoryProperties2, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceMemoryProperties2, VKI_vkGetPhysicalDeviceMemoryProperties2KHR, VKE_NONE },
    { "vkGetPhysicalDeviceMemoryProperties2KHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceMemoryProperties2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceMemoryProperties2, VKI_vkGetPhysicalDeviceMemoryProperties2, VKE_KHR_get_physical_device_properties2 },
    { "vkGetPhysicalDeviceMultisamplePropertiesEXT", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceMultisamplePropertiesEXT, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceMultisamplePropertiesEXT, VKI_vkGetPhysicalDeviceMultisamplePropertiesEXT, VKE_NONE },
    { "vkGetPhysicalDeviceOpticalFlowImageFormatsNV", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceOpticalFlowImageFormatsNV, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceOpticalFlowImageFormatsNV, VKI_vkGetPhysicalDeviceOpticalFlowImageFormatsNV, VKE_NONE },
    { "vkGetPhysicalDevicePresentRectanglesKHR", (PFN_vkVoidFunction)vkGetPhysicalDevicePresentRectanglesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDevicePresentRectanglesKHR, VKI_vkGetPhysicalDevicePresentRectanglesKHR, VKE_KHR_surface },
    { "vkGetPhysicalDeviceProperties", (PFN_vkVoidFunction)vkGetPhysicalDeviceProperties, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceProperties, VKI_vkGetPhysicalDeviceProperties, VKE_NONE },
    { "vkGetPhysicalDeviceProperties2", (PFN_vkVoidFunction)vkGetPhysicalDeviceProperties2, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceProperties2, VKI_vkGetPhysicalDeviceProperties2KHR, VKE_NONE },
    { "vkGetPhysicalDeviceProperties2KHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceProperties2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceProperties2, VKI_vkGetPhysicalDeviceProperties2, VKE_KHR_get_physical_device_properties2 },
    { "vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM, VKI_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM, VKE_NONE },
    { "vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM, VKI_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM, VKE_NONE },
    { "vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM, VKI_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM, VKE_NONE },
    { "vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM, VKI_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM, VKE_NONE },
    { "vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR, VKI_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR, VKE_NONE },
    { "vkGetPhysicalDeviceQueueFamilyProperties", (PFN_vkVoidFunction)vkGetPhysicalDeviceQueueFamilyProperties, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceQueueFamilyProperties, VKI_vkGetPhysicalDeviceQueueFamilyProperties, VKE_NONE },
    { "vkGetPhysicalDeviceQueueFamilyProperties2", (PFN_vkVoidFunction)vkGetPhysicalDeviceQueueFamilyProperties2, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceQueueFamilyProperties2, VKI_vkGetPhysicalDeviceQueueFamilyProperties2KHR, VKE_NONE },
    { "vkGetPhysicalDeviceQueueFamilyProperties2KHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceQueueFamilyProperties2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceQueueFamilyProperties2, VKI_vkGetPhysicalDeviceQueueFamilyProperties2, VKE_KHR_get_physical_device_properties2 },
    { "vkGetPhysicalDeviceSparseImageFormatProperties", (PFN_vkVoidFunction)vkGetPhysicalDeviceSparseImageFormatProperties, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSparseImageFormatProperties, VKI_vkGetPhysicalDeviceSparseImageFormatProperties, VKE_NONE },
    { "vkGetPhysicalDeviceSparseImageFormatProperties2", (PFN_vkVoidFunction)vkGetPhysicalDeviceSparseImageFormatProperties2, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSparseImageFormatProperties2, VKI_vkGetPhysicalDeviceSparseImageFormatProperties2KHR, VKE_NONE },
    { "vkGetPhysicalDeviceSparseImageFormatProperties2KHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceSparseImageFormatProperties2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSparseImageFormatProperties2, VKI_vkGetPhysicalDeviceSparseImageFormatProperties2, VKE_KHR_get_physical_device_properties2 },
    { "vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV, VKI_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV, VKE_NONE },
    { "vkGetPhysicalDeviceSurfaceCapabilities2EXT", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceSurfaceCapabilities2EXT, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSurfaceCapabilities2EXT, VKI_vkGetPhysicalDeviceSurfaceCapabilities2EXT, VKE_EXT_display_surface_counter },
    { "vkGetPhysicalDeviceSurfaceCapabilities2KHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceSurfaceCapabilities2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSurfaceCapabilities2KHR, VKI_vkGetPhysicalDeviceSurfaceCapabilities2KHR, VKE_KHR_surface },
    { "vkGetPhysicalDeviceSurfaceCapabilitiesKHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceSurfaceCapabilitiesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSurfaceCapabilitiesKHR, VKI_vkGetPhysicalDeviceSurfaceCapabilitiesKHR, VKE_KHR_surface },
    { "vkGetPhysicalDeviceSurfaceFormats2KHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceSurfaceFormats2KHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSurfaceFormats2KHR, VKI_vkGetPhysicalDeviceSurfaceFormats2KHR, VKE_KHR_surface },
    { "vkGetPhysicalDeviceSurfaceFormatsKHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceSurfaceFormatsKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSurfaceFormatsKHR, VKI_vkGetPhysicalDeviceSurfaceFormatsKHR, VKE_KHR_surface },
    { "vkGetPhysicalDeviceSurfacePresentModes2EXT", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceSurfacePresentModes2EXT, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSurfacePresentModes2EXT, VKI_vkGetPhysicalDeviceSurfacePresentModes2EXT, VKE_NONE },
    { "vkGetPhysicalDeviceSurfacePresentModesKHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceSurfacePresentModesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSurfacePresentModesKHR, VKI_vkGetPhysicalDeviceSurfacePresentModesKHR, VKE_KHR_surface },
    { "vkGetPhysicalDeviceSurfaceSupportKHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceSurfaceSupportKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceSurfaceSupportKHR, VKI_vkGetPhysicalDeviceSurfaceSupportKHR, VKE_KHR_surface },
    { "vkGetPhysicalDeviceToolProperties", (PFN_vkVoidFunction)vkGetPhysicalDeviceToolProperties, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceToolProperties, VKI_vkGetPhysicalDeviceToolPropertiesEXT, VKE_NONE },
    { "vkGetPhysicalDeviceToolPropertiesEXT", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceToolPropertiesEXT, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceToolProperties, VKI_vkGetPhysicalDeviceToolProperties, VKE_NONE },
    { "vkGetPhysicalDeviceVideoCapabilitiesKHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceVideoCapabilitiesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceVideoCapabilitiesKHR, VKI_vkGetPhysicalDeviceVideoCapabilitiesKHR, VKE_NONE },
    { "vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR, VKI_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR, VKE_NONE },
    { "vkGetPhysicalDeviceVideoFormatPropertiesKHR", (PFN_vkVoidFunction)trampoline_vkGetPhysicalDeviceVideoFormatPropertiesKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceVideoFormatPropertiesKHR, VKI_vkGetPhysicalDeviceVideoFormatPropertiesKHR, VKE_NONE },
    { "vkGetPhysicalDeviceWin32PresentationSupportKHR", (PFN_vkVoidFunction)vkGetPhysicalDeviceWin32PresentationSupportKHR, (PFN_vkVoidFunction)terminator_vkGetPhysicalDeviceWin32PresentationSupportKHR, VKI_vkGetPhysicalDeviceWin32PresentationSupportKHR, VKE_KHR_win32_surface },
    { "vkGetWinrtDisplayNV", (PFN_vkVoidFunction)trampoline_vkGetWinrtDisplayNV, (PFN_vkVoidFunction)terminator_vkGetWinrtDisplayNV, VKI_vkGetWinrtDisplayNV, VKE_NONE },
    { "vkReleaseDisplayEXT", (PFN_vkVoidFunction)trampoline_vkReleaseDisplayEXT, (PFN_vkVoidFunction)terminator_vkReleaseDisplayEXT, VKI_vkReleaseDisplayEXT, VKE_EXT_direct_mode_display },
    { "vkSubmitDebugUtilsMessageEXT", (PFN_vkVoidFunction)trampoline_vkSubmitDebugUtilsMessageEXT, (PFN_vkVoidFunction)terminator_vkSubmitDebugUtilsMessageEXT, VKI_vkSubmitDebugUtilsMessageEXT, VKE_EXT_debug_utils },
};

const struct vk_function vk_device_functions[VKD_COUNT] =
{
    { "vkAcquireFullScreenExclusiveModeEXT", (PFN_vkVoidFunction)trampoline_vkAcquireFullScreenExclusiveModeEXT, NULL, VKD_vkAcquireFullScreenExclusiveModeEXT, VKE_NONE },
    { "vkAcquireNextImage2KHR", (PFN_vkVoidFunction)vkAcquireNextImage2KHR, NULL, VKD_vkAcquireNextImage2KHR, VKE_NONE },
    { "vkAcquireNextImageKHR", (PFN_vkVoidFunction)vkAcquireNextImageKHR, NULL, VKD_vkAcquireNextImageKHR, VKE_NONE },
    { "vkAcquirePerformanceConfigurationINTEL", (PFN_vkVoidFunction)trampoline_vkAcquirePerformanceConfigurationINTEL, NULL, VKD_vkAcquirePerformanceConfigurationINTEL, VKE_NONE },
    { "vkAcquireProfilingLockKHR", (PFN_vkVoidFunction)trampoline_vkAcquireProfilingLockKHR, NULL, VKD_vkAcquireProfilingLockKHR, VKE_NONE },
    { "vkAllocateCommandBuffers", (PFN_vkVoidFunction)vkAllocateCommandBuffers, NULL, VKD_vkAllocateCommandBuffers, VKE_NONE },
    { "vkAllocateDescriptorSets", (PFN_vkVoidFunction)vkAllocateDescriptorSets, NULL, VKD_vkAllocateDescriptorSets, VKE_NONE },
    { "vkAllocateMemory", (PFN_vkVoidFunction)vkAllocateMemory, NULL, VKD_vkAllocateMemory, VKE_NONE },
    { "vkAntiLagUpdateAMD", (PFN_vkVoidFunction)trampoline_vkAntiLagUpdateAMD, NULL, VKD_vkAntiLagUpdateAMD, VKE_NONE },
    { "vkBeginCommandBuffer", (PFN_vkVoidFunction)vkBeginCommandBuffer, NULL, VKD_vkBeginCommandBuffer, VKE_NONE },
    { "vkBindAccelerationStructureMemoryNV", (PFN_vkVoidFunction)trampoline_vkBindAccelerationStructureMemoryNV, NULL, VKD_vkBindAccelerationStructureMemoryNV, VKE_NONE },
    { "vkBindBufferMemory", (PFN_vkVoidFunction)vkBindBufferMemory, NULL, VKD_vkBindBufferMemory, VKE_NONE },
    { "vkBindBufferMemory2", (PFN_vkVoidFunction)vkBindBufferMemory2, NULL, VKD_vkBindBufferMemory2, VKE_NONE },
    { "vkBindBufferMemory2KHR", (PFN_vkVoidFunction)trampoline_vkBindBufferMemory2KHR, NULL, VKD_vkBindBufferMemory2KHR, VKE_NONE },
    { "vkBindDataGraphPipelineSessionMemoryARM", (PFN_vkVoidFunction)trampoline_vkBindDataGraphPipelineSessionMemoryARM, NULL, VKD_vkBindDataGraphPipelineSessionMemoryARM, VKE_NONE },
    { "vkBindImageMemory", (PFN_vkVoidFunction)vkBindImageMemory, NULL, VKD_vkBindImageMemory, VKE_NONE },
    { "vkBindImageMemory2", (PFN_vkVoidFunction)vkBindImageMemory2, NULL, VKD_vkBindImageMemory2, VKE_NONE },
    { "vkBindImageMemory2KHR", (PFN_vkVoidFunction)trampoline_vkBindImageMemory2KHR, NULL, VKD_vkBindImageMemory2KHR, VKE_NONE },
    { "vkBindOpticalFlowSessionImageNV", (PFN_vkVoidFunction)trampoline_vkBindOpticalFlowSessionImageNV, NULL, VKD_vkBindOpticalFlowSessionImageNV, VKE_NONE },
    { "vkBindTensorMemoryARM", (PFN_vkVoidFunction)trampoline_vkBindTensorMemoryARM, NULL, VKD_vkBindTensorMemoryARM, VKE_NONE },
    { "vkBindVideoSessionMemoryKHR", (PFN_vkVoidFunction)trampoline_vkBindVideoSessionMemoryKHR, NULL, VKD_vkBindVideoSessionMemoryKHR, VKE_NONE },
    { "vkBuildAccelerationStructuresKHR", (PFN_vkVoidFunction)trampoline_vkBuildAccelerationStructuresKHR, NULL, VKD_vkBuildAccelerationStructuresKHR, VKE_NONE },
    { "vkBuildMicromapsEXT", (PFN_vkVoidFunction)trampoline_vkBuildMicromapsEXT, NULL, VKD_vkBuildMicromapsEXT, VKE_NONE },
    { "vkClearShaderInstrumentationMetricsARM", (PFN_vkVoidFunction)trampoline_vkClearShaderInstrumentationMetricsARM, NULL, VKD_vkClearShaderInstrumentationMetricsARM, VKE_NONE },
    { "vkCmdBeginConditionalRendering2EXT", (PFN_vkVoidFunction)trampoline_vkCmdBeginConditionalRendering2EXT, NULL, VKD_vkCmdBeginConditionalRendering2EXT, VKE_NONE },
    { "vkCmdBeginConditionalRenderingEXT", (PFN_vkVoidFunction)trampoline_vkCmdBeginConditionalRenderingEXT, NULL, VKD_vkCmdBeginConditionalRenderingEXT, VKE_NONE },
    { "vkCmdBeginCustomResolveEXT", (PFN_vkVoidFunction)trampoline_vkCmdBeginCustomResolveEXT, NULL, VKD_vkCmdBeginCustomResolveEXT, VKE_NONE },
    { "vkCmdBeginDebugUtilsLabelEXT", (PFN_vkVoidFunction)trampoline_vkCmdBeginDebugUtilsLabelEXT, (PFN_vkVoidFunction)terminator_vkCmdBeginDebugUtilsLabelEXT, VKD_vkCmdBeginDebugUtilsLabelEXT, VKE_EXT_debug_utils },
    { "vkCmdBeginGpaSampleAMD", (PFN_vkVoidFunction)trampoline_vkCmdBeginGpaSampleAMD, NULL, VKD_vkCmdBeginGpaSampleAMD, VKE_NONE },
    { "vkCmdBeginGpaSessionAMD", (PFN_vkVoidFunction)trampoline_vkCmdBeginGpaSessionAMD, NULL, VKD_vkCmdBeginGpaSessionAMD, VKE_NONE },
    { "vkCmdBeginPerTileExecutionQCOM", (PFN_vkVoidFunction)trampoline_vkCmdBeginPerTileExecutionQCOM, NULL, VKD_vkCmdBeginPerTileExecutionQCOM, VKE_NONE },
    { "vkCmdBeginQuery", (PFN_vkVoidFunction)vkCmdBeginQuery, NULL, VKD_vkCmdBeginQuery, VKE_NONE },
    { "vkCmdBeginQueryIndexedEXT", (PFN_vkVoidFunction)trampoline_vkCmdBeginQueryIndexedEXT, NULL, VKD_vkCmdBeginQueryIndexedEXT, VKE_NONE },
    { "vkCmdBeginRenderPass", (PFN_vkVoidFunction)vkCmdBeginRenderPass, NULL, VKD_vkCmdBeginRenderPass, VKE_NONE },
    { "vkCmdBeginRenderPass2", (PFN_vkVoidFunction)vkCmdBeginRenderPass2, NULL, VKD_vkCmdBeginRenderPass2, VKE_NONE },
    { "vkCmdBeginRenderPass2KHR", (PFN_vkVoidFunction)trampoline_vkCmdBeginRenderPass2KHR, NULL, VKD_vkCmdBeginRenderPass2KHR, VKE_NONE },
    { "vkCmdBeginRendering", (PFN_vkVoidFunction)vkCmdBeginRendering, NULL, VKD_vkCmdBeginRendering, VKE_NONE },
    { "vkCmdBeginRenderingKHR", (PFN_vkVoidFunction)trampoline_vkCmdBeginRenderingKHR, NULL, VKD_vkCmdBeginRenderingKHR, VKE_NONE },
    { "vkCmdBeginShaderInstrumentationARM", (PFN_vkVoidFunction)trampoline_vkCmdBeginShaderInstrumentationARM, NULL, VKD_vkCmdBeginShaderInstrumentationARM, VKE_NONE },
    { "vkCmdBeginTransformFeedback2EXT", (PFN_vkVoidFunction)trampoline_vkCmdBeginTransformFeedback2EXT, NULL, VKD_vkCmdBeginTransformFeedback2EXT, VKE_NONE },
    { "vkCmdBeginTransformFeedbackEXT", (PFN_vkVoidFunction)trampoline_vkCmdBeginTransformFeedbackEXT, NULL, VKD_vkCmdBeginTransformFeedbackEXT, VKE_NONE },
    { "vkCmdBeginVideoCodingKHR", (PFN_vkVoidFunction)trampoline_vkCmdBeginVideoCodingKHR, NULL, VKD_vkCmdBeginVideoCodingKHR, VKE_NONE },
    { "vkCmdBindDescriptorBufferEmbeddedSamplers2EXT", (PFN_vkVoidFunction)trampoline_vkCmdBindDescriptorBufferEmbeddedSamplers2EXT, NULL, VKD_vkCmdBindDescriptorBufferEmbeddedSamplers2EXT, VKE_NONE },
    { "vkCmdBindDescriptorBufferEmbeddedSamplersEXT", (PFN_vkVoidFunction)trampoline_vkCmdBindDescriptorBufferEmbeddedSamplersEXT, NULL, VKD_vkCmdBindDescriptorBufferEmbeddedSamplersEXT, VKE_NONE },
    { "vkCmdBindDescriptorBuffersEXT", (PFN_vkVoidFunction)trampoline_vkCmdBindDescriptorBuffersEXT, NULL, VKD_vkCmdBindDescriptorBuffersEXT, VKE_NONE },
    { "vkCmdBindDescriptorSets", (PFN_vkVoidFunction)vkCmdBindDescriptorSets, NULL, VKD_vkCmdBindDescriptorSets, VKE_NONE },
    { "vkCmdBindDescriptorSets2", (PFN_vkVoidFunction)vkCmdBindDescriptorSets2, NULL, VKD_vkCmdBindDescriptorSets2, VKE_NONE },
    { "vkCmdBindDescriptorSets2KHR", (PFN_vkVoidFunction)trampoline_vkCmdBindDescriptorSets2KHR, NULL, VKD_vkCmdBindDescriptorSets2KHR, VKE_NONE },
    { "vkCmdBindIndexBuffer", (PFN_vkVoidFunction)vkCmdBindIndexBuffer, NULL, VKD_vkCmdBindIndexBuffer, VKE_NONE },
    { "vkCmdBindIndexBuffer2", (PFN_vkVoidFunction)vkCmdBindIndexBuffer2, NULL, VKD_vkCmdBindIndexBuffer2, VKE_NONE },
    { "vkCmdBindIndexBuffer2KHR", (PFN_vkVoidFunction)trampoline_vkCmdBindIndexBuffer2KHR, NULL, VKD_vkCmdBindIndexBuffer2KHR, VKE_NONE },
    { "vkCmdBindIndexBuffer3KHR", (PFN_vkVoidFunction)trampoline_vkCmdBindIndexBuffer3KHR, NULL, VKD_vkCmdBindIndexBuffer3KHR, VKE_NONE },
    { "vkCmdBindInvocationMaskHUAWEI", (PFN_vkVoidFunction)trampoline_vkCmdBindInvocationMaskHUAWEI, NULL, VKD_vkCmdBindInvocationMaskHUAWEI, VKE_NONE },
    { "vkCmdBindPipeline", (PFN_vkVoidFunction)vkCmdBindPipeline, NULL, VKD_vkCmdBindPipeline, VKE_NONE },
    { "vkCmdBindPipelineShaderGroupNV", (PFN_vkVoidFunction)trampoline_vkCmdBindPipelineShaderGroupNV, NULL, VKD_vkCmdBindPipelineShaderGroupNV, VKE_NONE },
    { "vkCmdBindResourceHeapEXT", (PFN_vkVoidFunction)trampoline_vkCmdBindResourceHeapEXT, NULL, VKD_vkCmdBindResourceHeapEXT, VKE_NONE },
    { "vkCmdBindSamplerHeapEXT", (PFN_vkVoidFunction)trampoline_vkCmdBindSamplerHeapEXT, NULL, VKD_vkCmdBindSamplerHeapEXT, VKE_NONE },
    { "vkCmdBindShadersEXT", (PFN_vkVoidFunction)trampoline_vkCmdBindShadersEXT, NULL, VKD_vkCmdBindShadersEXT, VKE_NONE },
    { "vkCmdBindShadingRateImageNV", (PFN_vkVoidFunction)trampoline_vkCmdBindShadingRateImageNV, NULL, VKD_vkCmdBindShadingRateImageNV, VKE_NONE },
    { "vkCmdBindTileMemoryQCOM", (PFN_vkVoidFunction)trampoline_vkCmdBindTileMemoryQCOM, NULL, VKD_vkCmdBindTileMemoryQCOM, VKE_NONE },
    { "vkCmdBindTransformFeedbackBuffers2EXT", (PFN_vkVoidFunction)trampoline_vkCmdBindTransformFeedbackBuffers2EXT, NULL, VKD_vkCmdBindTransformFeedbackBuffers2EXT, VKE_NONE },
    { "vkCmdBindTransformFeedbackBuffersEXT", (PFN_vkVoidFunction)trampoline_vkCmdBindTransformFeedbackBuffersEXT, NULL, VKD_vkCmdBindTransformFeedbackBuffersEXT, VKE_NONE },
    { "vkCmdBindVertexBuffers", (PFN_vkVoidFunction)vkCmdBindVertexBuffers, NULL, VKD_vkCmdBindVertexBuffers, VKE_NONE },
    { "vkCmdBindVertexBuffers2", (PFN_vkVoidFunction)vkCmdBindVertexBuffers2, NULL, VKD_vkCmdBindVertexBuffers2, VKE_NONE },
    { "vkCmdBindVertexBuffers2EXT", (PFN_vkVoidFunction)trampoline_vkCmdBindVertexBuffers2EXT, NULL, VKD_vkCmdBindVertexBuffers2EXT, VKE_NONE },
    { "vkCmdBindVertexBuffers3KHR", (PFN_vkVoidFunction)trampoline_vkCmdBindVertexBuffers3KHR, NULL, VKD_vkCmdBindVertexBuffers3KHR, VKE_NONE },
    { "vkCmdBlitImage", (PFN_vkVoidFunction)vkCmdBlitImage, NULL, VKD_vkCmdBlitImage, VKE_NONE },
    { "vkCmdBlitImage2", (PFN_vkVoidFunction)vkCmdBlitImage2, NULL, VKD_vkCmdBlitImage2, VKE_NONE },
    { "vkCmdBlitImage2KHR", (PFN_vkVoidFunction)trampoline_vkCmdBlitImage2KHR, NULL, VKD_vkCmdBlitImage2KHR, VKE_NONE },
    { "vkCmdBuildAccelerationStructureNV", (PFN_vkVoidFunction)trampoline_vkCmdBuildAccelerationStructureNV, NULL, VKD_vkCmdBuildAccelerationStructureNV, VKE_NONE },
    { "vkCmdBuildAccelerationStructuresIndirectKHR", (PFN_vkVoidFunction)trampoline_vkCmdBuildAccelerationStructuresIndirectKHR, NULL, VKD_vkCmdBuildAccelerationStructuresIndirectKHR, VKE_NONE },
    { "vkCmdBuildAccelerationStructuresKHR", (PFN_vkVoidFunction)trampoline_vkCmdBuildAccelerationStructuresKHR, NULL, VKD_vkCmdBuildAccelerationStructuresKHR, VKE_NONE },
    { "vkCmdBuildClusterAccelerationStructureIndirectNV", (PFN_vkVoidFunction)trampoline_vkCmdBuildClusterAccelerationStructureIndirectNV, NULL, VKD_vkCmdBuildClusterAccelerationStructureIndirectNV, VKE_NONE },
    { "vkCmdBuildMicromapsEXT", (PFN_vkVoidFunction)trampoline_vkCmdBuildMicromapsEXT, NULL, VKD_vkCmdBuildMicromapsEXT, VKE_NONE },
    { "vkCmdBuildPartitionedAccelerationStructuresNV", (PFN_vkVoidFunction)trampoline_vkCmdBuildPartitionedAccelerationStructuresNV, NULL, VKD_vkCmdBuildPartitionedAccelerationStructuresNV, VKE_NONE },
    { "vkCmdClearAttachments", (PFN_vkVoidFunction)vkCmdClearAttachments, NULL, VKD_vkCmdClearAttachments, VKE_NONE },
    { "vkCmdClearColorImage", (PFN_vkVoidFunction)vkCmdClearColorImage, NULL, VKD_vkCmdClearColorImage, VKE_NONE },
    { "vkCmdClearDepthStencilImage", (PFN_vkVoidFunction)vkCmdClearDepthStencilImage, NULL, VKD_vkCmdClearDepthStencilImage, VKE_NONE },
    { "vkCmdControlVideoCodingKHR", (PFN_vkVoidFunction)trampoline_vkCmdControlVideoCodingKHR, NULL, VKD_vkCmdControlVideoCodingKHR, VKE_NONE },
    { "vkCmdConvertCooperativeVectorMatrixNV", (PFN_vkVoidFunction)trampoline_vkCmdConvertCooperativeVectorMatrixNV, NULL, VKD_vkCmdConvertCooperativeVectorMatrixNV, VKE_NONE },
    { "vkCmdCopyAccelerationStructureKHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyAccelerationStructureKHR, NULL, VKD_vkCmdCopyAccelerationStructureKHR, VKE_NONE },
    { "vkCmdCopyAccelerationStructureNV", (PFN_vkVoidFunction)trampoline_vkCmdCopyAccelerationStructureNV, NULL, VKD_vkCmdCopyAccelerationStructureNV, VKE_NONE },
    { "vkCmdCopyAccelerationStructureToMemoryKHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyAccelerationStructureToMemoryKHR, NULL, VKD_vkCmdCopyAccelerationStructureToMemoryKHR, VKE_NONE },
    { "vkCmdCopyBuffer", (PFN_vkVoidFunction)vkCmdCopyBuffer, NULL, VKD_vkCmdCopyBuffer, VKE_NONE },
    { "vkCmdCopyBuffer2", (PFN_vkVoidFunction)vkCmdCopyBuffer2, NULL, VKD_vkCmdCopyBuffer2, VKE_NONE },
    { "vkCmdCopyBuffer2KHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyBuffer2KHR, NULL, VKD_vkCmdCopyBuffer2KHR, VKE_NONE },
    { "vkCmdCopyBufferToImage", (PFN_vkVoidFunction)vkCmdCopyBufferToImage, NULL, VKD_vkCmdCopyBufferToImage, VKE_NONE },
    { "vkCmdCopyBufferToImage2", (PFN_vkVoidFunction)vkCmdCopyBufferToImage2, NULL, VKD_vkCmdCopyBufferToImage2, VKE_NONE },
    { "vkCmdCopyBufferToImage2KHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyBufferToImage2KHR, NULL, VKD_vkCmdCopyBufferToImage2KHR, VKE_NONE },
    { "vkCmdCopyGpaSessionResultsAMD", (PFN_vkVoidFunction)trampoline_vkCmdCopyGpaSessionResultsAMD, NULL, VKD_vkCmdCopyGpaSessionResultsAMD, VKE_NONE },
    { "vkCmdCopyImage", (PFN_vkVoidFunction)vkCmdCopyImage, NULL, VKD_vkCmdCopyImage, VKE_NONE },
    { "vkCmdCopyImage2", (PFN_vkVoidFunction)vkCmdCopyImage2, NULL, VKD_vkCmdCopyImage2, VKE_NONE },
    { "vkCmdCopyImage2KHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyImage2KHR, NULL, VKD_vkCmdCopyImage2KHR, VKE_NONE },
    { "vkCmdCopyImageToBuffer", (PFN_vkVoidFunction)vkCmdCopyImageToBuffer, NULL, VKD_vkCmdCopyImageToBuffer, VKE_NONE },
    { "vkCmdCopyImageToBuffer2", (PFN_vkVoidFunction)vkCmdCopyImageToBuffer2, NULL, VKD_vkCmdCopyImageToBuffer2, VKE_NONE },
    { "vkCmdCopyImageToBuffer2KHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyImageToBuffer2KHR, NULL, VKD_vkCmdCopyImageToBuffer2KHR, VKE_NONE },
    { "vkCmdCopyImageToMemoryKHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyImageToMemoryKHR, NULL, VKD_vkCmdCopyImageToMemoryKHR, VKE_NONE },
    { "vkCmdCopyMemoryIndirectKHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyMemoryIndirectKHR, NULL, VKD_vkCmdCopyMemoryIndirectKHR, VKE_NONE },
    { "vkCmdCopyMemoryIndirectNV", (PFN_vkVoidFunction)trampoline_vkCmdCopyMemoryIndirectNV, NULL, VKD_vkCmdCopyMemoryIndirectNV, VKE_NONE },
    { "vkCmdCopyMemoryKHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyMemoryKHR, NULL, VKD_vkCmdCopyMemoryKHR, VKE_NONE },
    { "vkCmdCopyMemoryToAccelerationStructureKHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyMemoryToAccelerationStructureKHR, NULL, VKD_vkCmdCopyMemoryToAccelerationStructureKHR, VKE_NONE },
    { "vkCmdCopyMemoryToImageIndirectKHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyMemoryToImageIndirectKHR, NULL, VKD_vkCmdCopyMemoryToImageIndirectKHR, VKE_NONE },
    { "vkCmdCopyMemoryToImageIndirectNV", (PFN_vkVoidFunction)trampoline_vkCmdCopyMemoryToImageIndirectNV, NULL, VKD_vkCmdCopyMemoryToImageIndirectNV, VKE_NONE },
    { "vkCmdCopyMemoryToImageKHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyMemoryToImageKHR, NULL, VKD_vkCmdCopyMemoryToImageKHR, VKE_NONE },
    { "vkCmdCopyMemoryToMicromapEXT", (PFN_vkVoidFunction)trampoline_vkCmdCopyMemoryToMicromapEXT, NULL, VKD_vkCmdCopyMemoryToMicromapEXT, VKE_NONE },
    { "vkCmdCopyMicromapEXT", (PFN_vkVoidFunction)trampoline_vkCmdCopyMicromapEXT, NULL, VKD_vkCmdCopyMicromapEXT, VKE_NONE },
    { "vkCmdCopyMicromapToMemoryEXT", (PFN_vkVoidFunction)trampoline_vkCmdCopyMicromapToMemoryEXT, NULL, VKD_vkCmdCopyMicromapToMemoryEXT, VKE_NONE },
    { "vkCmdCopyQueryPoolResults", (PFN_vkVoidFunction)vkCmdCopyQueryPoolResults, NULL, VKD_vkCmdCopyQueryPoolResults, VKE_NONE },
    { "vkCmdCopyQueryPoolResultsToMemoryKHR", (PFN_vkVoidFunction)trampoline_vkCmdCopyQueryPoolResultsToMemoryKHR, NULL, VKD_vkCmdCopyQueryPoolResultsToMemoryKHR, VKE_NONE },
    { "vkCmdCopyTensorARM", (PFN_vkVoidFunction)trampoline_vkCmdCopyTensorARM, NULL, VKD_vkCmdCopyTensorARM, VKE_NONE },
    { "vkCmdCuLaunchKernelNVX", (PFN_vkVoidFunction)trampoline_vkCmdCuLaunchKernelNVX, NULL, VKD_vkCmdCuLaunchKernelNVX, VKE_NONE },
    { "vkCmdDebugMarkerBeginEXT", (PFN_vkVoidFunction)trampoline_vkCmdDebugMarkerBeginEXT, NULL, VKD_vkCmdDebugMarkerBeginEXT, VKE_NONE },
    { "vkCmdDebugMarkerEndEXT", (PFN_vkVoidFunction)trampoline_vkCmdDebugMarkerEndEXT, NULL, VKD_vkCmdDebugMarkerEndEXT, VKE_NONE },
    { "vkCmdDebugMarkerInsertEXT", (PFN_vkVoidFunction)trampoline_vkCmdDebugMarkerInsertEXT, NULL, VKD_vkCmdDebugMarkerInsertEXT, VKE_NONE },
    { "vkCmdDecodeVideoKHR", (PFN_vkVoidFunction)trampoline_vkCmdDecodeVideoKHR, NULL, VKD_vkCmdDecodeVideoKHR, VKE_NONE },
    { "vkCmdDecompressMemoryEXT", (PFN_vkVoidFunction)trampoline_vkCmdDecompressMemoryEXT, NULL, VKD_vkCmdDecompressMemoryEXT, VKE_NONE },
    { "vkCmdDecompressMemoryIndirectCountEXT", (PFN_vkVoidFunction)trampoline_vkCmdDecompressMemoryIndirectCountEXT, NULL, VKD_vkCmdDecompressMemoryIndirectCountEXT, VKE_NONE },
    { "vkCmdDecompressMemoryIndirectCountNV", (PFN_vkVoidFunction)trampoline_vkCmdDecompressMemoryIndirectCountNV, NULL, VKD_vkCmdDecompressMemoryIndirectCountNV, VKE_NONE },
    { "vkCmdDecompressMemoryNV", (PFN_vkVoidFunction)trampoline_vkCmdDecompressMemoryNV, NULL, VKD_vkCmdDecompressMemoryNV, VKE_NONE },
    { "vkCmdDispatch", (PFN_vkVoidFunction)vkCmdDispatch, NULL, VKD_vkCmdDispatch, VKE_NONE },
    { "vkCmdDispatchBase", (PFN_vkVoidFunction)vkCmdDispatchBase, NULL, VKD_vkCmdDispatchBase, VKE_NONE },
    { "vkCmdDispatchBaseKHR", (PFN_vkVoidFunction)trampoline_vkCmdDispatchBaseKHR, NULL, VKD_vkCmdDispatchBaseKHR, VKE_NONE },
    { "vkCmdDispatchDataGraphARM", (PFN_vkVoidFunction)trampoline_vkCmdDispatchDataGraphARM, NULL, VKD_vkCmdDispatchDataGraphARM, VKE_NONE },
    { "vkCmdDispatchIndirect", (PFN_vkVoidFunction)vkCmdDispatchIndirect, NULL, VKD_vkCmdDispatchIndirect, VKE_NONE },
    { "vkCmdDispatchIndirect2KHR", (PFN_vkVoidFunction)trampoline_vkCmdDispatchIndirect2KHR, NULL, VKD_vkCmdDispatchIndirect2KHR, VKE_NONE },
    { "vkCmdDispatchTileQCOM", (PFN_vkVoidFunction)trampoline_vkCmdDispatchTileQCOM, NULL, VKD_vkCmdDispatchTileQCOM, VKE_NONE },
    { "vkCmdDraw", (PFN_vkVoidFunction)vkCmdDraw, NULL, VKD_vkCmdDraw, VKE_NONE },
    { "vkCmdDrawClusterHUAWEI", (PFN_vkVoidFunction)trampoline_vkCmdDrawClusterHUAWEI, NULL, VKD_vkCmdDrawClusterHUAWEI, VKE_NONE },
    { "vkCmdDrawClusterIndirectHUAWEI", (PFN_vkVoidFunction)trampoline_vkCmdDrawClusterIndirectHUAWEI, NULL, VKD_vkCmdDrawClusterIndirectHUAWEI, VKE_NONE },
    { "vkCmdDrawIndexed", (PFN_vkVoidFunction)vkCmdDrawIndexed, NULL, VKD_vkCmdDrawIndexed, VKE_NONE },
    { "vkCmdDrawIndexedIndirect", (PFN_vkVoidFunction)vkCmdDrawIndexedIndirect, NULL, VKD_vkCmdDrawIndexedIndirect, VKE_NONE },
    { "vkCmdDrawIndexedIndirect2KHR", (PFN_vkVoidFunction)trampoline_vkCmdDrawIndexedIndirect2KHR, NULL, VKD_vkCmdDrawIndexedIndirect2KHR, VKE_NONE },
    { "vkCmdDrawIndexedIndirectCount", (PFN_vkVoidFunction)vkCmdDrawIndexedIndirectCount, NULL, VKD_vkCmdDrawIndexedIndirectCount, VKE_NONE },
    { "vkCmdDrawIndexedIndirectCount2KHR", (PFN_vkVoidFunction)trampoline_vkCmdDrawIndexedIndirectCount2KHR, NULL, VKD_vkCmdDrawIndexedIndirectCount2KHR, VKE_NONE },
    { "vkCmdDrawIndexedIndirectCountAMD", (PFN_vkVoidFunction)trampoline_vkCmdDrawIndexedIndirectCountAMD, NULL, VKD_vkCmdDrawIndexedIndirectCountAMD, VKE_NONE },
    { "vkCmdDrawIndexedIndirectCountKHR", (PFN_vkVoidFunction)trampoline_vkCmdDrawIndexedIndirectCountKHR, NULL, VKD_vkCmdDrawIndexedIndirectCountKHR, VKE_NONE },
    { "vkCmdDrawIndirect", (PFN_vkVoidFunction)vkCmdDrawIndirect, NULL, VKD_vkCmdDrawIndirect, VKE_NONE },
    { "vkCmdDrawIndirect2KHR", (PFN_vkVoidFunction)trampoline_vkCmdDrawIndirect2KHR, NULL, VKD_vkCmdDrawIndirect2KHR, VKE_NONE },
    { "vkCmdDrawIndirectByteCount2EXT", (PFN_vkVoidFunction)trampoline_vkCmdDrawIndirectByteCount2EXT, NULL, VKD_vkCmdDrawIndirectByteCount2EXT, VKE_NONE },
    { "vkCmdDrawIndirectByteCountEXT", (PFN_vkVoidFunction)trampoline_vkCmdDrawIndirectByteCountEXT, NULL, VKD_vkCmdDrawIndirectByteCountEXT, VKE_NONE },
    { "vkCmdDrawIndirectCount", (PFN_vkVoidFunction)vkCmdDrawIndirectCount, NULL, VKD_vkCmdDrawIndirectCount, VKE_NONE },
    { "vkCmdDrawIndirectCount2KHR", (PFN_vkVoidFunction)trampoline_vkCmdDrawIndirectCount2KHR, NULL, VKD_vkCmdDrawIndirectCount2KHR, VKE_NONE },
    { "vkCmdDrawIndirectCountAMD", (PFN_vkVoidFunction)trampoline_vkCmdDrawIndirectCountAMD, NULL, VKD_vkCmdDrawIndirectCountAMD, VKE_NONE },
    { "vkCmdDrawIndirectCountKHR", (PFN_vkVoidFunction)trampoline_vkCmdDrawIndirectCountKHR, NULL, VKD_vkCmdDrawIndirectCountKHR, VKE_NONE },
    { "vkCmdDrawMeshTasksEXT", (PFN_vkVoidFunction)trampoline_vkCmdDrawMeshTasksEXT, NULL, VKD_vkCmdDrawMeshTasksEXT, VKE_NONE },
    { "vkCmdDrawMeshTasksIndirect2EXT", (PFN_vkVoidFunction)trampoline_vkCmdDrawMeshTasksIndirect2EXT, NULL, VKD_vkCmdDrawMeshTasksIndirect2EXT, VKE_NONE },
    { "vkCmdDrawMeshTasksIndirectCount2EXT", (PFN_vkVoidFunction)trampoline_vkCmdDrawMeshTasksIndirectCount2EXT, NULL, VKD_vkCmdDrawMeshTasksIndirectCount2EXT, VKE_NONE },
    { "vkCmdDrawMeshTasksIndirectCountEXT", (PFN_vkVoidFunction)trampoline_vkCmdDrawMeshTasksIndirectCountEXT, NULL, VKD_vkCmdDrawMeshTasksIndirectCountEXT, VKE_NONE },
    { "vkCmdDrawMeshTasksIndirectCountNV", (PFN_vkVoidFunction)trampoline_vkCmdDrawMeshTasksIndirectCountNV, NULL, VKD_vkCmdDrawMeshTasksIndirectCountNV, VKE_NONE },
    { "vkCmdDrawMeshTasksIndirectEXT", (PFN_vkVoidFunction)trampoline_vkCmdDrawMeshTasksIndirectEXT, NULL, VKD_vkCmdDrawMeshTasksIndirectEXT, VKE_NONE },
    { "vkCmdDrawMeshTasksIndirectNV", (PFN_vkVoidFunction)trampoline_vkCmdDrawMeshTasksIndirectNV, NULL, VKD_vkCmdDrawMeshTasksIndirectNV, VKE_NONE },
    { "vkCmdDrawMeshTasksNV", (PFN_vkVoidFunction)trampoline_vkCmdDrawMeshTasksNV, NULL, VKD_vkCmdDrawMeshTasksNV, VKE_NONE },
    { "vkCmdDrawMultiEXT", (PFN_vkVoidFunction)trampoline_vkCmdDrawMultiEXT, NULL, VKD_vkCmdDrawMultiEXT, VKE_NONE },
    { "vkCmdDrawMultiIndexedEXT", (PFN_vkVoidFunction)trampoline_vkCmdDrawMultiIndexedEXT, NULL, VKD_vkCmdDrawMultiIndexedEXT, VKE_NONE },
    { "vkCmdEncodeVideoKHR", (PFN_vkVoidFunction)trampoline_vkCmdEncodeVideoKHR, NULL, VKD_vkCmdEncodeVideoKHR, VKE_NONE },
    { "vkCmdEndConditionalRenderingEXT", (PFN_vkVoidFunction)trampoline_vkCmdEndConditionalRenderingEXT, NULL, VKD_vkCmdEndConditionalRenderingEXT, VKE_NONE },
    { "vkCmdEndDebugUtilsLabelEXT", (PFN_vkVoidFunction)trampoline_vkCmdEndDebugUtilsLabelEXT, (PFN_vkVoidFunction)terminator_vkCmdEndDebugUtilsLabelEXT, VKD_vkCmdEndDebugUtilsLabelEXT, VKE_EXT_debug_utils },
    { "vkCmdEndGpaSampleAMD", (PFN_vkVoidFunction)trampoline_vkCmdEndGpaSampleAMD, NULL, VKD_vkCmdEndGpaSampleAMD, VKE_NONE },
    { "vkCmdEndGpaSessionAMD", (PFN_vkVoidFunction)trampoline_vkCmdEndGpaSessionAMD, NULL, VKD_vkCmdEndGpaSessionAMD, VKE_NONE },
    { "vkCmdEndPerTileExecutionQCOM", (PFN_vkVoidFunction)trampoline_vkCmdEndPerTileExecutionQCOM, NULL, VKD_vkCmdEndPerTileExecutionQCOM, VKE_NONE },
    { "vkCmdEndQuery", (PFN_vkVoidFunction)vkCmdEndQuery, NULL, VKD_vkCmdEndQuery, VKE_NONE },
    { "vkCmdEndQueryIndexedEXT", (PFN_vkVoidFunction)trampoline_vkCmdEndQueryIndexedEXT, NULL, VKD_vkCmdEndQueryIndexedEXT, VKE_NONE },
    { "vkCmdEndRenderPass", (PFN_vkVoidFunction)vkCmdEndRenderPass, NULL, VKD_vkCmdEndRenderPass, VKE_NONE },
    { "vkCmdEndRenderPass2", (PFN_vkVoidFunction)vkCmdEndRenderPass2, NULL, VKD_vkCmdEndRenderPass2, VKE_NONE },
    { "vkCmdEndRenderPass2KHR", (PFN_vkVoidFunction)trampoline_vkCmdEndRenderPass2KHR, NULL, VKD_vkCmdEndRenderPass2KHR, VKE_NONE },
    { "vkCmdEndRendering", (PFN_vkVoidFunction)vkCmdEndRendering, NULL, VKD_vkCmdEndRendering, VKE_NONE },
    { "vkCmdEndRendering2EXT", (PFN_vkVoidFunction)trampoline_vkCmdEndRendering2EXT, NULL, VKD_vkCmdEndRendering2EXT, VKE_NONE },
    { "vkCmdEndRendering2KHR", (PFN_vkVoidFunction)trampoline_vkCmdEndRendering2KHR, NULL, VKD_vkCmdEndRendering2KHR, VKE_NONE },
    { "vkCmdEndRenderingKHR", (PFN_vkVoidFunction)trampoline_vkCmdEndRenderingKHR, NULL, VKD_vkCmdEndRenderingKHR, VKE_NONE },
    { "vkCmdEndShaderInstrumentationARM", (PFN_vkVoidFunction)trampoline_vkCmdEndShaderInstrumentationARM, NULL, VKD_vkCmdEndShaderInstrumentationARM, VKE_NONE },
    { "vkCmdEndTransformFeedback2EXT", (PFN_vkVoidFunction)trampoline_vkCmdEndTransformFeedback2EXT, NULL, VKD_vkCmdEndTransformFeedback2EXT, VKE_NONE },
    { "vkCmdEndTransformFeedbackEXT", (PFN_vkVoidFunction)trampoline_vkCmdEndTransformFeedbackEXT, NULL, VKD_vkCmdEndTransformFeedbackEXT, VKE_NONE },
    { "vkCmdEndVideoCodingKHR", (PFN_vkVoidFunction)trampoline_vkCmdEndVideoCodingKHR, NULL, VKD_vkCmdEndVideoCodingKHR, VKE_NONE },
    { "vkCmdExecuteCommands", (PFN_vkVoidFunction)vkCmdExecuteCommands, NULL, VKD_vkCmdExecuteCommands, VKE_NONE },
    { "vkCmdExecuteGeneratedCommandsEXT", (PFN_vkVoidFunction)trampoline_vkCmdExecuteGeneratedCommandsEXT, NULL, VKD_vkCmdExecuteGeneratedCommandsEXT, VKE_NONE },
    { "vkCmdExecuteGeneratedCommandsNV", (PFN_vkVoidFunction)trampoline_vkCmdExecuteGeneratedCommandsNV, NULL, VKD_vkCmdExecuteGeneratedCommandsNV, VKE_NONE },
    { "vkCmdFillBuffer", (PFN_vkVoidFunction)vkCmdFillBuffer, NULL, VKD_vkCmdFillBuffer, VKE_NONE },
    { "vkCmdFillMemoryKHR", (PFN_vkVoidFunction)trampoline_vkCmdFillMemoryKHR, NULL, VKD_vkCmdFillMemoryKHR, VKE_NONE },
    { "vkCmdInsertDebugUtilsLabelEXT", (PFN_vkVoidFunction)trampoline_vkCmdInsertDebugUtilsLabelEXT, (PFN_vkVoidFunction)terminator_vkCmdInsertDebugUtilsLabelEXT, VKD_vkCmdInsertDebugUtilsLabelEXT, VKE_EXT_debug_utils },
    { "vkCmdNextSubpass", (PFN_vkVoidFunction)vkCmdNextSubpass, NULL, VKD_vkCmdNextSubpass, VKE_NONE },
    { "vkCmdNextSubpass2", (PFN_vkVoidFunction)vkCmdNextSubpass2, NULL, VKD_vkCmdNextSubpass2, VKE_NONE },
    { "vkCmdNextSubpass2KHR", (PFN_vkVoidFunction)trampoline_vkCmdNextSubpass2KHR, NULL, VKD_vkCmdNextSubpass2KHR, VKE_NONE },
    { "vkCmdOpticalFlowExecuteNV", (PFN_vkVoidFunction)trampoline_vkCmdOpticalFlowExecuteNV, NULL, VKD_vkCmdOpticalFlowExecuteNV, VKE_NONE },
    { "vkCmdPipelineBarrier", (PFN_vkVoidFunction)vkCmdPipelineBarrier, NULL, VKD_vkCmdPipelineBarrier, VKE_NONE },
    { "vkCmdPipelineBarrier2", (PFN_vkVoidFunction)vkCmdPipelineBarrier2, NULL, VKD_vkCmdPipelineBarrier2, VKE_NONE },
    { "vkCmdPipelineBarrier2KHR", (PFN_vkVoidFunction)trampoline_vkCmdPipelineBarrier2KHR, NULL, VKD_vkCmdPipelineBarrier2KHR, VKE_NONE },
    { "vkCmdPreprocessGeneratedCommandsEXT", (PFN_vkVoidFunction)trampoline_vkCmdPreprocessGeneratedCommandsEXT, NULL, VKD_vkCmdPreprocessGeneratedCommandsEXT, VKE_NONE },
    { "vkCmdPreprocessGeneratedCommandsNV", (PFN_vkVoidFunction)trampoline_vkCmdPreprocessGeneratedCommandsNV, NULL, VKD_vkCmdPreprocessGeneratedCommandsNV, VKE_NONE },
    { "vkCmdPushConstants", (PFN_vkVoidFunction)vkCmdPushConstants, NULL, VKD_vkCmdPushConstants, VKE_NONE },
    { "vkCmdPushConstants2", (PFN_vkVoidFunction)vkCmdPushConstants2, NULL, VKD_vkCmdPushConstants2, VKE_NONE },
    { "vkCmdPushConstants2KHR", (PFN_vkVoidFunction)trampoline_vkCmdPushConstants2KHR, NULL, VKD_vkCmdPushConstants2KHR, VKE_NONE },
    { "vkCmdPushDataEXT", (PFN_vkVoidFunction)trampoline_vkCmdPushDataEXT, NULL, VKD_vkCmdPushDataEXT, VKE_NONE },
    { "vkCmdPushDescriptorSet", (PFN_vkVoidFunction)vkCmdPushDescriptorSet, NULL, VKD_vkCmdPushDescriptorSet, VKE_NONE },
    { "vkCmdPushDescriptorSet2", (PFN_vkVoidFunction)vkCmdPushDescriptorSet2, NULL, VKD_vkCmdPushDescriptorSet2, VKE_NONE },
    { "vkCmdPushDescriptorSet2KHR", (PFN_vkVoidFunction)trampoline_vkCmdPushDescriptorSet2KHR, NULL, VKD_vkCmdPushDescriptorSet2KHR, VKE_NONE },
    { "vkCmdPushDescriptorSetKHR", (PFN_vkVoidFunction)trampoline_vkCmdPushDescriptorSetKHR, NULL, VKD_vkCmdPushDescriptorSetKHR, VKE_NONE },
    { "vkCmdPushDescriptorSetWithTemplate", (PFN_vkVoidFunction)vkCmdPushDescriptorSetWithTemplate, NULL, VKD_vkCmdPushDescriptorSetWithTemplate, VKE_NONE },
    { "vkCmdPushDescriptorSetWithTemplate2", (PFN_vkVoidFunction)vkCmdPushDescriptorSetWithTemplate2, NULL, VKD_vkCmdPushDescriptorSetWithTemplate2, VKE_NONE },
    { "vkCmdPushDescriptorSetWithTemplate2KHR", (PFN_vkVoidFunction)trampoline_vkCmdPushDescriptorSetWithTemplate2KHR, NULL, VKD_vkCmdPushDescriptorSetWithTemplate2KHR, VKE_NONE },
    { "vkCmdPushDescriptorSetWithTemplateKHR", (PFN_vkVoidFunction)trampoline_vkCmdPushDescriptorSetWithTemplateKHR, NULL, VKD_vkCmdPushDescriptorSetWithTemplateKHR, VKE_NONE },
    { "vkCmdResetEvent", (PFN_vkVoidFunction)vkCmdResetEvent, NULL, VKD_vkCmdResetEvent, VKE_NONE },
    { "vkCmdResetEvent2", (PFN_vkVoidFunction)vkCmdResetEvent2, NULL, VKD_vkCmdResetEvent2, VKE_NONE },
    { "vkCmdResetEvent2KHR", (PFN_vkVoidFunction)trampoline_vkCmdResetEvent2KHR, NULL, VKD_vkCmdResetEvent2KHR, VKE_NONE },
    { "vkCmdResetQueryPool", (PFN_vkVoidFunction)vkCmdResetQueryPool, NULL, VKD_vkCmdResetQueryPool, VKE_NONE },
    { "vkCmdResolveImage", (PFN_vkVoidFunction)vkCmdResolveImage, NULL, VKD_vkCmdResolveImage, VKE_NONE },
    { "vkCmdResolveImage2", (PFN_vkVoidFunction)vkCmdResolveImage2, NULL, VKD_vkCmdResolveImage2, VKE_NONE },
    { "vkCmdResolveImage2KHR", (PFN_vkVoidFunction)trampoline_vkCmdResolveImage2KHR, NULL, VKD_vkCmdResolveImage2KHR, VKE_NONE },
    { "vkCmdSetAlphaToCoverageEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetAlphaToCoverageEnableEXT, NULL, VKD_vkCmdSetAlphaToCoverageEnableEXT, VKE_NONE },
    { "vkCmdSetAlphaToOneEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetAlphaToOneEnableEXT, NULL, VKD_vkCmdSetAlphaToOneEnableEXT, VKE_NONE },
    { "vkCmdSetAttachmentFeedbackLoopEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetAttachmentFeedbackLoopEnableEXT, NULL, VKD_vkCmdSetAttachmentFeedbackLoopEnableEXT, VKE_NONE },
    { "vkCmdSetBlendConstants", (PFN_vkVoidFunction)vkCmdSetBlendConstants, NULL, VKD_vkCmdSetBlendConstants, VKE_NONE },
    { "vkCmdSetCheckpointNV", (PFN_vkVoidFunction)trampoline_vkCmdSetCheckpointNV, NULL, VKD_vkCmdSetCheckpointNV, VKE_NONE },
    { "vkCmdSetCoarseSampleOrderNV", (PFN_vkVoidFunction)trampoline_vkCmdSetCoarseSampleOrderNV, NULL, VKD_vkCmdSetCoarseSampleOrderNV, VKE_NONE },
    { "vkCmdSetColorBlendAdvancedEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetColorBlendAdvancedEXT, NULL, VKD_vkCmdSetColorBlendAdvancedEXT, VKE_NONE },
    { "vkCmdSetColorBlendEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetColorBlendEnableEXT, NULL, VKD_vkCmdSetColorBlendEnableEXT, VKE_NONE },
    { "vkCmdSetColorBlendEquationEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetColorBlendEquationEXT, NULL, VKD_vkCmdSetColorBlendEquationEXT, VKE_NONE },
    { "vkCmdSetColorWriteEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetColorWriteEnableEXT, NULL, VKD_vkCmdSetColorWriteEnableEXT, VKE_NONE },
    { "vkCmdSetColorWriteMaskEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetColorWriteMaskEXT, NULL, VKD_vkCmdSetColorWriteMaskEXT, VKE_NONE },
    { "vkCmdSetComputeOccupancyPriorityNV", (PFN_vkVoidFunction)trampoline_vkCmdSetComputeOccupancyPriorityNV, NULL, VKD_vkCmdSetComputeOccupancyPriorityNV, VKE_NONE },
    { "vkCmdSetConservativeRasterizationModeEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetConservativeRasterizationModeEXT, NULL, VKD_vkCmdSetConservativeRasterizationModeEXT, VKE_NONE },
    { "vkCmdSetCoverageModulationModeNV", (PFN_vkVoidFunction)trampoline_vkCmdSetCoverageModulationModeNV, NULL, VKD_vkCmdSetCoverageModulationModeNV, VKE_NONE },
    { "vkCmdSetCoverageModulationTableEnableNV", (PFN_vkVoidFunction)trampoline_vkCmdSetCoverageModulationTableEnableNV, NULL, VKD_vkCmdSetCoverageModulationTableEnableNV, VKE_NONE },
    { "vkCmdSetCoverageModulationTableNV", (PFN_vkVoidFunction)trampoline_vkCmdSetCoverageModulationTableNV, NULL, VKD_vkCmdSetCoverageModulationTableNV, VKE_NONE },
    { "vkCmdSetCoverageReductionModeNV", (PFN_vkVoidFunction)trampoline_vkCmdSetCoverageReductionModeNV, NULL, VKD_vkCmdSetCoverageReductionModeNV, VKE_NONE },
    { "vkCmdSetCoverageToColorEnableNV", (PFN_vkVoidFunction)trampoline_vkCmdSetCoverageToColorEnableNV, NULL, VKD_vkCmdSetCoverageToColorEnableNV, VKE_NONE },
    { "vkCmdSetCoverageToColorLocationNV", (PFN_vkVoidFunction)trampoline_vkCmdSetCoverageToColorLocationNV, NULL, VKD_vkCmdSetCoverageToColorLocationNV, VKE_NONE },
    { "vkCmdSetCullMode", (PFN_vkVoidFunction)vkCmdSetCullMode, NULL, VKD_vkCmdSetCullMode, VKE_NONE },
    { "vkCmdSetCullModeEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetCullModeEXT, NULL, VKD_vkCmdSetCullModeEXT, VKE_NONE },
    { "vkCmdSetDepthBias", (PFN_vkVoidFunction)vkCmdSetDepthBias, NULL, VKD_vkCmdSetDepthBias, VKE_NONE },
    { "vkCmdSetDepthBias2EXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDepthBias2EXT, NULL, VKD_vkCmdSetDepthBias2EXT, VKE_NONE },
    { "vkCmdSetDepthBiasEnable", (PFN_vkVoidFunction)vkCmdSetDepthBiasEnable, NULL, VKD_vkCmdSetDepthBiasEnable, VKE_NONE },
    { "vkCmdSetDepthBiasEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDepthBiasEnableEXT, NULL, VKD_vkCmdSetDepthBiasEnableEXT, VKE_NONE },
    { "vkCmdSetDepthBounds", (PFN_vkVoidFunction)vkCmdSetDepthBounds, NULL, VKD_vkCmdSetDepthBounds, VKE_NONE },
    { "vkCmdSetDepthBoundsTestEnable", (PFN_vkVoidFunction)vkCmdSetDepthBoundsTestEnable, NULL, VKD_vkCmdSetDepthBoundsTestEnable, VKE_NONE },
    { "vkCmdSetDepthBoundsTestEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDepthBoundsTestEnableEXT, NULL, VKD_vkCmdSetDepthBoundsTestEnableEXT, VKE_NONE },
    { "vkCmdSetDepthClampEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDepthClampEnableEXT, NULL, VKD_vkCmdSetDepthClampEnableEXT, VKE_NONE },
    { "vkCmdSetDepthClampRangeEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDepthClampRangeEXT, NULL, VKD_vkCmdSetDepthClampRangeEXT, VKE_NONE },
    { "vkCmdSetDepthClipEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDepthClipEnableEXT, NULL, VKD_vkCmdSetDepthClipEnableEXT, VKE_NONE },
    { "vkCmdSetDepthClipNegativeOneToOneEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDepthClipNegativeOneToOneEXT, NULL, VKD_vkCmdSetDepthClipNegativeOneToOneEXT, VKE_NONE },
    { "vkCmdSetDepthCompareOp", (PFN_vkVoidFunction)vkCmdSetDepthCompareOp, NULL, VKD_vkCmdSetDepthCompareOp, VKE_NONE },
    { "vkCmdSetDepthCompareOpEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDepthCompareOpEXT, NULL, VKD_vkCmdSetDepthCompareOpEXT, VKE_NONE },
    { "vkCmdSetDepthTestEnable", (PFN_vkVoidFunction)vkCmdSetDepthTestEnable, NULL, VKD_vkCmdSetDepthTestEnable, VKE_NONE },
    { "vkCmdSetDepthTestEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDepthTestEnableEXT, NULL, VKD_vkCmdSetDepthTestEnableEXT, VKE_NONE },
    { "vkCmdSetDepthWriteEnable", (PFN_vkVoidFunction)vkCmdSetDepthWriteEnable, NULL, VKD_vkCmdSetDepthWriteEnable, VKE_NONE },
    { "vkCmdSetDepthWriteEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDepthWriteEnableEXT, NULL, VKD_vkCmdSetDepthWriteEnableEXT, VKE_NONE },
    { "vkCmdSetDescriptorBufferOffsets2EXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDescriptorBufferOffsets2EXT, NULL, VKD_vkCmdSetDescriptorBufferOffsets2EXT, VKE_NONE },
    { "vkCmdSetDescriptorBufferOffsetsEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDescriptorBufferOffsetsEXT, NULL, VKD_vkCmdSetDescriptorBufferOffsetsEXT, VKE_NONE },
    { "vkCmdSetDeviceMask", (PFN_vkVoidFunction)vkCmdSetDeviceMask, NULL, VKD_vkCmdSetDeviceMask, VKE_NONE },
    { "vkCmdSetDeviceMaskKHR", (PFN_vkVoidFunction)trampoline_vkCmdSetDeviceMaskKHR, NULL, VKD_vkCmdSetDeviceMaskKHR, VKE_NONE },
    { "vkCmdSetDiscardRectangleEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDiscardRectangleEXT, NULL, VKD_vkCmdSetDiscardRectangleEXT, VKE_NONE },
    { "vkCmdSetDiscardRectangleEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDiscardRectangleEnableEXT, NULL, VKD_vkCmdSetDiscardRectangleEnableEXT, VKE_NONE },
    { "vkCmdSetDiscardRectangleModeEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetDiscardRectangleModeEXT, NULL, VKD_vkCmdSetDiscardRectangleModeEXT, VKE_NONE },
    { "vkCmdSetDispatchParametersARM", (PFN_vkVoidFunction)trampoline_vkCmdSetDispatchParametersARM, NULL, VKD_vkCmdSetDispatchParametersARM, VKE_NONE },
    { "vkCmdSetEvent", (PFN_vkVoidFunction)vkCmdSetEvent, NULL, VKD_vkCmdSetEvent, VKE_NONE },
    { "vkCmdSetEvent2", (PFN_vkVoidFunction)vkCmdSetEvent2, NULL, VKD_vkCmdSetEvent2, VKE_NONE },
    { "vkCmdSetEvent2KHR", (PFN_vkVoidFunction)trampoline_vkCmdSetEvent2KHR, NULL, VKD_vkCmdSetEvent2KHR, VKE_NONE },
    { "vkCmdSetExclusiveScissorEnableNV", (PFN_vkVoidFunction)trampoline_vkCmdSetExclusiveScissorEnableNV, NULL, VKD_vkCmdSetExclusiveScissorEnableNV, VKE_NONE },
    { "vkCmdSetExclusiveScissorNV", (PFN_vkVoidFunction)trampoline_vkCmdSetExclusiveScissorNV, NULL, VKD_vkCmdSetExclusiveScissorNV, VKE_NONE },
    { "vkCmdSetExtraPrimitiveOverestimationSizeEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetExtraPrimitiveOverestimationSizeEXT, NULL, VKD_vkCmdSetExtraPrimitiveOverestimationSizeEXT, VKE_NONE },
    { "vkCmdSetFragmentShadingRateEnumNV", (PFN_vkVoidFunction)trampoline_vkCmdSetFragmentShadingRateEnumNV, NULL, VKD_vkCmdSetFragmentShadingRateEnumNV, VKE_NONE },
    { "vkCmdSetFragmentShadingRateKHR", (PFN_vkVoidFunction)trampoline_vkCmdSetFragmentShadingRateKHR, NULL, VKD_vkCmdSetFragmentShadingRateKHR, VKE_NONE },
    { "vkCmdSetFrontFace", (PFN_vkVoidFunction)vkCmdSetFrontFace, NULL, VKD_vkCmdSetFrontFace, VKE_NONE },
    { "vkCmdSetFrontFaceEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetFrontFaceEXT, NULL, VKD_vkCmdSetFrontFaceEXT, VKE_NONE },
    { "vkCmdSetLineRasterizationModeEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetLineRasterizationModeEXT, NULL, VKD_vkCmdSetLineRasterizationModeEXT, VKE_NONE },
    { "vkCmdSetLineStipple", (PFN_vkVoidFunction)vkCmdSetLineStipple, NULL, VKD_vkCmdSetLineStipple, VKE_NONE },
    { "vkCmdSetLineStippleEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetLineStippleEXT, NULL, VKD_vkCmdSetLineStippleEXT, VKE_NONE },
    { "vkCmdSetLineStippleEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetLineStippleEnableEXT, NULL, VKD_vkCmdSetLineStippleEnableEXT, VKE_NONE },
    { "vkCmdSetLineStippleKHR", (PFN_vkVoidFunction)trampoline_vkCmdSetLineStippleKHR, NULL, VKD_vkCmdSetLineStippleKHR, VKE_NONE },
    { "vkCmdSetLineWidth", (PFN_vkVoidFunction)vkCmdSetLineWidth, NULL, VKD_vkCmdSetLineWidth, VKE_NONE },
    { "vkCmdSetLogicOpEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetLogicOpEXT, NULL, VKD_vkCmdSetLogicOpEXT, VKE_NONE },
    { "vkCmdSetLogicOpEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetLogicOpEnableEXT, NULL, VKD_vkCmdSetLogicOpEnableEXT, VKE_NONE },
    { "vkCmdSetPatchControlPointsEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetPatchControlPointsEXT, NULL, VKD_vkCmdSetPatchControlPointsEXT, VKE_NONE },
    { "vkCmdSetPerformanceMarkerINTEL", (PFN_vkVoidFunction)trampoline_vkCmdSetPerformanceMarkerINTEL, NULL, VKD_vkCmdSetPerformanceMarkerINTEL, VKE_NONE },
    { "vkCmdSetPerformanceOverrideINTEL", (PFN_vkVoidFunction)trampoline_vkCmdSetPerformanceOverrideINTEL, NULL, VKD_vkCmdSetPerformanceOverrideINTEL, VKE_NONE },
    { "vkCmdSetPerformanceStreamMarkerINTEL", (PFN_vkVoidFunction)trampoline_vkCmdSetPerformanceStreamMarkerINTEL, NULL, VKD_vkCmdSetPerformanceStreamMarkerINTEL, VKE_NONE },
    { "vkCmdSetPolygonModeEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetPolygonModeEXT, NULL, VKD_vkCmdSetPolygonModeEXT, VKE_NONE },
    { "vkCmdSetPrimitiveRestartEnable", (PFN_vkVoidFunction)vkCmdSetPrimitiveRestartEnable, NULL, VKD_vkCmdSetPrimitiveRestartEnable, VKE_NONE },
    { "vkCmdSetPrimitiveRestartEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetPrimitiveRestartEnableEXT, NULL, VKD_vkCmdSetPrimitiveRestartEnableEXT, VKE_NONE },
    { "vkCmdSetPrimitiveRestartIndexEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetPrimitiveRestartIndexEXT, NULL, VKD_vkCmdSetPrimitiveRestartIndexEXT, VKE_NONE },
    { "vkCmdSetPrimitiveTopology", (PFN_vkVoidFunction)vkCmdSetPrimitiveTopology, NULL, VKD_vkCmdSetPrimitiveTopology, VKE_NONE },
    { "vkCmdSetPrimitiveTopologyEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetPrimitiveTopologyEXT, NULL, VKD_vkCmdSetPrimitiveTopologyEXT, VKE_NONE },
    { "vkCmdSetProvokingVertexModeEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetProvokingVertexModeEXT, NULL, VKD_vkCmdSetProvokingVertexModeEXT, VKE_NONE },
    { "vkCmdSetRasterizationSamplesEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetRasterizationSamplesEXT, NULL, VKD_vkCmdSetRasterizationSamplesEXT, VKE_NONE },
    { "vkCmdSetRasterizationStreamEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetRasterizationStreamEXT, NULL, VKD_vkCmdSetRasterizationStreamEXT, VKE_NONE },
    { "vkCmdSetRasterizerDiscardEnable", (PFN_vkVoidFunction)vkCmdSetRasterizerDiscardEnable, NULL, VKD_vkCmdSetRasterizerDiscardEnable, VKE_NONE },
    { "vkCmdSetRasterizerDiscardEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetRasterizerDiscardEnableEXT, NULL, VKD_vkCmdSetRasterizerDiscardEnableEXT, VKE_NONE },
    { "vkCmdSetRayTracingPipelineStackSizeKHR", (PFN_vkVoidFunction)trampoline_vkCmdSetRayTracingPipelineStackSizeKHR, NULL, VKD_vkCmdSetRayTracingPipelineStackSizeKHR, VKE_NONE },
    { "vkCmdSetRenderingAttachmentLocations", (PFN_vkVoidFunction)vkCmdSetRenderingAttachmentLocations, NULL, VKD_vkCmdSetRenderingAttachmentLocations, VKE_NONE },
    { "vkCmdSetRenderingAttachmentLocationsKHR", (PFN_vkVoidFunction)trampoline_vkCmdSetRenderingAttachmentLocationsKHR, NULL, VKD_vkCmdSetRenderingAttachmentLocationsKHR, VKE_NONE },
    { "vkCmdSetRenderingInputAttachmentIndices", (PFN_vkVoidFunction)vkCmdSetRenderingInputAttachmentIndices, NULL, VKD_vkCmdSetRenderingInputAttachmentIndices, VKE_NONE },
    { "vkCmdSetRenderingInputAttachmentIndicesKHR", (PFN_vkVoidFunction)trampoline_vkCmdSetRenderingInputAttachmentIndicesKHR, NULL, VKD_vkCmdSetRenderingInputAttachmentIndicesKHR, VKE_NONE },
    { "vkCmdSetRepresentativeFragmentTestEnableNV", (PFN_vkVoidFunction)trampoline_vkCmdSetRepresentativeFragmentTestEnableNV, NULL, VKD_vkCmdSetRepresentativeFragmentTestEnableNV, VKE_NONE },
    { "vkCmdSetSampleLocationsEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetSampleLocationsEXT, NULL, VKD_vkCmdSetSampleLocationsEXT, VKE_NONE },
    { "vkCmdSetSampleLocationsEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetSampleLocationsEnableEXT, NULL, VKD_vkCmdSetSampleLocationsEnableEXT, VKE_NONE },
    { "vkCmdSetSampleMaskEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetSampleMaskEXT, NULL, VKD_vkCmdSetSampleMaskEXT, VKE_NONE },
    { "vkCmdSetScissor", (PFN_vkVoidFunction)vkCmdSetScissor, NULL, VKD_vkCmdSetScissor, VKE_NONE },
    { "vkCmdSetScissorWithCount", (PFN_vkVoidFunction)vkCmdSetScissorWithCount, NULL, VKD_vkCmdSetScissorWithCount, VKE_NONE },
    { "vkCmdSetScissorWithCountEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetScissorWithCountEXT, NULL, VKD_vkCmdSetScissorWithCountEXT, VKE_NONE },
    { "vkCmdSetShadingRateImageEnableNV", (PFN_vkVoidFunction)trampoline_vkCmdSetShadingRateImageEnableNV, NULL, VKD_vkCmdSetShadingRateImageEnableNV, VKE_NONE },
    { "vkCmdSetStencilCompareMask", (PFN_vkVoidFunction)vkCmdSetStencilCompareMask, NULL, VKD_vkCmdSetStencilCompareMask, VKE_NONE },
    { "vkCmdSetStencilOp", (PFN_vkVoidFunction)vkCmdSetStencilOp, NULL, VKD_vkCmdSetStencilOp, VKE_NONE },
    { "vkCmdSetStencilOpEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetStencilOpEXT, NULL, VKD_vkCmdSetStencilOpEXT, VKE_NONE },
    { "vkCmdSetStencilReference", (PFN_vkVoidFunction)vkCmdSetStencilReference, NULL, VKD_vkCmdSetStencilReference, VKE_NONE },
    { "vkCmdSetStencilTestEnable", (PFN_vkVoidFunction)vkCmdSetStencilTestEnable, NULL, VKD_vkCmdSetStencilTestEnable, VKE_NONE },
    { "vkCmdSetStencilTestEnableEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetStencilTestEnableEXT, NULL, VKD_vkCmdSetStencilTestEnableEXT, VKE_NONE },
    { "vkCmdSetStencilWriteMask", (PFN_vkVoidFunction)vkCmdSetStencilWriteMask, NULL, VKD_vkCmdSetStencilWriteMask, VKE_NONE },
    { "vkCmdSetTessellationDomainOriginEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetTessellationDomainOriginEXT, NULL, VKD_vkCmdSetTessellationDomainOriginEXT, VKE_NONE },
    { "vkCmdSetVertexInputEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetVertexInputEXT, NULL, VKD_vkCmdSetVertexInputEXT, VKE_NONE },
    { "vkCmdSetViewport", (PFN_vkVoidFunction)vkCmdSetViewport, NULL, VKD_vkCmdSetViewport, VKE_NONE },
    { "vkCmdSetViewportShadingRatePaletteNV", (PFN_vkVoidFunction)trampoline_vkCmdSetViewportShadingRatePaletteNV, NULL, VKD_vkCmdSetViewportShadingRatePaletteNV, VKE_NONE },
    { "vkCmdSetViewportSwizzleNV", (PFN_vkVoidFunction)trampoline_vkCmdSetViewportSwizzleNV, NULL, VKD_vkCmdSetViewportSwizzleNV, VKE_NONE },
    { "vkCmdSetViewportWScalingEnableNV", (PFN_vkVoidFunction)trampoline_vkCmdSetViewportWScalingEnableNV, NULL, VKD_vkCmdSetViewportWScalingEnableNV, VKE_NONE },
    { "vkCmdSetViewportWScalingNV", (PFN_vkVoidFunction)trampoline_vkCmdSetViewportWScalingNV, NULL, VKD_vkCmdSetViewportWScalingNV, VKE_NONE },
    { "vkCmdSetViewportWithCount", (PFN_vkVoidFunction)vkCmdSetViewportWithCount, NULL, VKD_vkCmdSetViewportWithCount, VKE_NONE },
    { "vkCmdSetViewportWithCountEXT", (PFN_vkVoidFunction)trampoline_vkCmdSetViewportWithCountEXT, NULL, VKD_vkCmdSetViewportWithCountEXT, VKE_NONE },
    { "vkCmdSubpassShadingHUAWEI", (PFN_vkVoidFunction)trampoline_vkCmdSubpassShadingHUAWEI, NULL, VKD_vkCmdSubpassShadingHUAWEI, VKE_NONE },
    { "vkCmdTraceRaysIndirect2KHR", (PFN_vkVoidFunction)trampoline_vkCmdTraceRaysIndirect2KHR, NULL, VKD_vkCmdTraceRaysIndirect2KHR, VKE_NONE },
    { "vkCmdTraceRaysIndirectKHR", (PFN_vkVoidFunction)trampoline_vkCmdTraceRaysIndirectKHR, NULL, VKD_vkCmdTraceRaysIndirectKHR, VKE_NONE },
    { "vkCmdTraceRaysKHR", (PFN_vkVoidFunction)trampoline_vkCmdTraceRaysKHR, NULL, VKD_vkCmdTraceRaysKHR, VKE_NONE },
    { "vkCmdTraceRaysNV", (PFN_vkVoidFunction)trampoline_vkCmdTraceRaysNV, NULL, VKD_vkCmdTraceRaysNV, VKE_NONE },
    { "vkCmdUpdateBuffer", (PFN_vkVoidFunction)vkCmdUpdateBuffer, NULL, VKD_vkCmdUpdateBuffer, VKE_NONE },
    { "vkCmdUpdateMemoryKHR", (PFN_vkVoidFunction)trampoline_vkCmdUpdateMemoryKHR, NULL, VKD_vkCmdUpdateMemoryKHR, VKE_NONE },
    { "vkCmdUpdatePipelineIndirectBufferNV", (PFN_vkVoidFunction)trampoline_vkCmdUpdatePipelineIndirectBufferNV, NULL, VKD_vkCmdUpdatePipelineIndirectBufferNV, VKE_NONE },
    { "vkCmdWaitEvents", (PFN_vkVoidFunction)vkCmdWaitEvents, NULL, VKD_vkCmdWaitEvents, VKE_NONE },
    { "vkCmdWaitEvents2", (PFN_vkVoidFunction)vkCmdWaitEvents2, NULL, VKD_vkCmdWaitEvents2, VKE_NONE },
    { "vkCmdWaitEvents2KHR", (PFN_vkVoidFunction)trampoline_vkCmdWaitEvents2KHR, NULL, VKD_vkCmdWaitEvents2KHR, VKE_NONE },
    { "vkCmdWriteAccelerationStructuresPropertiesKHR", (PFN_vkVoidFunction)trampoline_vkCmdWriteAccelerationStructuresPropertiesKHR, NULL, VKD_vkCmdWriteAccelerationStructuresPropertiesKHR, VKE_NONE },
    { "vkCmdWriteAccelerationStructuresPropertiesNV", (PFN_vkVoidFunction)trampoline_vkCmdWriteAccelerationStructuresPropertiesNV, NULL, VKD_vkCmdWriteAccelerationStructuresPropertiesNV, VKE_NONE },
    { "vkCmdWriteBufferMarker2AMD", (PFN_vkVoidFunction)trampoline_vkCmdWriteBufferMarker2AMD, NULL, VKD_vkCmdWriteBufferMarker2AMD, VKE_NONE },
    { "vkCmdWriteBufferMarkerAMD", (PFN_vkVoidFunction)trampoline_vkCmdWriteBufferMarkerAMD, NULL, VKD_vkCmdWriteBufferMarkerAMD, VKE_NONE },
    { "vkCmdWriteMarkerToMemoryAMD", (PFN_vkVoidFunction)trampoline_vkCmdWriteMarkerToMemoryAMD, NULL, VKD_vkCmdWriteMarkerToMemoryAMD, VKE_NONE },
    { "vkCmdWriteMicromapsPropertiesEXT", (PFN_vkVoidFunction)trampoline_vkCmdWriteMicromapsPropertiesEXT, NULL, VKD_vkCmdWriteMicromapsPropertiesEXT, VKE_NONE },
    { "vkCmdWriteTimestamp", (PFN_vkVoidFunction)vkCmdWriteTimestamp, NULL, VKD_vkCmdWriteTimestamp, VKE_NONE },
    { "vkCmdWriteTimestamp2", (PFN_vkVoidFunction)vkCmdWriteTimestamp2, NULL, VKD_vkCmdWriteTimestamp2, VKE_NONE },
    { "vkCmdWriteTimestamp2KHR", (PFN_vkVoidFunction)trampoline_vkCmdWriteTimestamp2KHR, NULL, VKD_vkCmdWriteTimestamp2KHR, VKE_NONE },
    { "vkCompileDeferredNV", (PFN_vkVoidFunction)trampoline_vkCompileDeferredNV, NULL, VKD_vkCompileDeferredNV, VKE_NONE },
    { "vkConvertCooperativeVectorMatrixNV", (PFN_vkVoidFunction)trampoline_vkConvertCooperativeVectorMatrixNV, NULL, VKD_vkConvertCooperativeVectorMatrixNV, VKE_NONE },
    { "vkCopyAccelerationStructureKHR", (PFN_vkVoidFunction)trampoline_vkCopyAccelerationStructureKHR, NULL, VKD_vkCopyAccelerationStructureKHR, VKE_NONE },
    { "vkCopyAccelerationStructureToMemoryKHR", (PFN_vkVoidFunction)trampoline_vkCopyAccelerationStructureToMemoryKHR, NULL, VKD_vkCopyAccelerationStructureToMemoryKHR, VKE_NONE },
    { "vkCopyImageToImage", (PFN_vkVoidFunction)vkCopyImageToImage, NULL, VKD_vkCopyImageToImage, VKE_NONE },
    { "vkCopyImageToImageEXT", (PFN_vkVoidFunction)trampoline_vkCopyImageToImageEXT, NULL, VKD_vkCopyImageToImageEXT, VKE_NONE },
    { "vkCopyImageToMemory", (PFN_vkVoidFunction)vkCopyImageToMemory, NULL, VKD_vkCopyImageToMemory, VKE_NONE },
    { "vkCopyImageToMemoryEXT", (PFN_vkVoidFunction)trampoline_vkCopyImageToMemoryEXT, NULL, VKD_vkCopyImageToMemoryEXT, VKE_NONE },
    { "vkCopyMemoryToAccelerationStructureKHR", (PFN_vkVoidFunction)trampoline_vkCopyMemoryToAccelerationStructureKHR, NULL, VKD_vkCopyMemoryToAccelerationStructureKHR, VKE_NONE },
    { "vkCopyMemoryToImage", (PFN_vkVoidFunction)vkCopyMemoryToImage, NULL, VKD_vkCopyMemoryToImage, VKE_NONE },
    { "vkCopyMemoryToImageEXT", (PFN_vkVoidFunction)trampoline_vkCopyMemoryToImageEXT, NULL, VKD_vkCopyMemoryToImageEXT, VKE_NONE },
    { "vkCopyMemoryToMicromapEXT", (PFN_vkVoidFunction)trampoline_vkCopyMemoryToMicromapEXT, NULL, VKD_vkCopyMemoryToMicromapEXT, VKE_NONE },
    { "vkCopyMicromapEXT", (PFN_vkVoidFunction)trampoline_vkCopyMicromapEXT, NULL, VKD_vkCopyMicromapEXT, VKE_NONE },
    { "vkCopyMicromapToMemoryEXT", (PFN_vkVoidFunction)trampoline_vkCopyMicromapToMemoryEXT, NULL, VKD_vkCopyMicromapToMemoryEXT, VKE_NONE },
    { "vkCreateAccelerationStructure2KHR", (PFN_vkVoidFunction)trampoline_vkCreateAccelerationStructure2KHR, NULL, VKD_vkCreateAccelerationStructure2KHR, VKE_NONE },
    { "vkCreateAccelerationStructureKHR", (PFN_vkVoidFunction)trampoline_vkCreateAccelerationStructureKHR, NULL, VKD_vkCreateAccelerationStructureKHR, VKE_NONE },
    { "vkCreateAccelerationStructureNV", (PFN_vkVoidFunction)trampoline_vkCreateAccelerationStructureNV, NULL, VKD_vkCreateAccelerationStructureNV, VKE_NONE },
    { "vkCreateBuffer", (PFN_vkVoidFunction)vkCreateBuffer, NULL, VKD_vkCreateBuffer, VKE_NONE },
    { "vkCreateBufferView", (PFN_vkVoidFunction)vkCreateBufferView, NULL, VKD_vkCreateBufferView, VKE_NONE },
    { "vkCreateCommandPool", (PFN_vkVoidFunction)vkCreateCommandPool, NULL, VKD_vkCreateCommandPool, VKE_NONE },
    { "vkCreateComputePipelines", (PFN_vkVoidFunction)vkCreateComputePipelines, NULL, VKD_vkCreateComputePipelines, VKE_NONE },
    { "vkCreateCuFunctionNVX", (PFN_vkVoidFunction)trampoline_vkCreateCuFunctionNVX, NULL, VKD_vkCreateCuFunctionNVX, VKE_NONE },
    { "vkCreateCuModuleNVX", (PFN_vkVoidFunction)trampoline_vkCreateCuModuleNVX, NULL, VKD_vkCreateCuModuleNVX, VKE_NONE },
    { "vkCreateDataGraphPipelineSessionARM", (PFN_vkVoidFunction)trampoline_vkCreateDataGraphPipelineSessionARM, NULL, VKD_vkCreateDataGraphPipelineSessionARM, VKE_NONE },
    { "vkCreateDataGraphPipelinesARM", (PFN_vkVoidFunction)trampoline_vkCreateDataGraphPipelinesARM, NULL, VKD_vkCreateDataGraphPipelinesARM, VKE_NONE },
    { "vkCreateDeferredOperationKHR", (PFN_vkVoidFunction)trampoline_vkCreateDeferredOperationKHR, NULL, VKD_vkCreateDeferredOperationKHR, VKE_NONE },
    { "vkCreateDescriptorPool", (PFN_vkVoidFunction)vkCreateDescriptorPool, NULL, VKD_vkCreateDescriptorPool, VKE_NONE },
    { "vkCreateDescriptorSetLayout", (PFN_vkVoidFunction)vkCreateDescriptorSetLayout, NULL, VKD_vkCreateDescriptorSetLayout, VKE_NONE },
    { "vkCreateDescriptorUpdateTemplate", (PFN_vkVoidFunction)vkCreateDescriptorUpdateTemplate, NULL, VKD_vkCreateDescriptorUpdateTemplate, VKE_NONE },
    { "vkCreateDescriptorUpdateTemplateKHR", (PFN_vkVoidFunction)trampoline_vkCreateDescriptorUpdateTemplateKHR, NULL, VKD_vkCreateDescriptorUpdateTemplateKHR, VKE_NONE },
    { "vkCreateEvent", (PFN_vkVoidFunction)vkCreateEvent, NULL, VKD_vkCreateEvent, VKE_NONE },
    { "vkCreateExternalComputeQueueNV", (PFN_vkVoidFunction)trampoline_vkCreateExternalComputeQueueNV, NULL, VKD_vkCreateExternalComputeQueueNV, VKE_NONE },
    { "vkCreateFence", (PFN_vkVoidFunction)vkCreateFence, NULL, VKD_vkCreateFence, VKE_NONE },
    { "vkCreateFramebuffer", (PFN_vkVoidFunction)vkCreateFramebuffer, NULL, VKD_vkCreateFramebuffer, VKE_NONE },
    { "vkCreateGpaSessionAMD", (PFN_vkVoidFunction)trampoline_vkCreateGpaSessionAMD, NULL, VKD_vkCreateGpaSessionAMD, VKE_NONE },
    { "vkCreateGraphicsPipelines", (PFN_vkVoidFunction)vkCreateGraphicsPipelines, NULL, VKD_vkCreateGraphicsPipelines, VKE_NONE },
    { "vkCreateImage", (PFN_vkVoidFunction)vkCreateImage, NULL, VKD_vkCreateImage, VKE_NONE },
    { "vkCreateImageView", (PFN_vkVoidFunction)vkCreateImageView, NULL, VKD_vkCreateImageView, VKE_NONE },
    { "vkCreateIndirectCommandsLayoutEXT", (PFN_vkVoidFunction)trampoline_vkCreateIndirectCommandsLayoutEXT, NULL, VKD_vkCreateIndirectCommandsLayoutEXT, VKE_NONE },
    { "vkCreateIndirectCommandsLayoutNV", (PFN_vkVoidFunction)trampoline_vkCreateIndirectCommandsLayoutNV, NULL, VKD_vkCreateIndirectCommandsLayoutNV, VKE_NONE },
    { "vkCreateIndirectExecutionSetEXT", (PFN_vkVoidFunction)trampoline_vkCreateIndirectExecutionSetEXT, NULL, VKD_vkCreateIndirectExecutionSetEXT, VKE_NONE },
    { "vkCreateMicromapEXT", (PFN_vkVoidFunction)trampoline_vkCreateMicromapEXT, NULL, VKD_vkCreateMicromapEXT, VKE_NONE },
    { "vkCreateOpticalFlowSessionNV", (PFN_vkVoidFunction)trampoline_vkCreateOpticalFlowSessionNV, NULL, VKD_vkCreateOpticalFlowSessionNV, VKE_NONE },
    { "vkCreatePipelineBinariesKHR", (PFN_vkVoidFunction)trampoline_vkCreatePipelineBinariesKHR, NULL, VKD_vkCreatePipelineBinariesKHR, VKE_NONE },
    { "vkCreatePipelineCache", (PFN_vkVoidFunction)vkCreatePipelineCache, NULL, VKD_vkCreatePipelineCache, VKE_NONE },
    { "vkCreatePipelineLayout", (PFN_vkVoidFunction)vkCreatePipelineLayout, NULL, VKD_vkCreatePipelineLayout, VKE_NONE },
    { "vkCreatePrivateDataSlot", (PFN_vkVoidFunction)vkCreatePrivateDataSlot, NULL, VKD_vkCreatePrivateDataSlot, VKE_NONE },
    { "vkCreatePrivateDataSlotEXT", (PFN_vkVoidFunction)trampoline_vkCreatePrivateDataSlotEXT, NULL, VKD_vkCreatePrivateDataSlotEXT, VKE_NONE },
    { "vkCreateQueryPool", (PFN_vkVoidFunction)vkCreateQueryPool, NULL, VKD_vkCreateQueryPool, VKE_NONE },
    { "vkCreateRayTracingPipelinesKHR", (PFN_vkVoidFunction)trampoline_vkCreateRayTracingPipelinesKHR, NULL, VKD_vkCreateRayTracingPipelinesKHR, VKE_NONE },
    { "vkCreateRayTracingPipelinesNV", (PFN_vkVoidFunction)trampoline_vkCreateRayTracingPipelinesNV, NULL, VKD_vkCreateRayTracingPipelinesNV, VKE_NONE },
    { "vkCreateRenderPass", (PFN_vkVoidFunction)vkCreateRenderPass, NULL, VKD_vkCreateRenderPass, VKE_NONE },
    { "vkCreateRenderPass2", (PFN_vkVoidFunction)vkCreateRenderPass2, NULL, VKD_vkCreateRenderPass2, VKE_NONE },
    { "vkCreateRenderPass2KHR", (PFN_vkVoidFunction)trampoline_vkCreateRenderPass2KHR, NULL, VKD_vkCreateRenderPass2KHR, VKE_NONE },
    { "vkCreateSampler", (PFN_vkVoidFunction)vkCreateSampler, NULL, VKD_vkCreateSampler, VKE_NONE },
    { "vkCreateSamplerYcbcrConversion", (PFN_vkVoidFunction)vkCreateSamplerYcbcrConversion, NULL, VKD_vkCreateSamplerYcbcrConversion, VKE_NONE },
    { "vkCreateSamplerYcbcrConversionKHR", (PFN_vkVoidFunction)trampoline_vkCreateSamplerYcbcrConversionKHR, NULL, VKD_vkCreateSamplerYcbcrConversionKHR, VKE_NONE },
    { "vkCreateSemaphore", (PFN_vkVoidFunction)vkCreateSemaphore, NULL, VKD_vkCreateSemaphore, VKE_NONE },
    { "vkCreateShaderInstrumentationARM", (PFN_vkVoidFunction)trampoline_vkCreateShaderInstrumentationARM, NULL, VKD_vkCreateShaderInstrumentationARM, VKE_NONE },
    { "vkCreateShaderModule", (PFN_vkVoidFunction)vkCreateShaderModule, NULL, VKD_vkCreateShaderModule, VKE_NONE },
    { "vkCreateShadersEXT", (PFN_vkVoidFunction)trampoline_vkCreateShadersEXT, NULL, VKD_vkCreateShadersEXT, VKE_NONE },
    { "vkCreateSharedSwapchainsKHR", (PFN_vkVoidFunction)vkCreateSharedSwapchainsKHR, (PFN_vkVoidFunction)terminator_vkCreateSharedSwapchainsKHR, VKD_vkCreateSharedSwapchainsKHR, VKE_NONE },
    { "vkCreateSwapchainKHR", (PFN_vkVoidFunction)vkCreateSwapchainKHR, (PFN_vkVoidFunction)terminator_vkCreateSwapchainKHR, VKD_vkCreateSwapchainKHR, VKE_NONE },
    { "vkCreateTensorARM", (PFN_vkVoidFunction)trampoline_vkCreateTensorARM, NULL, VKD_vkCreateTensorARM, VKE_NONE },
    { "vkCreateTensorViewARM", (PFN_vkVoidFunction)trampoline_vkCreateTensorViewARM, NULL, VKD_vkCreateTensorViewARM, VKE_NONE },
    { "vkCreateValidationCacheEXT", (PFN_vkVoidFunction)trampoline_vkCreateValidationCacheEXT, NULL, VKD_vkCreateValidationCacheEXT, VKE_NONE },
    { "vkCreateVideoSessionKHR", (PFN_vkVoidFunction)trampoline_vkCreateVideoSessionKHR, NULL, VKD_vkCreateVideoSessionKHR, VKE_NONE },
    { "vkCreateVideoSessionParametersKHR", (PFN_vkVoidFunction)trampoline_vkCreateVideoSessionParametersKHR, NULL, VKD_vkCreateVideoSessionParametersKHR, VKE_NONE },
    { "vkDebugMarkerSetObjectNameEXT", (PFN_vkVoidFunction)trampoline_vkDebugMarkerSetObjectNameEXT, (PFN_vkVoidFunction)terminator_vkDebugMarkerSetObjectNameEXT, VKD_vkDebugMarkerSetObjectNameEXT, VKE_NONE },
    { "vkDebugMarkerSetObjectTagEXT", (PFN_vkVoidFunction)trampoline_vkDebugMarkerSetObjectTagEXT, (PFN_vkVoidFunction)terminator_vkDebugMarkerSetObjectTagEXT, VKD_vkDebugMarkerSetObjectTagEXT, VKE_NONE },
    { "vkDeferredOperationJoinKHR", (PFN_vkVoidFunction)trampoline_vkDeferredOperationJoinKHR, NULL, VKD_vkDeferredOperationJoinKHR, VKE_NONE },
    { "vkDestroyAccelerationStructureKHR", (PFN_vkVoidFunction)trampoline_vkDestroyAccelerationStructureKHR, NULL, VKD_vkDestroyAccelerationStructureKHR, VKE_NONE },
    { "vkDestroyAccelerationStructureNV", (PFN_vkVoidFunction)trampoline_vkDestroyAccelerationStructureNV, NULL, VKD_vkDestroyAccelerationStructureNV, VKE_NONE },
    { "vkDestroyBuffer", (PFN_vkVoidFunction)vkDestroyBuffer, NULL, VKD_vkDestroyBuffer, VKE_NONE },
    { "vkDestroyBufferView", (PFN_vkVoidFunction)vkDestroyBufferView, NULL, VKD_vkDestroyBufferView, VKE_NONE },
    { "vkDestroyCommandPool", (PFN_vkVoidFunction)vkDestroyCommandPool, NULL, VKD_vkDestroyCommandPool, VKE_NONE },
    { "vkDestroyCuFunctionNVX", (PFN_vkVoidFunction)trampoline_vkDestroyCuFunctionNVX, NULL, VKD_vkDestroyCuFunctionNVX, VKE_NONE },
    { "vkDestroyCuModuleNVX", (PFN_vkVoidFunction)trampoline_vkDestroyCuModuleNVX, NULL, VKD_vkDestroyCuModuleNVX, VKE_NONE },
    { "vkDestroyDataGraphPipelineSessionARM", (PFN_vkVoidFunction)trampoline_vkDestroyDataGraphPipelineSessionARM, NULL, VKD_vkDestroyDataGraphPipelineSessionARM, VKE_NONE },
    { "vkDestroyDeferredOperationKHR", (PFN_vkVoidFunction)trampoline_vkDestroyDeferredOperationKHR, NULL, VKD_vkDestroyDeferredOperationKHR, VKE_NONE },
    { "vkDestroyDescriptorPool", (PFN_vkVoidFunction)vkDestroyDescriptorPool, NULL, VKD_vkDestroyDescriptorPool, VKE_NONE },
    { "vkDestroyDescriptorSetLayout", (PFN_vkVoidFunction)vkDestroyDescriptorSetLayout, NULL, VKD_vkDestroyDescriptorSetLayout, VKE_NONE },
    { "vkDestroyDescriptorUpdateTemplate", (PFN_vkVoidFunction)vkDestroyDescriptorUpdateTemplate, NULL, VKD_vkDestroyDescriptorUpdateTemplate, VKE_NONE },
    { "vkDestroyDescriptorUpdateTemplateKHR", (PFN_vkVoidFunction)trampoline_vkDestroyDescriptorUpdateTemplateKHR, NULL, VKD_vkDestroyDescriptorUpdateTemplateKHR, VKE_NONE },
    { "vkDestroyDevice", (PFN_vkVoidFunction)vkDestroyDevice, NULL, VKD_vkDestroyDevice, VKE_NONE },
    { "vkDestroyEvent", (PFN_vkVoidFunction)vkDestroyEvent, NULL, VKD_vkDestroyEvent, VKE_NONE },
    { "vkDestroyExternalComputeQueueNV", (PFN_vkVoidFunction)trampoline_vkDestroyExternalComputeQueueNV, NULL, VKD_vkDestroyExternalComputeQueueNV, VKE_NONE },
    { "vkDestroyFence", (PFN_vkVoidFunction)vkDestroyFence, NULL, VKD_vkDestroyFence, VKE_NONE },
    { "vkDestroyFramebuffer", (PFN_vkVoidFunction)vkDestroyFramebuffer, NULL, VKD_vkDestroyFramebuffer, VKE_NONE },
    { "vkDestroyGpaSessionAMD", (PFN_vkVoidFunction)trampoline_vkDestroyGpaSessionAMD, NULL, VKD_vkDestroyGpaSessionAMD, VKE_NONE },
    { "vkDestroyImage", (PFN_vkVoidFunction)vkDestroyImage, NULL, VKD_vkDestroyImage, VKE_NONE },
    { "vkDestroyImageView", (PFN_vkVoidFunction)vkDestroyImageView, NULL, VKD_vkDestroyImageView, VKE_NONE },
    { "vkDestroyIndirectCommandsLayoutEXT", (PFN_vkVoidFunction)trampoline_vkDestroyIndirectCommandsLayoutEXT, NULL, VKD_vkDestroyIndirectCommandsLayoutEXT, VKE_NONE },
    { "vkDestroyIndirectCommandsLayoutNV", (PFN_vkVoidFunction)trampoline_vkDestroyIndirectCommandsLayoutNV, NULL, VKD_vkDestroyIndirectCommandsLayoutNV, VKE_NONE },
    { "vkDestroyIndirectExecutionSetEXT", (PFN_vkVoidFunction)trampoline_vkDestroyIndirectExecutionSetEXT, NULL, VKD_vkDestroyIndirectExecutionSetEXT, VKE_NONE },
    { "vkDestroyMicromapEXT", (PFN_vkVoidFunction)trampoline_vkDestroyMicromapEXT, NULL, VKD_vkDestroyMicromapEXT, VKE_NONE },
    { "vkDestroyOpticalFlowSessionNV", (PFN_vkVoidFunction)trampoline_vkDestroyOpticalFlowSessionNV, NULL, VKD_vkDestroyOpticalFlowSessionNV, VKE_NONE },
    { "vkDestroyPipeline", (PFN_vkVoidFunction)vkDestroyPipeline, NULL, VKD_vkDestroyPipeline, VKE_NONE },
    { "vkDestroyPipelineBinaryKHR", (PFN_vkVoidFunction)trampoline_vkDestroyPipelineBinaryKHR, NULL, VKD_vkDestroyPipelineBinaryKHR, VKE_NONE },
    { "vkDestroyPipelineCache", (PFN_vkVoidFunction)vkDestroyPipelineCache, NULL, VKD_vkDestroyPipelineCache, VKE_NONE },
    { "vkDestroyPipelineLayout", (PFN_vkVoidFunction)vkDestroyPipelineLayout, NULL, VKD_vkDestroyPipelineLayout, VKE_NONE },
    { "vkDestroyPrivateDataSlot", (PFN_vkVoidFunction)vkDestroyPrivateDataSlot, NULL, VKD_vkDestroyPrivateDataSlot, VKE_NONE },
    { "vkDestroyPrivateDataSlotEXT", (PFN_vkVoidFunction)trampoline_vkDestroyPrivateDataSlotEXT, NULL, VKD_vkDestroyPrivateDataSlotEXT, VKE_NONE },
    { "vkDestroyQueryPool", (PFN_vkVoidFunction)vkDestroyQueryPool, NULL, VKD_vkDestroyQueryPool, VKE_NONE },
    { "vkDestroyRenderPass", (PFN_vkVoidFunction)vkDestroyRenderPass, NULL, VKD_vkDestroyRenderPass, VKE_NONE },
    { "vkDestroySampler", (PFN_vkVoidFunction)vkDestroySampler, NULL, VKD_vkDestroySampler, VKE_NONE },
    { "vkDestroySamplerYcbcrConversion", (PFN_vkVoidFunction)vkDestroySamplerYcbcrConversion, NULL, VKD_vkDestroySamplerYcbcrConversion, VKE_NONE },
    { "vkDestroySamplerYcbcrConversionKHR", (PFN_vkVoidFunction)trampoline_vkDestroySamplerYcbcrConversionKHR, NULL, VKD_vkDestroySamplerYcbcrConversionKHR, VKE_NONE },
    { "vkDestroySemaphore", (PFN_vkVoidFunction)vkDestroySemaphore, NULL, VKD_vkDestroySemaphore, VKE_NONE },
    { "vkDestroyShaderEXT", (PFN_vkVoidFunction)trampoline_vkDestroyShaderEXT, NULL, VKD_vkDestroyShaderEXT, VKE_NONE },
    { "vkDestroyShaderInstrumentationARM", (PFN_vkVoidFunction)trampoline_vkDestroyShaderInstrumentationARM, NULL, VKD_vkDestroyShaderInstrumentationARM, VKE_NONE },
    { "vkDestroyShaderModule", (PFN_vkVoidFunction)vkDestroyShaderModule, NULL, VKD_vkDestroyShaderModule, VKE_NONE },
    { "vkDestroySwapchainKHR", (PFN_vkVoidFunction)vkDestroySwapchainKHR, NULL, VKD_vkDestroySwapchainKHR, VKE_NONE },
    { "vkDestroyTensorARM", (PFN_vkVoidFunction)trampoline_vkDestroyTensorARM, NULL, VKD_vkDestroyTensorARM, VKE_NONE },
    { "vkDestroyTensorViewARM", (PFN_vkVoidFunction)trampoline_vkDestroyTensorViewARM, NULL, VKD_vkDestroyTensorViewARM, VKE_NONE },
    { "vkDestroyValidationCacheEXT", (PFN_vkVoidFunction)trampoline_vkDestroyValidationCacheEXT, NULL, VKD_vkDestroyValidationCacheEXT, VKE_NONE },
    { "vkDestroyVideoSessionKHR", (PFN_vkVoidFunction)trampoline_vkDestroyVideoSessionKHR, NULL, VKD_vkDestroyVideoSessionKHR, VKE_NONE },
    { "vkDestroyVideoSessionParametersKHR", (PFN_vkVoidFunction)trampoline_vkDestroyVideoSessionParametersKHR, NULL, VKD_vkDestroyVideoSessionParametersKHR, VKE_NONE },
    { "vkDeviceWaitIdle", (PFN_vkVoidFunction)vkDeviceWaitIdle, NULL, VKD_vkDeviceWaitIdle, VKE_NONE },
    { "vkDisplayPowerControlEXT", (PFN_vkVoidFunction)trampoline_vkDisplayPowerControlEXT, NULL, VKD_vkDisplayPowerControlEXT, VKE_NONE },
    { "vkEndCommandBuffer", (PFN_vkVoidFunction)vkEndCommandBuffer, NULL, VKD_vkEndCommandBuffer, VKE_NONE },
    { "vkFlushMappedMemoryRanges", (PFN_vkVoidFunction)vkFlushMappedMemoryRanges, NULL, VKD_vkFlushMappedMemoryRanges, VKE_NONE },
    { "vkFreeCommandBuffers", (PFN_vkVoidFunction)vkFreeCommandBuffers, NULL, VKD_vkFreeCommandBuffers, VKE_NONE },
    { "vkFreeDescriptorSets", (PFN_vkVoidFunction)vkFreeDescriptorSets, NULL, VKD_vkFreeDescriptorSets, VKE_NONE },
    { "vkFreeMemory", (PFN_vkVoidFunction)vkFreeMemory, NULL, VKD_vkFreeMemory, VKE_NONE },
    { "vkGetAccelerationStructureBuildSizesKHR", (PFN_vkVoidFunction)trampoline_vkGetAccelerationStructureBuildSizesKHR, NULL, VKD_vkGetAccelerationStructureBuildSizesKHR, VKE_NONE },
    { "vkGetAccelerationStructureDeviceAddressKHR", (PFN_vkVoidFunction)trampoline_vkGetAccelerationStructureDeviceAddressKHR, NULL, VKD_vkGetAccelerationStructureDeviceAddressKHR, VKE_NONE },
    { "vkGetAccelerationStructureHandleNV", (PFN_vkVoidFunction)trampoline_vkGetAccelerationStructureHandleNV, NULL, VKD_vkGetAccelerationStructureHandleNV, VKE_NONE },
    { "vkGetAccelerationStructureMemoryRequirementsNV", (PFN_vkVoidFunction)trampoline_vkGetAccelerationStructureMemoryRequirementsNV, NULL, VKD_vkGetAccelerationStructureMemoryRequirementsNV, VKE_NONE },
    { "vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT", (PFN_vkVoidFunction)trampoline_vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT, NULL, VKD_vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT, VKE_NONE },
    { "vkGetBufferDeviceAddress", (PFN_vkVoidFunction)vkGetBufferDeviceAddress, NULL, VKD_vkGetBufferDeviceAddress, VKE_NONE },
    { "vkGetBufferDeviceAddressEXT", (PFN_vkVoidFunction)trampoline_vkGetBufferDeviceAddressEXT, NULL, VKD_vkGetBufferDeviceAddressEXT, VKE_NONE },
    { "vkGetBufferDeviceAddressKHR", (PFN_vkVoidFunction)trampoline_vkGetBufferDeviceAddressKHR, NULL, VKD_vkGetBufferDeviceAddressKHR, VKE_NONE },
    { "vkGetBufferMemoryRequirements", (PFN_vkVoidFunction)vkGetBufferMemoryRequirements, NULL, VKD_vkGetBufferMemoryRequirements, VKE_NONE },
    { "vkGetBufferMemoryRequirements2", (PFN_vkVoidFunction)vkGetBufferMemoryRequirements2, NULL, VKD_vkGetBufferMemoryRequirements2, VKE_NONE },
    { "vkGetBufferMemoryRequirements2KHR", (PFN_vkVoidFunction)trampoline_vkGetBufferMemoryRequirements2KHR, NULL, VKD_vkGetBufferMemoryRequirements2KHR, VKE_NONE },
    { "vkGetBufferOpaqueCaptureAddress", (PFN_vkVoidFunction)vkGetBufferOpaqueCaptureAddress, NULL, VKD_vkGetBufferOpaqueCaptureAddress, VKE_NONE },
    { "vkGetBufferOpaqueCaptureAddressKHR", (PFN_vkVoidFunction)trampoline_vkGetBufferOpaqueCaptureAddressKHR, NULL, VKD_vkGetBufferOpaqueCaptureAddressKHR, VKE_NONE },
    { "vkGetBufferOpaqueCaptureDescriptorDataEXT", (PFN_vkVoidFunction)trampoline_vkGetBufferOpaqueCaptureDescriptorDataEXT, NULL, VKD_vkGetBufferOpaqueCaptureDescriptorDataEXT, VKE_NONE },
    { "vkGetCalibratedTimestampsEXT", (PFN_vkVoidFunction)trampoline_vkGetCalibratedTimestampsEXT, NULL, VKD_vkGetCalibratedTimestampsEXT, VKE_NONE },
    { "vkGetCalibratedTimestampsKHR", (PFN_vkVoidFunction)trampoline_vkGetCalibratedTimestampsKHR, NULL, VKD_vkGetCalibratedTimestampsKHR, VKE_NONE },
    { "vkGetClusterAccelerationStructureBuildSizesNV", (PFN_vkVoidFunction)trampoline_vkGetClusterAccelerationStructureBuildSizesNV, NULL, VKD_vkGetClusterAccelerationStructureBuildSizesNV, VKE_NONE },
    { "vkGetDataGraphPipelineAvailablePropertiesARM", (PFN_vkVoidFunction)trampoline_vkGetDataGraphPipelineAvailablePropertiesARM, NULL, VKD_vkGetDataGraphPipelineAvailablePropertiesARM, VKE_NONE },
    { "vkGetDataGraphPipelinePropertiesARM", (PFN_vkVoidFunction)trampoline_vkGetDataGraphPipelinePropertiesARM, NULL, VKD_vkGetDataGraphPipelinePropertiesARM, VKE_NONE },
    { "vkGetDataGraphPipelineSessionBindPointRequirementsARM", (PFN_vkVoidFunction)trampoline_vkGetDataGraphPipelineSessionBindPointRequirementsARM, NULL, VKD_vkGetDataGraphPipelineSessionBindPointRequirementsARM, VKE_NONE },
    { "vkGetDataGraphPipelineSessionMemoryRequirementsARM", (PFN_vkVoidFunction)trampoline_vkGetDataGraphPipelineSessionMemoryRequirementsARM, NULL, VKD_vkGetDataGraphPipelineSessionMemoryRequirementsARM, VKE_NONE },
    { "vkGetDeferredOperationMaxConcurrencyKHR", (PFN_vkVoidFunction)trampoline_vkGetDeferredOperationMaxConcurrencyKHR, NULL, VKD_vkGetDeferredOperationMaxConcurrencyKHR, VKE_NONE },
    { "vkGetDeferredOperationResultKHR", (PFN_vkVoidFunction)trampoline_vkGetDeferredOperationResultKHR, NULL, VKD_vkGetDeferredOperationResultKHR, VKE_NONE },
    { "vkGetDescriptorEXT", (PFN_vkVoidFunction)trampoline_vkGetDescriptorEXT, NULL, VKD_vkGetDescriptorEXT, VKE_NONE },
    { "vkGetDescriptorSetHostMappingVALVE", (PFN_vkVoidFunction)trampoline_vkGetDescriptorSetHostMappingVALVE, NULL, VKD_vkGetDescriptorSetHostMappingVALVE, VKE_NONE },
    { "vkGetDescriptorSetLayoutBindingOffsetEXT", (PFN_vkVoidFunction)trampoline_vkGetDescriptorSetLayoutBindingOffsetEXT, NULL, VKD_vkGetDescriptorSetLayoutBindingOffsetEXT, VKE_NONE },
    { "vkGetDescriptorSetLayoutHostMappingInfoVALVE", (PFN_vkVoidFunction)trampoline_vkGetDescriptorSetLayoutHostMappingInfoVALVE, NULL, VKD_vkGetDescriptorSetLayoutHostMappingInfoVALVE, VKE_NONE },
    { "vkGetDescriptorSetLayoutSizeEXT", (PFN_vkVoidFunction)trampoline_vkGetDescriptorSetLayoutSizeEXT, NULL, VKD_vkGetDescriptorSetLayoutSizeEXT, VKE_NONE },
    { "vkGetDescriptorSetLayoutSupport", (PFN_vkVoidFunction)vkGetDescriptorSetLayoutSupport, NULL, VKD_vkGetDescriptorSetLayoutSupport, VKE_NONE },
    { "vkGetDescriptorSetLayoutSupportKHR", (PFN_vkVoidFunction)trampoline_vkGetDescriptorSetLayoutSupportKHR, NULL, VKD_vkGetDescriptorSetLayoutSupportKHR, VKE_NONE },
    { "vkGetDeviceAccelerationStructureCompatibilityKHR", (PFN_vkVoidFunction)trampoline_vkGetDeviceAccelerationStructureCompatibilityKHR, NULL, VKD_vkGetDeviceAccelerationStructureCompatibilityKHR, VKE_NONE },
    { "vkGetDeviceBufferMemoryRequirements", (PFN_vkVoidFunction)vkGetDeviceBufferMemoryRequirements, NULL, VKD_vkGetDeviceBufferMemoryRequirements, VKE_NONE },
    { "vkGetDeviceBufferMemoryRequirementsKHR", (PFN_vkVoidFunction)trampoline_vkGetDeviceBufferMemoryRequirementsKHR, NULL, VKD_vkGetDeviceBufferMemoryRequirementsKHR, VKE_NONE },
    { "vkGetDeviceCombinedImageSamplerIndexNVX", (PFN_vkVoidFunction)trampoline_vkGetDeviceCombinedImageSamplerIndexNVX, NULL, VKD_vkGetDeviceCombinedImageSamplerIndexNVX, VKE_NONE },
    { "vkGetDeviceFaultDebugInfoKHR", (PFN_vkVoidFunction)trampoline_vkGetDeviceFaultDebugInfoKHR, NULL, VKD_vkGetDeviceFaultDebugInfoKHR, VKE_NONE },
    { "vkGetDeviceFaultInfoEXT", (PFN_vkVoidFunction)trampoline_vkGetDeviceFaultInfoEXT, NULL, VKD_vkGetDeviceFaultInfoEXT, VKE_NONE },
    { "vkGetDeviceFaultReportsKHR", (PFN_vkVoidFunction)trampoline_vkGetDeviceFaultReportsKHR, NULL, VKD_vkGetDeviceFaultReportsKHR, VKE_NONE },
    { "vkGetDeviceGroupPeerMemoryFeatures", (PFN_vkVoidFunction)vkGetDeviceGroupPeerMemoryFeatures, NULL, VKD_vkGetDeviceGroupPeerMemoryFeatures, VKE_NONE },
    { "vkGetDeviceGroupPeerMemoryFeaturesKHR", (PFN_vkVoidFunction)trampoline_vkGetDeviceGroupPeerMemoryFeaturesKHR, NULL, VKD_vkGetDeviceGroupPeerMemoryFeaturesKHR, VKE_NONE },
    { "vkGetDeviceGroupPresentCapabilitiesKHR", (PFN_vkVoidFunction)vkGetDeviceGroupPresentCapabilitiesKHR, NULL, VKD_vkGetDeviceGroupPresentCapabilitiesKHR, VKE_KHR_surface },
    { "vkGetDeviceGroupSurfacePresentModes2EXT", (PFN_vkVoidFunction)trampoline_vkGetDeviceGroupSurfacePresentModes2EXT, (PFN_vkVoidFunction)terminator_vkGetDeviceGroupSurfacePresentModes2EXT, VKD_vkGetDeviceGroupSurfacePresentModes2EXT, VKE_NONE },
    { "vkGetDeviceGroupSurfacePresentModesKHR", (PFN_vkVoidFunction)vkGetDeviceGroupSurfacePresentModesKHR, (PFN_vkVoidFunction)terminator_vkGetDeviceGroupSurfacePresentModesKHR, VKD_vkGetDeviceGroupSurfacePresentModesKHR, VKE_KHR_surface },
    { "vkGetDeviceImageMemoryRequirements", (PFN_vkVoidFunction)vkGetDeviceImageMemoryRequirements, NULL, VKD_vkGetDeviceImageMemoryRequirements, VKE_NONE },
    { "vkGetDeviceImageMemoryRequirementsKHR", (PFN_vkVoidFunction)trampoline_vkGetDeviceImageMemoryRequirementsKHR, NULL, VKD_vkGetDeviceImageMemoryRequirementsKHR, VKE_NONE },
    { "vkGetDeviceImageSparseMemoryRequirements", (PFN_vkVoidFunction)vkGetDeviceImageSparseMemoryRequirements, NULL, VKD_vkGetDeviceImageSparseMemoryRequirements, VKE_NONE },
    { "vkGetDeviceImageSparseMemoryRequirementsKHR", (PFN_vkVoidFunction)trampoline_vkGetDeviceImageSparseMemoryRequirementsKHR, NULL, VKD_vkGetDeviceImageSparseMemoryRequirementsKHR, VKE_NONE },
    { "vkGetDeviceImageSubresourceLayout", (PFN_vkVoidFunction)vkGetDeviceImageSubresourceLayout, NULL, VKD_vkGetDeviceImageSubresourceLayout, VKE_NONE },
    { "vkGetDeviceImageSubresourceLayoutKHR", (PFN_vkVoidFunction)trampoline_vkGetDeviceImageSubresourceLayoutKHR, NULL, VKD_vkGetDeviceImageSubresourceLayoutKHR, VKE_NONE },
    { "vkGetDeviceMemoryCommitment", (PFN_vkVoidFunction)vkGetDeviceMemoryCommitment, NULL, VKD_vkGetDeviceMemoryCommitment, VKE_NONE },
    { "vkGetDeviceMemoryOpaqueCaptureAddress", (PFN_vkVoidFunction)vkGetDeviceMemoryOpaqueCaptureAddress, NULL, VKD_vkGetDeviceMemoryOpaqueCaptureAddress, VKE_NONE },
    { "vkGetDeviceMemoryOpaqueCaptureAddressKHR", (PFN_vkVoidFunction)trampoline_vkGetDeviceMemoryOpaqueCaptureAddressKHR, NULL, VKD_vkGetDeviceMemoryOpaqueCaptureAddressKHR, VKE_NONE },
    { "vkGetDeviceMicromapCompatibilityEXT", (PFN_vkVoidFunction)trampoline_vkGetDeviceMicromapCompatibilityEXT, NULL, VKD_vkGetDeviceMicromapCompatibilityEXT, VKE_NONE },
    { "vkGetDeviceProcAddr", (PFN_vkVoidFunction)vkGetDeviceProcAddr, NULL, VKD_vkGetDeviceProcAddr, VKE_NONE },
    { "vkGetDeviceQueue", (PFN_vkVoidFunction)vkGetDeviceQueue, NULL, VKD_vkGetDeviceQueue, VKE_NONE },
    { "vkGetDeviceQueue2", (PFN_vkVoidFunction)vkGetDeviceQueue2, NULL, VKD_vkGetDeviceQueue2, VKE_NONE },
    { "vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI", (PFN_vkVoidFunction)trampoline_vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI, NULL, VKD_vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI, VKE_NONE },
    { "vkGetDeviceTensorMemoryRequirementsARM", (PFN_vkVoidFunction)trampoline_vkGetDeviceTensorMemoryRequirementsARM, NULL, VKD_vkGetDeviceTensorMemoryRequirementsARM, VKE_NONE },
    { "vkGetDynamicRenderingTilePropertiesQCOM", (PFN_vkVoidFunction)trampoline_vkGetDynamicRenderingTilePropertiesQCOM, NULL, VKD_vkGetDynamicRenderingTilePropertiesQCOM, VKE_NONE },
    { "vkGetEncodedVideoSessionParametersKHR", (PFN_vkVoidFunction)trampoline_vkGetEncodedVideoSessionParametersKHR, NULL, VKD_vkGetEncodedVideoSessionParametersKHR, VKE_NONE },
    { "vkGetEventStatus", (PFN_vkVoidFunction)vkGetEventStatus, NULL, VKD_vkGetEventStatus, VKE_NONE },
    { "vkGetExternalComputeQueueDataNV", (PFN_vkVoidFunction)trampoline_vkGetExternalComputeQueueDataNV, NULL, VKD_vkGetExternalComputeQueueDataNV, VKE_NONE },
    { "vkGetFenceFdKHR", (PFN_vkVoidFunction)trampoline_vkGetFenceFdKHR, NULL, VKD_vkGetFenceFdKHR, VKE_NONE },
    { "vkGetFenceStatus", (PFN_vkVoidFunction)vkGetFenceStatus, NULL, VKD_vkGetFenceStatus, VKE_NONE },
    { "vkGetFenceWin32HandleKHR", (PFN_vkVoidFunction)trampoline_vkGetFenceWin32HandleKHR, NULL, VKD_vkGetFenceWin32HandleKHR, VKE_NONE },
    { "vkGetFramebufferTilePropertiesQCOM", (PFN_vkVoidFunction)trampoline_vkGetFramebufferTilePropertiesQCOM, NULL, VKD_vkGetFramebufferTilePropertiesQCOM, VKE_NONE },
    { "vkGetGeneratedCommandsMemoryRequirementsEXT", (PFN_vkVoidFunction)trampoline_vkGetGeneratedCommandsMemoryRequirementsEXT, NULL, VKD_vkGetGeneratedCommandsMemoryRequirementsEXT, VKE_NONE },
    { "vkGetGeneratedCommandsMemoryRequirementsNV", (PFN_vkVoidFunction)trampoline_vkGetGeneratedCommandsMemoryRequirementsNV, NULL, VKD_vkGetGeneratedCommandsMemoryRequirementsNV, VKE_NONE },
    { "vkGetGpaDeviceClockInfoAMD", (PFN_vkVoidFunction)trampoline_vkGetGpaDeviceClockInfoAMD, NULL, VKD_vkGetGpaDeviceClockInfoAMD, VKE_NONE },
    { "vkGetGpaSessionResultsAMD", (PFN_vkVoidFunction)trampoline_vkGetGpaSessionResultsAMD, NULL, VKD_vkGetGpaSessionResultsAMD, VKE_NONE },
    { "vkGetGpaSessionStatusAMD", (PFN_vkVoidFunction)trampoline_vkGetGpaSessionStatusAMD, NULL, VKD_vkGetGpaSessionStatusAMD, VKE_NONE },
    { "vkGetImageDrmFormatModifierPropertiesEXT", (PFN_vkVoidFunction)trampoline_vkGetImageDrmFormatModifierPropertiesEXT, NULL, VKD_vkGetImageDrmFormatModifierPropertiesEXT, VKE_NONE },
    { "vkGetImageMemoryRequirements", (PFN_vkVoidFunction)vkGetImageMemoryRequirements, NULL, VKD_vkGetImageMemoryRequirements, VKE_NONE },
    { "vkGetImageMemoryRequirements2", (PFN_vkVoidFunction)vkGetImageMemoryRequirements2, NULL, VKD_vkGetImageMemoryRequirements2, VKE_NONE },
    { "vkGetImageMemoryRequirements2KHR", (PFN_vkVoidFunction)trampoline_vkGetImageMemoryRequirements2KHR, NULL, VKD_vkGetImageMemoryRequirements2KHR, VKE_NONE },
    { "vkGetImageOpaqueCaptureDataEXT", (PFN_vkVoidFunction)trampoline_vkGetImageOpaqueCaptureDataEXT, NULL, VKD_vkGetImageOpaqueCaptureDataEXT, VKE_NONE },
    { "vkGetImageOpaqueCaptureDescriptorDataEXT", (PFN_vkVoidFunction)trampoline_vkGetImageOpaqueCaptureDescriptorDataEXT, NULL, VKD_vkGetImageOpaqueCaptureDescriptorDataEXT, VKE_NONE },
    { "vkGetImageSparseMemoryRequirements", (PFN_vkVoidFunction)vkGetImageSparseMemoryRequirements, NULL, VKD_vkGetImageSparseMemoryRequirements, VKE_NONE },
    { "vkGetImageSparseMemoryRequirements2", (PFN_vkVoidFunction)vkGetImageSparseMemoryRequirements2, NULL, VKD_vkGetImageSparseMemoryRequirements2, VKE_NONE },
    { "vkGetImageSparseMemoryRequirements2KHR", (PFN_vkVoidFunction)trampoline_vkGetImageSparseMemoryRequirements2KHR, NULL, VKD_vkGetImageSparseMemoryRequirements2KHR, VKE_NONE },
    { "vkGetImageSubresourceLayout", (PFN_vkVoidFunction)vkGetImageSubresourceLayout, NULL, VKD_vkGetImageSubresourceLayout, VKE_NONE },
    { "vkGetImageSubresourceLayout2", (PFN_vkVoidFunction)vkGetImageSubresourceLayout2, NULL, VKD_vkGetImageSubresourceLayout2, VKE_NONE },
    { "vkGetImageSubresourceLayout2EXT", (PFN_vkVoidFunction)trampoline_vkGetImageSubresourceLayout2EXT, NULL, VKD_vkGetImageSubresourceLayout2EXT, VKE_NONE },
    { "vkGetImageSubresourceLayout2KHR", (PFN_vkVoidFunction)trampoline_vkGetImageSubresourceLayout2KHR, NULL, VKD_vkGetImageSubresourceLayout2KHR, VKE_NONE },
    { "vkGetImageViewAddressNVX", (PFN_vkVoidFunction)trampoline_vkGetImageViewAddressNVX, NULL, VKD_vkGetImageViewAddressNVX, VKE_NONE },
    { "vkGetImageViewHandle64NVX", (PFN_vkVoidFunction)trampoline_vkGetImageViewHandle64NVX, NULL, VKD_vkGetImageViewHandle64NVX, VKE_NONE },
    { "vkGetImageViewHandleNVX", (PFN_vkVoidFunction)trampoline_vkGetImageViewHandleNVX, NULL, VKD_vkGetImageViewHandleNVX, VKE_NONE },
    { "vkGetImageViewOpaqueCaptureDescriptorDataEXT", (PFN_vkVoidFunction)trampoline_vkGetImageViewOpaqueCaptureDescriptorDataEXT, NULL, VKD_vkGetImageViewOpaqueCaptureDescriptorDataEXT, VKE_NONE },
    { "vkGetLatencyTimingsNV", (PFN_vkVoidFunction)trampoline_vkGetLatencyTimingsNV, NULL, VKD_vkGetLatencyTimingsNV, VKE_NONE },
    { "vkGetMemoryFdKHR", (PFN_vkVoidFunction)trampoline_vkGetMemoryFdKHR, NULL, VKD_vkGetMemoryFdKHR, VKE_NONE },
    { "vkGetMemoryFdPropertiesKHR", (PFN_vkVoidFunction)trampoline_vkGetMemoryFdPropertiesKHR, NULL, VKD_vkGetMemoryFdPropertiesKHR, VKE_NONE },
    { "vkGetMemoryHostPointerPropertiesEXT", (PFN_vkVoidFunction)trampoline_vkGetMemoryHostPointerPropertiesEXT, NULL, VKD_vkGetMemoryHostPointerPropertiesEXT, VKE_NONE },
    { "vkGetMemoryRemoteAddressNV", (PFN_vkVoidFunction)trampoline_vkGetMemoryRemoteAddressNV, NULL, VKD_vkGetMemoryRemoteAddressNV, VKE_NONE },
    { "vkGetMemoryWin32HandleKHR", (PFN_vkVoidFunction)trampoline_vkGetMemoryWin32HandleKHR, NULL, VKD_vkGetMemoryWin32HandleKHR, VKE_NONE },
    { "vkGetMemoryWin32HandleNV", (PFN_vkVoidFunction)trampoline_vkGetMemoryWin32HandleNV, NULL, VKD_vkGetMemoryWin32HandleNV, VKE_NONE },
    { "vkGetMemoryWin32HandlePropertiesKHR", (PFN_vkVoidFunction)trampoline_vkGetMemoryWin32HandlePropertiesKHR, NULL, VKD_vkGetMemoryWin32HandlePropertiesKHR, VKE_NONE },
    { "vkGetMicromapBuildSizesEXT", (PFN_vkVoidFunction)trampoline_vkGetMicromapBuildSizesEXT, NULL, VKD_vkGetMicromapBuildSizesEXT, VKE_NONE },
    { "vkGetPartitionedAccelerationStructuresBuildSizesNV", (PFN_vkVoidFunction)trampoline_vkGetPartitionedAccelerationStructuresBuildSizesNV, NULL, VKD_vkGetPartitionedAccelerationStructuresBuildSizesNV, VKE_NONE },
    { "vkGetPastPresentationTimingEXT", (PFN_vkVoidFunction)trampoline_vkGetPastPresentationTimingEXT, NULL, VKD_vkGetPastPresentationTimingEXT, VKE_NONE },
    { "vkGetPastPresentationTimingGOOGLE", (PFN_vkVoidFunction)trampoline_vkGetPastPresentationTimingGOOGLE, NULL, VKD_vkGetPastPresentationTimingGOOGLE, VKE_NONE },
    { "vkGetPerformanceParameterINTEL", (PFN_vkVoidFunction)trampoline_vkGetPerformanceParameterINTEL, NULL, VKD_vkGetPerformanceParameterINTEL, VKE_NONE },
    { "vkGetPipelineBinaryDataKHR", (PFN_vkVoidFunction)trampoline_vkGetPipelineBinaryDataKHR, NULL, VKD_vkGetPipelineBinaryDataKHR, VKE_NONE },
    { "vkGetPipelineCacheData", (PFN_vkVoidFunction)vkGetPipelineCacheData, NULL, VKD_vkGetPipelineCacheData, VKE_NONE },
    { "vkGetPipelineExecutableInternalRepresentationsKHR", (PFN_vkVoidFunction)trampoline_vkGetPipelineExecutableInternalRepresentationsKHR, NULL, VKD_vkGetPipelineExecutableInternalRepresentationsKHR, VKE_NONE },
    { "vkGetPipelineExecutablePropertiesKHR", (PFN_vkVoidFunction)trampoline_vkGetPipelineExecutablePropertiesKHR, NULL, VKD_vkGetPipelineExecutablePropertiesKHR, VKE_NONE },
    { "vkGetPipelineExecutableStatisticsKHR", (PFN_vkVoidFunction)trampoline_vkGetPipelineExecutableStatisticsKHR, NULL, VKD_vkGetPipelineExecutableStatisticsKHR, VKE_NONE },
    { "vkGetPipelineIndirectDeviceAddressNV", (PFN_vkVoidFunction)trampoline_vkGetPipelineIndirectDeviceAddressNV, NULL, VKD_vkGetPipelineIndirectDeviceAddressNV, VKE_NONE },
    { "vkGetPipelineIndirectMemoryRequirementsNV", (PFN_vkVoidFunction)trampoline_vkGetPipelineIndirectMemoryRequirementsNV, NULL, VKD_vkGetPipelineIndirectMemoryRequirementsNV, VKE_NONE },
    { "vkGetPipelineKeyKHR", (PFN_vkVoidFunction)trampoline_vkGetPipelineKeyKHR, NULL, VKD_vkGetPipelineKeyKHR, VKE_NONE },
    { "vkGetPipelinePropertiesEXT", (PFN_vkVoidFunction)trampoline_vkGetPipelinePropertiesEXT, NULL, VKD_vkGetPipelinePropertiesEXT, VKE_NONE },
    { "vkGetPrivateData", (PFN_vkVoidFunction)vkGetPrivateData, NULL, VKD_vkGetPrivateData, VKE_NONE },
    { "vkGetPrivateDataEXT", (PFN_vkVoidFunction)trampoline_vkGetPrivateDataEXT, NULL, VKD_vkGetPrivateDataEXT, VKE_NONE },
    { "vkGetQueryPoolResults", (PFN_vkVoidFunction)vkGetQueryPoolResults, NULL, VKD_vkGetQueryPoolResults, VKE_NONE },
    { "vkGetQueueCheckpointData2NV", (PFN_vkVoidFunction)trampoline_vkGetQueueCheckpointData2NV, NULL, VKD_vkGetQueueCheckpointData2NV, VKE_NONE },
    { "vkGetQueueCheckpointDataNV", (PFN_vkVoidFunction)trampoline_vkGetQueueCheckpointDataNV, NULL, VKD_vkGetQueueCheckpointDataNV, VKE_NONE },
    { "vkGetRayTracingCaptureReplayShaderGroupHandlesKHR", (PFN_vkVoidFunction)trampoline_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR, NULL, VKD_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR, VKE_NONE },
    { "vkGetRayTracingShaderGroupHandlesKHR", (PFN_vkVoidFunction)trampoline_vkGetRayTracingShaderGroupHandlesKHR, NULL, VKD_vkGetRayTracingShaderGroupHandlesKHR, VKE_NONE },
    { "vkGetRayTracingShaderGroupHandlesNV", (PFN_vkVoidFunction)trampoline_vkGetRayTracingShaderGroupHandlesNV, NULL, VKD_vkGetRayTracingShaderGroupHandlesNV, VKE_NONE },
    { "vkGetRayTracingShaderGroupStackSizeKHR", (PFN_vkVoidFunction)trampoline_vkGetRayTracingShaderGroupStackSizeKHR, NULL, VKD_vkGetRayTracingShaderGroupStackSizeKHR, VKE_NONE },
    { "vkGetRefreshCycleDurationGOOGLE", (PFN_vkVoidFunction)trampoline_vkGetRefreshCycleDurationGOOGLE, NULL, VKD_vkGetRefreshCycleDurationGOOGLE, VKE_NONE },
    { "vkGetRenderAreaGranularity", (PFN_vkVoidFunction)vkGetRenderAreaGranularity, NULL, VKD_vkGetRenderAreaGranularity, VKE_NONE },
    { "vkGetRenderingAreaGranularity", (PFN_vkVoidFunction)vkGetRenderingAreaGranularity, NULL, VKD_vkGetRenderingAreaGranularity, VKE_NONE },
    { "vkGetRenderingAreaGranularityKHR", (PFN_vkVoidFunction)trampoline_vkGetRenderingAreaGranularityKHR, NULL, VKD_vkGetRenderingAreaGranularityKHR, VKE_NONE },
    { "vkGetSamplerOpaqueCaptureDescriptorDataEXT", (PFN_vkVoidFunction)trampoline_vkGetSamplerOpaqueCaptureDescriptorDataEXT, NULL, VKD_vkGetSamplerOpaqueCaptureDescriptorDataEXT, VKE_NONE },
    { "vkGetSemaphoreCounterValue", (PFN_vkVoidFunction)vkGetSemaphoreCounterValue, NULL, VKD_vkGetSemaphoreCounterValue, VKE_NONE },
    { "vkGetSemaphoreCounterValueKHR", (PFN_vkVoidFunction)trampoline_vkGetSemaphoreCounterValueKHR, NULL, VKD_vkGetSemaphoreCounterValueKHR, VKE_NONE },
    { "vkGetSemaphoreFdKHR", (PFN_vkVoidFunction)trampoline_vkGetSemaphoreFdKHR, NULL, VKD_vkGetSemaphoreFdKHR, VKE_NONE },
    { "vkGetSemaphoreWin32HandleKHR", (PFN_vkVoidFunction)trampoline_vkGetSemaphoreWin32HandleKHR, NULL, VKD_vkGetSemaphoreWin32HandleKHR, VKE_NONE },
    { "vkGetShaderBinaryDataEXT", (PFN_vkVoidFunction)trampoline_vkGetShaderBinaryDataEXT, NULL, VKD_vkGetShaderBinaryDataEXT, VKE_NONE },
    { "vkGetShaderInfoAMD", (PFN_vkVoidFunction)trampoline_vkGetShaderInfoAMD, NULL, VKD_vkGetShaderInfoAMD, VKE_NONE },
    { "vkGetShaderInstrumentationValuesARM", (PFN_vkVoidFunction)trampoline_vkGetShaderInstrumentationValuesARM, NULL, VKD_vkGetShaderInstrumentationValuesARM, VKE_NONE },
    { "vkGetShaderModuleCreateInfoIdentifierEXT", (PFN_vkVoidFunction)trampoline_vkGetShaderModuleCreateInfoIdentifierEXT, NULL, VKD_vkGetShaderModuleCreateInfoIdentifierEXT, VKE_NONE },
    { "vkGetShaderModuleIdentifierEXT", (PFN_vkVoidFunction)trampoline_vkGetShaderModuleIdentifierEXT, NULL, VKD_vkGetShaderModuleIdentifierEXT, VKE_NONE },
    { "vkGetSwapchainCounterEXT", (PFN_vkVoidFunction)trampoline_vkGetSwapchainCounterEXT, NULL, VKD_vkGetSwapchainCounterEXT, VKE_NONE },
    { "vkGetSwapchainImagesKHR", (PFN_vkVoidFunction)vkGetSwapchainImagesKHR, NULL, VKD_vkGetSwapchainImagesKHR, VKE_NONE },
    { "vkGetSwapchainStatusKHR", (PFN_vkVoidFunction)trampoline_vkGetSwapchainStatusKHR, NULL, VKD_vkGetSwapchainStatusKHR, VKE_NONE },
    { "vkGetSwapchainTimeDomainPropertiesEXT", (PFN_vkVoidFunction)trampoline_vkGetSwapchainTimeDomainPropertiesEXT, NULL, VKD_vkGetSwapchainTimeDomainPropertiesEXT, VKE_NONE },
    { "vkGetSwapchainTimingPropertiesEXT", (PFN_vkVoidFunction)trampoline_vkGetSwapchainTimingPropertiesEXT, NULL, VKD_vkGetSwapchainTimingPropertiesEXT, VKE_NONE },
    { "vkGetTensorMemoryRequirementsARM", (PFN_vkVoidFunction)trampoline_vkGetTensorMemoryRequirementsARM, NULL, VKD_vkGetTensorMemoryRequirementsARM, VKE_NONE },
    { "vkGetTensorOpaqueCaptureDataARM", (PFN_vkVoidFunction)trampoline_vkGetTensorOpaqueCaptureDataARM, NULL, VKD_vkGetTensorOpaqueCaptureDataARM, VKE_NONE },
    { "vkGetTensorOpaqueCaptureDescriptorDataARM", (PFN_vkVoidFunction)trampoline_vkGetTensorOpaqueCaptureDescriptorDataARM, NULL, VKD_vkGetTensorOpaqueCaptureDescriptorDataARM, VKE_NONE },
    { "vkGetTensorViewOpaqueCaptureDescriptorDataARM", (PFN_vkVoidFunction)trampoline_vkGetTensorViewOpaqueCaptureDescriptorDataARM, NULL, VKD_vkGetTensorViewOpaqueCaptureDescriptorDataARM, VKE_NONE },
    { "vkGetValidationCacheDataEXT", (PFN_vkVoidFunction)trampoline_vkGetValidationCacheDataEXT, NULL, VKD_vkGetValidationCacheDataEXT, VKE_NONE },
    { "vkGetVideoSessionMemoryRequirementsKHR", (PFN_vkVoidFunction)trampoline_vkGetVideoSessionMemoryRequirementsKHR, NULL, VKD_vkGetVideoSessionMemoryRequirementsKHR, VKE_NONE },
    { "vkImportFenceFdKHR", (PFN_vkVoidFunction)trampoline_vkImportFenceFdKHR, NULL, VKD_vkImportFenceFdKHR, VKE_NONE },
    { "vkImportFenceWin32HandleKHR", (PFN_vkVoidFunction)trampoline_vkImportFenceWin32HandleKHR, NULL, VKD_vkImportFenceWin32HandleKHR, VKE_NONE },
    { "vkImportSemaphoreFdKHR", (PFN_vkVoidFunction)trampoline_vkImportSemaphoreFdKHR, NULL, VKD_vkImportSemaphoreFdKHR, VKE_NONE },
    { "vkImportSemaphoreWin32HandleKHR", (PFN_vkVoidFunction)trampoline_vkImportSemaphoreWin32HandleKHR, NULL, VKD_vkImportSemaphoreWin32HandleKHR, VKE_NONE },
    { "vkInitializePerformanceApiINTEL", (PFN_vkVoidFunction)trampoline_vkInitializePerformanceApiINTEL, NULL, VKD_vkInitializePerformanceApiINTEL, VKE_NONE },
    { "vkInvalidateMappedMemoryRanges", (PFN_vkVoidFunction)vkInvalidateMappedMemoryRanges, NULL, VKD_vkInvalidateMappedMemoryRanges, VKE_NONE },
    { "vkLatencySleepNV", (PFN_vkVoidFunction)trampoline_vkLatencySleepNV, NULL, VKD_vkLatencySleepNV, VKE_NONE },
    { "vkMapMemory", (PFN_vkVoidFunction)vkMapMemory, NULL, VKD_vkMapMemory, VKE_NONE },
    { "vkMapMemory2", (PFN_vkVoidFunction)vkMapMemory2, NULL, VKD_vkMapMemory2, VKE_NONE },
    { "vkMapMemory2KHR", (PFN_vkVoidFunction)trampoline_vkMapMemory2KHR, NULL, VKD_vkMapMemory2KHR, VKE_NONE },
    { "vkMergePipelineCaches", (PFN_vkVoidFunction)vkMergePipelineCaches, NULL, VKD_vkMergePipelineCaches, VKE_NONE },
    { "vkMergeValidationCachesEXT", (PFN_vkVoidFunction)trampoline_vkMergeValidationCachesEXT, NULL, VKD_vkMergeValidationCachesEXT, VKE_NONE },
    { "vkQueueBeginDebugUtilsLabelEXT", (PFN_vkVoidFunction)trampoline_vkQueueBeginDebugUtilsLabelEXT, (PFN_vkVoidFunction)terminator_vkQueueBeginDebugUtilsLabelEXT, VKD_vkQueueBeginDebugUtilsLabelEXT, VKE_EXT_debug_utils },
    { "vkQueueBindSparse", (PFN_vkVoidFunction)vkQueueBindSparse, NULL, VKD_vkQueueBindSparse, VKE_NONE },
    { "vkQueueEndDebugUtilsLabelEXT", (PFN_vkVoidFunction)trampoline_vkQueueEndDebugUtilsLabelEXT, (PFN_vkVoidFunction)terminator_vkQueueEndDebugUtilsLabelEXT, VKD_vkQueueEndDebugUtilsLabelEXT, VKE_EXT_debug_utils },
    { "vkQueueInsertDebugUtilsLabelEXT", (PFN_vkVoidFunction)trampoline_vkQueueInsertDebugUtilsLabelEXT, (PFN_vkVoidFunction)terminator_vkQueueInsertDebugUtilsLabelEXT, VKD_vkQueueInsertDebugUtilsLabelEXT, VKE_EXT_debug_utils },
    { "vkQueueNotifyOutOfBandNV", (PFN_vkVoidFunction)trampoline_vkQueueNotifyOutOfBandNV, NULL, VKD_vkQueueNotifyOutOfBandNV, VKE_NONE },
    { "vkQueuePresentKHR", (PFN_vkVoidFunction)vkQueuePresentKHR, NULL, VKD_vkQueuePresentKHR, VKE_NONE },
    { "vkQueueSetPerfHintQCOM", (PFN_vkVoidFunction)trampoline_vkQueueSetPerfHintQCOM, NULL, VKD_vkQueueSetPerfHintQCOM, VKE_NONE },
    { "vkQueueSetPerformanceConfigurationINTEL", (PFN_vkVoidFunction)trampoline_vkQueueSetPerformanceConfigurationINTEL, NULL, VKD_vkQueueSetPerformanceConfigurationINTEL, VKE_NONE },
    { "vkQueueSubmit", (PFN_vkVoidFunction)vkQueueSubmit, NULL, VKD_vkQueueSubmit, VKE_NONE },
    { "vkQueueSubmit2", (PFN_vkVoidFunction)vkQueueSubmit2, NULL, VKD_vkQueueSubmit2, VKE_NONE },
    { "vkQueueSubmit2KHR", (PFN_vkVoidFunction)trampoline_vkQueueSubmit2KHR, NULL, VKD_vkQueueSubmit2KHR, VKE_NONE },
    { "vkQueueWaitIdle", (PFN_vkVoidFunction)vkQueueWaitIdle, NULL, VKD_vkQueueWaitIdle, VKE_NONE },
    { "vkRegisterCustomBorderColorEXT", (PFN_vkVoidFunction)trampoline_vkRegisterCustomBorderColorEXT, NULL, VKD_vkRegisterCustomBorderColorEXT, VKE_NONE },
    { "vkRegisterDeviceEventEXT", (PFN_vkVoidFunction)trampoline_vkRegisterDeviceEventEXT, NULL, VKD_vkRegisterDeviceEventEXT, VKE_NONE },
    { "vkRegisterDisplayEventEXT", (PFN_vkVoidFunction)trampoline_vkRegisterDisplayEventEXT, NULL, VKD_vkRegisterDisplayEventEXT, VKE_NONE },
    { "vkReleaseCapturedPipelineDataKHR", (PFN_vkVoidFunction)trampoline_vkReleaseCapturedPipelineDataKHR, NULL, VKD_vkReleaseCapturedPipelineDataKHR, VKE_NONE },
    { "vkReleaseFullScreenExclusiveModeEXT", (PFN_vkVoidFunction)trampoline_vkReleaseFullScreenExclusiveModeEXT, NULL, VKD_vkReleaseFullScreenExclusiveModeEXT, VKE_NONE },
    { "vkReleasePerformanceConfigurationINTEL", (PFN_vkVoidFunction)trampoline_vkReleasePerformanceConfigurationINTEL, NULL, VKD_vkReleasePerformanceConfigurationINTEL, VKE_NONE },
    { "vkReleaseProfilingLockKHR", (PFN_vkVoidFunction)trampoline_vkReleaseProfilingLockKHR, NULL, VKD_vkReleaseProfilingLockKHR, VKE_NONE },
    { "vkReleaseSwapchainImagesEXT", (PFN_vkVoidFunction)trampoline_vkReleaseSwapchainImagesEXT, NULL, VKD_vkReleaseSwapchainImagesEXT, VKE_NONE },
    { "vkReleaseSwapchainImagesKHR", (PFN_vkVoidFunction)trampoline_vkReleaseSwapchainImagesKHR, NULL, VKD_vkReleaseSwapchainImagesKHR, VKE_NONE },
    { "vkResetCommandBuffer", (PFN_vkVoidFunction)vkResetCommandBuffer, NULL, VKD_vkResetCommandBuffer, VKE_NONE },
    { "vkResetCommandPool", (PFN_vkVoidFunction)vkResetCommandPool, NULL, VKD_vkResetCommandPool, VKE_NONE },
    { "vkResetDescriptorPool", (PFN_vkVoidFunction)vkResetDescriptorPool, NULL, VKD_vkResetDescriptorPool, VKE_NONE },
    { "vkResetEvent", (PFN_vkVoidFunction)vkResetEvent, NULL, VKD_vkResetEvent, VKE_NONE },
    { "vkResetFences", (PFN_vkVoidFunction)vkResetFences, NULL, VKD_vkResetFences, VKE_NONE },
    { "vkResetGpaSessionAMD", (PFN_vkVoidFunction)trampoline_vkResetGpaSessionAMD, NULL, VKD_vkResetGpaSessionAMD, VKE_NONE },
    { "vkResetQueryPool", (PFN_vkVoidFunction)vkResetQueryPool, NULL, VKD_vkResetQueryPool, VKE_NONE },
    { "vkResetQueryPoolEXT", (PFN_vkVoidFunction)trampoline_vkResetQueryPoolEXT, NULL, VKD_vkResetQueryPoolEXT, VKE_NONE },
    { "vkSetDebugUtilsObjectNameEXT", (PFN_vkVoidFunction)trampoline_vkSetDebugUtilsObjectNameEXT, (PFN_vkVoidFunction)terminator_vkSetDebugUtilsObjectNameEXT, VKD_vkSetDebugUtilsObjectNameEXT, VKE_EXT_debug_utils },
    { "vkSetDebugUtilsObjectTagEXT", (PFN_vkVoidFunction)trampoline_vkSetDebugUtilsObjectTagEXT, (PFN_vkVoidFunction)terminator_vkSetDebugUtilsObjectTagEXT, VKD_vkSetDebugUtilsObjectTagEXT, VKE_EXT_debug_utils },
    { "vkSetDeviceMemoryPriorityEXT", (PFN_vkVoidFunction)trampoline_vkSetDeviceMemoryPriorityEXT, NULL, VKD_vkSetDeviceMemoryPriorityEXT, VKE_NONE },
    { "vkSetEvent", (PFN_vkVoidFunction)vkSetEvent, NULL, VKD_vkSetEvent, VKE_NONE },
    { "vkSetGpaDeviceClockModeAMD", (PFN_vkVoidFunction)trampoline_vkSetGpaDeviceClockModeAMD, NULL, VKD_vkSetGpaDeviceClockModeAMD, VKE_NONE },
    { "vkSetHdrMetadataEXT", (PFN_vkVoidFunction)trampoline_vkSetHdrMetadataEXT, NULL, VKD_vkSetHdrMetadataEXT, VKE_NONE },
    { "vkSetLatencyMarkerNV", (PFN_vkVoidFunction)trampoline_vkSetLatencyMarkerNV, NULL, VKD_vkSetLatencyMarkerNV, VKE_NONE },
    { "vkSetLatencySleepModeNV", (PFN_vkVoidFunction)trampoline_vkSetLatencySleepModeNV, NULL, VKD_vkSetLatencySleepModeNV, VKE_NONE },
    { "vkSetLocalDimmingAMD", (PFN_vkVoidFunction)trampoline_vkSetLocalDimmingAMD, NULL, VKD_vkSetLocalDimmingAMD, VKE_NONE },
    { "vkSetPrivateData", (PFN_vkVoidFunction)vkSetPrivateData, NULL, VKD_vkSetPrivateData, VKE_NONE },
    { "vkSetPrivateDataEXT", (PFN_vkVoidFunction)trampoline_vkSetPrivateDataEXT, NULL, VKD_vkSetPrivateDataEXT, VKE_NONE },
    { "vkSetSwapchainPresentTimingQueueSizeEXT", (PFN_vkVoidFunction)trampoline_vkSetSwapchainPresentTimingQueueSizeEXT, NULL, VKD_vkSetSwapchainPresentTimingQueueSizeEXT, VKE_NONE },
    { "vkSignalSemaphore", (PFN_vkVoidFunction)vkSignalSemaphore, NULL, VKD_vkSignalSemaphore, VKE_NONE },
    { "vkSignalSemaphoreKHR", (PFN_vkVoidFunction)trampoline_vkSignalSemaphoreKHR, NULL, VKD_vkSignalSemaphoreKHR, VKE_NONE },
    { "vkTransitionImageLayout", (PFN_vkVoidFunction)vkTransitionImageLayout, NULL, VKD_vkTransitionImageLayout, VKE_NONE },
    { "vkTransitionImageLayoutEXT", (PFN_vkVoidFunction)trampoline_vkTransitionImageLayoutEXT, NULL, VKD_vkTransitionImageLayoutEXT, VKE_NONE },
    { "vkTrimCommandPool", (PFN_vkVoidFunction)vkTrimCommandPool, NULL, VKD_vkTrimCommandPool, VKE_NONE },
    { "vkTrimCommandPoolKHR", (PFN_vkVoidFunction)trampoline_vkTrimCommandPoolKHR, NULL, VKD_vkTrimCommandPoolKHR, VKE_NONE },
    { "vkUninitializePerformanceApiINTEL", (PFN_vkVoidFunction)trampoline_vkUninitializePerformanceApiINTEL, NULL, VKD_vkUninitializePerformanceApiINTEL, VKE_NONE },
    { "vkUnmapMemory", (PFN_vkVoidFunction)vkUnmapMemory, NULL, VKD_vkUnmapMemory, VKE_NONE },
    { "vkUnmapMemory2", (PFN_vkVoidFunction)vkUnmapMemory2, NULL, VKD_vkUnmapMemory2, VKE_NONE },
    { "vkUnmapMemory2KHR", (PFN_vkVoidFunction)trampoline_vkUnmapMemory2KHR, NULL, VKD_vkUnmapMemory2KHR, VKE_NONE },
    { "vkUnregisterCustomBorderColorEXT", (PFN_vkVoidFunction)trampoline_vkUnregisterCustomBorderColorEXT, NULL, VKD_vkUnregisterCustomBorderColorEXT, VKE_NONE },
    { "vkUpdateDescriptorSetWithTemplate", (PFN_vkVoidFunction)vkUpdateDescriptorSetWithTemplate, NULL, VKD_vkUpdateDescriptorSetWithTemplate, VKE_NONE },
    { "vkUpdateDescriptorSetWithTemplateKHR", (PFN_vkVoidFunction)trampoline_vkUpdateDescriptorSetWithTemplateKHR, NULL, VKD_vkUpdateDescriptorSetWithTemplateKHR, VKE_NONE },
    { "vkUpdateDescriptorSets", (PFN_vkVoidFunction)vkUpdateDescriptorSets, NULL, VKD_vkUpdateDescriptorSets, VKE_NONE },
    { "vkUpdateIndirectExecutionSetPipelineEXT", (PFN_vkVoidFunction)trampoline_vkUpdateIndirectExecutionSetPipelineEXT, NULL, VKD_vkUpdateIndirectExecutionSetPipelineEXT, VKE_NONE },
    { "vkUpdateIndirectExecutionSetShaderEXT", (PFN_vkVoidFunction)trampoline_vkUpdateIndirectExecutionSetShaderEXT, NULL, VKD_vkUpdateIndirectExecutionSetShaderEXT, VKE_NONE },
    { "vkUpdateVideoSessionParametersKHR", (PFN_vkVoidFunction)trampoline_vkUpdateVideoSessionParametersKHR, NULL, VKD_vkUpdateVideoSessionParametersKHR, VKE_NONE },
    { "vkWaitForFences", (PFN_vkVoidFunction)vkWaitForFences, NULL, VKD_vkWaitForFences, VKE_NONE },
    { "vkWaitForPresent2KHR", (PFN_vkVoidFunction)trampoline_vkWaitForPresent2KHR, NULL, VKD_vkWaitForPresent2KHR, VKE_NONE },
    { "vkWaitForPresentKHR", (PFN_vkVoidFunction)trampoline_vkWaitForPresentKHR, NULL, VKD_vkWaitForPresentKHR, VKE_NONE },
    { "vkWaitSemaphores", (PFN_vkVoidFunction)vkWaitSemaphores, NULL, VKD_vkWaitSemaphores, VKE_NONE },
    { "vkWaitSemaphoresKHR", (PFN_vkVoidFunction)trampoline_vkWaitSemaphoresKHR, NULL, VKD_vkWaitSemaphoresKHR, VKE_NONE },
    { "vkWriteAccelerationStructuresPropertiesKHR", (PFN_vkVoidFunction)trampoline_vkWriteAccelerationStructuresPropertiesKHR, NULL, VKD_vkWriteAccelerationStructuresPropertiesKHR, VKE_NONE },
    { "vkWriteMicromapsPropertiesEXT", (PFN_vkVoidFunction)trampoline_vkWriteMicromapsPropertiesEXT, NULL, VKD_vkWriteMicromapsPropertiesEXT, VKE_NONE },
    { "vkWriteResourceDescriptorsEXT", (PFN_vkVoidFunction)trampoline_vkWriteResourceDescriptorsEXT, NULL, VKD_vkWriteResourceDescriptorsEXT, VKE_NONE },
    { "vkWriteSamplerDescriptorsEXT", (PFN_vkVoidFunction)trampoline_vkWriteSamplerDescriptorsEXT, NULL, VKD_vkWriteSamplerDescriptorsEXT, VKE_NONE },
};

const char *const vk_instance_extensions[VKE_COUNT] =
{
    "VK_KHR_surface",
    "VK_KHR_win32_surface",
    "VK_KHR_display",
    "VK_KHR_get_display_properties2",
    "VK_KHR_get_physical_device_properties2",
    "VK_KHR_device_group_creation",
    "VK_KHR_external_memory_capabilities",
    "VK_KHR_external_semaphore_capabilities",
    "VK_KHR_external_fence_capabilities",
    "VK_NV_external_memory_capabilities",
    "VK_EXT_direct_mode_display",
    "VK_EXT_acquire_drm_display",
    "VK_EXT_display_surface_counter",
    "VK_EXT_headless_surface",
    "VK_EXT_debug_report",
    "VK_EXT_debug_utils",
    "VK_KHR_get_surface_capabilities2",
    "VK_KHR_surface_protected_capabilities",
    "VK_KHR_surface_maintenance1",
    "VK_KHR_portability_enumeration",
    "VK_EXT_validation_flags",
    "VK_EXT_swapchain_colorspace",
    "VK_EXT_validation_features",
    "VK_EXT_surface_maintenance1",
    "VK_GOOGLE_surfaceless_query",
    "VK_LUNARG_direct_driver_loading",
    "VK_EXT_layer_settings",
};
