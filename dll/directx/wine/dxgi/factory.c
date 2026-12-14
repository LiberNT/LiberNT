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

#include <ddraw.h>
#include <ddrawi.h>
#include <ddrawgdi.h>

WINE_DEFAULT_DEBUG_CHANNEL(dxgi);

ULONG WINAPI DrvQueryAdapterPopulationUniqueness(void);

#ifdef __LIBERNT__
static HRESULT dxgi_factory_create_warp_adapter(unsigned int flags, REFIID iid, void **adapter);
#endif

static void dxgi_factory_read_uniqueness(struct dxgi_factory *factory)
{
    factory->display_uniqueness = DdQueryDisplaySettingsUniqueness();
    factory->adapter_uniqueness = DrvQueryAdapterPopulationUniqueness();
}

static inline struct dxgi_factory *impl_from_IWineDXGIFactory(IWineDXGIFactory *iface)
{
    return CONTAINING_RECORD(iface, struct dxgi_factory, IWineDXGIFactory_iface);
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_QueryInterface(IWineDXGIFactory *iface, REFIID iid, void **out)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IWineDXGIFactory)
            || IsEqualGUID(iid, &IID_IDXGIFactory7)
            || IsEqualGUID(iid, &IID_IDXGIFactory6)
            || IsEqualGUID(iid, &IID_IDXGIFactory5)
            || IsEqualGUID(iid, &IID_IDXGIFactory4)
            || IsEqualGUID(iid, &IID_IDXGIFactory3)
            || IsEqualGUID(iid, &IID_IDXGIFactory2)
            || (factory->extended && IsEqualGUID(iid, &IID_IDXGIFactory1))
            || IsEqualGUID(iid, &IID_IDXGIFactory)
            || IsEqualGUID(iid, &IID_IDXGIObject)
            || IsEqualGUID(iid, &IID_IUnknown))
    {
        IUnknown_AddRef(iface);
        *out = iface;
        return S_OK;
    }
#ifdef __LIBERNT__
    if (IsEqualGUID(iid, &IID_IDXGIFactoryMedia))
    {
        IUnknown_AddRef(iface);
        *out = &factory->IDXGIFactoryMedia_iface;
        return S_OK;
    }
#endif

    WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE dxgi_factory_AddRef(IWineDXGIFactory *iface)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);
    ULONG refcount = InterlockedIncrement(&factory->refcount);

    TRACE("%p increasing refcount to %lu.\n", iface, refcount);

    return refcount;
}

static ULONG STDMETHODCALLTYPE dxgi_factory_Release(IWineDXGIFactory *iface)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);
    ULONG refcount = InterlockedDecrement(&factory->refcount);

    TRACE("%p decreasing refcount to %lu.\n", iface, refcount);

    if (!refcount)
    {
        if (factory->device_window)
            DestroyWindow(factory->device_window);

#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
        wined3d_decref(factory->wined3d);
#endif
        dxgi_private_store_cleanup(&factory->private_store);
#ifdef __LIBERNT__
        dxgi_status_stop(factory->adapters_watch, &factory->display_watch);
        dxgi_status_list_cleanup(&factory->adapters_changed);
        dxgi_status_list_cleanup(&factory->occlusion);
        dxgi_status_list_cleanup(&factory->stereo);
        free(factory->associations);
#endif
        free(factory);
    }

    return refcount;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_SetPrivateData(IWineDXGIFactory *iface,
        REFGUID guid, UINT data_size, const void *data)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p, guid %s, data_size %u, data %p.\n", iface, debugstr_guid(guid), data_size, data);

    return dxgi_set_private_data(&factory->private_store, guid, data_size, data);
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_SetPrivateDataInterface(IWineDXGIFactory *iface,
        REFGUID guid, const IUnknown *object)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p, guid %s, object %p.\n", iface, debugstr_guid(guid), object);

    return dxgi_set_private_data_interface(&factory->private_store, guid, object);
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_GetPrivateData(IWineDXGIFactory *iface,
        REFGUID guid, UINT *data_size, void *data)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p, guid %s, data_size %p, data %p.\n", iface, debugstr_guid(guid), data_size, data);

    return dxgi_get_private_data(&factory->private_store, guid, data_size, data);
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_GetParent(IWineDXGIFactory *iface, REFIID iid, void **parent)
{
    WARN("iface %p, iid %s, parent %p.\n", iface, debugstr_guid(iid), parent);

    *parent = NULL;

    return E_NOINTERFACE;
}

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
static HRESULT dxgi_factory_enum_adapter(IWineDXGIFactory *iface, UINT adapter_idx,
        DXGI_GPU_PREFERENCE preference, IDXGIAdapter1 **adapter)
#else
static HRESULT STDMETHODCALLTYPE dxgi_factory_EnumAdapters1(IWineDXGIFactory *iface,
        UINT adapter_idx, IDXGIAdapter1 **adapter)
#endif
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);
    struct dxgi_adapter *adapter_object;
#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    UINT adapter_count;
#else
    DXGI_GPU_PREFERENCE user_preference = dxgi_get_user_gpu_preference();
    BOOL foreign = FALSE;
    LUID luid = {0};
#endif
    HRESULT hr;

    TRACE("iface %p, adapter_idx %u, adapter %p.\n", iface, adapter_idx, adapter);

    if (!adapter)
        return DXGI_ERROR_INVALID_CALL;

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    if (user_preference != DXGI_GPU_PREFERENCE_UNSPECIFIED)
        preference = user_preference;
    if (FAILED(hr = dxgi_get_wddm_adapter(factory, adapter_idx, preference, &adapter_idx, &luid, &foreign)))
#else
    dxgi_factory_lock(factory);
    adapter_count = wined3d_get_adapter_count(factory->wined3d);
    dxgi_factory_unlock(factory);
    if (adapter_idx >= adapter_count)
#endif
    {
        *adapter = NULL;
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
        return hr;
#else
        return DXGI_ERROR_NOT_FOUND;
#endif
    }

    if (FAILED(hr = dxgi_adapter_create(factory, adapter_idx, &adapter_object)))
    {
        *adapter = NULL;
        return hr;
    }
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    adapter_object->wddm_luid = luid;
    adapter_object->wddm_foreign = foreign;
