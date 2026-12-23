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
static HWND SurfaceWindow;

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
WindowSurface(VkInstance Instance, const VkWin32SurfaceCreateInfoKHR *Info, const VkAllocationCallbacks *Allocator,
              VkSurfaceKHR *Surface)
{
    PFN_vkCreateWin32SurfaceKHR Real = (PFN_vkCreateWin32SurfaceKHR)RealFunction("vkCreateWin32SurfaceKHR");

    SurfaceWindow = Info->hwnd;
    return Real(Instance, Info, Allocator, Surface);
}

/* A Win32 surface has only the extent of its window, also when that is empty */
static VkResult VKAPI_PTR
WindowCapabilities(VkPhysicalDevice Device, VkSurfaceKHR Surface, VkSurfaceCapabilitiesKHR *Capabilities)
{
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR Real =
        (PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)RealFunction("vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    VkResult Result = Real(Device, Surface, Capabilities);
    RECT Client;

    if (Result != VK_SUCCESS)
        return Result;
    if (!GetClientRect(SurfaceWindow, &Client))
        return VK_ERROR_SURFACE_LOST_KHR;
    Capabilities->currentExtent.width = Client.right;
    Capabilities->currentExtent.height = Client.bottom;
    Capabilities->minImageExtent = Capabilities->currentExtent;
    Capabilities->maxImageExtent = Capabilities->currentExtent;
    return VK_SUCCESS;
}

static VkResult VKAPI_PTR
WindowSwapchain(VkDevice Device, const VkSwapchainCreateInfoKHR *Info, const VkAllocationCallbacks *Allocator,
                VkSwapchainKHR *Swapchain)
{
    PFN_vkCreateSwapchainKHR Real = (PFN_vkCreateSwapchainKHR)RealFunction("vkCreateSwapchainKHR");

    if (!Info->imageExtent.width || !Info->imageExtent.height)
        return VK_ERROR_INITIALIZATION_FAILED;
    return Real(Device, Info, Allocator, Swapchain);
}

static PFN_vkVoidFunction VKAPI_PTR
DeviceFunction(VkDevice Device, const char *Name)
{
    PFN_vkGetDeviceProcAddr Real = (PFN_vkGetDeviceProcAddr)RealFunction("vkGetDeviceProcAddr");

    if (!strcmp(Name, "vkGetDeviceProcAddr"))
        return (PFN_vkVoidFunction)DeviceFunction;
    if (!strcmp(Name, "vkCreateSwapchainKHR"))
        return (PFN_vkVoidFunction)WindowSwapchain;
    return Real(Device, Name);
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
    if (!strcmp(Name, "vkGetDeviceProcAddr"))
        return (PFN_vkVoidFunction)DeviceFunction;
    if (!strcmp(Name, "vkCreateSwapchainKHR"))
        return (PFN_vkVoidFunction)WindowSwapchain;
    if (!strcmp(Name, "vkCreateWin32SurfaceKHR"))
        return (PFN_vkVoidFunction)WindowSurface;
    if (!strcmp(Name, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"))
        return (PFN_vkVoidFunction)WindowCapabilities;
    return Real ? Real(Instance, Name) : NULL;
}
