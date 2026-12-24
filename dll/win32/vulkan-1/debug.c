/*
 * PROJECT:     LiberNT Vulkan loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     VK_EXT_debug_utils and VK_EXT_debug_report
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "vulkan_private.h"

struct vk_debug_callback
{
    struct vk_debug_callback *Next;
    BOOL IsReport;
    VkDebugUtilsMessengerCreateInfoEXT Messenger;
    VkDebugReportCallbackCreateInfoEXT Report;
    ULONG DriverCount;
    uint64_t Handles[ANYSIZE_ARRAY];
};

static const struct
{
    VkDebugReportObjectTypeEXT Report;
    VkObjectType Object;
} VkObjectTypes[] =
{
    { VK_DEBUG_REPORT_OBJECT_TYPE_SURFACE_KHR_EXT, VK_OBJECT_TYPE_SURFACE_KHR },
    { VK_DEBUG_REPORT_OBJECT_TYPE_SWAPCHAIN_KHR_EXT, VK_OBJECT_TYPE_SWAPCHAIN_KHR },
    { VK_DEBUG_REPORT_OBJECT_TYPE_DEBUG_REPORT_CALLBACK_EXT_EXT, VK_OBJECT_TYPE_DEBUG_REPORT_CALLBACK_EXT },
    { VK_DEBUG_REPORT_OBJECT_TYPE_DISPLAY_KHR_EXT, VK_OBJECT_TYPE_DISPLAY_KHR },
    { VK_DEBUG_REPORT_OBJECT_TYPE_DISPLAY_MODE_KHR_EXT, VK_OBJECT_TYPE_DISPLAY_MODE_KHR },
    { VK_DEBUG_REPORT_OBJECT_TYPE_VALIDATION_CACHE_EXT_EXT, VK_OBJECT_TYPE_VALIDATION_CACHE_EXT },
    { VK_DEBUG_REPORT_OBJECT_TYPE_SAMPLER_YCBCR_CONVERSION_EXT, VK_OBJECT_TYPE_SAMPLER_YCBCR_CONVERSION },
    { VK_DEBUG_REPORT_OBJECT_TYPE_DESCRIPTOR_UPDATE_TEMPLATE_EXT, VK_OBJECT_TYPE_DESCRIPTOR_UPDATE_TEMPLATE },
    { VK_DEBUG_REPORT_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR_EXT, VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR },
    { VK_DEBUG_REPORT_OBJECT_TYPE_ACCELERATION_STRUCTURE_NV_EXT, VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_NV },
};

static VkObjectType vk_object_type(VkDebugReportObjectTypeEXT Type)
{
    ULONG i;

    if (Type <= VK_DEBUG_REPORT_OBJECT_TYPE_COMMAND_POOL_EXT)
        return (VkObjectType)Type;
    for (i = 0; i < ARRAYSIZE(VkObjectTypes) && VkObjectTypes[i].Report != Type; i++) ;
    return i < ARRAYSIZE(VkObjectTypes) ? VkObjectTypes[i].Object : VK_OBJECT_TYPE_UNKNOWN;
}

static VkDebugReportObjectTypeEXT vk_report_type(VkObjectType Type)
{
    ULONG i;

    if (Type <= VK_OBJECT_TYPE_COMMAND_POOL)
        return (VkDebugReportObjectTypeEXT)Type;
    for (i = 0; i < ARRAYSIZE(VkObjectTypes) && VkObjectTypes[i].Object != Type; i++) ;
    return i < ARRAYSIZE(VkObjectTypes) ? VkObjectTypes[i].Report : VK_DEBUG_REPORT_OBJECT_TYPE_UNKNOWN_EXT;
}

static struct vk_debug_callback *vk_new_callback(struct vk_instance *Instance)
{
    struct vk_debug_callback *Callback = vk_alloc(FIELD_OFFSET(struct vk_debug_callback, Handles[Instance->DriverCount]));

    if (Callback)
        Callback->DriverCount = Instance->DriverCount;
    return Callback;
}

static void vk_link_callback(struct vk_instance *Instance, struct vk_debug_callback *Callback)
{
    AcquireSRWLockExclusive(&Instance->Lock);
    Callback->Next = Instance->Callbacks;
    Instance->Callbacks = Callback;
    ReleaseSRWLockExclusive(&Instance->Lock);
}

static struct vk_debug_callback *vk_unlink_callback(struct vk_instance *Instance, uint64_t Handle)
{
    struct vk_debug_callback *Callback, **Link;

    AcquireSRWLockExclusive(&Instance->Lock);
    for (Link = &Instance->Callbacks; *Link && (uint64_t)(ULONG_PTR)*Link != Handle; Link = &(*Link)->Next) ;
    Callback = *Link;
    if (Callback)
        *Link = Callback->Next;
    ReleaseSRWLockExclusive(&Instance->Lock);
    return Callback;
}

void vk_free_callbacks(struct vk_instance *Instance)
{
    struct vk_debug_callback *Callback;

    while ((Callback = Instance->Callbacks) != NULL)
    {
        Instance->Callbacks = Callback->Next;
        vk_free(Callback);
    }
}

/* A callback may use the instance, so the list is copied before anybody is called. */
static struct vk_debug_callback *vk_copy_callbacks(struct vk_instance *Instance, ULONG *Count)
{
    struct vk_debug_callback *Callback, *Copy = NULL;