#endif

    *adapter = (IDXGIAdapter1 *)&adapter_object->IWineDXGIAdapter_iface;

    TRACE("Returning adapter %p.\n", *adapter);

    return S_OK;
}

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
static HRESULT STDMETHODCALLTYPE dxgi_factory_EnumAdapters1(IWineDXGIFactory *iface,
        UINT adapter_idx, IDXGIAdapter1 **adapter)
{
    return dxgi_factory_enum_adapter(iface, adapter_idx, DXGI_GPU_PREFERENCE_UNSPECIFIED, adapter);
}
#endif

static HRESULT STDMETHODCALLTYPE dxgi_factory_EnumAdapters(IWineDXGIFactory *iface,
        UINT adapter_idx, IDXGIAdapter **adapter)
{
    TRACE("iface %p, adapter_idx %u, adapter %p.\n", iface, adapter_idx, adapter);

    return dxgi_factory_EnumAdapters1(iface, adapter_idx, (IDXGIAdapter1 **)adapter);
}

#ifdef __LIBERNT__
static void dxgi_factory_set_association(struct dxgi_factory *factory, HWND window, UINT flags)
{
    struct dxgi_window_association *associations;
    SIZE_T i, size;

    dxgi_factory_lock(factory);
    if (!window)
    {
        factory->association_count = 0;
        dxgi_factory_unlock(factory);
        return;
    }
    for (i = 0; i < factory->association_count; ++i)
    {
        if (factory->associations[i].window == window)
            break;
    }
    if (i == factory->association_size)
    {
        size = max(4, factory->association_size * 2);
        if (!(associations = realloc(factory->associations, size * sizeof(*associations))))
        {
            dxgi_factory_unlock(factory);
            return;
        }
        factory->associations = associations;
        factory->association_size = size;
    }
    if (i == factory->association_count)
        ++factory->association_count;
    factory->associations[i].window = window;
    factory->associations[i].flags = flags;
    dxgi_factory_unlock(factory);
}

BOOL WINAPI RosDxgiGetWindowAssociation(IDXGIFactory *iface, HWND window, UINT *flags)
{
    struct dxgi_factory *factory;
    BOOL found = FALSE;
    SIZE_T i;

    if (!flags || !(factory = unsafe_impl_from_IDXGIFactory(iface)))
        return FALSE;
    dxgi_factory_lock(factory);
    for (i = 0; i < factory->association_count; ++i)
    {
        if (factory->associations[i].window == window)
        {
            *flags = factory->associations[i].flags;
            found = TRUE;
            break;
        }
    }
    dxgi_factory_unlock(factory);
    return found;
}
#endif

static HRESULT STDMETHODCALLTYPE dxgi_factory_MakeWindowAssociation(IWineDXGIFactory *iface,
        HWND window, UINT flags)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p, window %p, flags %#x.\n", iface, window, flags);

    if (flags > DXGI_MWA_VALID)
        return DXGI_ERROR_INVALID_CALL;

    if (!window)
    {
#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
        wined3d_unregister_windows(factory->wined3d);
#endif
#ifdef __LIBERNT__
        dxgi_factory_set_association(factory, NULL, 0);
#endif
        return S_OK;
    }

#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    if (!wined3d_register_window(factory->wined3d, window, NULL, flags))
        return E_FAIL;
#else
    if (!IsWindow(window))
        return DXGI_ERROR_INVALID_CALL;
#endif
#ifdef __LIBERNT__
    dxgi_factory_set_association(factory, window, flags);
#endif

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_GetWindowAssociation(IWineDXGIFactory *iface, HWND *window)
{
    TRACE("iface %p, window %p.\n", iface, window);

    if (!window)
        return DXGI_ERROR_INVALID_CALL;

    /* The tests show that this always returns NULL for some unknown reason. */
    *window = NULL;

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_CreateSwapChain(IWineDXGIFactory *iface,
        IUnknown *device, DXGI_SWAP_CHAIN_DESC *desc, IDXGISwapChain **swapchain)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreen_desc;
    DXGI_SWAP_CHAIN_DESC1 swapchain_desc;

    TRACE("iface %p, device %p, desc %p, swapchain %p.\n", iface, device, desc, swapchain);

    if (!desc)
    {
        WARN("Invalid pointer.\n");
        return DXGI_ERROR_INVALID_CALL;
    }

    swapchain_desc.Width = desc->BufferDesc.Width;
    swapchain_desc.Height = desc->BufferDesc.Height;
    swapchain_desc.Format = desc->BufferDesc.Format;
    swapchain_desc.Stereo = FALSE;
    swapchain_desc.SampleDesc = desc->SampleDesc;
    swapchain_desc.BufferUsage = desc->BufferUsage;
    swapchain_desc.BufferCount = desc->BufferCount;
    swapchain_desc.Scaling = DXGI_SCALING_STRETCH;
    swapchain_desc.SwapEffect = desc->SwapEffect;
    swapchain_desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    swapchain_desc.Flags = desc->Flags;

    fullscreen_desc.RefreshRate = desc->BufferDesc.RefreshRate;
    fullscreen_desc.ScanlineOrdering = desc->BufferDesc.ScanlineOrdering;
    fullscreen_desc.Scaling = desc->BufferDesc.Scaling;
    fullscreen_desc.Windowed = desc->Windowed;

    return IWineDXGIFactory_CreateSwapChainForHwnd(&factory->IWineDXGIFactory_iface,
            device, desc->OutputWindow, &swapchain_desc, &fullscreen_desc, NULL,
            (IDXGISwapChain1 **)swapchain);
}

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
static HRESULT dxgi_create_software_module_adapter(HMODULE swrast, IDXGIAdapter **adapter);
#endif

static HRESULT STDMETHODCALLTYPE dxgi_factory_CreateSoftwareAdapter(IWineDXGIFactory *iface,
        HMODULE swrast, IDXGIAdapter **adapter)
{
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    TRACE("iface %p, swrast %p, adapter %p.\n", iface, swrast, adapter);

    return dxgi_create_software_module_adapter(swrast, adapter);
#else
    if (!swrast || !adapter)
        return DXGI_ERROR_INVALID_CALL;

    FIXME("iface %p, swrast %p, adapter %p stub!\n", iface, swrast, adapter);

    return E_NOTIMPL;
#endif
}

