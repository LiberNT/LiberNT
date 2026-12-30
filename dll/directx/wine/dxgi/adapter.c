/*
 * Copyright 2008 Henri Verbeet for CodeWeavers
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
 *
 */

#include "dxgi_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(dxgi);

#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
static void dxgi_video_memory_info_from_wined3d(DXGI_QUERY_VIDEO_MEMORY_INFO *info,
        const struct wined3d_video_memory_info *wined3d_info)
{
    info->Budget = wined3d_info->budget;
    info->CurrentUsage = wined3d_info->current_usage;
    info->CurrentReservation = wined3d_info->current_reservation;
    info->AvailableForReservation = wined3d_info->available_reservation;
}
#endif

static inline struct dxgi_adapter *impl_from_IWineDXGIAdapter(IWineDXGIAdapter *iface)
{
    return CONTAINING_RECORD(iface, struct dxgi_adapter, IWineDXGIAdapter_iface);
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_QueryInterface(IWineDXGIAdapter *iface, REFIID iid, void **out)
{
    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IWineDXGIAdapter)
            || IsEqualGUID(iid, &IID_IDXGIAdapter4)
            || IsEqualGUID(iid, &IID_IDXGIAdapter3)
            || IsEqualGUID(iid, &IID_IDXGIAdapter2)
            || IsEqualGUID(iid, &IID_IDXGIAdapter1)
            || IsEqualGUID(iid, &IID_IDXGIAdapter)
            || IsEqualGUID(iid, &IID_IDXGIObject)
            || IsEqualGUID(iid, &IID_IUnknown))
    {
        IUnknown_AddRef(iface);
        *out = iface;
        return S_OK;
    }

    WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE dxgi_adapter_AddRef(IWineDXGIAdapter *iface)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
    ULONG refcount = InterlockedIncrement(&adapter->refcount);

    TRACE("%p increasing refcount to %lu.\n", iface, refcount);

    return refcount;
}

static ULONG STDMETHODCALLTYPE dxgi_adapter_Release(IWineDXGIAdapter *iface)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
    ULONG refcount = InterlockedDecrement(&adapter->refcount);

    TRACE("%p decreasing refcount to %lu.\n", iface, refcount);

    if (!refcount)
    {
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
        if (adapter->wddm_memory_adapter)
            dxgi_close_wddm_adapter(adapter->wddm_memory_adapter);
        if (adapter->software_module)
            FreeLibrary(adapter->software_module);
        dxgi_status_list_cleanup(&adapter->budget_changed);
        dxgi_status_list_cleanup(&adapter->protection_teardown);
        free(adapter->wddm_outputs);
#endif
        dxgi_private_store_cleanup(&adapter->private_store);
        IWineDXGIFactory_Release(&adapter->factory->IWineDXGIFactory_iface);
        free(adapter);
    }

    return refcount;
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_SetPrivateData(IWineDXGIAdapter *iface,
        REFGUID guid, UINT data_size, const void *data)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);

    TRACE("iface %p, guid %s, data_size %u, data %p.\n", iface, debugstr_guid(guid), data_size, data);

    return dxgi_set_private_data(&adapter->private_store, guid, data_size, data);
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_SetPrivateDataInterface(IWineDXGIAdapter *iface,
        REFGUID guid, const IUnknown *object)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);

    TRACE("iface %p, guid %s, object %p.\n", iface, debugstr_guid(guid), object);

    return dxgi_set_private_data_interface(&adapter->private_store, guid, object);
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_GetPrivateData(IWineDXGIAdapter *iface,
        REFGUID guid, UINT *data_size, void *data)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);

    TRACE("iface %p, guid %s, data_size %p, data %p.\n", iface, debugstr_guid(guid), data_size, data);

    return dxgi_get_private_data(&adapter->private_store, guid, data_size, data);
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_GetParent(IWineDXGIAdapter *iface, REFIID iid, void **parent)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);

    TRACE("iface %p, iid %s, parent %p.\n", iface, debugstr_guid(iid), parent);

    return IWineDXGIFactory_QueryInterface(&adapter->factory->IWineDXGIFactory_iface, iid, parent);
}

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
static BOOL dxgi_adapter_add_output(struct dxgi_adapter *adapter, const WCHAR *device_name)
{
    struct dxgi_adapter_output *outputs;
    unsigned int i;

    for (i = 0; i < adapter->wddm_output_count; ++i)
    {
        if (!lstrcmpiW(adapter->wddm_outputs[i].device_name, device_name))
        {
            adapter->wddm_outputs[i].enumerated = TRUE;
            return TRUE;
        }
    }
    if (!(outputs = realloc(adapter->wddm_outputs, (adapter->wddm_output_count + 1) * sizeof(*outputs))))
        return FALSE;
    adapter->wddm_outputs = outputs;
    lstrcpynW(outputs[i].device_name, device_name, ARRAY_SIZE(outputs[i].device_name));
    outputs[i].enumerated = TRUE;
    ++adapter->wddm_output_count;
    return TRUE;
}

