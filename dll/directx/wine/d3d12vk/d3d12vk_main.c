/*
 * Copyright 2018 Józef Kucia for CodeWeavers
 * Copyright 2026 Earzu Chan <contact@earzuchan.me>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <vkd3d.h>
#include <assert.h>
#include <dll/directx/d3d12vk.h>

static HRESULT
d3d12vk_signal_event(HANDLE event)
{
    return SetEvent(event) ? S_OK : E_FAIL;
}

static const char * const d3d12vk_instance_extensions[] =
{
    VK_KHR_SURFACE_EXTENSION_NAME,
    "VK_KHR_win32_surface",
};

static INIT_ONCE d3d12vk_instance_once = INIT_ONCE_STATIC_INIT;
static struct vkd3d_instance *d3d12vk_instance;

static void
d3d12vk_fill_instance_create_info(struct vkd3d_instance_create_info *instance_create_info,
        struct vkd3d_optional_instance_extensions_info *optional_instance_extensions_info,
        struct vkd3d_application_info *application_info)
{
    memset(application_info, 0, sizeof(*application_info));
    application_info->type = VKD3D_STRUCTURE_TYPE_APPLICATION_INFO;
    application_info->api_version = VKD3D_API_VERSION_1_2;

    memset(optional_instance_extensions_info, 0, sizeof(*optional_instance_extensions_info));
    optional_instance_extensions_info->type = VKD3D_STRUCTURE_TYPE_OPTIONAL_INSTANCE_EXTENSIONS_INFO;
    optional_instance_extensions_info->next = application_info;
    optional_instance_extensions_info->extensions = d3d12vk_instance_extensions;
    optional_instance_extensions_info->extension_count = ARRAYSIZE(d3d12vk_instance_extensions);

    memset(instance_create_info, 0, sizeof(*instance_create_info));
    instance_create_info->type = VKD3D_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instance_create_info->next = optional_instance_extensions_info;
    instance_create_info->pfn_signal_event = d3d12vk_signal_event;
    instance_create_info->wchar_size = sizeof(WCHAR);
}

static BOOL CALLBACK
d3d12vk_create_instance(INIT_ONCE *once, void *parameter, void **context)
{
    struct vkd3d_optional_instance_extensions_info optional_instance_extensions_info;
    struct vkd3d_instance_create_info instance_create_info;
    struct vkd3d_application_info application_info;
    struct vkd3d_instance *instance;
    HMODULE module;

    d3d12vk_fill_instance_create_info(&instance_create_info, &optional_instance_extensions_info, &application_info);
    if (FAILED(vkd3d_create_instance(&instance_create_info, &instance)))
        return FALSE;
    assert(instance);
    /* The instance calls d3d12vk_signal_event, so the bridge keeps it and stays loaded until the process ends */
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            (const WCHAR *)d3d12vk_signal_event, &module))
    {
        vkd3d_instance_decref(instance);
        return FALSE;
    }
    d3d12vk_instance = instance;
    return TRUE;
}

HRESULT WINAPI
D3D12VkCreateDevice(IDXGIAdapter *adapter, D3D_FEATURE_LEVEL minimum_feature_level, BOOL independent,
        D3D12_DRED_ENABLEMENT auto_breadcrumbs, D3D12_DRED_ENABLEMENT page_fault, UINT configuration_flags,
        REFIID iid, void **device)
{
    static const char * const device_extensions[] =
    {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        "VK_EXT_external_memory_host",
    };
    struct vkd3d_optional_instance_extensions_info optional_instance_extensions_info;
    struct vkd3d_optional_device_extensions_info optional_device_extensions_info;
    struct vkd3d_device_configuration_info device_configuration;
    struct vkd3d_instance_create_info instance_create_info;
    struct vkd3d_device_create_info device_create_info;
    struct vkd3d_application_info application_info;
    IDXGIAdapter1 *adapter1;
    DXGI_ADAPTER_DESC1 desc;
    HRESULT hr;

    if (!adapter)
        return E_INVALIDARG;
    if (FAILED(hr = IDXGIAdapter_QueryInterface(adapter, &IID_IDXGIAdapter1, (void **)&adapter1)))
        return hr;
    hr = IDXGIAdapter1_GetDesc1(adapter1, &desc);
    IDXGIAdapter1_Release(adapter1);
    if (FAILED(hr))
        return hr;
    /* The bridge never stacks on a software adapter: those run their own D3D12 driver. */
    if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || (desc.VendorId == 0x1414 && desc.DeviceId == 0x008c)
            || (!desc.AdapterLuid.LowPart && !desc.AdapterLuid.HighPart))
        return DXGI_ERROR_UNSUPPORTED;

    d3d12vk_fill_instance_create_info(&instance_create_info, &optional_instance_extensions_info, &application_info);

    memset(&optional_device_extensions_info, 0, sizeof(optional_device_extensions_info));
    optional_device_extensions_info.type = VKD3D_STRUCTURE_TYPE_OPTIONAL_DEVICE_EXTENSIONS_INFO;
    optional_device_extensions_info.extensions = device_extensions;
    optional_device_extensions_info.extension_count = ARRAYSIZE(device_extensions);

    memset(&device_create_info, 0, sizeof(device_create_info));
    device_create_info.type = VKD3D_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    device_create_info.next = &optional_device_extensions_info;
    device_create_info.minimum_feature_level = minimum_feature_level;
    if (InitOnceExecuteOnce(&d3d12vk_instance_once, d3d12vk_create_instance, NULL, NULL))
        device_create_info.instance = d3d12vk_instance;
    else
        device_create_info.instance_create_info = &instance_create_info;
    device_create_info.parent = (IUnknown *)adapter;
    device_create_info.adapter_luid = desc.AdapterLuid;
    if (independent)
    {
        memset(&device_configuration, 0, sizeof(device_configuration));
        device_configuration.type = VKD3D_STRUCTURE_TYPE_DEVICE_CONFIGURATION_INFO;
        device_configuration.next = device_create_info.next;
        device_configuration.dred_auto_breadcrumbs = auto_breadcrumbs;
        device_configuration.dred_page_fault = page_fault;
        device_configuration.configuration_flags = configuration_flags;
        device_create_info.next = &device_configuration;
    }
    else
    {
        vkd3d_set_dred_enablement(auto_breadcrumbs, page_fault);
        vkd3d_set_device_configuration_flags(configuration_flags);
    }

    /* vkd3d reports a Vulkan loader or instance it cannot create as E_FAIL */
    if ((hr = vkd3d_create_device(&device_create_info, iid, device)) == E_FAIL)
        hr = DXGI_ERROR_UNSUPPORTED;
    assert(FAILED(hr) || !device || *device);
    return hr;
}