static BOOL STDMETHODCALLTYPE dxgi_factory_IsCurrent(IWineDXGIFactory *iface)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p.\n", iface);

    return factory->display_uniqueness == DdQueryDisplaySettingsUniqueness()
            && factory->adapter_uniqueness == DrvQueryAdapterPopulationUniqueness();
}

static BOOL STDMETHODCALLTYPE dxgi_factory_IsWindowedStereoEnabled(IWineDXGIFactory *iface)
{
    FIXME("iface %p stub!\n", iface);

    return FALSE;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_CreateSwapChainForHwnd(IWineDXGIFactory *iface,
        IUnknown *device, HWND window, const DXGI_SWAP_CHAIN_DESC1 *desc,
        const DXGI_SWAP_CHAIN_FULLSCREEN_DESC *fullscreen_desc,
        IDXGIOutput *output, IDXGISwapChain1 **swapchain)
{
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC windowed_fullscreen_desc = {0};
    IWineDXGISwapChainFactory *swapchain_factory;
    ID3D12CommandQueue *command_queue;
    HRESULT hr;

    TRACE("iface %p, device %p, window %p, desc %p, fullscreen_desc %p, output %p, swapchain %p.\n",
            iface, device, window, desc, fullscreen_desc, output, swapchain);

    if (!device || !window || !desc || !swapchain)
    {
        WARN("Invalid pointer.\n");
        return DXGI_ERROR_INVALID_CALL;
    }

    if (!dxgi_validate_swapchain_desc(desc))
        return DXGI_ERROR_INVALID_CALL;
#ifdef __LIBERNT__
    if (desc->Scaling == DXGI_SCALING_ASPECT_RATIO_STRETCH || desc->AlphaMode == DXGI_ALPHA_MODE_PREMULTIPLIED
            || desc->AlphaMode == DXGI_ALPHA_MODE_STRAIGHT)
    {
        WARN("Scaling %#x or alpha mode %#x requires a composition swapchain.\n", desc->Scaling, desc->AlphaMode);
        return DXGI_ERROR_INVALID_CALL;
    }
#endif

    if (!fullscreen_desc || !dxgi_validate_swapchain_fullscreen_desc(fullscreen_desc))
    {
        if (fullscreen_desc)
            windowed_fullscreen_desc = *fullscreen_desc;
        else
            windowed_fullscreen_desc.RefreshRate.Denominator = 1;
        windowed_fullscreen_desc.Windowed = TRUE;
        fullscreen_desc = &windowed_fullscreen_desc;
    }

    if (output)
        FIXME("Ignoring output %p.\n", output);

    if (SUCCEEDED(IUnknown_QueryInterface(device, &IID_IWineDXGISwapChainFactory, (void **)&swapchain_factory)))
    {
        hr = IWineDXGISwapChainFactory_create_swapchain(swapchain_factory,
                (IDXGIFactory *)iface, window, desc, fullscreen_desc, output, swapchain);
        IWineDXGISwapChainFactory_Release(swapchain_factory);
        return hr;
    }

    if (SUCCEEDED(IUnknown_QueryInterface(device, &IID_ID3D12CommandQueue, (void **)&command_queue)))
    {
        hr = d3d12_swapchain_create(iface, command_queue, window, desc, fullscreen_desc, swapchain);
        ID3D12CommandQueue_Release(command_queue);
        return hr;
    }

    ERR("This is not the device we're looking for.\n");
    return DXGI_ERROR_UNSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_CreateSwapChainForCoreWindow(IWineDXGIFactory *iface,
        IUnknown *device, IUnknown *window, const DXGI_SWAP_CHAIN_DESC1 *desc,
        IDXGIOutput *output, IDXGISwapChain1 **swapchain)
{
    TRACE("iface %p, device %p, window %p, desc %p, output %p, swapchain %p.\n",
            iface, device, window, desc, output, swapchain);

    if (swapchain)
        *swapchain = NULL;
    /* TODO: chains on a CoreWindow; no component creates one yet, so every window is refused as not being one */
    return DXGI_ERROR_INVALID_CALL;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_GetSharedResourceAdapterLuid(IWineDXGIFactory *iface,
        HANDLE resource, LUID *luid)
{
    TRACE("iface %p, resource %p, luid %p.\n", iface, resource, luid);

    if (!resource || !luid)
        return DXGI_ERROR_INVALID_CALL;
    return dxgi_get_shared_resource_luid(resource, luid);
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_RegisterOcclusionStatusWindow(IWineDXGIFactory *iface,
        HWND window, UINT message, DWORD *cookie)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);
    HRESULT hr;

    TRACE("iface %p, window %p, message %#x, cookie %p.\n", iface, window, message, cookie);

    if (SUCCEEDED(hr = dxgi_status_list_add_window(&factory->occlusion, window, message, cookie)))
        dxgi_status_watch_display(&factory->occlusion, &factory->display_watch);
    return hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_RegisterStereoStatusEvent(IWineDXGIFactory *iface,
        HANDLE event, DWORD *cookie)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p, event %p, cookie %p.\n", iface, event, cookie);

    /* TODO: signal changes once windowed stereo can be enabled */
    return dxgi_status_list_add_event(&factory->stereo, event, TRUE, cookie);
}

static void STDMETHODCALLTYPE dxgi_factory_UnregisterStereoStatus(IWineDXGIFactory *iface, DWORD cookie)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p, cookie %#lx.\n", iface, cookie);

    dxgi_status_list_remove(&factory->stereo, cookie);
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_RegisterStereoStatusWindow(IWineDXGIFactory *iface,
        HWND window, UINT message, DWORD *cookie)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p, window %p, message %#x, cookie %p.\n", iface, window, message, cookie);

    return dxgi_status_list_add_window(&factory->stereo, window, message, cookie);
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_RegisterOcclusionStatusEvent(IWineDXGIFactory *iface,
        HANDLE event, DWORD *cookie)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);
    HRESULT hr;

    TRACE("iface %p, event %p, cookie %p.\n", iface, event, cookie);

    if (SUCCEEDED(hr = dxgi_status_list_add_event(&factory->occlusion, event, TRUE, cookie)))
        dxgi_status_watch_display(&factory->occlusion, &factory->display_watch);
    return hr;
}