static void dxgi_adapter_move_primary_output_first(struct dxgi_adapter *adapter)
{
    struct dxgi_adapter_output primary;
    unsigned int i;

    for (i = 0; i < adapter->wddm_output_count; ++i)
    {
        if (!dxgi_wddm_display_is_primary(adapter->wddm_outputs[i].device_name))
            continue;
        primary = adapter->wddm_outputs[i];
        memmove(&adapter->wddm_outputs[1], &adapter->wddm_outputs[0], i * sizeof(primary));
        adapter->wddm_outputs[0] = primary;
        break;
    }
}

/* An adapter object keeps the outputs it enumerated when their displays leave the desktop */
static HRESULT dxgi_adapter_get_output_name(struct dxgi_adapter *adapter, UINT output_idx,
        WCHAR device_name[CCHDEVICENAME])
{
    const struct dxgi_adapter_output *output;
    WCHAR name[CCHDEVICENAME];
    HRESULT hr = S_OK;
    unsigned int i;

    AcquireSRWLockExclusive(&adapter->wddm_outputs_lock);
    for (i = 0; i < adapter->wddm_output_count; ++i)
        adapter->wddm_outputs[i].enumerated = FALSE;
    for (i = 0; SUCCEEDED(hr = dxgi_get_wddm_output_device_name(adapter->factory, &adapter->wddm_luid, i, name)); ++i)
    {
        if (!dxgi_adapter_add_output(adapter, name))
        {
            hr = E_OUTOFMEMORY;
            break;
        }
    }
    dxgi_adapter_move_primary_output_first(adapter);
    for (i = 0; hr == DXGI_ERROR_NOT_FOUND && i < adapter->wddm_output_count; ++i)
    {
        output = &adapter->wddm_outputs[i];
        if (!output->enumerated && !dxgi_wddm_display_is_detached(output->device_name))
            continue;
        if (!output_idx--)
        {
            lstrcpynW(device_name, output->device_name, CCHDEVICENAME);
            hr = S_OK;
        }
    }
    ReleaseSRWLockExclusive(&adapter->wddm_outputs_lock);
    return hr;
}
#endif

static HRESULT STDMETHODCALLTYPE dxgi_adapter_EnumOutputs(IWineDXGIAdapter *iface,
        UINT output_idx, IDXGIOutput **output)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
    struct dxgi_output *output_object;
    unsigned int output_count;
    HRESULT hr;

    TRACE("iface %p, output_idx %u, output %p.\n", iface, output_idx, output);

    if (!output)
        return E_INVALIDARG;

#ifdef __LIBERNT__
    if (adapter->factory->software || adapter->wddm_warp_view || adapter->software_module)
    {
        *output = NULL;
        return DXGI_ERROR_NOT_FOUND;
    }
#endif

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    {
        WCHAR device_name[CCHDEVICENAME];

        (void)output_count;
        if (FAILED(hr = dxgi_adapter_get_output_name(adapter, output_idx, device_name)))
        {
            *output = NULL;
            return hr;
        }
        if (FAILED(hr = dxgi_output_create_wddm(adapter, device_name, &output_object)))
        {
            *output = NULL;
            return hr;
        }
        *output = (IDXGIOutput *)&output_object->IDXGIOutput6_iface;
        TRACE("Returning output %p.\n", *output);
        return S_OK;
    }
#else
    output_count = wined3d_adapter_get_output_count(adapter->wined3d_adapter);
    if (output_idx >= output_count)
    {
        *output = NULL;
        return DXGI_ERROR_NOT_FOUND;
    }

    if (FAILED(hr = dxgi_output_create(adapter, output_idx, &output_object)))
    {
        *output = NULL;
        return hr;
    }

    *output = (IDXGIOutput *)&output_object->IDXGIOutput6_iface;

    TRACE("Returning output %p.\n", *output);

    return S_OK;
#endif
}

