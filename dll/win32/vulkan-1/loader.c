/*
 * PROJECT:     LiberNT Vulkan loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver discovery, global entry points and dispatch setup
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "vulkan_private.h"
#include <stdlib.h>
#include <string.h>
#include <strsafe.h>
#include <d3dkmthk.h>

#define VK_LOADER_ICD_INTERFACE_VERSION 5
#define VK_LOADER_MIN_ICD_INTERFACE_VERSION 3
#define VK_MANIFEST_MAX_SIZE 0x10000

static CRITICAL_SECTION VkLoaderLock;
static BOOL VkIcdSearched;
static struct vk_icd VkIcd;
static struct vk_icd *VkActiveIcd;
static SRWLOCK VkInstanceLock = SRWLOCK_INIT;
static struct vk_instance_entry *VkInstances;

static void vk_set_dispatch(void *Handle, struct vk_table *Table)
{
    ((VK_LOADER_DATA *)Handle)->loaderData = Table;
}

static struct vk_table *vk_alloc_table(ULONG Count)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                     FIELD_OFFSET(struct vk_table, Functions[Count]));
}

struct vk_table *vk_instance_table(VkInstance Instance)
{
    struct vk_instance_entry *Entry;

    AcquireSRWLockShared(&VkInstanceLock);
    for (Entry = VkInstances; Entry && Entry->Instance != Instance; Entry = Entry->Next) ;
    ReleaseSRWLockShared(&VkInstanceLock);
    return Entry ? &Entry->Table : NULL;
}

static BOOL vk_has_physical_device(const struct vk_instance_entry *Entry, VkPhysicalDevice PhysicalDevice)
{
    ULONG i;

    for (i = 0; i < Entry->PhysicalDeviceCount; i++)
    {
        if (Entry->PhysicalDevices[i] == PhysicalDevice)
            return TRUE;
    }
    return FALSE;
}

struct vk_table *vk_physical_device_table(VkPhysicalDevice PhysicalDevice)
{
    struct vk_instance_entry *Entry;

    AcquireSRWLockShared(&VkInstanceLock);
    for (Entry = VkInstances; Entry && !vk_has_physical_device(Entry, PhysicalDevice); Entry = Entry->Next) ;
    ReleaseSRWLockShared(&VkInstanceLock);
    return Entry ? &Entry->Table : NULL;
}

static BOOL vk_add_physical_devices(struct vk_table *Table, const VkPhysicalDevice *PhysicalDevices, ULONG Count)
{
    struct vk_instance_entry *Entry = CONTAINING_RECORD(Table, struct vk_instance_entry, Table);
    VkPhysicalDevice *Grown;
    SIZE_T Size;
    ULONG i;

    AcquireSRWLockExclusive(&VkInstanceLock);
    for (i = 0; i < Count; i++)
    {
        if (vk_has_physical_device(Entry, PhysicalDevices[i]))
            continue;
        Size = (Entry->PhysicalDeviceCount + 1) * sizeof(*Grown);
        Grown = Entry->PhysicalDevices ? HeapReAlloc(GetProcessHeap(), 0, Entry->PhysicalDevices, Size)
                                       : HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Grown)
            break;
        Entry->PhysicalDevices = Grown;
        Grown[Entry->PhysicalDeviceCount++] = PhysicalDevices[i];
    }
    ReleaseSRWLockExclusive(&VkInstanceLock);
    return i == Count;
}

static int vk_export_compare(const void *Name, const void *Export)
{
    return strcmp(Name, ((const struct vk_export *)Export)->Name);
}

static PFN_vkVoidFunction vk_find_export(const char *Name)
{
    const struct vk_export *Export;

    Export = bsearch(Name, vk_exports, vk_export_count, sizeof(*vk_exports), vk_export_compare);
    return Export ? Export->Function : NULL;
}

static BOOL vk_manifest_library(const WCHAR *ManifestPath, WCHAR *Library, DWORD LibraryChars)
{
    HANDLE File;
    char *Text, *Key, *Value, *Start = NULL, *Out;
    DWORD Size, Read;
    WCHAR Path[MAX_PATH];
    const WCHAR *Slash, *Other;
    BOOL Result = FALSE;

    File = CreateFileW(ManifestPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    Size = GetFileSize(File, NULL);
    Text = (Size != INVALID_FILE_SIZE && Size < VK_MANIFEST_MAX_SIZE) ?
           HeapAlloc(GetProcessHeap(), 0, Size + 1) : NULL;
    if (!Text || !ReadFile(File, Text, Size, &Read, NULL))
    {
        if (Text)
            HeapFree(GetProcessHeap(), 0, Text);
        CloseHandle(File);
        return FALSE;
    }
    CloseHandle(File);
    Text[Read] = 0;

    Key = strstr(Text, "\"library_path\"");
    Value = Key ? strchr(Key + sizeof("\"library_path\"") - 1, ':') : NULL;
    Value = Value ? strchr(Value, '"') : NULL;
    if (Value)
    {
        Start = Out = Value + 1;
        for (Value = Start; *Value && *Value != '"'; Value++)
        {
            if (*Value == '\\' && Value[1])
                Value++;
            *Out++ = *Value;
        }
        if (*Value == '"')
            *Out = 0;
        else
            Start = NULL;
    }

    if (Start && MultiByteToWideChar(CP_UTF8, 0, Start, -1, Path, ARRAYSIZE(Path)))
    {
        if (!wcspbrk(Path, L"\\/") || Path[0] == L'\\' || Path[0] == L'/' || (Path[0] && Path[1] == L':'))
        {
            Result = SUCCEEDED(StringCchCopyW(Library, LibraryChars, Path));
        }
        else
        {
            Slash = wcsrchr(ManifestPath, L'\\');
            Other = wcsrchr(ManifestPath, L'/');
            if (!Slash || (Other && Other > Slash))
                Slash = Other;
            if (Slash && (DWORD)(Slash - ManifestPath + 1) < LibraryChars)
            {
                memcpy(Library, ManifestPath, (Slash - ManifestPath + 1) * sizeof(WCHAR));
                Library[Slash - ManifestPath + 1] = 0;
                Result = SUCCEEDED(StringCchCatW(Library, LibraryChars, Path));
            }
        }
    }

    HeapFree(GetProcessHeap(), 0, Text);
    return Result;
}

static BOOL vk_load_icd(const WCHAR *ManifestPath)
{
    WCHAR Library[MAX_PATH], Manifest[MAX_PATH];
    PFN_vkNegotiateLoaderICDInterfaceVersion Negotiate;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
    uint32_t Version = VK_LOADER_ICD_INTERFACE_VERSION;
    HMODULE Module;
    DWORD Chars;

    Chars = ExpandEnvironmentStringsW(ManifestPath, Manifest, ARRAYSIZE(Manifest));
    if (!Chars || Chars > ARRAYSIZE(Manifest))
        return FALSE;
    if (!vk_manifest_library(Manifest, Library, ARRAYSIZE(Library)))
        return FALSE;

    Module = LoadLibraryExW(Library, NULL, 0);
    if (!Module)
        return FALSE;

    Negotiate = (PFN_vkNegotiateLoaderICDInterfaceVersion)GetProcAddress(Module, "vk_icdNegotiateLoaderICDInterfaceVersion");
    GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)GetProcAddress(Module, "vk_icdGetInstanceProcAddr");
    if (!Negotiate || !GetInstanceProcAddr ||
        Negotiate(&Version) != VK_SUCCESS || Version < VK_LOADER_MIN_ICD_INTERFACE_VERSION)
    {
        FreeLibrary(Module);
        return FALSE;
    }

    VkIcd.Module = Module;
    VkIcd.GetInstanceProcAddr = GetInstanceProcAddr;
    VkActiveIcd = &VkIcd;
    return TRUE;
}

static void vk_load_icd_list(WCHAR *List)
{
    WCHAR *Path = List, *Next;

    while (Path && *Path && !VkActiveIcd)
    {
        Next = wcschr(Path, L';');
        if (Next)
            *Next++ = 0;
        if (*Path)
            vk_load_icd(Path);
        Path = Next;
    }
}

static WCHAR *vk_query_adapter_value(D3DKMT_HANDLE Adapter, const WCHAR *ValueName, ULONG ValueType)
{
    D3DKMT_QUERYADAPTERINFO Query;
    D3DDDI_QUERYREGISTRY_INFO *Info;
    UINT Size = sizeof(*Info);
    WCHAR *Value = NULL;
    ULONG Chars;

    for (;;)
    {
        Info = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
        if (!Info)
            return NULL;
        Info->QueryType = D3DDDI_QUERYREGISTRY_ADAPTERKEY;
        Info->QueryFlags.TranslatePath = 1;
        Info->ValueType = ValueType;
        if (FAILED(StringCchCopyW(Info->ValueName, ARRAYSIZE(Info->ValueName), ValueName)))
            break;

        ZeroMemory(&Query, sizeof(Query));
        Query.hAdapter = Adapter;
        Query.Type = KMTQAITYPE_QUERYREGISTRY;
        Query.pPrivateDriverData = Info;
        Query.PrivateDriverDataSize = Size;
        if (D3DKMTQueryAdapterInfo(&Query) < 0)
            break;

        if (Info->Status == D3DDDI_QUERYREGISTRY_STATUS_BUFFER_OVERFLOW &&
            Size == sizeof(*Info) && Info->OutputValueSize < VK_MANIFEST_MAX_SIZE)
        {
            Size = FIELD_OFFSET(D3DDDI_QUERYREGISTRY_INFO, OutputString) + Info->OutputValueSize;
            if (Size < sizeof(*Info))
                Size = sizeof(*Info);
            HeapFree(GetProcessHeap(), 0, Info);
            continue;
        }

        if (Info->Status == D3DDDI_QUERYREGISTRY_STATUS_SUCCESS)
        {
            Chars = Info->OutputValueSize / sizeof(WCHAR);
            Value = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Chars + 2) * sizeof(WCHAR));
            if (Value)
                memcpy(Value, Info->OutputString, Chars * sizeof(WCHAR));
        }
        break;
    }

    HeapFree(GetProcessHeap(), 0, Info);
    return Value;
}

static BOOL vk_umd_is_bridge_or_software(const WCHAR *Path)
{
    const WCHAR *Base = Path;
    const WCHAR *P;

    if (!Path || !Path[0])
        return TRUE;

    for (P = Path; *P; P++)
    {
        if (*P == L'\\' || *P == L'/')
            Base = P + 1;
    }

    return _wcsicmp(Base, L"d3d12vk.dll") == 0 ||
           _wcsicmp(Base, L"softgpud3d12.dll") == 0 ||
           _wcsicmp(Base, L"d3d10warp.dll") == 0;
}

static BOOL vk_adapter_has_native_dx12_umd(D3DKMT_HANDLE Adapter)
{
    D3DKMT_UMDFILENAMEINFO Name;
    D3DKMT_QUERYADAPTERINFO Query;

    ZeroMemory(&Name, sizeof(Name));
    ZeroMemory(&Query, sizeof(Query));
    Name.Version = KMTUMDVERSION_DX12;
    Query.hAdapter = Adapter;
    Query.Type = KMTQAITYPE_UMDRIVERNAME;
    Query.pPrivateDriverData = &Name;
    Query.PrivateDriverDataSize = sizeof(Name);
    if (D3DKMTQueryAdapterInfo(&Query) < 0)
        return FALSE;

    Name.UmdFileName[ARRAYSIZE(Name.UmdFileName) - 1] = UNICODE_NULL;
    return !vk_umd_is_bridge_or_software(Name.UmdFileName);
}

static void vk_load_adapter_manifest(D3DKMT_HANDLE Adapter, const WCHAR *ValueName)
{
    WCHAR *Value, *Path;

    Value = vk_query_adapter_value(Adapter, ValueName, REG_MULTI_SZ);
    if (!Value)
        Value = vk_query_adapter_value(Adapter, ValueName, REG_SZ);
    for (Path = Value; Path && *Path && !VkActiveIcd; Path += wcslen(Path) + 1)
        vk_load_icd(Path);
    HeapFree(GetProcessHeap(), 0, Value);
}

static BOOL vk_is_wow64_process(void)
{
    BOOL Wow64;

    return IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64;
}

static void vk_load_adapter_icds(void)
{
    D3DKMT_ENUMADAPTERS2 Enumeration;
    D3DKMT_ADAPTERINFO *Adapters;
    D3DKMT_ADAPTERTYPE *Types;
    D3DKMT_CLOSEADAPTER Close;
    const WCHAR *ValueName = L"VulkanDriverName";
    BOOL HasNativeDx12Hw = FALSE;
    ULONG i;

    if (sizeof(void *) == sizeof(ULONG) && vk_is_wow64_process())
        ValueName = L"VulkanDriverNameWow";

    ZeroMemory(&Enumeration, sizeof(Enumeration));
    if (D3DKMTEnumAdapters2(&Enumeration) < 0 || !Enumeration.NumAdapters)
        return;
    Adapters = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Enumeration.NumAdapters * sizeof(*Adapters));
    Types = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Enumeration.NumAdapters * sizeof(*Types));
    if (!Adapters || !Types)
    {
        HeapFree(GetProcessHeap(), 0, Adapters);
        HeapFree(GetProcessHeap(), 0, Types);
        return;
    }
    Enumeration.pAdapters = Adapters;
    if (D3DKMTEnumAdapters2(&Enumeration) < 0)
    {
        HeapFree(GetProcessHeap(), 0, Adapters);
        HeapFree(GetProcessHeap(), 0, Types);
        return;
    }

    for (i = 0; i < Enumeration.NumAdapters; i++)
    {
        D3DKMT_QUERYADAPTERINFO Query;
        ZeroMemory(&Query, sizeof(Query));
        Query.hAdapter = Adapters[i].hAdapter;
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &Types[i];
        Query.PrivateDriverDataSize = sizeof(Types[i]);
        (void)D3DKMTQueryAdapterInfo(&Query);
    }

    for (i = 0; i < Enumeration.NumAdapters && !VkActiveIcd; i++)
    {
        if (!Types[i].SoftwareDevice && Types[i].RenderSupported)
            vk_load_adapter_manifest(Adapters[i].hAdapter, ValueName);
    }

    if (!VkActiveIcd)
    {
        for (i = 0; i < Enumeration.NumAdapters; i++)
        {
            if (!Types[i].SoftwareDevice && Types[i].RenderSupported &&
                vk_adapter_has_native_dx12_umd(Adapters[i].hAdapter))
            {
                HasNativeDx12Hw = TRUE;
                break;
            }
        }
        if (HasNativeDx12Hw)
        {
            WCHAR DozenPath[MAX_PATH];
            UINT Len = GetSystemDirectoryW(DozenPath, ARRAYSIZE(DozenPath));
            if (Len && Len + 14 < ARRAYSIZE(DozenPath))
            {
                if (DozenPath[Len - 1] != L'\\')
                    DozenPath[Len++] = L'\\';
                wcscpy(DozenPath + Len, L"dzn_icd.json");
                vk_load_icd(DozenPath);
            }
        }
    }

    for (i = 0; i < Enumeration.NumAdapters && !VkActiveIcd; i++)
    {
        if (Types[i].SoftwareDevice)
            vk_load_adapter_manifest(Adapters[i].hAdapter, ValueName);
    }

    for (i = 0; i < Enumeration.NumAdapters; i++)
    {
        Close.hAdapter = Adapters[i].hAdapter;
        D3DKMTCloseAdapter(&Close);
    }

    HeapFree(GetProcessHeap(), 0, Adapters);
    HeapFree(GetProcessHeap(), 0, Types);
}

static struct vk_icd *vk_get_icd(void)
{
    static const WCHAR *const EnvironmentNames[] = { L"VK_DRIVER_FILES", L"VK_ICD_FILENAMES" };
    WCHAR Buffer[1024];
    DWORD Length, Index, Type, Data, DataSize, NameChars;
    LONG Status;
    HKEY Key;
    ULONG i;
    BOOL Override = FALSE;

    EnterCriticalSection(&VkLoaderLock);
    if (!VkIcdSearched)
    {
        VkIcdSearched = TRUE;

        for (i = 0; i < ARRAYSIZE(EnvironmentNames) && !Override; i++)
        {
            Length = GetEnvironmentVariableW(EnvironmentNames[i], Buffer, ARRAYSIZE(Buffer));
            if (Length && Length < ARRAYSIZE(Buffer))
            {
                Override = TRUE;
                vk_load_icd_list(Buffer);
            }
        }

        if (!Override)
            vk_load_adapter_icds();

        if (!Override && !VkActiveIcd &&
            RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\Vulkan\\Drivers", 0, KEY_READ, &Key) == ERROR_SUCCESS)
        {
            for (Index = 0; !VkActiveIcd; Index++)
            {
                NameChars = ARRAYSIZE(Buffer);
                DataSize = sizeof(Data);
                Status = RegEnumValueW(Key, Index, Buffer, &NameChars, NULL, &Type, (BYTE *)&Data, &DataSize);
                if (Status == ERROR_MORE_DATA)
                    continue;
                if (Status != ERROR_SUCCESS)
                    break;
                if (Type == REG_DWORD && DataSize == sizeof(Data) && Data == 0)
                    vk_load_icd(Buffer);
            }
            RegCloseKey(Key);
        }
    }
    LeaveCriticalSection(&VkLoaderLock);

    return VkActiveIcd;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateInstanceVersion(uint32_t *pApiVersion)
{
    *pApiVersion = VK_API_VERSION_1_3;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateInstanceLayerProperties(uint32_t *pPropertyCount, VkLayerProperties *pProperties)
{
    *pPropertyCount = 0;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateInstanceExtensionProperties(const char *pLayerName, uint32_t *pPropertyCount,
                                                                      VkExtensionProperties *pProperties)
{
    struct vk_icd *Icd;
    PFN_vkEnumerateInstanceExtensionProperties Enumerate = NULL;

    if (pLayerName)
        return VK_ERROR_LAYER_NOT_PRESENT;

    Icd = vk_get_icd();
    if (Icd)
        Enumerate = (PFN_vkEnumerateInstanceExtensionProperties)Icd->GetInstanceProcAddr(NULL, "vkEnumerateInstanceExtensionProperties");
    if (!Enumerate)
    {
        *pPropertyCount = 0;
        return VK_SUCCESS;
    }
    return Enumerate(NULL, pPropertyCount, pProperties);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateInstance(const VkInstanceCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator,
                                                VkInstance *pInstance)
{
    struct vk_icd *Icd;
    struct vk_instance_entry *Entry;
    PFN_vkCreateInstance Create;
    PFN_vkDestroyInstance Destroy;
    VkResult Result;
    ULONG i;

    if (pCreateInfo->enabledLayerCount)
        return VK_ERROR_LAYER_NOT_PRESENT;

    Icd = vk_get_icd();
    Create = Icd ? (PFN_vkCreateInstance)Icd->GetInstanceProcAddr(NULL, "vkCreateInstance") : NULL;
    if (!Create)
        return VK_ERROR_INCOMPATIBLE_DRIVER;

    Result = Create(pCreateInfo, pAllocator, pInstance);
    if (Result != VK_SUCCESS)
        return Result;

    Entry = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, FIELD_OFFSET(struct vk_instance_entry, Table.Functions[VKI_COUNT]));
    if (!Entry)
    {
        Destroy = (PFN_vkDestroyInstance)Icd->GetInstanceProcAddr(*pInstance, "vkDestroyInstance");
        if (Destroy)
            Destroy(*pInstance, pAllocator);
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }

    Entry->Instance = *pInstance;
    Entry->Table.Icd = Icd;
    for (i = 0; i < VKI_COUNT; i++)
        Entry->Table.Functions[i] = Icd->GetInstanceProcAddr(*pInstance, vk_instance_function_names[i]);

    AcquireSRWLockExclusive(&VkInstanceLock);
    Entry->Next = VkInstances;
    VkInstances = Entry;
    ReleaseSRWLockExclusive(&VkInstanceLock);
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyInstance(VkInstance instance, const VkAllocationCallbacks *pAllocator)
{
    struct vk_instance_entry **Link, *Entry;

    if (!instance)
        return;

    AcquireSRWLockExclusive(&VkInstanceLock);
    for (Link = &VkInstances; *Link && (*Link)->Instance != instance; Link = &(*Link)->Next) ;
    Entry = *Link;
    if (Entry)
        *Link = Entry->Next;
    ReleaseSRWLockExclusive(&VkInstanceLock);
    if (!Entry)
        return;

    ((PFN_vkDestroyInstance)Entry->Table.Functions[VKI_vkDestroyInstance])(instance, pAllocator);
    HeapFree(GetProcessHeap(), 0, Entry->PhysicalDevices);
    HeapFree(GetProcessHeap(), 0, Entry);
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumeratePhysicalDevices(VkInstance instance, uint32_t *pPhysicalDeviceCount,
                                                          VkPhysicalDevice *pPhysicalDevices)
{
    struct vk_table *Table = vk_instance_table(instance);
    VkResult Result;

    Result = ((PFN_vkEnumeratePhysicalDevices)Table->Functions[VKI_vkEnumeratePhysicalDevices])(instance, pPhysicalDeviceCount, pPhysicalDevices);
    if ((Result == VK_SUCCESS || Result == VK_INCOMPLETE) && pPhysicalDevices &&
        !vk_add_physical_devices(Table, pPhysicalDevices, *pPhysicalDeviceCount))
    {
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    return Result;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumeratePhysicalDeviceGroups(VkInstance instance, uint32_t *pPhysicalDeviceGroupCount,
                                                               VkPhysicalDeviceGroupProperties *pPhysicalDeviceGroupProperties)
{
    struct vk_table *Table = vk_instance_table(instance);
    PFN_vkEnumeratePhysicalDeviceGroups Enumerate;
    VkResult Result;
    uint32_t i;

    Enumerate = (PFN_vkEnumeratePhysicalDeviceGroups)Table->Functions[VKI_vkEnumeratePhysicalDeviceGroups];
    if (!Enumerate)
        return VK_ERROR_INITIALIZATION_FAILED;

    Result = Enumerate(instance, pPhysicalDeviceGroupCount, pPhysicalDeviceGroupProperties);
    if ((Result == VK_SUCCESS || Result == VK_INCOMPLETE) && pPhysicalDeviceGroupProperties)
    {
        for (i = 0; i < *pPhysicalDeviceGroupCount; i++)
        {
            if (!vk_add_physical_devices(Table, pPhysicalDeviceGroupProperties[i].physicalDevices,
                                         pPhysicalDeviceGroupProperties[i].physicalDeviceCount))
            {
                return VK_ERROR_OUT_OF_HOST_MEMORY;
            }
        }
    }
    return Result;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateDeviceLayerProperties(VkPhysicalDevice physicalDevice, uint32_t *pPropertyCount,
                                                                VkLayerProperties *pProperties)
{
    *pPropertyCount = 0;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateDeviceExtensionProperties(VkPhysicalDevice physicalDevice, const char *pLayerName,
                                                                    uint32_t *pPropertyCount, VkExtensionProperties *pProperties)
{
    struct vk_table *Table = vk_physical_device_table(physicalDevice);

    if (pLayerName)
        return VK_ERROR_LAYER_NOT_PRESENT;
    return ((PFN_vkEnumerateDeviceExtensionProperties)Table->Functions[VKI_vkEnumerateDeviceExtensionProperties])(physicalDevice, NULL, pPropertyCount, pProperties);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateDevice(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo *pCreateInfo,
                                              const VkAllocationCallbacks *pAllocator, VkDevice *pDevice)
{
    struct vk_table *InstanceTable = vk_physical_device_table(physicalDevice);
    struct vk_table *Table;
    PFN_vkGetDeviceProcAddr GetDeviceProcAddr;
    PFN_vkDestroyDevice Destroy;
    VkResult Result;
    ULONG i;

    if (pCreateInfo->enabledLayerCount)
        return VK_ERROR_LAYER_NOT_PRESENT;

    GetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)InstanceTable->Functions[VKI_vkGetDeviceProcAddr];
    if (!GetDeviceProcAddr)
        return VK_ERROR_INITIALIZATION_FAILED;

    Result = ((PFN_vkCreateDevice)InstanceTable->Functions[VKI_vkCreateDevice])(physicalDevice, pCreateInfo, pAllocator, pDevice);
    if (Result != VK_SUCCESS)
        return Result;

    Table = vk_alloc_table(VKD_COUNT);
    if (!Table)
    {
        Destroy = (PFN_vkDestroyDevice)GetDeviceProcAddr(*pDevice, "vkDestroyDevice");
        if (Destroy)
            Destroy(*pDevice, pAllocator);
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }

    Table->Icd = InstanceTable->Icd;
    Table->GetDeviceProcAddr = GetDeviceProcAddr;
    for (i = 0; i < VKD_COUNT; i++)
        Table->Functions[i] = GetDeviceProcAddr(*pDevice, vk_device_function_names[i]);
    vk_set_dispatch(*pDevice, Table);
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyDevice(VkDevice device, const VkAllocationCallbacks *pAllocator)
{
    struct vk_table *Table;

    if (!device)
        return;
    Table = vk_device_table(device);
    ((PFN_vkDestroyDevice)Table->Functions[VKD_vkDestroyDevice])(device, pAllocator);
    HeapFree(GetProcessHeap(), 0, Table);
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceQueue(VkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, VkQueue *pQueue)
{
    struct vk_table *Table = vk_device_table(device);

    ((PFN_vkGetDeviceQueue)Table->Functions[VKD_vkGetDeviceQueue])(device, queueFamilyIndex, queueIndex, pQueue);
    if (*pQueue)
        vk_set_dispatch(*pQueue, Table);
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceQueue2(VkDevice device, const VkDeviceQueueInfo2 *pQueueInfo, VkQueue *pQueue)
{
    struct vk_table *Table = vk_device_table(device);

    ((PFN_vkGetDeviceQueue2)Table->Functions[VKD_vkGetDeviceQueue2])(device, pQueueInfo, pQueue);
    if (*pQueue)
        vk_set_dispatch(*pQueue, Table);
}

VKAPI_ATTR VkResult VKAPI_CALL vkAllocateCommandBuffers(VkDevice device, const VkCommandBufferAllocateInfo *pAllocateInfo,
                                                        VkCommandBuffer *pCommandBuffers)
{
    struct vk_table *Table = vk_device_table(device);
    VkResult Result;
    uint32_t i;

    Result = ((PFN_vkAllocateCommandBuffers)Table->Functions[VKD_vkAllocateCommandBuffers])(device, pAllocateInfo, pCommandBuffers);
    if (Result == VK_SUCCESS)
    {
        for (i = 0; i < pAllocateInfo->commandBufferCount; i++)
            vk_set_dispatch(pCommandBuffers[i], Table);
    }
    return Result;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice device, const char *pName)
{
    if (!device || !pName)
        return NULL;

    if (!strcmp(pName, "vkGetDeviceProcAddr") || !strcmp(pName, "vkDestroyDevice") ||
        !strcmp(pName, "vkGetDeviceQueue") || !strcmp(pName, "vkGetDeviceQueue2") ||
        !strcmp(pName, "vkAllocateCommandBuffers"))
    {
        return vk_find_export(pName);
    }

    return vk_device_table(device)->GetDeviceProcAddr(device, pName);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char *pName)
{
    PFN_vkVoidFunction Function;

    if (!pName)
        return NULL;

    if (!strcmp(pName, "vkGetInstanceProcAddr") || !strcmp(pName, "vkCreateInstance") ||
        !strcmp(pName, "vkEnumerateInstanceExtensionProperties") ||
        !strcmp(pName, "vkEnumerateInstanceLayerProperties") || !strcmp(pName, "vkEnumerateInstanceVersion"))
    {
        return vk_find_export(pName);
    }

    if (!instance)
        return NULL;

    Function = vk_find_export(pName);
    if (Function)
        return Function;

    return vk_instance_table(instance)->Icd->GetInstanceProcAddr(instance, pName);
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
    if (fdwReason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hinstDLL);
        InitializeCriticalSection(&VkLoaderLock);
    }
    else if (fdwReason == DLL_PROCESS_DETACH && !lpvReserved)
    {
        DeleteCriticalSection(&VkLoaderLock);
    }
    return TRUE;
}
