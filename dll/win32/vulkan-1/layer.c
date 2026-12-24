/*
 * PROJECT:     LiberNT Vulkan loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Vulkan layers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "vulkan_private.h"
#include <stdlib.h>
#include <string.h>
#include <strsafe.h>

struct vk_layer_search
{
    struct vk_layer *First;
    struct vk_layer **Link;
    BOOL Implicit;
    WCHAR *Disable, *Allow;
};

static char *vk_copy_text(const char *Text)
{
    char *Copy = Text ? vk_alloc(strlen(Text) + 1) : NULL;

    if (Copy)
        strcpy(Copy, Text);
    return Copy;
}

static ULONG vk_json_number(const struct vk_json *Object, const char *Name)
{
    const struct vk_json *Value = vk_json_member(Object, Name);

    return Value && Value->Text ? strtoul(Value->Text, NULL, 10) : 0;
}

static void vk_read_layer_extensions(struct vk_names *Names, const struct vk_json *List)
{
    const struct vk_json *Item;

    if (!List || List->Type != VK_JSON_ARRAY)
        return;
    for (Item = List->Child; Item; Item = Item->Next)
    {
        if (vk_json_string(Item, "name"))
            vk_add_name(Names, vk_json_string(Item, "name"), vk_json_number(Item, "spec_version"));
    }
}

static void vk_free_layer(struct vk_layer *Layer)
{
    vk_free(Layer->InstanceExtensions.Properties);
    vk_free(Layer->DeviceExtensions.Properties);
    vk_free(Layer->EnableName);
    vk_free(Layer->EnableValue);
    vk_free(Layer->DisableName);
    vk_free(Layer->NegotiateName);
    vk_free(Layer->InstanceProcName);
    vk_free(Layer->DeviceProcName);
    vk_free(Layer->VersionName);
    vk_free(Layer->ExtensionsName);
    vk_free(Layer->LayersName);
    vk_free(Layer);
}

void vk_free_layers(struct vk_layer *Layers)
{
    struct vk_layer *Next;

    for (; Layers; Layers = Next)
    {
        Next = Layers->Next;
        vk_free_layer(Layers);
    }
}

struct vk_layer *vk_find_layer(struct vk_layer *Layers, const char *Name)
{
    while (Layers && strcmp(Layers->Properties.layerName, Name))
        Layers = Layers->Next;
    return Layers;
}

/* TODO: layers that are made of other layers (component_layers) */
static void vk_read_layer(struct vk_layer_search *Search, const struct vk_json *Object, const WCHAR *Manifest)
{
    const char *Name = vk_json_string(Object, "name"), *Type = vk_json_string(Object, "type");
    const struct vk_json *Functions = vk_json_member(Object, "functions"), *Member;
    struct vk_layer *Layer;

    if (!Name || !Type || (strcmp(Type, "GLOBAL") && strcmp(Type, "INSTANCE")) || vk_find_layer(Search->First, Name))
        return;
    if (vk_filter_matches(Search->Disable, Name, Search->Implicit) && !vk_filter_matches(Search->Allow, Name, Search->Implicit))
        return;
    Member = vk_json_member(Object, "disable_environment");
    if (Search->Implicit && (!Member || Member->Type != VK_JSON_OBJECT || !Member->Child))
        return;

    Layer = vk_alloc(sizeof(*Layer));
    if (!Layer)
        return;
    if (!vk_manifest_version(Object, &Layer->Properties.specVersion) ||
        !vk_manifest_library(Object, Manifest, Layer->Library, ARRAYSIZE(Layer->Library)))
    {
        vk_free(Layer);
        return;
    }
    Layer->Implicit = Search->Implicit;
    StringCchCopyA(Layer->Properties.layerName, ARRAYSIZE(Layer->Properties.layerName), Name);
    if (vk_json_string(Object, "description"))
        StringCchCopyA(Layer->Properties.description, ARRAYSIZE(Layer->Properties.description), vk_json_string(Object, "description"));
    Layer->Properties.implementationVersion = vk_json_number(Object, "implementation_version");
    vk_read_layer_extensions(&Layer->InstanceExtensions, vk_json_member(Object, "instance_extensions"));
    vk_read_layer_extensions(&Layer->DeviceExtensions, vk_json_member(Object, "device_extensions"));
    Layer->NegotiateName = vk_copy_text(vk_json_string(Functions, "vkNegotiateLoaderLayerInterfaceVersion"));
    Layer->InstanceProcName = vk_copy_text(vk_json_string(Functions, "vkGetInstanceProcAddr"));
    Layer->DeviceProcName = vk_copy_text(vk_json_string(Functions, "vkGetDeviceProcAddr"));
    if (Search->Implicit)
    {
        Layer->DisableName = vk_copy_text(Member->Child->Name);
        Member = vk_json_member(Object, "enable_environment");
        if (Member && Member->Type == VK_JSON_OBJECT && Member->Child)
        {
            Layer->EnableName = vk_copy_text(Member->Child->Name);
            Layer->EnableValue = vk_copy_text(Member->Child->Text);
        }
        Functions = vk_json_member(Object, "pre_instance_functions");
        Layer->VersionName = vk_copy_text(vk_json_string(Functions, "vkEnumerateInstanceVersion"));
        Layer->ExtensionsName = vk_copy_text(vk_json_string(Functions, "vkEnumerateInstanceExtensionProperties"));
        Layer->LayersName = vk_copy_text(vk_json_string(Functions, "vkEnumerateInstanceLayerProperties"));
    }
    *Search->Link = Layer;
    Search->Link = &Layer->Next;
}

