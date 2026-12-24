/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the loader test shares with its Vulkan drivers and layers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <stdio.h>
#include <string.h>
#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>
#include <vulkan/vk_layer.h>

#define MAX_NAMES 8

typedef void (__cdecl *PFN_PART_LOG)(const char *Format, ...);

typedef struct
{
    PFN_PART_LOG Log;
    char Name[8];
    uint32_t Interface;
    uint32_t ApiVersion;
    uint32_t DeviceCount;
    uint32_t DeviceId;
    VkPhysicalDeviceType DeviceType;
    VkResult CreateResult;
    VkResult EnumerateResult;
    BOOL NoPhysicalDeviceProcAddr;
    BOOL KnowsEverything;
    const char *Missing;
    const char *InstanceExtensions[MAX_NAMES];
    const char *DeviceExtensions[MAX_NAMES];
} PART_CONFIG;

static inline void PartListNames(char *Text, const char *const *Names, uint32_t Count)
{
    uint32_t i;

    strcpy(Text, "[");
    for (i = 0; i < Count; i++)
    {
        if (i)
            strcat(Text, " ");
        strcat(Text, Names[i]);
    }
    strcat(Text, "]");
}

static inline uint32_t PartCountNames(const char *const *Names)
{
    uint32_t Count;

    for (Count = 0; Count < MAX_NAMES && Names[Count]; Count++) ;
    return Count;
}

static inline VkResult PartReturnNames(const char *const *Names, uint32_t *Count, VkExtensionProperties *Properties)
{
    const uint32_t Total = PartCountNames(Names);
    uint32_t i;

    if (!Properties)
    {
        *Count = Total;
        return VK_SUCCESS;
    }
    for (i = 0; i < Total && i < *Count; i++)
    {
        memset(&Properties[i], 0, sizeof(Properties[i]));
        strcpy(Properties[i].extensionName, Names[i]);
        Properties[i].specVersion = 1;
    }
    *Count = i;
    return i < Total ? VK_INCOMPLETE : VK_SUCCESS;
}