static HRESULT dxgi_adapter_get_desc(struct dxgi_adapter *adapter, DXGI_ADAPTER_DESC3 *desc)
{
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    memset(desc, 0, sizeof(*desc));
    if (adapter->software_module)
    {
        desc->Flags = 0;
        return S_OK;
    }
    if (adapter->factory->software)
    {
        desc->Flags = DXGI_ADAPTER_FLAG3_SOFTWARE | DXGI_ADAPTER_FLAG3_ACG_COMPATIBLE
                | DXGI_ADAPTER_FLAG3_SUPPORT_MONITORED_FENCES | DXGI_ADAPTER_FLAG3_KEYED_MUTEX_CONFORMANCE;
        desc->GraphicsPreemptionGranularity = DXGI_GRAPHICS_PREEMPTION_INSTRUCTION_BOUNDARY;
        desc->ComputePreemptionGranularity = DXGI_COMPUTE_PREEMPTION_INSTRUCTION_BOUNDARY;
        if (!adapter->factory->null_driver)
        {
            desc->VendorId = 0x1414;
            desc->DeviceId = 0x008c;
            lstrcpynW(desc->Description, L"Microsoft Basic Render Driver", ARRAY_SIZE(desc->Description));
        }
        return S_OK;
    }
    desc->AdapterLuid = adapter->wddm_luid;
    {
        HRESULT hr = dxgi_get_wddm_adapter_desc(desc->AdapterLuid, desc);
        if (SUCCEEDED(hr))
        {
            if (adapter->wddm_warp_view)
            {
                desc->Flags |= DXGI_ADAPTER_FLAG3_SOFTWARE;
            }
            else if (desc->Flags & DXGI_ADAPTER_FLAG3_SOFTWARE)
            {
                WCHAR device_name[CCHDEVICENAME];
                if (dxgi_get_wddm_output_device_name(adapter->factory, &adapter->wddm_luid,
                        0, device_name) == S_OK)
                    desc->Flags &= ~DXGI_ADAPTER_FLAG3_SOFTWARE;
            }
        }
        return hr;
    }
#else
    char description[ARRAY_SIZE(desc->Description)];
    struct wined3d_adapter_identifier adapter_id;
    HRESULT hr;

    adapter_id.driver_size = 0;
    adapter_id.description = description;
    adapter_id.description_size = sizeof(description);

    if (FAILED(hr = wined3d_adapter_get_identifier(adapter->wined3d_adapter, 0, &adapter_id)))
        return hr;

    if (!MultiByteToWideChar(CP_ACP, 0, description, -1, desc->Description, ARRAY_SIZE(description)))
    {
        DWORD err = GetLastError();
        ERR("Failed to translate description %s (%#lx).\n", debugstr_a(description), err);
        hr = E_FAIL;
    }

    desc->VendorId = adapter_id.vendor_id;
    desc->DeviceId = adapter_id.device_id;
    desc->SubSysId = adapter_id.subsystem_id;
    desc->Revision = adapter_id.revision;
    desc->DedicatedVideoMemory = adapter_id.video_memory;
    desc->DedicatedSystemMemory = 0; /* FIXME */
    desc->SharedSystemMemory = adapter_id.shared_system_memory;
    desc->AdapterLuid = adapter_id.adapter_luid;
    desc->Flags = 0;
    desc->GraphicsPreemptionGranularity = 0; /* FIXME */
    desc->ComputePreemptionGranularity = 0; /* FIXME */

    return hr;
#endif
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_GetDesc(IWineDXGIAdapter *iface, DXGI_ADAPTER_DESC *desc)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
    DXGI_ADAPTER_DESC3 desc3;
    HRESULT hr;

    TRACE("iface %p, desc %p.\n", iface, desc);

    if (!desc)
        return E_INVALIDARG;

    if (SUCCEEDED(hr = dxgi_adapter_get_desc(adapter, &desc3)))
        memcpy(desc, &desc3, sizeof(*desc));

    return hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_CheckInterfaceSupport(IWineDXGIAdapter *iface,
        REFGUID guid, LARGE_INTEGER *umd_version)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    struct wined3d_adapter_identifier adapter_id;
    struct wined3d_caps caps;
    HRESULT hr;
#endif

    TRACE("iface %p, guid %s, umd_version %p.\n", iface, debugstr_guid(guid), umd_version);

    /* This method works only for D3D10 interfaces. */
    if (!(IsEqualGUID(guid, &IID_IDXGIDevice)
            || IsEqualGUID(guid, &IID_ID3D10Device)
            || IsEqualGUID(guid, &IID_ID3D10Device1)))
    {
        WARN("Returning DXGI_ERROR_UNSUPPORTED for %s.\n", debugstr_guid(guid));
        return DXGI_ERROR_UNSUPPORTED;
    }

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    if (adapter->software_module)
    {
        if (!GetProcAddress(adapter->software_module, "OpenAdapter10_2")
                && !GetProcAddress(adapter->software_module, "OpenAdapter10"))
            return DXGI_ERROR_UNSUPPORTED;
        if (umd_version)
            umd_version->QuadPart = 0;
        return S_OK;
    }
    if (adapter->factory->null_driver)
    {
        if (umd_version)
            umd_version->QuadPart = 0;
        return S_OK;
    }
    if (!adapter->factory->software && dxgi_wddm_adapter_has_d3d11_umd(adapter->wddm_luid))
    {
        if (umd_version && FAILED(dxgi_get_wddm_umd_version(adapter->wddm_luid, umd_version)))
            umd_version->QuadPart = 0;
        return S_OK;
    }
    return DXGI_ERROR_UNSUPPORTED;
#else
    adapter_id.driver_size = 0;
    adapter_id.description_size = 0;

    dxgi_factory_lock(adapter->factory);
    hr = wined3d_get_device_caps(adapter->wined3d_adapter, WINED3D_DEVICE_TYPE_HAL, &caps);
    if (SUCCEEDED(hr))
        hr = wined3d_adapter_get_identifier(adapter->wined3d_adapter, 0, &adapter_id);
    dxgi_factory_unlock(adapter->factory);

    if (FAILED(hr))
        return hr;
    if (caps.max_feature_level < WINED3D_FEATURE_LEVEL_10)
        return DXGI_ERROR_UNSUPPORTED;

    if (umd_version)
        *umd_version = adapter_id.driver_version;

    return S_OK;
#endif
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_GetDesc1(IWineDXGIAdapter *iface, DXGI_ADAPTER_DESC1 *desc)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
    DXGI_ADAPTER_DESC3 desc3;
    HRESULT hr;

    TRACE("iface %p, desc %p.\n", iface, desc);

    if (!desc)
        return E_INVALIDARG;

    if (SUCCEEDED(hr = dxgi_adapter_get_desc(adapter, &desc3)))
    {
        memcpy(desc, &desc3, sizeof(*desc));
        desc->Flags &= DXGI_ADAPTER_FLAG_REMOTE | DXGI_ADAPTER_FLAG_SOFTWARE;
    }

    return hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_GetDesc2(IWineDXGIAdapter *iface, DXGI_ADAPTER_DESC2 *desc)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
    DXGI_ADAPTER_DESC3 desc3;
    HRESULT hr;

    TRACE("iface %p, desc %p.\n", iface, desc);

    if (!desc)
        return E_INVALIDARG;

    if (SUCCEEDED(hr = dxgi_adapter_get_desc(adapter, &desc3)))
    {
        memcpy(desc, &desc3, sizeof(*desc));
        desc->Flags &= DXGI_ADAPTER_FLAG_REMOTE | DXGI_ADAPTER_FLAG_SOFTWARE;
    }

    return hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_RegisterHardwareContentProtectionTeardownStatusEvent(
        IWineDXGIAdapter *iface, HANDLE event, DWORD *cookie)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);

    TRACE("iface %p, event %p, cookie %p.\n", iface, event, cookie);

    /* TODO: signal a teardown once protected sessions exist */
    return dxgi_status_list_add_event(&adapter->protection_teardown, event, FALSE, cookie);
}

