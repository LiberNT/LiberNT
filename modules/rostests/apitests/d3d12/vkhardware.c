/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stand in for vulkan-1.dll and report the software Vulkan device as the hardware of an adapter
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windows.h>
#include <string.h>
#include <wine/vulkan.h>

static LUID HardwareLuid;
static BOOL RefuseInstances;

static FARPROC
RealFunction(const char *Name)
{
    WCHAR Path[MAX_PATH];
    UINT Length = GetSystemDirectoryW(Path, MAX_PATH);
    HMODULE Real;

    if (!Length || Length + sizeof("\\vulkan-1.dll") > MAX_PATH)
        return NULL;
    lstrcatW(Path, L"\\vulkan-1.dll");
    Real = LoadLibraryW(Path);
    return Real ? GetProcAddress(Real, Name) : NULL;
}

static void VKAPI_PTR
HardwareProperties(VkPhysicalDevice Device, VkPhysicalDeviceProperties *Properties)
{
    PFN_vkGetPhysicalDeviceProperties Real = (PFN_vkGetPhysicalDeviceProperties)RealFunction("vkGetPhysicalDeviceProperties");

    Real(Device, Properties);
    Properties->deviceType = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
}

static void VKAPI_PTR
HardwareProperties2(VkPhysicalDevice Device, VkPhysicalDeviceProperties2 *Properties)
{
    PFN_vkGetPhysicalDeviceProperties2 Real = (PFN_vkGetPhysicalDeviceProperties2)RealFunction("vkGetPhysicalDeviceProperties2");
    VkBaseOutStructure *Next;
    VkPhysicalDeviceIDProperties *Id;

    Real(Device, Properties);
    Properties->properties.deviceType = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    for (Next = Properties->pNext; Next; Next = Next->pNext)
    {
        if (Next->sType != VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES)
            continue;
        Id = (VkPhysicalDeviceIDProperties *)Next;
        memcpy(Id->deviceLUID, &HardwareLuid, sizeof(HardwareLuid));
        Id->deviceLUIDValid = VK_TRUE;
    }
}

static VkResult VKAPI_PTR
NoInstance(const VkInstanceCreateInfo *Info, const VkAllocationCallbacks *Allocator, VkInstance *Instance)
{
    return VK_ERROR_INITIALIZATION_FAILED;
}

void CDECL
SetRefuseInstances(BOOL Refuse)
{
    RefuseInstances = Refuse;
}

void CDECL
SetHardwareLuid(const LUID *Luid)
{
    HardwareLuid = *Luid;
}

PFN_vkVoidFunction VKAPI_PTR
vkGetInstanceProcAddr(VkInstance Instance, const char *Name)
{
    PFN_vkGetInstanceProcAddr Real = (PFN_vkGetInstanceProcAddr)RealFunction("vkGetInstanceProcAddr");

    if (!strcmp(Name, "vkGetInstanceProcAddr"))
        return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
    if (RefuseInstances && !strcmp(Name, "vkCreateInstance"))
        return (PFN_vkVoidFunction)NoInstance;
    if (!strcmp(Name, "vkGetPhysicalDeviceProperties"))
        return (PFN_vkVoidFunction)HardwareProperties;
    if (!strcmp(Name, "vkGetPhysicalDeviceProperties2") || !strcmp(Name, "vkGetPhysicalDeviceProperties2KHR"))
        return (PFN_vkVoidFunction)HardwareProperties2;
    return Real ? Real(Instance, Name) : NULL;
}
