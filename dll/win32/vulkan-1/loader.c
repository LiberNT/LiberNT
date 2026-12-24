/*
 * PROJECT:     LiberNT Vulkan loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Global entry points, instances, devices and dispatch setup
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "vulkan_private.h"
#include <stdlib.h>
#include <string.h>

#define VK_MAX_PRE_INSTANCE_LAYERS 8

static const struct vk_function VkGlobalFunctions[] =
{
    { "vkCreateInstance", (PFN_vkVoidFunction)vkCreateInstance },
    { "vkEnumerateInstanceExtensionProperties", (PFN_vkVoidFunction)vkEnumerateInstanceExtensionProperties },
    { "vkEnumerateInstanceLayerProperties", (PFN_vkVoidFunction)vkEnumerateInstanceLayerProperties },
    { "vkEnumerateInstanceVersion", (PFN_vkVoidFunction)vkEnumerateInstanceVersion },
};

static const struct
{
    enum vk_instance_extension Extension;
    uint32_t Version;
} VkLoaderExtensions[] =
{
    { VKE_EXT_debug_report, VK_EXT_DEBUG_REPORT_SPEC_VERSION },
    { VKE_EXT_debug_utils, VK_EXT_DEBUG_UTILS_SPEC_VERSION },
    { VKE_KHR_portability_enumeration, VK_KHR_PORTABILITY_ENUMERATION_SPEC_VERSION },
    { VKE_LUNARG_direct_driver_loading, VK_LUNARG_DIRECT_DRIVER_LOADING_SPEC_VERSION },
};

static int __cdecl vk_function_compare(const void *Name, const void *Function)
{
    return strcmp(Name, ((const struct vk_function *)Function)->Name);
}

static const struct vk_function *vk_find_function(const struct vk_function *Functions, ULONG Count, const char *Name)
{
    return bsearch(Name, Functions, Count, sizeof(*Functions), vk_function_compare);
}

static inline void vk_set_dispatch(void *Handle, const void *Table)
{
    ((VK_LOADER_DATA *)Handle)->loaderData = (void *)Table;
}

static const void *vk_skip_loader_structures(const void *Next, VkStructureType Type)
{
    while (Next && ((const VkBaseInStructure *)Next)->sType == Type)
        Next = ((const VkBaseInStructure *)Next)->pNext;
    return Next;
}

static const void *vk_find_structure(const void *Next, VkStructureType Type)
{
    while (Next && ((const VkBaseInStructure *)Next)->sType != Type)
        Next = ((const VkBaseInStructure *)Next)->pNext;
    return Next;
}

struct vk_pre_instance
{
    HMODULE Modules[VK_MAX_PRE_INSTANCE_LAYERS];
    FARPROC Functions[VK_MAX_PRE_INSTANCE_LAYERS];
    ULONG Count;
    struct vk_layer *Layers;
};

static void vk_open_pre_instance(struct vk_pre_instance *Pre, SIZE_T NameOffset)
{
    struct vk_layer *Layer;
    const char *Name;
    HMODULE Module;

    Pre->Count = 0;
    Pre->Layers = vk_read_layers();
    for (Layer = Pre->Layers; Layer && Pre->Count < VK_MAX_PRE_INSTANCE_LAYERS; Layer = Layer->Next)
    {
        Name = *(char *const *)((const char *)Layer + NameOffset);
        if (!Name || !vk_layer_is_on(Layer))
            continue;
        Module = LoadLibraryExW(Layer->Library, NULL, 0);
        if (!Module)
            continue;
        Pre->Modules[Pre->Count] = Module;
        Pre->Functions[Pre->Count] = GetProcAddress(Module, Name);
        if (Pre->Functions[Pre->Count])
            Pre->Count++;
        else
            FreeLibrary(Module);
    }
}

static void vk_close_pre_instance(struct vk_pre_instance *Pre)
{
    while (Pre->Count)
        FreeLibrary(Pre->Modules[--Pre->Count]);
    vk_free_layers(Pre->Layers);
}

static VkResult VKAPI_CALL vk_base_version(const VkEnumerateInstanceVersionChain *Chain, uint32_t *Version)
{
    *Version = VK_HEADER_VERSION_COMPLETE;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateInstanceVersion(uint32_t *pApiVersion)
{
    VkEnumerateInstanceVersionChain Chain[VK_MAX_PRE_INSTANCE_LAYERS + 1];
    struct vk_pre_instance Pre;
    VkResult Result;
    ULONG i;

    vk_open_pre_instance(&Pre, FIELD_OFFSET(struct vk_layer, VersionName));
    for (i = 0; i <= Pre.Count; i++)
    {
        Chain[i].header.type = VK_CHAIN_TYPE_ENUMERATE_INSTANCE_VERSION;
        Chain[i].header.version = VK_CURRENT_CHAIN_VERSION;
        Chain[i].header.size = sizeof(Chain[i]);
        *(FARPROC *)&Chain[i].pfnNextLayer = i < Pre.Count ? Pre.Functions[i] : (FARPROC)vk_base_version;
        Chain[i].pNextLink = i < Pre.Count ? &Chain[i + 1] : NULL;
    }
    Result = Chain[0].pfnNextLayer(Chain[0].pNextLink, pApiVersion);
    vk_close_pre_instance(&Pre);
    return Result;
}

static VkResult VKAPI_CALL vk_base_layers(const VkEnumerateInstanceLayerPropertiesChain *Chain, uint32_t *Count, VkLayerProperties *Properties)
{
    struct vk_layer *Layers = vk_read_layers(), *Layer;
    uint32_t Total = 0, Room = Properties ? *Count : 0;

    for (Layer = Layers; Layer; Layer = Layer->Next)
    {
        if (Total < Room)
            Properties[Total] = Layer->Properties;
        Total++;
    }
    vk_free_layers(Layers);
    *Count = !Properties || Total < Room ? Total : Room;
    return Properties && Room < Total ? VK_INCOMPLETE : VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateInstanceLayerProperties(uint32_t *pPropertyCount, VkLayerProperties *pProperties)
{
    VkEnumerateInstanceLayerPropertiesChain Chain[VK_MAX_PRE_INSTANCE_LAYERS + 1];
    struct vk_pre_instance Pre;
    VkResult Result;
    ULONG i;

    vk_open_pre_instance(&Pre, FIELD_OFFSET(struct vk_layer, LayersName));
    for (i = 0; i <= Pre.Count; i++)
    {
        Chain[i].header.type = VK_CHAIN_TYPE_ENUMERATE_INSTANCE_LAYER_PROPERTIES;
        Chain[i].header.version = VK_CURRENT_CHAIN_VERSION;
        Chain[i].header.size = sizeof(Chain[i]);
        *(FARPROC *)&Chain[i].pfnNextLayer = i < Pre.Count ? Pre.Functions[i] : (FARPROC)vk_base_layers;
        Chain[i].pNextLink = i < Pre.Count ? &Chain[i + 1] : NULL;
    }
    Result = Chain[0].pfnNextLayer(Chain[0].pNextLink, pPropertyCount, pProperties);
    vk_close_pre_instance(&Pre);
    return Result;
}

static BOOL vk_shows_unknown_extensions(void)
{
    WCHAR *Value = vk_environment(L"VK_LOADER_DISABLE_INST_EXT_FILTER");
    BOOL Shows = Value && _wtoi(Value);

    vk_free(Value);
    return Shows;
}

static VkResult VKAPI_CALL vk_base_extensions(const VkEnumerateInstanceExtensionPropertiesChain *Chain, const char *Name,
                                              uint32_t *Count, VkExtensionProperties *Properties)
{
    struct vk_layer *Layers = vk_read_layers(), *Layer;
    struct vk_names Names = { 0 }, Offered;
    const VkExtensionProperties *Extension;
    struct vk_driver *Driver;
    VkResult Result = VK_SUCCESS;
    BOOL ShowAll, Ok = TRUE;
    ULONG i;

    if (Name && *Name)
    {
        Layer = vk_find_layer(Layers, Name);
        Result = Layer ? vk_return_names(&Layer->InstanceExtensions, Count, Properties) : VK_ERROR_LAYER_NOT_PRESENT;
        vk_free_layers(Layers);
        return Result;
    }

    ShowAll = vk_shows_unknown_extensions();
    for (Driver = vk_get_drivers(); Driver; Driver = Driver->Next)
    {
        Ok = vk_read_driver_extensions(Driver, &Offered) && Ok;
        for (i = 0; i < Offered.Count; i++)
        {
            Extension = &Offered.Properties[i];
            if (ShowAll || vk_known_extension(Extension->extensionName) != VKE_COUNT)
                Ok = vk_add_name(&Names, Extension->extensionName, Extension->specVersion) && Ok;
        }
        vk_free(Offered.Properties);
    }
    for (i = 0; i < ARRAYSIZE(VkLoaderExtensions); i++)
        Ok = vk_add_name(&Names, vk_instance_extensions[VkLoaderExtensions[i].Extension], VkLoaderExtensions[i].Version) && Ok;
    for (Layer = Layers; Layer; Layer = Layer->Next)
    {
        for (i = 0; vk_layer_is_on(Layer) && i < Layer->InstanceExtensions.Count; i++)
        {
            Extension = &Layer->InstanceExtensions.Properties[i];
            Ok = vk_add_name(&Names, Extension->extensionName, Extension->specVersion) && Ok;
        }
    }
    Result = Ok ? vk_return_names(&Names, Count, Properties) : VK_ERROR_OUT_OF_HOST_MEMORY;
    vk_free(Names.Properties);
    vk_free_layers(Layers);
    return Result;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateInstanceExtensionProperties(const char *pLayerName, uint32_t *pPropertyCount,
                                                                      VkExtensionProperties *pProperties)
{
    VkEnumerateInstanceExtensionPropertiesChain Chain[VK_MAX_PRE_INSTANCE_LAYERS + 1];
    struct vk_pre_instance Pre;
    VkResult Result;
    ULONG i;

    vk_open_pre_instance(&Pre, FIELD_OFFSET(struct vk_layer, ExtensionsName));
    for (i = 0; i <= Pre.Count; i++)
    {
        Chain[i].header.type = VK_CHAIN_TYPE_ENUMERATE_INSTANCE_EXTENSION_PROPERTIES;
        Chain[i].header.version = VK_CURRENT_CHAIN_VERSION;
        Chain[i].header.size = sizeof(Chain[i]);
        *(FARPROC *)&Chain[i].pfnNextLayer = i < Pre.Count ? Pre.Functions[i] : (FARPROC)vk_base_extensions;
        Chain[i].pNextLink = i < Pre.Count ? &Chain[i + 1] : NULL;
    }
    Result = Chain[0].pfnNextLayer(Chain[0].pNextLink, pLayerName, pPropertyCount, pProperties);
    vk_close_pre_instance(&Pre);
    return Result;
}

static BOOL vk_add_driver_extensions(struct vk_names *Names, const struct vk_driver *Driver)
{
    struct vk_names Offered;
    BOOL Ok = TRUE;
    ULONG i;

    for (; Driver; Driver = Driver->Next)
    {
        Ok = vk_read_driver_extensions(Driver, &Offered) && Ok;
        for (i = 0; i < Offered.Count; i++)
            Ok = vk_add_name(Names, Offered.Properties[i].extensionName, Offered.Properties[i].specVersion) && Ok;
        vk_free(Offered.Properties);
    }
    return Ok;
}

static BOOL vk_extension_is_available(const struct vk_instance *Instance, const struct vk_names *Offered, const char *Name)
{
    ULONG Extension = vk_known_extension(Name), i;

    if (Extension == VKE_COUNT && !vk_shows_unknown_extensions())
        return FALSE;
    for (i = 0; i < ARRAYSIZE(VkLoaderExtensions); i++)
    {
        if (VkLoaderExtensions[i].Extension == Extension)
            return TRUE;
    }
    for (i = 0; i < Instance->ActiveCount; i++)
    {
        if (vk_has_name(&Instance->Active[i].Layer->InstanceExtensions, Name))
            return TRUE;
    }
    return vk_has_name(Offered, Name);
}

static VkResult vk_check_extensions(struct vk_instance *Instance, const VkInstanceCreateInfo *Info)
{
    struct vk_names Offered = { 0 };
    VkResult Result = VK_SUCCESS;
    ULONG Extension;
    uint32_t i;

    if (!vk_add_driver_extensions(&Offered, Instance->DirectDrivers) || !vk_add_driver_extensions(&Offered, vk_get_drivers()))
        Result = VK_ERROR_OUT_OF_HOST_MEMORY;
    for (i = 0; Result == VK_SUCCESS && i < Info->enabledExtensionCount; i++)
    {
        if (!vk_extension_is_available(Instance, &Offered, Info->ppEnabledExtensionNames[i]))
            Result = VK_ERROR_EXTENSION_NOT_PRESENT;
        Extension = vk_known_extension(Info->ppEnabledExtensionNames[i]);
        if (Extension != VKE_COUNT)
            Instance->Extensions[Extension] = TRUE;
    }
    vk_free(Offered.Properties);
    return Result;
}

static void vk_free_driver_instance(struct vk_driver_instance *Driver)
{
    vk_free(Driver->Extensions.Properties);
    vk_free(Driver);
}

static void vk_destroy_driver_instance(struct vk_driver_instance *Driver, const VkAllocationCallbacks *Allocator)
{
    PFN_vkDestroyInstance Destroy = (PFN_vkDestroyInstance)Driver->Functions[VKI_vkDestroyInstance];

    if (Destroy)
        Destroy(Driver->Handle, Allocator);
}

static void vk_destroy_driver_instances(struct vk_instance *Instance, const VkAllocationCallbacks *Allocator)
{
    struct vk_driver_instance *Driver;

    while ((Driver = Instance->Drivers) != NULL)
    {
        Instance->Drivers = Driver->Next;
        vk_destroy_driver_instance(Driver, Allocator);
        vk_free_driver_instance(Driver);
    }
}

static void vk_free_instance(struct vk_instance *Instance)
{
    struct vk_physical_device *Physical;
    struct vk_driver_instance *Failed;
    struct vk_driver *Driver;

    while ((Physical = Instance->PhysicalDevices) != NULL)
    {
        Instance->PhysicalDevices = Physical->Next;
        Physical->Magic = 0;
        vk_free(Physical);
    }
    while ((Failed = Instance->FailedDrivers) != NULL)
    {
        Instance->FailedDrivers = Failed->Next;
        vk_free_driver_instance(Failed);
    }
    while ((Driver = Instance->DirectDrivers) != NULL)
    {
        Instance->DirectDrivers = Driver->Next;
        vk_free(Driver);
    }
    vk_free_callbacks(Instance);
    vk_release_layers(Instance);
    Instance->Magic = 0;
    vk_free(Instance);
}

/* A driver may have a function under the name it had as an extension, or only under its new name. */
static void vk_fill_driver_functions(struct vk_driver_instance *Driver)
{
    PFN_vkGetInstanceProcAddr Get = Driver->Driver->GetInstanceProcAddr;
    PFN_GetPhysicalDeviceProcAddr GetPhysical = Driver->Driver->GetPhysicalDeviceProcAddr;
    ULONG i;

    Driver->GetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)Get(Driver->Handle, "vkGetDeviceProcAddr");
    for (i = 0; i < VKI_COUNT; i++)
    {
        Driver->Functions[i] = Get(Driver->Handle, vk_instance_functions[i].Name);
        if (!Driver->Functions[i] && GetPhysical)
            Driver->Functions[i] = GetPhysical(Driver->Handle, vk_instance_functions[i].Name);
    }
    for (i = 0; i < VKI_COUNT; i++)
    {
        if (!Driver->Functions[i])
            Driver->Functions[i] = Driver->Functions[vk_instance_functions[i].Alias];
    }
}