static void STDMETHODCALLTYPE dxgi_adapter_UnregisterHardwareContentProtectionTeardownStatus(
        IWineDXGIAdapter *iface, DWORD cookie)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);

    TRACE("iface %p, cookie %#lx.\n", iface, cookie);

    dxgi_status_list_remove(&adapter->protection_teardown, cookie);
}

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
static LONG dxgi_adapter_get_kmt_adapter(struct dxgi_adapter *adapter)
{
    LONG kmt_adapter = InterlockedCompareExchange(&adapter->wddm_memory_adapter, 0, 0);

    if (!kmt_adapter && (kmt_adapter = dxgi_open_wddm_adapter(adapter->wddm_luid)))
    {
        LONG published = InterlockedCompareExchange(&adapter->wddm_memory_adapter, kmt_adapter, 0);

        if (published)
        {
            dxgi_close_wddm_adapter(kmt_adapter);
            kmt_adapter = published;
        }
    }
    return kmt_adapter;
}
#endif

static HRESULT STDMETHODCALLTYPE dxgi_adapter_QueryVideoMemoryInfo(IWineDXGIAdapter *iface,
        UINT node_index, DXGI_MEMORY_SEGMENT_GROUP segment_group, DXGI_QUERY_VIDEO_MEMORY_INFO *info)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    LONG kmt_adapter;

    TRACE("iface %p, node_index %u, segment_group %#x, info %p.\n",
            iface, node_index, segment_group, info);

    if (!info || segment_group > DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL)
        return E_INVALIDARG;
    if (adapter->factory->software || adapter->software_module)
    {
        memset(info, 0, sizeof(*info));
        return S_OK;
    }

    kmt_adapter = dxgi_adapter_get_kmt_adapter(adapter);
    if (!kmt_adapter)
        return E_FAIL;
    return dxgi_query_wddm_video_memory_info(kmt_adapter, node_index, segment_group, info);