    AcquireSRWLockShared(&Instance->Lock);
    for (*Count = 0, Callback = Instance->Callbacks; Callback; Callback = Callback->Next)
        ++*Count;
    if (*Count)
        Copy = vk_alloc(*Count * sizeof(*Copy));
    if (!Copy)
        *Count = 0;
    for (*Count = 0, Callback = Instance->Callbacks; Copy && Callback; Callback = Callback->Next)
        Copy[(*Count)++] = *Callback;
    ReleaseSRWLockShared(&Instance->Lock);
    return Copy;
}

static void vk_message(struct vk_instance *Instance, VkDebugUtilsMessageSeverityFlagBitsEXT Severity, VkDebugUtilsMessageTypeFlagsEXT Types,
                       const VkDebugUtilsMessengerCallbackDataEXT *Data, VkDebugReportFlagsEXT Flags, VkDebugReportObjectTypeEXT Type,
                       uint64_t Object, size_t Location, const char *Prefix)
{
    struct vk_debug_callback *Callbacks;
    ULONG Count, i;

    Callbacks = vk_copy_callbacks(Instance, &Count);
    for (i = 0; i < Count; i++)
    {
        if (Callbacks[i].IsReport)
        {
            if (Callbacks[i].Report.flags & Flags)
            {
                Callbacks[i].Report.pfnCallback(Flags, Type, Object, Location, Data->messageIdNumber, Prefix, Data->pMessage,
                                                Callbacks[i].Report.pUserData);
            }
        }
        else if ((Callbacks[i].Messenger.messageSeverity & Severity) && (Callbacks[i].Messenger.messageType & Types))
        {
            Callbacks[i].Messenger.pfnUserCallback(Severity, Types, Data, Callbacks[i].Messenger.pUserData);
        }
    }
    vk_free(Callbacks);
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkCreateDebugUtilsMessengerEXT(VkInstance instance, const VkDebugUtilsMessengerCreateInfoEXT *pCreateInfo,
    const VkAllocationCallbacks *pAllocator, VkDebugUtilsMessengerEXT *pMessenger)
{
    struct vk_instance *Instance = vk_instance(instance);
    struct vk_debug_callback *Callback = vk_new_callback(Instance);
    PFN_vkCreateDebugUtilsMessengerEXT Create;
    PFN_vkDestroyDebugUtilsMessengerEXT Undo;
    struct vk_driver_instance *Driver, *Failed;
    VkDebugUtilsMessengerEXT Handle;
    VkResult Result = VK_SUCCESS;

    if (!Callback)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    Callback->Messenger = *pCreateInfo;
    Callback->Messenger.pNext = NULL;
    for (Driver = Instance->Drivers; Driver; Driver = Driver->Next)
    {
        Create = (PFN_vkCreateDebugUtilsMessengerEXT)Driver->Functions[VKI_vkCreateDebugUtilsMessengerEXT];
        if (!Create)
            continue;
        Result = Create(Driver->Handle, pCreateInfo, pAllocator, &Handle);
        if (Result != VK_SUCCESS)
            break;
        Callback->Handles[Driver->Index] = (uint64_t)Handle;
    }
    if (Result != VK_SUCCESS)
    {
        for (Failed = Driver, Driver = Instance->Drivers; Driver != Failed; Driver = Driver->Next)
        {
            Undo = (PFN_vkDestroyDebugUtilsMessengerEXT)Driver->Functions[VKI_vkDestroyDebugUtilsMessengerEXT];
            if (Undo && Callback->Handles[Driver->Index])
                Undo(Driver->Handle, (VkDebugUtilsMessengerEXT)Callback->Handles[Driver->Index], pAllocator);
        }
        vk_free(Callback);
        return Result;
    }
    vk_link_callback(Instance, Callback);
    *pMessenger = (VkDebugUtilsMessengerEXT)(ULONG_PTR)Callback;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL terminator_vkDestroyDebugUtilsMessengerEXT(VkInstance instance, VkDebugUtilsMessengerEXT messenger,
                                                                      const VkAllocationCallbacks *pAllocator)
{
    struct vk_instance *Instance = vk_instance(instance);
    struct vk_debug_callback *Callback = messenger ? vk_unlink_callback(Instance, (uint64_t)messenger) : NULL;
    PFN_vkDestroyDebugUtilsMessengerEXT Undo;
    struct vk_driver_instance *Driver;

    if (!Callback)
        return;
    for (Driver = Instance->Drivers; Driver; Driver = Driver->Next)
    {
        Undo = (PFN_vkDestroyDebugUtilsMessengerEXT)Driver->Functions[VKI_vkDestroyDebugUtilsMessengerEXT];
        if (Undo && Driver->Index < Callback->DriverCount && Callback->Handles[Driver->Index])
            Undo(Driver->Handle, (VkDebugUtilsMessengerEXT)Callback->Handles[Driver->Index], pAllocator);
    }
    vk_free(Callback);
}

VKAPI_ATTR void VKAPI_CALL terminator_vkSubmitDebugUtilsMessageEXT(VkInstance instance, VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
    VkDebugUtilsMessageTypeFlagsEXT messageTypes, const VkDebugUtilsMessengerCallbackDataEXT *pCallbackData)
{
    VkDebugReportObjectTypeEXT Type = VK_DEBUG_REPORT_OBJECT_TYPE_UNKNOWN_EXT;
    VkDebugReportFlagsEXT Flags = 0;
    uint64_t Object = 0;

    if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
        Flags = VK_DEBUG_REPORT_ERROR_BIT_EXT;
    else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
        Flags = messageTypes & VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT ? VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT : VK_DEBUG_REPORT_WARNING_BIT_EXT;
    else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT)
        Flags = VK_DEBUG_REPORT_INFORMATION_BIT_EXT;
    else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT)
        Flags = VK_DEBUG_REPORT_DEBUG_BIT_EXT;
    if (pCallbackData->objectCount)
    {
        Type = vk_report_type(pCallbackData->pObjects[0].objectType);
        Object = pCallbackData->pObjects[0].objectHandle;
    }
    vk_message(vk_instance(instance), messageSeverity, messageTypes, pCallbackData, Flags, Type, Object, 0, pCallbackData->pMessageIdName);
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkCreateDebugReportCallbackEXT(VkInstance instance, const VkDebugReportCallbackCreateInfoEXT *pCreateInfo,
    const VkAllocationCallbacks *pAllocator, VkDebugReportCallbackEXT *pCallback)
{
    struct vk_instance *Instance = vk_instance(instance);
    struct vk_debug_callback *Callback = vk_new_callback(Instance);
    PFN_vkCreateDebugReportCallbackEXT Create;
    PFN_vkDestroyDebugReportCallbackEXT Undo;
    struct vk_driver_instance *Driver, *Failed;
    VkDebugReportCallbackEXT Handle;
    VkResult Result = VK_SUCCESS;

    if (!Callback)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    Callback->IsReport = TRUE;
    Callback->Report = *pCreateInfo;
    Callback->Report.pNext = NULL;
    for (Driver = Instance->Drivers; Driver; Driver = Driver->Next)
    {
        Create = (PFN_vkCreateDebugReportCallbackEXT)Driver->Functions[VKI_vkCreateDebugReportCallbackEXT];
        if (!Create)
            continue;
        Result = Create(Driver->Handle, pCreateInfo, pAllocator, &Handle);
        if (Result != VK_SUCCESS)
            break;
        Callback->Handles[Driver->Index] = (uint64_t)Handle;
    }
    if (Result != VK_SUCCESS)
    {
        for (Failed = Driver, Driver = Instance->Drivers; Driver != Failed; Driver = Driver->Next)
        {
            Undo = (PFN_vkDestroyDebugReportCallbackEXT)Driver->Functions[VKI_vkDestroyDebugReportCallbackEXT];
            if (Undo && Callback->Handles[Driver->Index])
                Undo(Driver->Handle, (VkDebugReportCallbackEXT)Callback->Handles[Driver->Index], pAllocator);
        }
        vk_free(Callback);
        return Result;
    }
    vk_link_callback(Instance, Callback);
    *pCallback = (VkDebugReportCallbackEXT)(ULONG_PTR)Callback;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL terminator_vkDestroyDebugReportCallbackEXT(VkInstance instance, VkDebugReportCallbackEXT callback,
                                                                      const VkAllocationCallbacks *pAllocator)
{
    struct vk_instance *Instance = vk_instance(instance);
    struct vk_debug_callback *Callback = callback ? vk_unlink_callback(Instance, (uint64_t)callback) : NULL;
    PFN_vkDestroyDebugReportCallbackEXT Undo;
    struct vk_driver_instance *Driver;

    if (!Callback)
        return;
    for (Driver = Instance->Drivers; Driver; Driver = Driver->Next)
    {
        Undo = (PFN_vkDestroyDebugReportCallbackEXT)Driver->Functions[VKI_vkDestroyDebugReportCallbackEXT];
        if (Undo && Driver->Index < Callback->DriverCount && Callback->Handles[Driver->Index])
            Undo(Driver->Handle, (VkDebugReportCallbackEXT)Callback->Handles[Driver->Index], pAllocator);
    }
    vk_free(Callback);
}

VKAPI_ATTR void VKAPI_CALL terminator_vkDebugReportMessageEXT(VkInstance instance, VkDebugReportFlagsEXT flags, VkDebugReportObjectTypeEXT objectType,
    uint64_t object, size_t location, int32_t messageCode, const char *pLayerPrefix, const char *pMessage)
{
    struct vk_instance *Instance = vk_instance(instance);
    VkDebugUtilsMessengerCallbackDataEXT Data = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CALLBACK_DATA_EXT };
    VkDebugUtilsObjectNameInfoEXT Name = { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT };
    VkDebugUtilsMessageTypeFlagsEXT Types = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
    VkDebugUtilsMessageSeverityFlagBitsEXT Severity = 0;
    struct vk_driver_instance *Driver;
    PFN_vkDebugReportMessageEXT Report;

    for (Driver = Instance->Drivers; Driver; Driver = Driver->Next)
    {
        Report = (PFN_vkDebugReportMessageEXT)Driver->Functions[VKI_vkDebugReportMessageEXT];
        if (Report)
            Report(Driver->Handle, flags, objectType, object, location, messageCode, pLayerPrefix, pMessage);
    }

    if (flags & VK_DEBUG_REPORT_ERROR_BIT_EXT)
        Severity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    else if (flags & (VK_DEBUG_REPORT_WARNING_BIT_EXT | VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT))
        Severity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
    else if (flags & VK_DEBUG_REPORT_INFORMATION_BIT_EXT)
        Severity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT;
    else if (flags & VK_DEBUG_REPORT_DEBUG_BIT_EXT)
        Severity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT;
    if (flags & VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT)
        Types = VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    Name.objectType = vk_object_type(objectType);
    Name.objectHandle = object;
    Data.pMessageIdName = pLayerPrefix;
    Data.messageIdNumber = messageCode;
    Data.pMessage = pMessage;
    Data.objectCount = 1;
    Data.pObjects = &Name;
    vk_message(Instance, Severity, Types, &Data, flags, objectType, object, location, pLayerPrefix);
}

/* Instances, physical devices and surfaces have other handles in the driver. */
static uint64_t vk_driver_object(struct vk_device *Device, VkObjectType Type, uint64_t Object)
{
    struct vk_physical_device *Physical;

    switch (Type)
    {
        case VK_OBJECT_TYPE_INSTANCE:
            return Object == (uint64_t)(ULONG_PTR)Device->Instance ? (uint64_t)(ULONG_PTR)Device->Driver->Handle : Object;
        case VK_OBJECT_TYPE_PHYSICAL_DEVICE:
            Physical = (struct vk_physical_device *)(ULONG_PTR)Object;
            return Physical && Physical->Magic == VK_PHYSICAL_MAGIC ? (uint64_t)(ULONG_PTR)Physical->Handle : Object;
        case VK_OBJECT_TYPE_SURFACE_KHR:
            return (uint64_t)vk_driver_surface(Device->Driver, (VkSurfaceKHR)Object);
        default:
            return Object;
    }
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkSetDebugUtilsObjectNameEXT(VkDevice device, const VkDebugUtilsObjectNameInfoEXT *pNameInfo)
{
    struct vk_device *Device = vk_device_table(device);
    VkDebugUtilsObjectNameInfoEXT Info = *pNameInfo;
    PFN_vkSetDebugUtilsObjectNameEXT Set = (PFN_vkSetDebugUtilsObjectNameEXT)Device->DriverFunctions[VKD_vkSetDebugUtilsObjectNameEXT];

    Info.objectHandle = vk_driver_object(Device, Info.objectType, Info.objectHandle);
    return Set ? Set(device, &Info) : VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkSetDebugUtilsObjectTagEXT(VkDevice device, const VkDebugUtilsObjectTagInfoEXT *pTagInfo)
{
    struct vk_device *Device = vk_device_table(device);
    VkDebugUtilsObjectTagInfoEXT Info = *pTagInfo;
    PFN_vkSetDebugUtilsObjectTagEXT Set = (PFN_vkSetDebugUtilsObjectTagEXT)Device->DriverFunctions[VKD_vkSetDebugUtilsObjectTagEXT];

    Info.objectHandle = vk_driver_object(Device, Info.objectType, Info.objectHandle);
    return Set ? Set(device, &Info) : VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkDebugMarkerSetObjectNameEXT(VkDevice device, const VkDebugMarkerObjectNameInfoEXT *pNameInfo)
{
    struct vk_device *Device = vk_device_table(device);
    VkDebugMarkerObjectNameInfoEXT Info = *pNameInfo;

    Info.object = vk_driver_object(Device, vk_object_type(Info.objectType), Info.object);
    return ((PFN_vkDebugMarkerSetObjectNameEXT)Device->DriverFunctions[VKD_vkDebugMarkerSetObjectNameEXT])(device, &Info);
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkDebugMarkerSetObjectTagEXT(VkDevice device, const VkDebugMarkerObjectTagInfoEXT *pTagInfo)
{
    struct vk_device *Device = vk_device_table(device);
    VkDebugMarkerObjectTagInfoEXT Info = *pTagInfo;

    Info.object = vk_driver_object(Device, vk_object_type(Info.objectType), Info.object);
    return ((PFN_vkDebugMarkerSetObjectTagEXT)Device->DriverFunctions[VKD_vkDebugMarkerSetObjectTagEXT])(device, &Info);
}

#define VK_LABEL_FUNCTION(Name, Handle, Parameters, Arguments) \
    VKAPI_ATTR void VKAPI_CALL terminator_##Name Parameters \
    { \
        PFN_##Name Function = (PFN_##Name)vk_device_table(Handle)->DriverFunctions[VKD_##Name]; \
        if (Function) \
            Function Arguments; \
    }

VK_LABEL_FUNCTION(vkQueueBeginDebugUtilsLabelEXT, queue, (VkQueue queue, const VkDebugUtilsLabelEXT *pLabelInfo), (queue, pLabelInfo))
VK_LABEL_FUNCTION(vkQueueEndDebugUtilsLabelEXT, queue, (VkQueue queue), (queue))
VK_LABEL_FUNCTION(vkQueueInsertDebugUtilsLabelEXT, queue, (VkQueue queue, const VkDebugUtilsLabelEXT *pLabelInfo), (queue, pLabelInfo))
VK_LABEL_FUNCTION(vkCmdBeginDebugUtilsLabelEXT, commandBuffer, (VkCommandBuffer commandBuffer, const VkDebugUtilsLabelEXT *pLabelInfo), (commandBuffer, pLabelInfo))
VK_LABEL_FUNCTION(vkCmdEndDebugUtilsLabelEXT, commandBuffer, (VkCommandBuffer commandBuffer), (commandBuffer))
VK_LABEL_FUNCTION(vkCmdInsertDebugUtilsLabelEXT, commandBuffer, (VkCommandBuffer commandBuffer, const VkDebugUtilsLabelEXT *pLabelInfo), (commandBuffer, pLabelInfo))
