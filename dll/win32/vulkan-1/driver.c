/*
 * PROJECT:     LiberNT Vulkan loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Vulkan drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "vulkan_private.h"
#include <string.h>
#include <strsafe.h>

#define VK_LOADER_DRIVER_INTERFACE 7
#define VK_OLDEST_DRIVER_INTERFACE 3

static CRITICAL_SECTION VkDriverLock;
static CRITICAL_SECTION_DEBUG VkDriverLockDebug =
{
    0, 0, &VkDriverLock, { &VkDriverLockDebug.ProcessLocksList, &VkDriverLockDebug.ProcessLocksList }, 0, 0, { 0 }
};
static CRITICAL_SECTION VkDriverLock = { &VkDriverLockDebug, -1, 0, 0, 0, 0 };
static struct vk_driver *VkDrivers;

struct vk_driver_search
{
    struct vk_driver **Link;
    WCHAR *Seen[64];
    ULONG SeenCount;
    WCHAR *Select, *Disable;
};

ULONG vk_known_extension(const char *Name)
{
    ULONG i;

    for (i = 0; i < VKE_COUNT && strcmp(vk_instance_extensions[i], Name); i++) ;
    return i;
}

/* A driver may answer differently from one call to the next. */
BOOL vk_read_driver_extensions(const struct vk_driver *Driver, struct vk_names *Names)
{
    uint32_t Count = 0;
    VkResult Result;

    Names->Properties = NULL;
    Names->Count = 0;
    if (Driver->EnumerateExtensions(NULL, &Count, NULL) != VK_SUCCESS || !Count)
        return TRUE;
    Names->Properties = vk_alloc(Count * sizeof(*Names->Properties));
    if (!Names->Properties)
        return FALSE;
    Result = Driver->EnumerateExtensions(NULL, &Count, Names->Properties);
    if (Result == VK_SUCCESS || Result == VK_INCOMPLETE)
    {
        Names->Count = Count;
    }
    else
    {
        vk_free(Names->Properties);
        Names->Properties = NULL;
    }
    return TRUE;
}

static struct vk_driver *vk_open_driver(HMODULE Module, PFN_vkGetInstanceProcAddr GetInstanceProcAddr)
{
    PFN_vk_icdNegotiateLoaderICDInterfaceVersion Negotiate = NULL;
    uint32_t Version = VK_LOADER_DRIVER_INTERFACE;
    struct vk_driver *Driver;

    if (Module)
    {
        GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)GetProcAddress(Module, "vk_icdGetInstanceProcAddr");
        Negotiate = (PFN_vk_icdNegotiateLoaderICDInterfaceVersion)GetProcAddress(Module, "vk_icdNegotiateLoaderICDInterfaceVersion");
    }
    if (!GetInstanceProcAddr)
        return NULL;
    if (!Negotiate)
        Negotiate = (PFN_vk_icdNegotiateLoaderICDInterfaceVersion)GetInstanceProcAddr(NULL, "vk_icdNegotiateLoaderICDInterfaceVersion");
    if (!Negotiate || Negotiate(&Version) != VK_SUCCESS || Version < VK_OLDEST_DRIVER_INTERFACE)
        return NULL;

    Driver = vk_alloc(sizeof(*Driver));
    if (!Driver)
        return NULL;
    Driver->Module = Module;
    Driver->GetInstanceProcAddr = GetInstanceProcAddr;
    if (Version >= 4)
    {
        if (Module)
            Driver->GetPhysicalDeviceProcAddr = (PFN_GetPhysicalDeviceProcAddr)GetProcAddress(Module, "vk_icdGetPhysicalDeviceProcAddr");
        if (!Driver->GetPhysicalDeviceProcAddr && Version >= 7)
        {
            Driver->GetPhysicalDeviceProcAddr =
                (PFN_GetPhysicalDeviceProcAddr)GetInstanceProcAddr(NULL, "vk_icdGetPhysicalDeviceProcAddr");
        }
    }
    Driver->CreateInstance = (PFN_vkCreateInstance)GetInstanceProcAddr(NULL, "vkCreateInstance");
    Driver->OnlyVersion10 = !GetInstanceProcAddr(NULL, "vkEnumerateInstanceVersion");
    Driver->EnumerateExtensions =
        (PFN_vkEnumerateInstanceExtensionProperties)GetInstanceProcAddr(NULL, "vkEnumerateInstanceExtensionProperties");
    if (!Driver->CreateInstance || !Driver->EnumerateExtensions)
    {
        vk_free(Driver);
        return NULL;
    }
    return Driver;
}