#else
    struct wined3d_video_memory_info wined3d_info;
    HRESULT hr;

    TRACE("iface %p, node_index %u, segment_group %#x, info %p.\n",
            iface, node_index, segment_group, info);

    if (SUCCEEDED(hr = wined3d_adapter_get_video_memory_info(adapter->wined3d_adapter, node_index,
            (enum wined3d_memory_segment_group)segment_group, &wined3d_info)))
    {
        dxgi_video_memory_info_from_wined3d(info, &wined3d_info);

        TRACE("Budget 0x%s, usage 0x%s, available for reservation 0x%s, reservation 0x%s.\n",
                wine_dbgstr_longlong(info->Budget), wine_dbgstr_longlong(info->CurrentUsage),
                wine_dbgstr_longlong(info->AvailableForReservation),
                wine_dbgstr_longlong(info->CurrentReservation));
    }

    return hr;
#endif
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_SetVideoMemoryReservation(IWineDXGIAdapter *iface,
        UINT node_index, DXGI_MEMORY_SEGMENT_GROUP segment_group, UINT64 reservation)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
    LONG kmt_adapter;

    TRACE("iface %p, node_index %u, segment_group %#x, reservation 0x%s.\n",
            iface, node_index, segment_group, wine_dbgstr_longlong(reservation));

    if (segment_group > DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL)
        return E_INVALIDARG;
    if (adapter->factory->software || adapter->software_module)
        return S_OK;
    if (!(kmt_adapter = dxgi_adapter_get_kmt_adapter(adapter)))
        return E_FAIL;
    return dxgi_set_wddm_video_memory_reservation(kmt_adapter, node_index, segment_group, reservation);
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_RegisterVideoMemoryBudgetChangeNotificationEvent(
        IWineDXGIAdapter *iface, HANDLE event, DWORD *cookie)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);

    TRACE("iface %p, event %p, cookie %p.\n", iface, event, cookie);

    /* FIXME: only the budget current at registration is reported; later budget changes are not signaled */
    return dxgi_status_list_add_event(&adapter->budget_changed, event, TRUE, cookie);
}

static void STDMETHODCALLTYPE dxgi_adapter_UnregisterVideoMemoryBudgetChangeNotification(
        IWineDXGIAdapter *iface, DWORD cookie)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);

    TRACE("iface %p, cookie %#lx.\n", iface, cookie);

    dxgi_status_list_remove(&adapter->budget_changed, cookie);
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_GetDesc3(IWineDXGIAdapter *iface, DXGI_ADAPTER_DESC3 *desc)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
    HRESULT hr;

    TRACE("iface %p, desc %p.\n", iface, desc);

    if (!desc)
        return E_INVALIDARG;

    if (FAILED(hr = dxgi_adapter_get_desc(adapter, desc)))
        return hr;
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    if (!adapter->factory->software && dxgi_wddm_adapters_mix_fences())
        desc->Flags |= DXGI_ADAPTER_FLAG3_SUPPORT_NON_MONITORED_FENCES;
#endif
    return hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_adapter_get_adapter_info(IWineDXGIAdapter *iface,
        struct wine_dxgi_adapter_info *info)
{
    struct dxgi_adapter *adapter = impl_from_IWineDXGIAdapter(iface);
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    DXGI_ADAPTER_DESC3 desc;
    HRESULT hr;

    TRACE("iface %p, info %p.\n", iface, info);

    if (!info)
        return E_INVALIDARG;
    memset(info, 0, sizeof(*info));
    if (FAILED(hr = dxgi_adapter_get_desc(adapter, &desc)))
        return hr;
    info->vendor_id = desc.VendorId;
    info->device_id = desc.DeviceId;
    info->luid = desc.AdapterLuid;
    return S_OK;
#else
    struct wined3d_adapter_identifier adapter_id;
    HRESULT hr;

