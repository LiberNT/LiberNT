/*
 * PROJECT:     LiberNT Vulkan loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private definitions of the Vulkan loader
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <windows.h>

#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>
#include <vulkan/vk_layer.h>

#define VK_INSTANCE_MAGIC 0x494B5600
#define VK_PHYSICAL_MAGIC 0x504B5600
#define VK_MAX_LAYERS     32

struct vk_function
{
    const char *Name;
    PFN_vkVoidFunction Function;
    PFN_vkVoidFunction Terminator;
    USHORT Alias;
    USHORT Extension;
};

#include "loader_gen.h"

struct vk_table
{
    struct vk_instance *Instance;
    PFN_vkVoidFunction Functions[VKI_COUNT];
};

struct vk_names
{
    ULONG Count;
    VkExtensionProperties *Properties;
};

struct vk_driver
{
    struct vk_driver *Next;
    HMODULE Module;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
    PFN_GetPhysicalDeviceProcAddr GetPhysicalDeviceProcAddr;
    PFN_vkCreateInstance CreateInstance;
    PFN_vkEnumerateInstanceExtensionProperties EnumerateExtensions;
    BOOL OnlyVersion10;
    BOOL Portability;
};

struct vk_driver_instance
{
    struct vk_driver_instance *Next;
    struct vk_driver *Driver;
    VkInstance Handle;
    ULONG Index;
    struct vk_names Extensions;
    PFN_vkGetDeviceProcAddr GetDeviceProcAddr;
    PFN_vkVoidFunction Functions[VKI_COUNT];
};

/* The first member of a handle is what layers tell instances and devices apart with. */
struct vk_physical_device
{
    struct vk_table *Table;
    ULONG Magic;
    struct vk_physical_device *Next;
    struct vk_driver_instance *Driver;
    VkPhysicalDevice Handle;
};

struct vk_layer
{
    struct vk_layer *Next;
    WCHAR Library[MAX_PATH];
    VkLayerProperties Properties;
    BOOL Implicit;
    struct vk_names InstanceExtensions;
    struct vk_names DeviceExtensions;
    char *EnableName, *EnableValue, *DisableName;
    char *NegotiateName, *InstanceProcName, *DeviceProcName;
    char *VersionName, *ExtensionsName, *LayersName;
};

struct vk_active_layer
{
    struct vk_layer *Layer;
    HMODULE Module;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr GetDeviceProcAddr;
    PFN_GetPhysicalDeviceProcAddr GetPhysicalDeviceProcAddr;
};

struct vk_instance
{
    struct vk_table *Table;
    ULONG Magic;
    ULONG ApiVersion;
    BOOL Extensions[VKE_COUNT];
    BOOL Portability;
    const VkDirectDriverLoadingListLUNARG *DirectList;
    struct vk_driver *DirectDrivers;
    struct vk_driver_instance *Drivers;
    struct vk_driver_instance *FailedDrivers;
    ULONG DriverCount;
    struct vk_physical_device *PhysicalDevices;
    struct vk_layer *Layers;
    struct vk_active_layer Active[VK_MAX_LAYERS];
    ULONG ActiveCount;
    struct vk_debug_callback *Callbacks;
    SRWLOCK Lock;
    struct vk_table Chain;
};

struct vk_device
{
    struct vk_instance *Instance;
    struct vk_driver_instance *Driver;
    VkDevice Handle;
    PFN_vkGetDeviceProcAddr DriverGetProcAddr;
    PFN_vkGetDeviceProcAddr ChainGetProcAddr;
    BOOL Swapchain, DisplaySwapchain, DeviceGroup, FullScreenExclusive, DebugMarker;
    PFN_vkVoidFunction Functions[VKD_COUNT];
    PFN_vkVoidFunction DriverFunctions[VKD_COUNT];
};

static inline struct vk_table *vk_instance_table(const void *Handle)
{
    return *(struct vk_table *const *)Handle;
}

static inline struct vk_device *vk_device_table(const void *Handle)
{
    return *(struct vk_device *const *)Handle;
}

static inline struct vk_instance *vk_instance(VkInstance Handle)
{
    return (struct vk_instance *)Handle;
}

static inline struct vk_physical_device *vk_physical_device(VkPhysicalDevice Handle)
{
    return (struct vk_physical_device *)Handle;
}

static inline void *vk_alloc(SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
}

static inline void vk_free(void *Memory)
{
    HeapFree(GetProcessHeap(), 0, Memory);
}

enum vk_json_type { VK_JSON_NULL, VK_JSON_BOOLEAN, VK_JSON_NUMBER, VK_JSON_STRING, VK_JSON_ARRAY, VK_JSON_OBJECT };

struct vk_json
{
    enum vk_json_type Type;
    struct vk_json *Next;
    struct vk_json *Child;
    char *Name;
    char *Text;
};

struct vk_json *vk_json_read(const WCHAR *Path);
void vk_json_free(struct vk_json *Value);
struct vk_json *vk_json_member(const struct vk_json *Object, const char *Name);
const char *vk_json_string(const struct vk_json *Object, const char *Name);

typedef void (*vk_manifest_callback)(const WCHAR *Path, void *Context);

BOOL vk_is_elevated(void);
WCHAR *vk_environment(const WCHAR *Name);
BOOL vk_environment_matches(const char *Name, const char *Value);
void vk_enumerate_path_list(const WCHAR *List, vk_manifest_callback Callback, void *Context);
void vk_enumerate_registry(HKEY Root, const WCHAR *KeyName, vk_manifest_callback Callback, void *Context);
void vk_enumerate_adapters(const WCHAR *ValueName, BOOL Software, vk_manifest_callback Callback, void *Context);
BOOL vk_has_native_dx12_adapter(void);
BOOL vk_filter_matches(const WCHAR *Filter, const char *Name, BOOL Implicit);
BOOL vk_manifest_version(const struct vk_json *Object, uint32_t *Version);
BOOL vk_manifest_library(const struct vk_json *Object, const WCHAR *ManifestPath, WCHAR *Library, DWORD LibraryChars);
BOOL vk_add_name(struct vk_names *Names, const char *Name, uint32_t Version);
BOOL vk_has_name(const struct vk_names *Names, const char *Name);
VkResult vk_return_names(const struct vk_names *Names, uint32_t *Count, VkExtensionProperties *Properties);

struct vk_driver *vk_get_drivers(void);
struct vk_driver *vk_open_direct_driver(PFN_vkGetInstanceProcAddr GetInstanceProcAddr);
BOOL vk_read_driver_extensions(const struct vk_driver *Driver, struct vk_names *Names);
ULONG vk_known_extension(const char *Name);

struct vk_layer *vk_read_layers(void);
void vk_free_layers(struct vk_layer *Layers);
struct vk_layer *vk_find_layer(struct vk_layer *Layers, const char *Name);
BOOL vk_layer_is_on(const struct vk_layer *Layer);
VkResult vk_activate_layers(struct vk_instance *Instance, const VkInstanceCreateInfo *Info);
void vk_release_layers(struct vk_instance *Instance);

VkSurfaceKHR vk_driver_surface(struct vk_driver_instance *Driver, VkSurfaceKHR Surface);
void vk_free_callbacks(struct vk_instance *Instance);

PFN_vkVoidFunction VKAPI_CALL terminator_vkGetInstanceProcAddr(VkInstance instance, const char *pName);
PFN_vkVoidFunction VKAPI_CALL terminator_vkGetDeviceProcAddr(VkDevice device, const char *pName);