static void vk_read_layer_manifest(const WCHAR *Path, void *Context)
{
    WCHAR Manifest[MAX_PATH];
    const struct vk_json *List;
    struct vk_json *Json;
    DWORD Chars;

    Chars = ExpandEnvironmentStringsW(Path, Manifest, ARRAYSIZE(Manifest));
    if (!Chars || Chars > ARRAYSIZE(Manifest))
        return;
    Json = vk_json_read(Manifest);
    if (vk_json_string(Json, "file_format_version"))
    {
        List = vk_json_member(Json, "layers");
        if (List && List->Type == VK_JSON_ARRAY)
        {
            for (List = List->Child; List; List = List->Next)
                vk_read_layer(Context, List, Manifest);
        }
        else
        {
            vk_read_layer(Context, vk_json_member(Json, "layer"), Manifest);
        }
    }
    vk_json_free(Json);
}

static void vk_read_layer_kind(struct vk_layer_search *Search, const WCHAR *PathName, const WCHAR *AddName, const WCHAR *KeyName,
                               const WCHAR *AdapterValue)
{
    WCHAR *Paths = vk_environment(PathName), *Added;

    if (Paths)
    {
        vk_enumerate_path_list(Paths, vk_read_layer_manifest, Search);
        vk_free(Paths);
        return;
    }
    Added = vk_environment(AddName);
    if (Added)
        vk_enumerate_path_list(Added, vk_read_layer_manifest, Search);
    vk_free(Added);
    vk_enumerate_adapters(AdapterValue, FALSE, vk_read_layer_manifest, Search);
    vk_enumerate_registry(HKEY_LOCAL_MACHINE, KeyName, vk_read_layer_manifest, Search);
    if (!vk_is_elevated())
        vk_enumerate_registry(HKEY_CURRENT_USER, KeyName, vk_read_layer_manifest, Search);
}

/* TODO: the override layer and settings file of the Vulkan configurator */
struct vk_layer *vk_read_layers(void)
{
    struct vk_layer_search Search;

    ZeroMemory(&Search, sizeof(Search));
    Search.Link = &Search.First;
    Search.Disable = vk_environment(L"VK_LOADER_LAYERS_DISABLE");
    Search.Allow = vk_environment(L"VK_LOADER_LAYERS_ALLOW");
    Search.Implicit = TRUE;
    vk_read_layer_kind(&Search, L"VK_IMPLICIT_LAYER_PATH", L"VK_ADD_IMPLICIT_LAYER_PATH",
                       L"SOFTWARE\\Khronos\\Vulkan\\ImplicitLayers", L"VulkanImplicitLayers");
    Search.Implicit = FALSE;
    vk_read_layer_kind(&Search, L"VK_LAYER_PATH", L"VK_ADD_LAYER_PATH",
                       L"SOFTWARE\\Khronos\\Vulkan\\ExplicitLayers", L"VulkanExplicitLayers");
    vk_free(Search.Disable);
    vk_free(Search.Allow);
    return Search.First;
}

BOOL vk_layer_is_on(const struct vk_layer *Layer)
{
    if (!Layer->Implicit || !Layer->DisableName || vk_environment_matches(Layer->DisableName, NULL))
        return FALSE;
    return !Layer->EnableName || vk_environment_matches(Layer->EnableName, Layer->EnableValue);
}