    TRACE("iface %p, info %p.\n", iface, info);

    memset(&adapter_id, 0, sizeof(adapter_id));
    if (SUCCEEDED(hr = wined3d_adapter_get_identifier(adapter->wined3d_adapter, 0, &adapter_id)))
    {
        info->driver_uuid = adapter_id.driver_uuid;
        info->device_uuid = adapter_id.device_uuid;
        info->vendor_id = adapter_id.vendor_id;
        info->device_id = adapter_id.device_id;
        info->luid = adapter_id.adapter_luid;
    }

    return hr;
#endif
}

static const struct IWineDXGIAdapterVtbl dxgi_adapter_vtbl =
{
    dxgi_adapter_QueryInterface,
    dxgi_adapter_AddRef,
    dxgi_adapter_Release,
    dxgi_adapter_SetPrivateData,
    dxgi_adapter_SetPrivateDataInterface,
    dxgi_adapter_GetPrivateData,
    dxgi_adapter_GetParent,
    /* IDXGIAdapter methods */
    dxgi_adapter_EnumOutputs,
    dxgi_adapter_GetDesc,
    dxgi_adapter_CheckInterfaceSupport,
    /* IDXGIAdapter1 methods */
    dxgi_adapter_GetDesc1,
    /* IDXGIAdapter2 methods */
    dxgi_adapter_GetDesc2,
    /* IDXGIAdapter3 methods */
    dxgi_adapter_RegisterHardwareContentProtectionTeardownStatusEvent,
    dxgi_adapter_UnregisterHardwareContentProtectionTeardownStatus,
    dxgi_adapter_QueryVideoMemoryInfo,
    dxgi_adapter_SetVideoMemoryReservation,
    dxgi_adapter_RegisterVideoMemoryBudgetChangeNotificationEvent,
    dxgi_adapter_UnregisterVideoMemoryBudgetChangeNotification,
    /* IDXGIAdapter4 methods */
    dxgi_adapter_GetDesc3,
    /* IWineDXGIAdapter methods */
    dxgi_adapter_get_adapter_info,
};

struct dxgi_adapter *unsafe_impl_from_IDXGIAdapter(IDXGIAdapter *iface)
{
    IWineDXGIAdapter *wine_adapter;
    struct dxgi_adapter *adapter;
    HRESULT hr;

    if (!iface)
        return NULL;
    if (FAILED(hr = IDXGIAdapter_QueryInterface(iface, &IID_IWineDXGIAdapter, (void **)&wine_adapter)))
    {
        ERR("Failed to get IWineDXGIAdapter interface, hr %#lx.\n", hr);
        return NULL;
    }
    assert(wine_adapter->lpVtbl == &dxgi_adapter_vtbl);
    adapter = CONTAINING_RECORD(wine_adapter, struct dxgi_adapter, IWineDXGIAdapter_iface);
    IWineDXGIAdapter_Release(wine_adapter);
    return adapter;
}

static void dxgi_adapter_init(struct dxgi_adapter *adapter, struct dxgi_factory *factory, UINT ordinal)
{
    adapter->IWineDXGIAdapter_iface.lpVtbl = &dxgi_adapter_vtbl;
    adapter->refcount = 1;
#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    adapter->wined3d_adapter = wined3d_get_adapter(factory->wined3d, ordinal);
#endif
    dxgi_private_store_init(&adapter->private_store);
    adapter->ordinal = ordinal;
    adapter->factory = factory;
#ifdef __LIBERNT__
    memset(&adapter->wddm_luid, 0, sizeof(adapter->wddm_luid));
    adapter->wddm_foreign = FALSE;
    adapter->wddm_warp_view = FALSE;
    adapter->wddm_memory_adapter = 0;
    adapter->software_module = NULL;
    dxgi_status_list_init(&adapter->budget_changed);
    dxgi_status_list_init(&adapter->protection_teardown);
#endif
    IWineDXGIFactory_AddRef(&adapter->factory->IWineDXGIFactory_iface);
}

HRESULT dxgi_adapter_create(struct dxgi_factory *factory, UINT ordinal, struct dxgi_adapter **adapter)
{
    if (!(*adapter = calloc(1, sizeof(**adapter))))
        return E_OUTOFMEMORY;

    dxgi_adapter_init(*adapter, factory, ordinal);
    return S_OK;
}
