/*
 * Copyright 2016-2017 Józef Kucia for CodeWeavers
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

#include "vkd3d_private.h"

static const struct vkd3d_device_configuration_info *vkd3d_find_device_configuration(const void *next)
{
    const struct vkd3d_device_configuration_info *info;

    for (info = next; info; info = info->next)
    {
        if (info->type == VKD3D_STRUCTURE_TYPE_DEVICE_CONFIGURATION_INFO)
            return info;
    }
    return NULL;
}

HRESULT vkd3d_create_device(const struct vkd3d_device_create_info *create_info,
        REFIID iid, void **device)
{
    const struct vkd3d_device_configuration_info *configuration;
    struct d3d12_device *object, *existing;
    struct vkd3d_instance *instance;
    HRESULT hr;

    TRACE("create_info %p, iid %s, device %p.\n", create_info, debugstr_guid(iid), device);

    if (!create_info)
        return E_INVALIDARG;
    if (create_info->type != VKD3D_STRUCTURE_TYPE_DEVICE_CREATE_INFO)
    {
        WARN("Invalid structure type %#x.\n", create_info->type);
        return E_INVALIDARG;
    }
    if (!create_info->instance && !create_info->instance_create_info)
    {
        WARN("Instance or instance create info is required.\n");
        return E_INVALIDARG;
    }
    if (create_info->instance && create_info->instance_create_info)
    {
        WARN("Instance and instance create info are mutually exclusive parameters.\n");
        return E_INVALIDARG;
    }

    if (create_info->minimum_feature_level < D3D_FEATURE_LEVEL_11_0
            || !is_valid_feature_level(create_info->minimum_feature_level))
    {
        WARN("Invalid feature level %#x.\n", create_info->minimum_feature_level);
        return E_INVALIDARG;
    }

    configuration = vkd3d_find_device_configuration(create_info->next);
    if (!configuration
            && (object = d3d12_device_get_singleton(&create_info->adapter_luid, create_info->minimum_feature_level)))
    {
        if (!device)
        {
            ID3D12Device14_Release(&object->ID3D12Device14_iface);
            return S_FALSE;
        }
        return return_interface(&object->ID3D12Device14_iface, &IID_ID3D12Device, iid, device);
    }

    if ((instance = create_info->instance))
    {
        vkd3d_instance_incref(instance);
    }
    else if (FAILED(hr = vkd3d_create_instance(create_info->instance_create_info, &instance)))
    {
        WARN("Failed to create instance, hr %s.\n", debugstr_hresult(hr));
        return E_FAIL;
    }

    hr = d3d12_device_create(instance, create_info, &object);
    vkd3d_instance_decref(instance);
    if (FAILED(hr))
        return hr;

    if (configuration)
    {
        object->dred_auto_breadcrumbs = configuration->dred_auto_breadcrumbs;
        object->dred_page_fault = configuration->dred_page_fault;
        object->configuration_flags = configuration->configuration_flags;
    }
    else if ((existing = d3d12_device_store_singleton(object, create_info->minimum_feature_level)))
    {
        ID3D12Device14_Release(&object->ID3D12Device14_iface);
        object = existing;
    }

    if (!device)
    {
        ID3D12Device14_Release(&object->ID3D12Device14_iface);
        return S_FALSE;
    }

    return return_interface(&object->ID3D12Device14_iface, &IID_ID3D12Device, iid, device);
}

void vkd3d_set_log_callback(PFN_vkd3d_log callback)
{
    vkd3d_shader_set_log_callback(callback);
    vkd3d_dbg_set_log_callback(callback);
}