static void STDMETHODCALLTYPE dxgi_factory_UnregisterOcclusionStatus(IWineDXGIFactory *iface, DWORD cookie)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p, cookie %#lx.\n", iface, cookie);

    dxgi_status_list_remove(&factory->occlusion, cookie);
}

#ifdef __LIBERNT__
static HRESULT dxgi_factory_create_composition_swapchain(IWineDXGIFactory *iface, IUnknown *device,
        const DXGI_SWAP_CHAIN_DESC1 *desc, UINT video_flags, IDXGIOutput *output, IDXGISwapChain1 **swapchain)
{
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreen_desc = {0};
    IWineDXGISwapChainFactory *swapchain_factory;
    DXGI_SWAP_CHAIN_DESC1 checked_desc;
    HRESULT hr;

    assert(!(video_flags & ~DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO));

    if (!swapchain)
        return DXGI_ERROR_INVALID_CALL;
    *swapchain = NULL;
    if (!device || !desc)
        return DXGI_ERROR_INVALID_CALL;
    checked_desc = *desc;
    checked_desc.Flags &= ~video_flags;
    if (!desc->Width || !desc->Height ||
            desc->Scaling != DXGI_SCALING_STRETCH ||
            (desc->SwapEffect != DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL &&
             desc->SwapEffect != DXGI_SWAP_EFFECT_FLIP_DISCARD) ||
            !dxgi_validate_swapchain_desc(&checked_desc))
        return DXGI_ERROR_INVALID_CALL;
    if (output)
        return DXGI_ERROR_UNSUPPORTED;
    if (FAILED(IUnknown_QueryInterface(device, &IID_IWineDXGISwapChainFactory,
            (void **)&swapchain_factory)))
        return DXGI_ERROR_UNSUPPORTED;

    fullscreen_desc.Windowed = TRUE;
    /* The private factory accepts a NULL window for an unbound composition
     * chain. DirectComposition supplies the target when its tree is committed. */
    hr = IWineDXGISwapChainFactory_create_swapchain(swapchain_factory,
            (IDXGIFactory *)iface, NULL, desc, &fullscreen_desc, NULL, swapchain);
    IWineDXGISwapChainFactory_Release(swapchain_factory);
    return hr;
}
#endif

static HRESULT STDMETHODCALLTYPE dxgi_factory_CreateSwapChainForComposition(IWineDXGIFactory *iface,
        IUnknown *device, const DXGI_SWAP_CHAIN_DESC1 *desc, IDXGIOutput *output, IDXGISwapChain1 **swapchain)
{
#ifdef __LIBERNT__
    TRACE("iface %p, device %p, desc %p, output %p, swapchain %p.\n", iface, device, desc, output, swapchain);

    return dxgi_factory_create_composition_swapchain(iface, device, desc, 0, output, swapchain);
#else
    FIXME("iface %p, device %p, desc %p, output %p, swapchain %p stub!\n",
            iface, device, desc, output, swapchain);

    return E_NOTIMPL;
#endif
}