static BOOL vk_has_basic_functions(const struct vk_driver_instance *Driver)
{
    static const USHORT Needed[] =
    {
        VKI_vkCreateDevice, VKI_vkDestroyInstance, VKI_vkEnumerateDeviceExtensionProperties, VKI_vkEnumeratePhysicalDevices,
        VKI_vkGetPhysicalDeviceFeatures, VKI_vkGetPhysicalDeviceFormatProperties,
        VKI_vkGetPhysicalDeviceImageFormatProperties, VKI_vkGetPhysicalDeviceMemoryProperties, VKI_vkGetPhysicalDeviceProperties,
        VKI_vkGetPhysicalDeviceQueueFamilyProperties, VKI_vkGetPhysicalDeviceSparseImageFormatProperties,
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Needed) && Driver->Functions[Needed[i]]; i++) ;
    return i == ARRAYSIZE(Needed) && Driver->GetDeviceProcAddr;
}

static VkResult vk_create_driver_instance(struct vk_instance *Instance, struct vk_driver *Driver, const VkInstanceCreateInfo *Info,
                                          const VkAllocationCallbacks *Allocator)
{
    VkInstanceCreateInfo DriverInfo = *Info;
    VkApplicationInfo Application;
    struct vk_driver_instance *Created;
    const char **Names = NULL;
    VkResult Result;
    uint32_t i;

    if (Driver->Portability && !Instance->Portability)
        return VK_ERROR_INCOMPATIBLE_DRIVER;
    if (Info->enabledExtensionCount)
    {
        Names = vk_alloc(Info->enabledExtensionCount * sizeof(*Names));
        if (!Names)
            return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    Created = vk_alloc(sizeof(*Created));
    if (!Created || !vk_read_driver_extensions(Driver, &Created->Extensions))
    {
        vk_free(Created);
        vk_free(Names);
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }

    DriverInfo.pNext = vk_skip_loader_structures(Info->pNext, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO);
    DriverInfo.flags &= ~VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    DriverInfo.enabledLayerCount = 0;
    DriverInfo.ppEnabledLayerNames = NULL;
    DriverInfo.enabledExtensionCount = 0;
    DriverInfo.ppEnabledExtensionNames = Names;
    for (i = 0; i < Info->enabledExtensionCount; i++)
    {
        if (vk_has_name(&Created->Extensions, Info->ppEnabledExtensionNames[i]))
            Names[DriverInfo.enabledExtensionCount++] = Info->ppEnabledExtensionNames[i];
    }
    if (Driver->OnlyVersion10 && Info->pApplicationInfo && Info->pApplicationInfo->apiVersion >= VK_API_VERSION_1_1)
    {
        Application = *Info->pApplicationInfo;
        Application.apiVersion = VK_API_VERSION_1_0;
        DriverInfo.pApplicationInfo = &Application;
    }

    Result = Driver->CreateInstance(&DriverInfo, Allocator, &Created->Handle);
    vk_free(Names);
    if (Result != VK_SUCCESS)
    {
        vk_free_driver_instance(Created);
        return Result;
    }
    Created->Driver = Driver;
    vk_fill_driver_functions(Created);
    if (!vk_has_basic_functions(Created))
    {
        vk_destroy_driver_instance(Created, Allocator);
        vk_free_driver_instance(Created);
        return VK_ERROR_INCOMPATIBLE_DRIVER;
    }
    Created->Index = Instance->DriverCount++;
    Created->Next = Instance->Drivers;
    Instance->Drivers = Created;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL vk_terminate_create_instance(const VkInstanceCreateInfo *Info, const VkAllocationCallbacks *Allocator,
                                                        VkInstance *Created)
{
    struct vk_instance *Instance = vk_instance(*Created);
    struct vk_driver *Lists[2] = { Instance->DirectDrivers, NULL }, *Driver;
    ULONG i;

    if (!Instance->DirectList || Instance->DirectList->mode != VK_DIRECT_DRIVER_LOADING_MODE_EXCLUSIVE_LUNARG)
        Lists[1] = vk_get_drivers();
    for (i = 0; i < ARRAYSIZE(Lists); i++)
    {
        for (Driver = Lists[i]; Driver; Driver = Driver->Next)
        {
            if (vk_create_driver_instance(Instance, Driver, Info, Allocator) == VK_ERROR_OUT_OF_HOST_MEMORY)
            {
                vk_destroy_driver_instances(Instance, Allocator);
                return VK_ERROR_OUT_OF_HOST_MEMORY;
            }
        }
    }
    return Instance->Drivers ? VK_SUCCESS : VK_ERROR_INCOMPATIBLE_DRIVER;
}

static VkResult VKAPI_CALL vk_set_instance_data(VkInstance Instance, void *Object)
{
    vk_set_dispatch(Object, vk_instance_table(Instance));
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL vk_set_device_data(VkDevice Device, void *Object)
{
    vk_set_dispatch(Object, vk_device_table(Device));
    return VK_SUCCESS;
}

/* TODO: give layers the callbacks to make devices of their own (VK_LOADER_LAYER_CREATE_DEVICE_CALLBACK) */
static VkResult vk_call_create_instance(struct vk_instance *Instance, const VkInstanceCreateInfo *Info,
                                        const VkAllocationCallbacks *Allocator, VkInstance *Created)
{
    VkLayerInstanceCreateInfo LinkInfo = { VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO };
    VkLayerInstanceCreateInfo DataInfo = { VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO };
    VkLayerInstanceCreateInfo FeatureInfo = { VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO };
    VkLayerInstanceLink Links[VK_MAX_LAYERS];
    VkInstanceCreateInfo LayerInfo = *Info;
    PFN_vkCreateInstance Create;
    ULONG i;

    if (!Instance->ActiveCount)
        return vk_terminate_create_instance(Info, Allocator, Created);

    for (i = 0; i < Instance->ActiveCount; i++)
    {
        const BOOL Last = i + 1 == Instance->ActiveCount;

        Links[i].pNext = Last ? NULL : &Links[i + 1];
        Links[i].pfnNextGetInstanceProcAddr = Last ? terminator_vkGetInstanceProcAddr : Instance->Active[i + 1].GetInstanceProcAddr;
        Links[i].pfnNextGetPhysicalDeviceProcAddr = Last ? terminator_vkGetInstanceProcAddr : Instance->Active[i + 1].GetPhysicalDeviceProcAddr;
    }
    FeatureInfo.pNext = Info->pNext;
    FeatureInfo.function = VK_LOADER_FEATURES;
    DataInfo.pNext = &FeatureInfo;
    DataInfo.function = VK_LOADER_DATA_CALLBACK;
    DataInfo.u.pfnSetInstanceLoaderData = vk_set_instance_data;
    LinkInfo.pNext = &DataInfo;
    LinkInfo.function = VK_LAYER_LINK_INFO;
    LinkInfo.u.pLayerInfo = Links;
    LayerInfo.pNext = &LinkInfo;
    Create = (PFN_vkCreateInstance)Instance->Active[0].GetInstanceProcAddr(NULL, "vkCreateInstance");
    return Create ? Create(&LayerInfo, Allocator, Created) : VK_ERROR_INITIALIZATION_FAILED;
}

static VkResult vk_open_direct_drivers(struct vk_instance *Instance, const VkInstanceCreateInfo *Info)
{
    struct vk_driver **Link = &Instance->DirectDrivers;
    uint32_t i;

    for (i = 0; i < Info->enabledExtensionCount; i++)
    {
        if (!strcmp(Info->ppEnabledExtensionNames[i], VK_LUNARG_DIRECT_DRIVER_LOADING_EXTENSION_NAME))
            Instance->DirectList = vk_find_structure(Info->pNext, VK_STRUCTURE_TYPE_DIRECT_DRIVER_LOADING_LIST_LUNARG);
    }
    for (i = 0; Instance->DirectList && i < Instance->DirectList->driverCount; i++)
    {
        *Link = vk_open_direct_driver((PFN_vkGetInstanceProcAddr)Instance->DirectList->pDrivers[i].pfnGetInstanceProcAddr);
        if (*Link)
            Link = &(*Link)->Next;
    }
    return Instance->DirectDrivers || vk_get_drivers() ? VK_SUCCESS : VK_ERROR_INCOMPATIBLE_DRIVER;
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateInstance(const VkInstanceCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator,
                                                VkInstance *pInstance)
{
    struct vk_instance *Instance = vk_alloc(sizeof(*Instance));
    VkInstance Created = (VkInstance)Instance;
    VkResult Result;
    ULONG i;

    if (!Instance)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    Instance->Table = &Instance->Chain;
    Instance->Chain.Instance = Instance;
    Instance->Magic = VK_INSTANCE_MAGIC;
    Instance->ApiVersion = pCreateInfo->pApplicationInfo && pCreateInfo->pApplicationInfo->apiVersion ?
                           pCreateInfo->pApplicationInfo->apiVersion : VK_API_VERSION_1_0;
    InitializeSRWLock(&Instance->Lock);

    Result = vk_activate_layers(Instance, pCreateInfo);
    if (Result == VK_SUCCESS)
        Result = vk_open_direct_drivers(Instance, pCreateInfo);
    if (Result == VK_SUCCESS)
        Result = vk_check_extensions(Instance, pCreateInfo);
    if (Result == VK_SUCCESS)
    {
        Instance->Portability = (pCreateInfo->flags & VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR) &&
                                Instance->Extensions[VKE_KHR_portability_enumeration];
        Result = vk_call_create_instance(Instance, pCreateInfo, pAllocator, &Created);
    }
    if (Result != VK_SUCCESS)
    {
        vk_destroy_driver_instances(Instance, pAllocator);
        vk_free_instance(Instance);
        return Result;
    }

    Instance->DirectList = NULL;
    for (i = 0; i < VKI_COUNT; i++)
    {
        if (Instance->ActiveCount)
            Instance->Chain.Functions[i] = Instance->Active[0].GetInstanceProcAddr((VkInstance)Instance, vk_instance_functions[i].Name);
        if (!Instance->Chain.Functions[i])
            Instance->Chain.Functions[i] = vk_instance_functions[i].Terminator;
    }
    *pInstance = (VkInstance)Instance;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL terminator_vkDestroyInstance(VkInstance instance, const VkAllocationCallbacks *pAllocator)
{
    vk_destroy_driver_instances(vk_instance(instance), pAllocator);
}

VKAPI_ATTR void VKAPI_CALL vkDestroyInstance(VkInstance instance, const VkAllocationCallbacks *pAllocator)
{
    if (!instance)
        return;
    ((PFN_vkDestroyInstance)vk_instance_table(instance)->Functions[VKI_vkDestroyInstance])(instance, pAllocator);
    vk_free_instance(vk_instance(instance));
}

static struct vk_physical_device *vk_wrap_physical_device(struct vk_instance *Instance, struct vk_driver_instance *Driver, VkPhysicalDevice Handle)
{
    struct vk_physical_device *Physical;

    for (Physical = Instance->PhysicalDevices; Physical; Physical = Physical->Next)
    {
        if (Physical->Handle == Handle)
            return Physical;
    }
    Physical = vk_alloc(sizeof(*Physical));
    if (!Physical)
        return NULL;
    Physical->Table = &Instance->Chain;
    Physical->Magic = VK_PHYSICAL_MAGIC;
    Physical->Driver = Driver;
    Physical->Handle = Handle;
    Physical->Next = Instance->PhysicalDevices;
    Instance->PhysicalDevices = Physical;
    return Physical;
}

static VkResult vk_read_physical_devices(struct vk_driver_instance *Driver, VkPhysicalDevice **Devices, uint32_t *Count)
{
    PFN_vkEnumeratePhysicalDevices Enumerate = (PFN_vkEnumeratePhysicalDevices)Driver->Functions[VKI_vkEnumeratePhysicalDevices];
    VkResult Result;

    *Devices = NULL;
    *Count = 0;
    Result = Enumerate(Driver->Handle, Count, NULL);
    if (Result != VK_SUCCESS || !*Count)
        return Result;
    *Devices = vk_alloc(*Count * sizeof(**Devices));
    if (!*Devices)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    Result = Enumerate(Driver->Handle, Count, *Devices);
    if (Result == VK_SUCCESS || Result == VK_INCOMPLETE)
        return VK_SUCCESS;
    vk_free(*Devices);
    *Devices = NULL;
    return Result;
}

/* TODO: order the devices as the display adapters are ordered, for drivers with vk_icdEnumerateAdapterPhysicalDevices */
static VkResult vk_list_physical_devices(struct vk_instance *Instance, struct vk_physical_device ***List, uint32_t *ListCount)
{
    struct vk_driver_instance **Link = &Instance->Drivers, *Driver;
    struct vk_physical_device **Grown, *Physical;
    VkPhysicalDevice *Devices;
    uint32_t Count, i, j;
    VkResult Result;

    *List = NULL;
    *ListCount = 0;
    while ((Driver = *Link) != NULL)
    {
        Result = vk_read_physical_devices(Driver, &Devices, &Count);
        if (Result == VK_ERROR_OUT_OF_HOST_MEMORY)
            goto Fail;
        if (Result != VK_SUCCESS)
        {
            *Link = Driver->Next;
            vk_destroy_driver_instance(Driver, NULL);
            Driver->Next = Instance->FailedDrivers;
            Instance->FailedDrivers = Driver;
            continue;
        }
        Link = &Driver->Next;
        if (!Count)
            continue;
        Grown = vk_alloc((*ListCount + Count) * sizeof(*Grown));
        if (!Grown)
        {
            vk_free(Devices);
            goto Fail;
        }
        if (*ListCount)
            memcpy(Grown, *List, *ListCount * sizeof(*Grown));
        vk_free(*List);
        *List = Grown;
        for (i = 0; i < Count; i++)
        {
            Physical = vk_wrap_physical_device(Instance, Driver, Devices[i]);
            if (!Physical)
            {
                vk_free(Devices);
                goto Fail;
            }
            for (j = 0; j < *ListCount && Grown[j] != Physical; j++) ;
            if (j == *ListCount)
                Grown[(*ListCount)++] = Physical;
        }
        vk_free(Devices);
    }
    return *ListCount ? VK_SUCCESS : VK_ERROR_INITIALIZATION_FAILED;

Fail:
    vk_free(*List);
    *List = NULL;
    return VK_ERROR_OUT_OF_HOST_MEMORY;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkEnumeratePhysicalDevices(VkInstance instance, uint32_t *pPhysicalDeviceCount,
                                                                     VkPhysicalDevice *pPhysicalDevices)
{
    struct vk_instance *Instance = vk_instance(instance);
    struct vk_physical_device **List;
    uint32_t Count, i;
    VkResult Result;

    AcquireSRWLockExclusive(&Instance->Lock);
    Result = vk_list_physical_devices(Instance, &List, &Count);
    ReleaseSRWLockExclusive(&Instance->Lock);
    if (Result != VK_SUCCESS)
        return Result;
    if (pPhysicalDevices)
    {
        for (i = 0; i < Count && i < *pPhysicalDeviceCount; i++)
            pPhysicalDevices[i] = (VkPhysicalDevice)List[i];
        if (i < Count)
            Result = VK_INCOMPLETE;
        Count = i;
    }
    vk_free(List);
    *pPhysicalDeviceCount = Count;
    return Result;
}

static VkResult vk_read_driver_groups(struct vk_driver_instance *Driver, VkPhysicalDeviceGroupProperties **Groups, uint32_t *Count)
{
    PFN_vkEnumeratePhysicalDeviceGroups Enumerate =
        (PFN_vkEnumeratePhysicalDeviceGroups)Driver->Functions[VKI_vkEnumeratePhysicalDeviceGroups];
    VkPhysicalDevice *Devices;
    VkResult Result;
    uint32_t i;

    *Groups = NULL;
    *Count = 0;
    if (!Enumerate)
    {
        Result = vk_read_physical_devices(Driver, &Devices, Count);
        if (Result != VK_SUCCESS || !*Count)
            return Result;
        *Groups = vk_alloc(*Count * sizeof(**Groups));
        for (i = 0; *Groups && i < *Count; i++)
        {
            (*Groups)[i].physicalDeviceCount = 1;
            (*Groups)[i].physicalDevices[0] = Devices[i];
        }
        vk_free(Devices);
        return *Groups ? VK_SUCCESS : VK_ERROR_OUT_OF_HOST_MEMORY;
    }

    Result = Enumerate(Driver->Handle, Count, NULL);
    if (Result != VK_SUCCESS || !*Count)
        return Result;
    *Groups = vk_alloc(*Count * sizeof(**Groups));
    if (!*Groups)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    for (i = 0; i < *Count; i++)
        (*Groups)[i].sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GROUP_PROPERTIES;
    Result = Enumerate(Driver->Handle, Count, *Groups);
    if (Result == VK_SUCCESS || Result == VK_INCOMPLETE)
        return VK_SUCCESS;
    vk_free(*Groups);
    *Groups = NULL;
    return Result;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkEnumeratePhysicalDeviceGroups(VkInstance instance, uint32_t *pPhysicalDeviceGroupCount,
    VkPhysicalDeviceGroupProperties *pPhysicalDeviceGroupProperties)
{
    struct vk_instance *Instance = vk_instance(instance);
    uint32_t Total = 0, Filled = 0, Count, i, j;
    VkPhysicalDeviceGroupProperties *Groups, *Out;
    struct vk_physical_device *Physical;
    struct vk_driver_instance *Driver;
    VkResult Result = VK_SUCCESS;

    AcquireSRWLockExclusive(&Instance->Lock);
    for (Driver = Instance->Drivers; Driver && Result == VK_SUCCESS; Driver = Driver->Next)
    {
        if (vk_read_driver_groups(Driver, &Groups, &Count) == VK_ERROR_OUT_OF_HOST_MEMORY)
        {
            Result = VK_ERROR_OUT_OF_HOST_MEMORY;
            break;
        }
        for (i = 0; Groups && i < Count; i++, Total++)
        {
            if (!pPhysicalDeviceGroupProperties || Filled == *pPhysicalDeviceGroupCount)
                continue;
            Out = &pPhysicalDeviceGroupProperties[Filled++];
            Out->physicalDeviceCount = Groups[i].physicalDeviceCount;
            Out->subsetAllocation = Groups[i].subsetAllocation;
            for (j = 0; j < Groups[i].physicalDeviceCount; j++)
            {
                Physical = vk_wrap_physical_device(Instance, Driver, Groups[i].physicalDevices[j]);
                if (!Physical)
                    Result = VK_ERROR_OUT_OF_HOST_MEMORY;
                Out->physicalDevices[j] = (VkPhysicalDevice)Physical;
            }
        }
        vk_free(Groups);
    }
    ReleaseSRWLockExclusive(&Instance->Lock);
    if (Result != VK_SUCCESS)
        return Result;
    if (!Total)
        return VK_ERROR_INITIALIZATION_FAILED;
    *pPhysicalDeviceGroupCount = pPhysicalDeviceGroupProperties ? Filled : Total;
    return pPhysicalDeviceGroupProperties && Filled < Total ? VK_INCOMPLETE : VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkEnumerateDeviceLayerProperties(VkPhysicalDevice physicalDevice, uint32_t *pPropertyCount,
                                                                           VkLayerProperties *pProperties)
{
    const struct vk_instance *Instance = vk_instance_table(physicalDevice)->Instance;
    uint32_t i;

    for (i = 0; pProperties && i < *pPropertyCount && i < Instance->ActiveCount; i++)
        pProperties[i] = Instance->Active[i].Layer->Properties;
    *pPropertyCount = pProperties ? i : Instance->ActiveCount;
    return pProperties && i < Instance->ActiveCount ? VK_INCOMPLETE : VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateDeviceLayerProperties(VkPhysicalDevice physicalDevice, uint32_t *pPropertyCount,
                                                                VkLayerProperties *pProperties)
{
    return terminator_vkEnumerateDeviceLayerProperties(physicalDevice, pPropertyCount, pProperties);
}

static VkResult vk_read_device_extensions(PFN_vkEnumerateDeviceExtensionProperties Enumerate, VkPhysicalDevice Device, struct vk_names *Names)
{
    VkResult Result;

    Names->Properties = NULL;
    Names->Count = 0;
    Result = Enumerate(Device, NULL, (uint32_t *)&Names->Count, NULL);
    if (Result != VK_SUCCESS || !Names->Count)
        return Result;
    Names->Properties = vk_alloc(Names->Count * sizeof(*Names->Properties));
    if (!Names->Properties)
    {
        Names->Count = 0;
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    Result = Enumerate(Device, NULL, (uint32_t *)&Names->Count, Names->Properties);
    if (Result == VK_SUCCESS || Result == VK_INCOMPLETE)
        return VK_SUCCESS;
    vk_free(Names->Properties);
    Names->Properties = NULL;
    Names->Count = 0;
    return Result;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkEnumerateDeviceExtensionProperties(VkPhysicalDevice physicalDevice, const char *pLayerName,
    uint32_t *pPropertyCount, VkExtensionProperties *pProperties)
{
    struct vk_physical_device *Physical = vk_physical_device(physicalDevice);
    const struct vk_instance *Instance = Physical->Table->Instance;
    const struct vk_layer *Layer;
    struct vk_names Names;
    VkResult Result;
    ULONG i, j;

    if (pLayerName && *pLayerName)
    {
        Layer = vk_find_layer(Instance->Layers, pLayerName);
        if (Layer)
            return vk_return_names(&Layer->DeviceExtensions, pPropertyCount, pProperties);
        *pPropertyCount = 0;
        return VK_SUCCESS;
    }

    Result = vk_read_device_extensions(
        (PFN_vkEnumerateDeviceExtensionProperties)Physical->Driver->Functions[VKI_vkEnumerateDeviceExtensionProperties], Physical->Handle, &Names);
    if (Result != VK_SUCCESS)
        return Result;
    for (i = 0; i < Instance->ActiveCount; i++)
    {
        Layer = Instance->Active[i].Layer;
        for (j = 0; Layer->Implicit && j < Layer->DeviceExtensions.Count; j++)
        {
            if (!vk_add_name(&Names, Layer->DeviceExtensions.Properties[j].extensionName, Layer->DeviceExtensions.Properties[j].specVersion))
                Result = VK_ERROR_OUT_OF_HOST_MEMORY;
        }
    }
    if (Result == VK_SUCCESS)
        Result = vk_return_names(&Names, pPropertyCount, pProperties);
    vk_free(Names.Properties);
    return Result;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateDeviceExtensionProperties(VkPhysicalDevice physicalDevice, const char *pLayerName,
                                                                    uint32_t *pPropertyCount, VkExtensionProperties *pProperties)
{
    return ((PFN_vkEnumerateDeviceExtensionProperties)vk_instance_table(physicalDevice)->Functions[VKI_vkEnumerateDeviceExtensionProperties])(
        physicalDevice, pLayerName, pPropertyCount, pProperties);
}

static VkResult vk_check_device_extensions(VkPhysicalDevice Physical, const VkDeviceCreateInfo *Info)
{
    const struct vk_table *Table = vk_instance_table(Physical);
    struct vk_names Names;
    VkResult Result;
    uint32_t i;
    ULONG j;

    Result = vk_read_device_extensions(
        (PFN_vkEnumerateDeviceExtensionProperties)Table->Functions[VKI_vkEnumerateDeviceExtensionProperties], Physical, &Names);
    for (i = 0; Result == VK_SUCCESS && i < Info->enabledExtensionCount; i++)
    {
        if (vk_has_name(&Names, Info->ppEnabledExtensionNames[i]))
            continue;
        for (j = 0; j < Table->Instance->ActiveCount; j++)
        {
            if (vk_has_name(&Table->Instance->Active[j].Layer->DeviceExtensions, Info->ppEnabledExtensionNames[i]))
                break;
        }
        if (j == Table->Instance->ActiveCount)
            Result = VK_ERROR_EXTENSION_NOT_PRESENT;
    }
    vk_free(Names.Properties);
    return Result;
}

static VkResult vk_call_driver_create_device(struct vk_physical_device *Physical, const VkDeviceCreateInfo *Info,
                                             const VkAllocationCallbacks *Allocator, VkDevice *Created)
{
    PFN_vkCreateDevice Create = (PFN_vkCreateDevice)Physical->Driver->Functions[VKI_vkCreateDevice];
    VkDeviceGroupDeviceCreateInfo *Group;
    const VkPhysicalDevice *Devices;
    VkPhysicalDevice *Handles;
    VkResult Result;
    uint32_t i;

    Group = (VkDeviceGroupDeviceCreateInfo *)vk_find_structure(Info->pNext, VK_STRUCTURE_TYPE_DEVICE_GROUP_DEVICE_CREATE_INFO);
    if (!Group || !Group->physicalDeviceCount)
        return Create(Physical->Handle, Info, Allocator, Created);
    Handles = vk_alloc(Group->physicalDeviceCount * sizeof(*Handles));
    if (!Handles)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    Devices = Group->pPhysicalDevices;
    for (i = 0; i < Group->physicalDeviceCount; i++)
        Handles[i] = vk_physical_device(Devices[i])->Handle;
    Group->pPhysicalDevices = Handles;
    Result = Create(Physical->Handle, Info, Allocator, Created);
    Group->pPhysicalDevices = Devices;
    vk_free(Handles);
    return Result;
}

VKAPI_ATTR VkResult VKAPI_CALL terminator_vkCreateDevice(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo *pCreateInfo,
                                                         const VkAllocationCallbacks *pAllocator, VkDevice *pDevice)
{
    struct vk_physical_device *Physical = vk_physical_device(physicalDevice);
    struct vk_device *Device = (struct vk_device *)*pDevice;
    VkDeviceCreateInfo Info = *pCreateInfo;
    const char **Extensions = NULL;
    struct vk_names Names;
    VkResult Result;
    uint32_t i;

    Result = vk_read_device_extensions(
        (PFN_vkEnumerateDeviceExtensionProperties)Physical->Driver->Functions[VKI_vkEnumerateDeviceExtensionProperties], Physical->Handle, &Names);
    if (Result != VK_SUCCESS)
        return Result;
    if (pCreateInfo->enabledExtensionCount)
    {
        Extensions = vk_alloc(pCreateInfo->enabledExtensionCount * sizeof(*Extensions));
        if (!Extensions)
        {
            vk_free(Names.Properties);
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
    }
    Info.pNext = vk_skip_loader_structures(pCreateInfo->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO);
    Info.enabledLayerCount = 0;
    Info.ppEnabledLayerNames = NULL;
    Info.enabledExtensionCount = 0;
    Info.ppEnabledExtensionNames = Extensions;
    for (i = 0; i < pCreateInfo->enabledExtensionCount; i++)
    {
        const char *Name = pCreateInfo->ppEnabledExtensionNames[i];

        if (!vk_has_name(&Names, Name))
            continue;
        Extensions[Info.enabledExtensionCount++] = Name;
        Device->Swapchain |= !strcmp(Name, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        Device->DisplaySwapchain |= !strcmp(Name, VK_KHR_DISPLAY_SWAPCHAIN_EXTENSION_NAME);
        Device->DeviceGroup |= !strcmp(Name, VK_KHR_DEVICE_GROUP_EXTENSION_NAME);
        Device->FullScreenExclusive |= !strcmp(Name, VK_EXT_FULL_SCREEN_EXCLUSIVE_EXTENSION_NAME);
        Device->DebugMarker |= !strcmp(Name, VK_EXT_DEBUG_MARKER_EXTENSION_NAME);
    }
    Result = vk_call_driver_create_device(Physical, &Info, pAllocator, &Device->Handle);
    vk_free(Extensions);
    vk_free(Names.Properties);
    if (Result != VK_SUCCESS)
        return Result;

    Device->Driver = Physical->Driver;
    Device->DriverGetProcAddr = Physical->Driver->GetDeviceProcAddr;
    for (i = 0; i < VKD_COUNT; i++)
    {
        if (vk_device_functions[i].Terminator)
            Device->DriverFunctions[i] = Device->DriverGetProcAddr(Device->Handle, vk_device_functions[i].Name);
    }
    vk_set_dispatch(Device->Handle, Device);
    *pDevice = Device->Handle;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateDevice(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo *pCreateInfo,
                                              const VkAllocationCallbacks *pAllocator, VkDevice *pDevice)
{
    struct vk_table *Table = vk_instance_table(physicalDevice);
    struct vk_instance *Instance = Table->Instance;
    VkLayerDeviceCreateInfo LinkInfo = { VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO };
    VkLayerDeviceCreateInfo DataInfo = { VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO };
    VkLayerDeviceLink Links[VK_MAX_LAYERS];
    VkDeviceCreateInfo Info = *pCreateInfo;
    PFN_vkGetInstanceProcAddr NextInstance = terminator_vkGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr NextDevice = terminator_vkGetDeviceProcAddr;
    PFN_vkDestroyDevice Destroy;
    VkLayerDeviceLink *First = NULL;
    struct vk_device *Device;
    VkDevice Created;
    VkResult Result;
    ULONG i;

    Result = vk_check_device_extensions(physicalDevice, pCreateInfo);
    if (Result != VK_SUCCESS)
        return Result;
    Device = vk_alloc(sizeof(*Device));
    if (!Device)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    Device->Instance = Instance;

    for (i = Instance->ActiveCount; i--;)
    {
        if (!Instance->Active[i].GetDeviceProcAddr)
            continue;
        Links[i].pNext = First;
        Links[i].pfnNextGetInstanceProcAddr = NextInstance;
        Links[i].pfnNextGetDeviceProcAddr = NextDevice;
        First = &Links[i];
        NextInstance = Instance->Active[i].GetInstanceProcAddr;
        NextDevice = Instance->Active[i].GetDeviceProcAddr;
    }
    Device->ChainGetProcAddr = NextDevice;
    if (First)
    {
        DataInfo.pNext = pCreateInfo->pNext;
        DataInfo.function = VK_LOADER_DATA_CALLBACK;
        DataInfo.u.pfnSetDeviceLoaderData = vk_set_device_data;
        LinkInfo.pNext = &DataInfo;
        LinkInfo.function = VK_LAYER_LINK_INFO;
        LinkInfo.u.pLayerInfo = First;
        Info.pNext = &LinkInfo;
    }

    Created = (VkDevice)Device;
    Result = ((PFN_vkCreateDevice)(First ? NextInstance((VkInstance)Instance, "vkCreateDevice") : (PFN_vkVoidFunction)terminator_vkCreateDevice))(
        physicalDevice, &Info, pAllocator, &Created);
    if (Result != VK_SUCCESS)
    {
        if (Device->Handle)
        {
            Destroy = (PFN_vkDestroyDevice)Device->DriverGetProcAddr(Device->Handle, "vkDestroyDevice");
            if (Destroy)
                Destroy(Device->Handle, pAllocator);
        }
        vk_free(Device);
        return Result;
    }
    vk_set_dispatch(Created, Device);
    for (i = 0; i < VKD_COUNT; i++)
        Device->Functions[i] = Device->ChainGetProcAddr(Created, vk_device_functions[i].Name);
    *pDevice = Created;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyDevice(VkDevice device, const VkAllocationCallbacks *pAllocator)
{
    struct vk_device *Device;

    if (!device)
        return;
    Device = vk_device_table(device);
    ((PFN_vkDestroyDevice)Device->Functions[VKD_vkDestroyDevice])(device, pAllocator);
    vk_free(Device);
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceQueue(VkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, VkQueue *pQueue)
{
    struct vk_device *Device = vk_device_table(device);

    ((PFN_vkGetDeviceQueue)Device->Functions[VKD_vkGetDeviceQueue])(device, queueFamilyIndex, queueIndex, pQueue);
    if (*pQueue)
        vk_set_dispatch(*pQueue, Device);
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceQueue2(VkDevice device, const VkDeviceQueueInfo2 *pQueueInfo, VkQueue *pQueue)
{
    struct vk_device *Device = vk_device_table(device);

    ((PFN_vkGetDeviceQueue2)Device->Functions[VKD_vkGetDeviceQueue2])(device, pQueueInfo, pQueue);
    if (*pQueue)
        vk_set_dispatch(*pQueue, Device);
}

VKAPI_ATTR VkResult VKAPI_CALL vkAllocateCommandBuffers(VkDevice device, const VkCommandBufferAllocateInfo *pAllocateInfo,
                                                        VkCommandBuffer *pCommandBuffers)
{
    struct vk_device *Device = vk_device_table(device);
    VkResult Result;
    uint32_t i;

    Result = ((PFN_vkAllocateCommandBuffers)Device->Functions[VKD_vkAllocateCommandBuffers])(device, pAllocateInfo, pCommandBuffers);
    if (Result == VK_SUCCESS)
    {
        for (i = 0; i < pAllocateInfo->commandBufferCount; i++)
            vk_set_dispatch(pCommandBuffers[i], Device);
    }
    return Result;
}

static BOOL vk_device_has_extension_of(const struct vk_device *Device, ULONG Function)
{
    switch (Function)
    {
        case VKD_vkCreateSwapchainKHR:
            return Device->Swapchain;
        case VKD_vkCreateSharedSwapchainsKHR:
            return Device->DisplaySwapchain;
        case VKD_vkGetDeviceGroupSurfacePresentModesKHR:
            return Device->Swapchain || Device->DeviceGroup;
        case VKD_vkGetDeviceGroupSurfacePresentModes2EXT:
            return Device->FullScreenExclusive;
        case VKD_vkDebugMarkerSetObjectNameEXT:
        case VKD_vkDebugMarkerSetObjectTagEXT:
            return Device->DebugMarker;
        default:
            return Device->Instance->Extensions[VKE_EXT_debug_utils];
    }
}

PFN_vkVoidFunction VKAPI_CALL terminator_vkGetDeviceProcAddr(VkDevice device, const char *pName)
{
    struct vk_device *Device = vk_device_table(device);
    const struct vk_function *Function;
    ULONG Index;

    if (!strcmp(pName, "vkGetDeviceProcAddr"))
        return (PFN_vkVoidFunction)terminator_vkGetDeviceProcAddr;
    Function = vk_find_function(vk_device_functions, VKD_COUNT, pName);
    if (!Function || !Function->Terminator)
        return Device->DriverGetProcAddr(device, pName);
    Index = Function - vk_device_functions;
    if (!vk_device_has_extension_of(Device, Index) || (!Device->DriverFunctions[Index] && Function->Extension != VKE_EXT_debug_utils))
        return NULL;
    return Function->Terminator;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice device, const char *pName)
{
    if (!device || !pName || strncmp(pName, "vk", 2))
        return NULL;
    if (!strcmp(pName, "vkGetDeviceProcAddr"))
        return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    if (!strcmp(pName, "vkDestroyDevice"))
        return (PFN_vkVoidFunction)vkDestroyDevice;
    if (!strcmp(pName, "vkGetDeviceQueue"))
        return (PFN_vkVoidFunction)vkGetDeviceQueue;
    if (!strcmp(pName, "vkGetDeviceQueue2"))
        return (PFN_vkVoidFunction)vkGetDeviceQueue2;
    if (!strcmp(pName, "vkAllocateCommandBuffers"))
        return (PFN_vkVoidFunction)vkAllocateCommandBuffers;
    return vk_device_table(device)->ChainGetProcAddr(device, pName);
}

PFN_vkVoidFunction VKAPI_CALL terminator_vkGetInstanceProcAddr(VkInstance instance, const char *pName)
{
    const struct vk_function *Function;

    if (!strcmp(pName, "vkGetInstanceProcAddr"))
        return (PFN_vkVoidFunction)terminator_vkGetInstanceProcAddr;
    if (!strcmp(pName, "vkCreateInstance"))
        return (PFN_vkVoidFunction)vk_terminate_create_instance;
    if (!strcmp(pName, "vkGetDeviceProcAddr"))
        return (PFN_vkVoidFunction)terminator_vkGetDeviceProcAddr;
    Function = vk_find_function(vk_instance_functions, VKI_COUNT, pName);
    return Function ? Function->Terminator : NULL;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char *pName)
{
    const struct vk_instance *Instance = vk_instance(instance);
    const struct vk_function *Function;

    if (!pName)
        return NULL;
    if (!strcmp(pName, "vkGetInstanceProcAddr"))
        return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
    Function = vk_find_function(VkGlobalFunctions, ARRAYSIZE(VkGlobalFunctions), pName);
    if (Function)
        return !Instance || Instance->ApiVersion < VK_API_VERSION_1_3 ? Function->Function : NULL;
    if (!Instance || Instance->Magic != VK_INSTANCE_MAGIC)
        return NULL;

    Function = vk_find_function(vk_instance_functions, VKI_COUNT, pName);
    if (!Function)
        Function = vk_find_function(vk_device_functions, VKD_COUNT, pName);
    if (Function)
        return Function->Extension == VKE_NONE || Instance->Extensions[Function->Extension] ? Function->Function : NULL;
    return Instance->ActiveCount ? Instance->Active[0].GetInstanceProcAddr(instance, pName) : NULL;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
    if (fdwReason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(hinstDLL);
    return TRUE;
}
