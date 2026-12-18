/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Entry point of the Direct3D 12 on Vulkan bridge loaded by d3d12.dll
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define D3D12VK_DLL_NAME L"d3d12vk.dll"
#define D3D12VK_CREATE_DEVICE_NAME "D3D12VkCreateDevice"

typedef HRESULT (WINAPI *PFN_D3D12VK_CREATE_DEVICE)(IDXGIAdapter *adapter, D3D_FEATURE_LEVEL minimum_feature_level,
        BOOL independent, D3D12_DRED_ENABLEMENT auto_breadcrumbs, D3D12_DRED_ENABLEMENT page_fault,
        UINT configuration_flags, REFIID iid, void **device);

#ifdef __cplusplus
}
#endif