static BOOL vk_open_layer(struct vk_active_layer *Active, struct vk_layer *Layer)
{
    PFN_vkNegotiateLoaderLayerInterfaceVersion Negotiate;
    VkNegotiateLayerInterface Interface = { LAYER_NEGOTIATE_INTERFACE_STRUCT };

    ZeroMemory(Active, sizeof(*Active));
    Active->Layer = Layer;
    Active->Module = LoadLibraryExW(Layer->Library, NULL, 0);
    if (!Active->Module)
        return FALSE;
    Negotiate = (PFN_vkNegotiateLoaderLayerInterfaceVersion)
        GetProcAddress(Active->Module, Layer->NegotiateName ? Layer->NegotiateName : "vkNegotiateLoaderLayerInterfaceVersion");
    Interface.loaderLayerInterfaceVersion = CURRENT_LOADER_LAYER_INTERFACE_VERSION;
    if (Negotiate && Negotiate(&Interface) == VK_SUCCESS && Interface.loaderLayerInterfaceVersion >= CURRENT_LOADER_LAYER_INTERFACE_VERSION)
    {
        Active->GetInstanceProcAddr = Interface.pfnGetInstanceProcAddr;
        Active->GetDeviceProcAddr = Interface.pfnGetDeviceProcAddr;
        Active->GetPhysicalDeviceProcAddr = Interface.pfnGetPhysicalDeviceProcAddr;
    }
    if (!Active->GetInstanceProcAddr)
    {
        Active->GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)
            GetProcAddress(Active->Module, Layer->InstanceProcName ? Layer->InstanceProcName : "vkGetInstanceProcAddr");
    }
    if (!Active->GetDeviceProcAddr)
    {
        Active->GetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)
            GetProcAddress(Active->Module, Layer->DeviceProcName ? Layer->DeviceProcName : "vkGetDeviceProcAddr");
    }
    if (Active->GetInstanceProcAddr)
        return TRUE;
    FreeLibrary(Active->Module);
    return FALSE;
}

/* A layer that was asked for by name must load, any other one may be missing. */
static VkResult vk_activate_layer(struct vk_instance *Instance, struct vk_layer *Layer, BOOL Needed)
{
    ULONG i;

    for (i = 0; i < Instance->ActiveCount; i++)
    {
        if (Instance->Active[i].Layer == Layer)
            return VK_SUCCESS;
    }
    if (Instance->ActiveCount == VK_MAX_LAYERS || !vk_open_layer(&Instance->Active[Instance->ActiveCount], Layer))
        return Needed ? VK_ERROR_LAYER_NOT_PRESENT : VK_SUCCESS;
    Instance->ActiveCount++;
    return VK_SUCCESS;
}

VkResult vk_activate_layers(struct vk_instance *Instance, const VkInstanceCreateInfo *Info)
{
    WCHAR *Names, *Name, *Next, *Enable;
    char Text[VK_MAX_EXTENSION_NAME_SIZE];
    struct vk_layer *Layer;
    VkResult Result;
    ULONG i;

    Instance->Layers = vk_read_layers();
    for (i = 0; i < Info->enabledLayerCount; i++)
    {
        if (!vk_find_layer(Instance->Layers, Info->ppEnabledLayerNames[i]))
            return VK_ERROR_LAYER_NOT_PRESENT;
    }

    Enable = vk_environment(L"VK_LOADER_LAYERS_ENABLE");
    for (Layer = Instance->Layers; Layer; Layer = Layer->Next)
    {
        if (vk_layer_is_on(Layer))
            vk_activate_layer(Instance, Layer, FALSE);
    }
    Names = vk_environment(L"VK_INSTANCE_LAYERS");
    for (Name = Names; Name && *Name; Name = Next)
    {
        Next = wcschr(Name, L';');
        if (Next)
            *Next++ = 0;
        else
            Next = Name + wcslen(Name);
        if (WideCharToMultiByte(CP_UTF8, 0, Name, -1, Text, sizeof(Text), NULL, NULL) &&
            (Layer = vk_find_layer(Instance->Layers, Text)) != NULL)
        {
            vk_activate_layer(Instance, Layer, FALSE);
        }
    }
    vk_free(Names);
    for (Layer = Instance->Layers; Layer; Layer = Layer->Next)
    {
        if (vk_filter_matches(Enable, Layer->Properties.layerName, Layer->Implicit))
            vk_activate_layer(Instance, Layer, FALSE);
    }
    vk_free(Enable);

    for (i = 0; i < Info->enabledLayerCount; i++)
    {
        Result = vk_activate_layer(Instance, vk_find_layer(Instance->Layers, Info->ppEnabledLayerNames[i]), TRUE);
        if (Result != VK_SUCCESS)
            return Result;
    }
    return VK_SUCCESS;
}

void vk_release_layers(struct vk_instance *Instance)
{
    while (Instance->ActiveCount)
        FreeLibrary(Instance->Active[--Instance->ActiveCount].Module);
    vk_free_layers(Instance->Layers);
    Instance->Layers = NULL;
}