struct vk_driver *vk_open_direct_driver(PFN_vkGetInstanceProcAddr GetInstanceProcAddr)
{
    return GetInstanceProcAddr ? vk_open_driver(NULL, GetInstanceProcAddr) : NULL;
}

static void vk_load_driver(const WCHAR *Path, void *Context)
{
    struct vk_driver_search *Search = Context;
    WCHAR Manifest[MAX_PATH], Library[MAX_PATH];
    const WCHAR *Slash, *Other;
    const struct vk_json *Object, *Portability;
    struct vk_driver *Driver;
    struct vk_json *Json;
    char Name[MAX_PATH];
    uint32_t Version;
    HMODULE Module;
    DWORD Chars;
    ULONG i;

    Chars = ExpandEnvironmentStringsW(Path, Manifest, ARRAYSIZE(Manifest));
    if (!Chars || Chars > ARRAYSIZE(Manifest))
        return;
    for (i = 0; i < Search->SeenCount; i++)
    {
        if (!_wcsicmp(Search->Seen[i], Manifest))
            return;
    }
    if (Search->SeenCount < ARRAYSIZE(Search->Seen) && (Search->Seen[Search->SeenCount] = vk_alloc(sizeof(Manifest))) != NULL)
        memcpy(Search->Seen[Search->SeenCount++], Manifest, sizeof(Manifest));

    Slash = wcsrchr(Manifest, L'\\');
    Other = wcsrchr(Manifest, L'/');
    if (!Slash || (Other && Other > Slash))
        Slash = Other;
    if (!WideCharToMultiByte(CP_UTF8, 0, Slash ? Slash + 1 : Manifest, -1, Name, sizeof(Name), NULL, NULL))
        return;
    if (Search->Select ? !vk_filter_matches(Search->Select, Name, FALSE) : vk_filter_matches(Search->Disable, Name, FALSE))
        return;

    Json = vk_json_read(Manifest);
    Object = vk_json_member(Json, "ICD");
    if (vk_json_string(Json, "file_format_version") && vk_manifest_version(Object, &Version) &&
        vk_manifest_library(Object, Manifest, Library, ARRAYSIZE(Library)) && (Module = LoadLibraryExW(Library, NULL, 0)) != NULL)
    {
        Driver = vk_open_driver(Module, NULL);
        if (Driver)
        {
            Portability = vk_json_member(Object, "is_portability_driver");
            Driver->Portability = Portability && Portability->Type == VK_JSON_BOOLEAN && !strcmp(Portability->Text, "true");
            *Search->Link = Driver;
            Search->Link = &Driver->Next;
        }
        else
        {
            FreeLibrary(Module);
        }
    }
    vk_json_free(Json);
}

static void vk_load_fallbacks(struct vk_driver_search *Search)
{
    WCHAR Path[MAX_PATH];
    UINT Length;

    if (vk_has_native_dx12_adapter())
    {
        Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
        if (Length && Length < ARRAYSIZE(Path) && SUCCEEDED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\dzn_icd.json")))
            vk_load_driver(Path, Search);
    }
    if (!VkDrivers)
        vk_enumerate_adapters(L"VulkanDriverName", TRUE, vk_load_driver, Search);
}

struct vk_driver *vk_get_drivers(void)
{
    struct vk_driver_search Search;
    WCHAR *Files, *Added;

    EnterCriticalSection(&VkDriverLock);
    if (!VkDrivers)
    {
        ZeroMemory(&Search, sizeof(Search));
        Search.Link = &VkDrivers;
        Search.Select = vk_environment(L"VK_LOADER_DRIVERS_SELECT");
        Search.Disable = vk_environment(L"VK_LOADER_DRIVERS_DISABLE");
        Files = vk_environment(L"VK_DRIVER_FILES");
        if (!Files)
            Files = vk_environment(L"VK_ICD_FILENAMES");
        if (Files)
        {
            vk_enumerate_path_list(Files, vk_load_driver, &Search);
        }
        else
        {
            Added = vk_environment(L"VK_ADD_DRIVER_FILES");
            if (Added)
                vk_enumerate_path_list(Added, vk_load_driver, &Search);
            vk_free(Added);
            vk_enumerate_adapters(L"VulkanDriverName", FALSE, vk_load_driver, &Search);
            vk_enumerate_registry(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\Vulkan\\Drivers", vk_load_driver, &Search);
            if (!VkDrivers)
                vk_load_fallbacks(&Search);
        }
        vk_free(Files);
        vk_free(Search.Select);
        vk_free(Search.Disable);
        while (Search.SeenCount)
            vk_free(Search.Seen[--Search.SeenCount]);
    }
    LeaveCriticalSection(&VkDriverLock);
    return VkDrivers;
}