static UINT STDMETHODCALLTYPE dxgi_factory_GetCreationFlags(IWineDXGIFactory *iface)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p.\n", iface);

    return factory->creation_flags;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_EnumAdapterByLuid(IWineDXGIFactory *iface,
        LUID luid, REFIID iid, void **adapter)
{
    unsigned int adapter_index;
    DXGI_ADAPTER_DESC1 desc;
    IDXGIAdapter1 *adapter1;
    HRESULT hr;

    TRACE("iface %p, luid %08lx:%08lx, iid %s, adapter %p.\n",
            iface, luid.HighPart, luid.LowPart, debugstr_guid(iid), adapter);

    if (!adapter)
        return DXGI_ERROR_INVALID_CALL;

    adapter_index = 0;
    while ((hr = dxgi_factory_EnumAdapters1(iface, adapter_index, &adapter1)) == S_OK)
    {
        if (FAILED(hr = IDXGIAdapter1_GetDesc1(adapter1, &desc)))
        {
            WARN("Failed to get adapter %u desc, hr %#lx.\n", adapter_index, hr);
            ++adapter_index;
            continue;
        }

        if (desc.AdapterLuid.LowPart == luid.LowPart
                && desc.AdapterLuid.HighPart == luid.HighPart)
        {
            hr = IDXGIAdapter1_QueryInterface(adapter1, iid, adapter);
            IDXGIAdapter1_Release(adapter1);
            return hr;
        }

        IDXGIAdapter1_Release(adapter1);
        ++adapter_index;
    }
    if (hr != DXGI_ERROR_NOT_FOUND)
        WARN("Failed to enumerate adapters, hr %#lx.\n", hr);

    WARN("Adapter could not be found.\n");
    return DXGI_ERROR_NOT_FOUND;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_EnumWarpAdapter(IWineDXGIFactory *iface,
        REFIID iid, void **adapter)
{
#ifdef __LIBERNT__
    IDXGIAdapter1 *adapter_object;
    unsigned int i;

    TRACE("iface %p, iid %s, adapter %p.\n", iface, debugstr_guid(iid), adapter);

    if (!adapter)
        return DXGI_ERROR_INVALID_CALL;

    for (i = 0; SUCCEEDED(dxgi_factory_EnumAdapters1(iface, i, &adapter_object)); ++i)
    {
        DXGI_ADAPTER_DESC1 desc;
        HRESULT hr = IDXGIAdapter1_GetDesc1(adapter_object, &desc);

        if (SUCCEEDED(hr) && dxgi_wddm_adapter_is_render_only_software(desc.AdapterLuid) &&
                dxgi_wddm_adapter_has_d3d11_umd(desc.AdapterLuid))
        {
            struct dxgi_adapter *impl = unsafe_impl_from_IDXGIAdapter((IDXGIAdapter *)adapter_object);
            if (impl)
                impl->wddm_warp_view = TRUE;
            hr = IDXGIAdapter1_QueryInterface(adapter_object, iid, adapter);
            IDXGIAdapter1_Release(adapter_object);
            return hr;
        }
        IDXGIAdapter1_Release(adapter_object);
    }
    for (i = 0; SUCCEEDED(dxgi_factory_EnumAdapters1(iface, i, &adapter_object)); ++i)
    {
        DXGI_ADAPTER_DESC1 desc;
        HRESULT hr = IDXGIAdapter1_GetDesc1(adapter_object, &desc);

        if (SUCCEEDED(hr) && dxgi_wddm_adapter_is_software_render(desc.AdapterLuid) &&
                dxgi_wddm_adapter_has_d3d11_umd(desc.AdapterLuid))
        {
            struct dxgi_adapter *impl = unsafe_impl_from_IDXGIAdapter((IDXGIAdapter *)adapter_object);
            if (impl)
                impl->wddm_warp_view = TRUE;
            hr = IDXGIAdapter1_QueryInterface(adapter_object, iid, adapter);
            IDXGIAdapter1_Release(adapter_object);
            return hr;
        }
        IDXGIAdapter1_Release(adapter_object);
    }
    return DXGI_ERROR_UNSUPPORTED;
#else
    IDXGIAdapter1 *adapter_object;
    HRESULT hr;

    FIXME("iface %p, iid %s, adapter %p semi-stub, returning a hardware adapter.\n",
            iface, debugstr_guid(iid), adapter);

    if (!adapter)
        return DXGI_ERROR_INVALID_CALL;

    if (FAILED(hr = dxgi_factory_EnumAdapters1(iface, 0, &adapter_object)))
        return hr;

    hr = IDXGIAdapter1_QueryInterface(adapter_object, iid, adapter);
    IDXGIAdapter1_Release(adapter_object);
    return hr;
#endif
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_CheckFeatureSupport(IWineDXGIFactory *iface,
        DXGI_FEATURE feature, void *feature_data, UINT data_size)
{
    TRACE("iface %p, feature %#x, feature_data %p, data_size %u.\n",
            iface, feature, feature_data, data_size);

    switch (feature)
    {
        case DXGI_FEATURE_PRESENT_ALLOW_TEARING:
            if (data_size != sizeof(BOOL))
                return DXGI_ERROR_INVALID_CALL;
            *(BOOL *)feature_data = TRUE;
            return S_OK;

        default:
            WARN("Unsupported feature %#x.\n", feature);
            return DXGI_ERROR_INVALID_CALL;
    }
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_EnumAdapterByGpuPreference(IWineDXGIFactory *iface,
        UINT adapter_idx, DXGI_GPU_PREFERENCE gpu_preference, REFIID iid, void **adapter)
{
    IDXGIAdapter1 *adapter_object;
    HRESULT hr;

    TRACE("iface %p, adapter_idx %u, gpu_preference %#x, iid %s, adapter %p.\n",
            iface, adapter_idx, gpu_preference, debugstr_guid(iid), adapter);

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    if (FAILED(hr = dxgi_factory_enum_adapter(iface, adapter_idx, gpu_preference, &adapter_object)))
        return hr;
#else
    if (gpu_preference != DXGI_GPU_PREFERENCE_UNSPECIFIED)
        FIXME("Ignoring GPU preference %#x.\n", gpu_preference);

    if (FAILED(hr = dxgi_factory_EnumAdapters1(iface, adapter_idx, &adapter_object)))
        return hr;
#endif

    hr = IDXGIAdapter1_QueryInterface(adapter_object, iid, adapter);
    IDXGIAdapter1_Release(adapter_object);
    return hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_RegisterAdaptersChangedEvent(IWineDXGIFactory *iface,
        HANDLE event, DWORD *cookie)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);
    HRESULT hr;

    TRACE("iface %p, event %p, cookie %p.\n", iface, event, cookie);

    if (SUCCEEDED(hr = dxgi_status_list_add_event(&factory->adapters_changed, event, FALSE, cookie)))
        dxgi_status_watch_adapters(&factory->adapters_changed, &factory->adapters_watch);
    return hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_UnregisterAdaptersChangedEvent(IWineDXGIFactory *iface,
        DWORD cookie)
{
    struct dxgi_factory *factory = impl_from_IWineDXGIFactory(iface);

    TRACE("iface %p, cookie %#lx.\n", iface, cookie);

    return dxgi_status_list_remove(&factory->adapters_changed, cookie) ? S_OK : DXGI_ERROR_NOT_FOUND;
}

#ifdef __LIBERNT__
static inline struct dxgi_factory *impl_from_IDXGIFactoryMedia(IDXGIFactoryMedia *iface)
{
    return CONTAINING_RECORD(iface, struct dxgi_factory, IDXGIFactoryMedia_iface);
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_media_QueryInterface(IDXGIFactoryMedia *iface, REFIID iid, void **out)
{
    struct dxgi_factory *factory = impl_from_IDXGIFactoryMedia(iface);

    return dxgi_factory_QueryInterface(&factory->IWineDXGIFactory_iface, iid, out);
}

static ULONG STDMETHODCALLTYPE dxgi_factory_media_AddRef(IDXGIFactoryMedia *iface)
{
    struct dxgi_factory *factory = impl_from_IDXGIFactoryMedia(iface);

    return dxgi_factory_AddRef(&factory->IWineDXGIFactory_iface);
}

static ULONG STDMETHODCALLTYPE dxgi_factory_media_Release(IDXGIFactoryMedia *iface)
{
    struct dxgi_factory *factory = impl_from_IDXGIFactoryMedia(iface);

    return dxgi_factory_Release(&factory->IWineDXGIFactory_iface);
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_media_CreateSwapChainForCompositionSurfaceHandle(
        IDXGIFactoryMedia *iface, IUnknown *device, HANDLE surface, const DXGI_SWAP_CHAIN_DESC1 *desc,
        IDXGIOutput *output, IDXGISwapChain1 **swapchain)
{
    struct dxgi_factory *factory = impl_from_IDXGIFactoryMedia(iface);

    TRACE("iface %p, device %p, surface %p, desc %p, output %p, swapchain %p.\n",
            iface, device, surface, desc, output, swapchain);

    /* TODO: YUV swap chains (DXGI_SWAP_CHAIN_FLAG_YUV_VIDEO with a YUV format); they fail as invalid calls */
    /* TODO: ResizeBuffers of a surface handle swap chain accepts DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO; it fails as an invalid call */
    /* TODO: bind the swap chain to the composition surface object so that IDCompositionDevice::CreateSurfaceFromHandle can present it */
    return dxgi_factory_create_composition_swapchain(&factory->IWineDXGIFactory_iface, device, desc,
            DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO, output, swapchain);
}

static HRESULT STDMETHODCALLTYPE dxgi_factory_media_CreateDecodeSwapChainForCompositionSurfaceHandle(
        IDXGIFactoryMedia *iface, IUnknown *device, HANDLE surface, DXGI_DECODE_SWAP_CHAIN_DESC *desc,
        IDXGIResource *yuv_decode_buffers, IDXGIOutput *output, IDXGIDecodeSwapChain **swapchain)
{
    FIXME("iface %p, device %p, surface %p, desc %p, buffers %p, output %p, swapchain %p stub!\n",
            iface, device, surface, desc, yuv_decode_buffers, output, swapchain);

    /* TODO: decode swap chains */
    if (swapchain)
        *swapchain = NULL;
    return E_NOTIMPL;
}

static const struct IDXGIFactoryMediaVtbl dxgi_factory_media_vtbl =
{
    dxgi_factory_media_QueryInterface,
    dxgi_factory_media_AddRef,
    dxgi_factory_media_Release,
    dxgi_factory_media_CreateSwapChainForCompositionSurfaceHandle,
    dxgi_factory_media_CreateDecodeSwapChainForCompositionSurfaceHandle,
};
#endif

static const struct IWineDXGIFactoryVtbl dxgi_factory_vtbl =
{
    dxgi_factory_QueryInterface,
    dxgi_factory_AddRef,
    dxgi_factory_Release,
    dxgi_factory_SetPrivateData,
    dxgi_factory_SetPrivateDataInterface,
    dxgi_factory_GetPrivateData,
    dxgi_factory_GetParent,
    dxgi_factory_EnumAdapters,
    dxgi_factory_MakeWindowAssociation,
    dxgi_factory_GetWindowAssociation,
    dxgi_factory_CreateSwapChain,
    dxgi_factory_CreateSoftwareAdapter,
    /* IDXGIFactory1 methods */
    dxgi_factory_EnumAdapters1,
    dxgi_factory_IsCurrent,
    /* IDXGIFactory2 methods */
    dxgi_factory_IsWindowedStereoEnabled,
    dxgi_factory_CreateSwapChainForHwnd,
    dxgi_factory_CreateSwapChainForCoreWindow,
    dxgi_factory_GetSharedResourceAdapterLuid,
    dxgi_factory_RegisterStereoStatusWindow,
    dxgi_factory_RegisterStereoStatusEvent,
    dxgi_factory_UnregisterStereoStatus,
    dxgi_factory_RegisterOcclusionStatusWindow,
    dxgi_factory_RegisterOcclusionStatusEvent,
    dxgi_factory_UnregisterOcclusionStatus,
    dxgi_factory_CreateSwapChainForComposition,
    /* IDXGIFactory3 methods */
    dxgi_factory_GetCreationFlags,
    /* IDXGIFactory4 methods */
    dxgi_factory_EnumAdapterByLuid,
    dxgi_factory_EnumWarpAdapter,
    /* IDXIGFactory5 methods */
    dxgi_factory_CheckFeatureSupport,
    /* IDXGIFactory6 methods */
    dxgi_factory_EnumAdapterByGpuPreference,
    /* IDXGIFactory7 methods */
    dxgi_factory_RegisterAdaptersChangedEvent,
    dxgi_factory_UnregisterAdaptersChangedEvent,
};

struct dxgi_factory *unsafe_impl_from_IDXGIFactory(IDXGIFactory *iface)
{
    IWineDXGIFactory *wine_factory;
    struct dxgi_factory *factory;
    HRESULT hr;

    if (!iface)
        return NULL;
    if (FAILED(hr = IDXGIFactory_QueryInterface(iface, &IID_IWineDXGIFactory, (void **)&wine_factory)))
    {
        ERR("Failed to get IWineDXGIFactory interface, hr %#lx.\n", hr);
        return NULL;
    }
    assert(wine_factory->lpVtbl == &dxgi_factory_vtbl);
    factory = CONTAINING_RECORD(wine_factory, struct dxgi_factory, IWineDXGIFactory_iface);
    IWineDXGIFactory_Release(wine_factory);
    return factory;
}

#ifdef __LIBERNT__
static CRITICAL_SECTION dxgi_driver_call_cs;
static CRITICAL_SECTION_DEBUG dxgi_driver_call_cs_debug =
{
    0, 0, &dxgi_driver_call_cs,
    { &dxgi_driver_call_cs_debug.ProcessLocksList, &dxgi_driver_call_cs_debug.ProcessLocksList },
    0, 0, { (DWORD_PTR)(__FILE__ ": dxgi_driver_call_cs") }
};
static CRITICAL_SECTION dxgi_driver_call_cs = { &dxgi_driver_call_cs_debug, -1, 0, 0, 0, 0 };
#endif

/* A factory a driver creates from inside its own entry points owns a WineD3D
 * object nobody else uses; it serializes on a lock of its own, because another
 * thread may hold the WineD3D lock while it waits on that driver. */
void dxgi_factory_lock(const struct dxgi_factory *factory)
{
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    (void)factory;
    dxgi_lock();
#else
#ifdef __LIBERNT__
    if (factory->driver_call)
    {
        EnterCriticalSection(&dxgi_driver_call_cs);
        return;
    }
#endif
    wined3d_mutex_lock();
#endif
}

void dxgi_factory_unlock(const struct dxgi_factory *factory)
{
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    (void)factory;
    dxgi_unlock();
#else
#ifdef __LIBERNT__
    if (factory->driver_call)
    {
        LeaveCriticalSection(&dxgi_driver_call_cs);
        return;
    }
#endif
    wined3d_mutex_unlock();
#endif
}

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
static HRESULT dxgi_factory_init(struct dxgi_factory *factory, BOOL extended)
{
    factory->IWineDXGIFactory_iface.lpVtbl = &dxgi_factory_vtbl;
    factory->IDXGIFactoryMedia_iface.lpVtbl = &dxgi_factory_media_vtbl;
    factory->refcount = 1;
    dxgi_private_store_init(&factory->private_store);
    factory->extended = extended;
    return S_OK;
}

static HRESULT dxgi_factory_create_warp_adapter(unsigned int flags, REFIID iid, void **adapter)
{
    struct dxgi_adapter *adapter_object;
    struct dxgi_factory *factory;
    HRESULT hr;

    (void)flags;
    *adapter = NULL;
    if (!(factory = calloc(1, sizeof(*factory))))
        return E_OUTOFMEMORY;

    factory->IWineDXGIFactory_iface.lpVtbl = &dxgi_factory_vtbl;
    factory->IDXGIFactoryMedia_iface.lpVtbl = &dxgi_factory_media_vtbl;
    factory->refcount = 1;
    dxgi_private_store_init(&factory->private_store);
    factory->extended = TRUE;
    factory->software = TRUE;
    factory->null_driver = TRUE;
    dxgi_factory_read_uniqueness(factory);

    if (FAILED(hr = dxgi_adapter_create(factory, 0, &adapter_object)))
    {
        IWineDXGIFactory_Release(&factory->IWineDXGIFactory_iface);
        return hr;
    }

    hr = IWineDXGIAdapter_QueryInterface(&adapter_object->IWineDXGIAdapter_iface,
            iid, adapter);
    IWineDXGIAdapter_Release(&adapter_object->IWineDXGIAdapter_iface);
    IWineDXGIFactory_Release(&factory->IWineDXGIFactory_iface);
    return hr;
}

HRESULT WINAPI RosDxgiCreateNullAdapter(REFIID iid, void **adapter)
{
    TRACE("iid %s, adapter %p.\n", debugstr_guid(iid), adapter);

    if (!adapter)
        return DXGI_ERROR_INVALID_CALL;

    return dxgi_factory_create_warp_adapter(0, iid, adapter);
}

static HRESULT dxgi_create_software_module_adapter(HMODULE swrast, IDXGIAdapter **adapter)
{
    struct dxgi_adapter *adapter_object;
    struct dxgi_factory *factory;
    HMODULE owned;
    HRESULT hr;

    if (!adapter)
        return DXGI_ERROR_INVALID_CALL;
    *adapter = NULL;
    if (!swrast)
        return E_INVALIDARG;

    /* the adapter keeps the module loaded: device creation resolves the user-mode driver entry points from it */
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            (const WCHAR *)swrast, &owned))
        return HRESULT_FROM_WIN32(GetLastError());

    /* no kernel adapter of its own: same shape as the null software-rendering adapter, no LUID */
    if (!(factory = calloc(1, sizeof(*factory))))
    {
        FreeLibrary(owned);
        return E_OUTOFMEMORY;
    }
    factory->IWineDXGIFactory_iface.lpVtbl = &dxgi_factory_vtbl;
    factory->IDXGIFactoryMedia_iface.lpVtbl = &dxgi_factory_media_vtbl;
    factory->refcount = 1;
    dxgi_private_store_init(&factory->private_store);
    factory->extended = TRUE;
    factory->software = TRUE;
    /* A caller-supplied module is a real UMD, not the null driver's no-op path. */
    dxgi_factory_read_uniqueness(factory);

    if (FAILED(hr = dxgi_adapter_create(factory, 0, &adapter_object)))
    {
        IWineDXGIFactory_Release(&factory->IWineDXGIFactory_iface);
        FreeLibrary(owned);
        return hr;
    }
    adapter_object->software_module = owned;

    hr = IWineDXGIAdapter_QueryInterface(&adapter_object->IWineDXGIAdapter_iface,
            &IID_IDXGIAdapter, (void **)adapter);
    IWineDXGIAdapter_Release(&adapter_object->IWineDXGIAdapter_iface);
    IWineDXGIFactory_Release(&factory->IWineDXGIFactory_iface);
    return hr;
}
#else
#ifdef __LIBERNT__
static struct wined3d *dxgi_cached_wined3d;
static BOOL dxgi_wined3d_initialized;
/* Protected by the recursive WineD3D mutex. ICD pixel-format initialization
 * can call CreateDXGIFactory again while the outer factory probes WGL. */
static DWORD dxgi_wined3d_initializing_thread;

static void dxgi_init_cached_wined3d(void)
{
    unsigned int flags = WINED3D_NO3D;

    if (dxgi_wined3d_initialized)
        return;

    dxgi_wined3d_initializing_thread = GetCurrentThreadId();
    dxgi_cached_wined3d = wined3d_create(flags);
    dxgi_wined3d_initializing_thread = 0;
    dxgi_wined3d_initialized = dxgi_cached_wined3d != NULL;
}

static BOOL dxgi_is_icd_initializing(void)
{
    HMODULE module = GetModuleHandleW(L"opengl32.dll");
    BOOL (WINAPI *is_initializing)(void);

    if (!module)
        return FALSE;
    is_initializing = (void *)GetProcAddress(module, "RosOpenGLIsDriverInitializing");
    return is_initializing && is_initializing();
}
#endif

static HRESULT dxgi_factory_init(struct dxgi_factory *factory, BOOL extended)
{
    factory->IWineDXGIFactory_iface.lpVtbl = &dxgi_factory_vtbl;
#ifdef __LIBERNT__
    factory->IDXGIFactoryMedia_iface.lpVtbl = &dxgi_factory_media_vtbl;
#endif
    factory->refcount = 1;
    wined3d_private_store_init(&factory->private_store);

#ifdef __LIBERNT__
    /* A driver queries DXGI from inside its own entry points, possibly while
     * another thread holds the WineD3D lock and waits on this one, so its
     * uncached enumeration object is built without that lock. */
    if (dxgi_is_icd_initializing())
    {
        if (!(factory->wined3d = wined3d_create(WINED3D_NO3D)))
        {
            wined3d_private_store_cleanup(&factory->private_store);
            return DXGI_ERROR_UNSUPPORTED;
        }
        factory->driver_call = TRUE;
        factory->extended = extended;
        return S_OK;
    }
#endif
    dxgi_factory_lock(factory);
#ifdef __LIBERNT__
    if (dxgi_wined3d_initializing_thread == GetCurrentThreadId())
    {
        /* The ICD needs adapter metadata to finish loading. WGL cannot
         * create a hardware context yet. Build an uncached enumeration
         * object and let subsequent factories probe the completed ICD. */
        factory->wined3d = wined3d_create(WINED3D_NO3D);
    }
    else
    {
        dxgi_init_cached_wined3d();
        factory->wined3d = dxgi_cached_wined3d;
        if (factory->wined3d)
            wined3d_incref(factory->wined3d);
    }
#else
    factory->wined3d = wined3d_create(0);
#endif
    dxgi_factory_unlock(factory);
    if (!factory->wined3d)
    {
        wined3d_private_store_cleanup(&factory->private_store);
        return DXGI_ERROR_UNSUPPORTED;
    }

    factory->extended = extended;

    return S_OK;
}

#ifdef __LIBERNT__
static HRESULT dxgi_factory_init_software(struct dxgi_factory *factory, unsigned int flags)
{
    if (!(flags & WINED3D_NULL_DRIVER))
        return DXGI_ERROR_UNSUPPORTED;

    factory->IWineDXGIFactory_iface.lpVtbl = &dxgi_factory_vtbl;
#ifdef __LIBERNT__
    factory->IDXGIFactoryMedia_iface.lpVtbl = &dxgi_factory_media_vtbl;
#endif
    factory->refcount = 1;
    wined3d_private_store_init(&factory->private_store);

    dxgi_factory_lock(factory);
    factory->wined3d = wined3d_create(WINED3D_NO3D | flags);
    dxgi_factory_unlock(factory);
    if (!factory->wined3d)
    {
        wined3d_private_store_cleanup(&factory->private_store);
        return DXGI_ERROR_UNSUPPORTED;
    }

    factory->extended = TRUE;
    factory->software = TRUE;
    factory->null_driver = TRUE;
    dxgi_factory_read_uniqueness(factory);
    return S_OK;
}

static HRESULT dxgi_factory_create_warp_adapter(unsigned int flags, REFIID iid, void **adapter)
{
    struct dxgi_adapter *adapter_object;
    struct dxgi_factory *factory;
    HRESULT hr;

    *adapter = NULL;
    if (!(factory = calloc(1, sizeof(*factory))))
        return E_OUTOFMEMORY;

    if (FAILED(hr = dxgi_factory_init_software(factory, flags)))
    {
        free(factory);
        return hr;
    }

    if (FAILED(hr = dxgi_adapter_create(factory, 0, &adapter_object)))
    {
        IWineDXGIFactory_Release(&factory->IWineDXGIFactory_iface);
        return hr;
    }

    hr = IWineDXGIAdapter_QueryInterface(&adapter_object->IWineDXGIAdapter_iface,
            iid, adapter);
    IWineDXGIAdapter_Release(&adapter_object->IWineDXGIAdapter_iface);
    IWineDXGIFactory_Release(&factory->IWineDXGIFactory_iface);
    return hr;
}

HRESULT WINAPI RosDxgiCreateNullAdapter(REFIID iid, void **adapter)
{
    TRACE("iid %s, adapter %p.\n", debugstr_guid(iid), adapter);

    if (!adapter)
        return DXGI_ERROR_INVALID_CALL;

    return dxgi_factory_create_warp_adapter(WINED3D_NULL_DRIVER, iid, adapter);
}
#endif
#endif

#ifdef __LIBERNT__
BOOL WINAPI RosDxgiIsNullAdapter(IDXGIAdapter *iface)
{
    IWineDXGIAdapter *wine_adapter;
    struct dxgi_adapter *adapter;

    if (!iface)
        return FALSE;
    if (FAILED(IDXGIAdapter_QueryInterface(iface, &IID_IWineDXGIAdapter, (void **)&wine_adapter)))
        return FALSE;
    adapter = CONTAINING_RECORD(wine_adapter, struct dxgi_adapter, IWineDXGIAdapter_iface);
    IWineDXGIAdapter_Release(wine_adapter);
#if defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    if (adapter->software_module)
        return FALSE;
#endif
    return adapter->factory && adapter->factory->null_driver;
}

HMODULE WINAPI RosDxgiGetSoftwareModule(IDXGIAdapter *iface)
{
#if defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    IWineDXGIAdapter *wine_adapter;
    struct dxgi_adapter *adapter;

    if (!iface)
        return NULL;
    if (FAILED(IDXGIAdapter_QueryInterface(iface, &IID_IWineDXGIAdapter, (void **)&wine_adapter)))
        return NULL;
    adapter = CONTAINING_RECORD(wine_adapter, struct dxgi_adapter, IWineDXGIAdapter_iface);
    IWineDXGIAdapter_Release(wine_adapter);
    return adapter->software_module;
#else
    (void)iface;
    return NULL;
#endif
}
#endif

HRESULT dxgi_factory_create(REFIID riid, void **factory, BOOL extended, UINT flags)
{
    struct dxgi_factory *object;
    HRESULT hr;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    if (FAILED(hr = dxgi_factory_init(object, extended)))
    {
        WARN("Failed to initialize factory, hr %#lx.\n", hr);
        free(object);
        return hr;
    }

    object->creation_flags = flags;
    dxgi_factory_read_uniqueness(object);

    TRACE("Created factory %p.\n", object);

    hr = IWineDXGIFactory_QueryInterface(&object->IWineDXGIFactory_iface, riid, factory);
    IWineDXGIFactory_Release(&object->IWineDXGIFactory_iface);
    return hr;
}

HWND dxgi_factory_get_device_window(struct dxgi_factory *factory)
{
    dxgi_factory_lock(factory);

    if (!factory->device_window)
    {
        if (!(factory->device_window = CreateWindowA("static", "DXGI device window",
                WS_DISABLED, 0, 0, 0, 0, NULL, NULL, NULL, NULL)))
        {
            dxgi_factory_unlock(factory);
            ERR("Failed to create a window.\n");
            return NULL;
        }
        SetWindowPos(factory->device_window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        TRACE("Created device window %p for factory %p.\n", factory->device_window, factory);
    }

    dxgi_factory_unlock(factory);

    return factory->device_window;
}
