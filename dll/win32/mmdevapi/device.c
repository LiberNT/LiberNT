/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IMMDevice, IMMEndpoint and IMMDeviceCollection of the audio endpoints
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <devicetopology.h>
#include <dsound.h>
#include <strmif.h>
#include <uuids.h>

#include "endpoint.h"
#include "activate.h"

#define DEVICE_STATES (DEVICE_STATE_ACTIVE | DEVICE_STATE_DISABLED | DEVICE_STATE_NOTPRESENT | DEVICE_STATE_UNPLUGGED)

struct collection
{
    IMMDeviceCollection IMMDeviceCollection_iface;
    LONG references;
    UINT count;
    struct endpoint endpoints[ANYSIZE_ARRAY];
};

static MMDevice *device_from_interface(IMMDevice *iface)
{
    return CONTAINING_RECORD(iface, MMDevice, IMMDevice_iface);
}

static struct endpoint get_endpoint(const MMDevice *device)
{
    struct endpoint endpoint = { device->devguid, device->flow };

    return endpoint;
}

static HRESULT WINAPI device_QueryInterface(IMMDevice *iface, REFIID iid, void **object)
{
    MMDevice *device = device_from_interface(iface);

    if (!object)
        return E_POINTER;
    *object = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IMMDevice) || (device->calls && IsEqualIID(iid, &IID_CallDevice)))
        *object = &device->IMMDevice_iface;
    else if (IsEqualIID(iid, &IID_IMMEndpoint))
        *object = &device->IMMEndpoint_iface;
    else
        return E_NOINTERFACE;
    IMMDevice_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI device_AddRef(IMMDevice *iface)
{
    return InterlockedIncrement(&device_from_interface(iface)->references);
}

static ULONG WINAPI device_Release(IMMDevice *iface)
{
    MMDevice *device = device_from_interface(iface);
    ULONG references = InterlockedDecrement(&device->references);

    if (!references)
        free(device);
    return references;
}

static HRESULT activate_directsound(MMDevice *device, REFIID iid, void **object)
{
    const CLSID *class_id;
    IDirectSoundCapture *capture;
    IDirectSound *render;
    IUnknown *unknown;
    HRESULT hr;

    if (device->flow == eRender && IsEqualIID(iid, &IID_IDirectSound8))
        class_id = &CLSID_DirectSound8;
    else if (device->flow == eRender && IsEqualIID(iid, &IID_IDirectSound))
        class_id = &CLSID_DirectSound;
    else if (device->flow == eCapture && IsEqualIID(iid, &IID_IDirectSoundCapture))
        class_id = &CLSID_DirectSoundCapture8;
    else
        return E_NOINTERFACE;
    if (FAILED(hr = CoCreateInstance(class_id, NULL, CLSCTX_INPROC_SERVER, iid, (void **)&unknown)))
        return hr;
    if (device->flow == eRender)
    {
        render = (IDirectSound *)unknown;
        hr = IDirectSound_Initialize(render, &device->devguid);
    }
    else
    {
        capture = (IDirectSoundCapture *)unknown;
        hr = IDirectSoundCapture_Initialize(capture, &device->devguid);
    }
    if (FAILED(hr))
    {
        IUnknown_Release(unknown);
        return hr;
    }
    *object = unknown;
    return S_OK;
}

static HRESULT activate_filter(MMDevice *device, void **object)
{
    static const WCHAR property_name[] = L"DSGuid";
    IPersistPropertyBag *persist;
    IPropertyBag *bag;
    IBaseFilter *filter;
    HRESULT hr;

    if (device->flow != eRender)
        return E_NOINTERFACE;
    if (FAILED(hr = CoCreateInstance(&CLSID_DSoundRender, NULL, CLSCTX_INPROC_SERVER, &IID_IBaseFilter, (void **)&filter)))
        return hr;
    hr = IBaseFilter_QueryInterface(filter, &IID_IPersistPropertyBag, (void **)&persist);
    if (SUCCEEDED(hr))
    {
        if (SUCCEEDED(hr = guid_bag_create(property_name, &device->devguid, &bag)))
        {
            hr = IPersistPropertyBag_Load(persist, bag, NULL);
            IPropertyBag_Release(bag);
        }
        IPersistPropertyBag_Release(persist);
    }
    if (FAILED(hr))
    {
        IBaseFilter_Release(filter);
        return hr;
    }
    *object = filter;
    return S_OK;
}

static INIT_ONCE activator_once = INIT_ONCE_STATIC_INIT;
static IMMDeviceActivator *activator;

/* audioses.dll has the streams, the sessions and the volume of an endpoint */
static BOOL CALLBACK load_activator(INIT_ONCE *once, void *parameter, void **context)
{
    HRESULT (WINAPI *get_class_object)(REFCLSID, REFIID, void **);
    HMODULE module = LoadLibraryExW(L"audioses.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    IClassFactory *factory;
    HRESULT hr;

    if (!module)
        return FALSE;
    if ((get_class_object = (void *)GetProcAddress(module, "DllGetClassObject")))
    {
        if (SUCCEEDED(hr = get_class_object(&CLSID_AudioClientBinder, &IID_IClassFactory, (void **)&factory)))
        {
            hr = IClassFactory_CreateInstance(factory, NULL, &IID_IMMDeviceActivator, (void **)&activator);
            IClassFactory_Release(factory);
        }
        if (SUCCEEDED(hr))
            return TRUE;
        SetLastError(ERROR_PROC_NOT_FOUND);
    }
    FreeLibrary(module);
    return FALSE;
}

static HRESULT WINAPI device_Activate(IMMDevice *iface, REFIID iid, DWORD context, PROPVARIANT *params, void **object)
{
    MMDevice *device = device_from_interface(iface);
    struct endpoint endpoint = get_endpoint(device);

    if (!object)
        return E_POINTER;
    *object = NULL;

    if (IsEqualIID(iid, &IID_IDirectSound) || IsEqualIID(iid, &IID_IDirectSound8) ||
        IsEqualIID(iid, &IID_IDirectSoundCapture) || IsEqualIID(iid, &IID_IBaseFilter))
    {
        /* TODO: give DirectSound the session and the stream flags of DIRECTX_AUDIO_ACTIVATION_PARAMS */
        if (params && params->vt != VT_EMPTY && (params->vt != VT_BLOB || !params->blob.pBlobData ||
                                                 params->blob.cbSize != sizeof(DIRECTX_AUDIO_ACTIVATION_PARAMS)))
            return E_INVALIDARG;
        return IsEqualIID(iid, &IID_IBaseFilter) ? activate_filter(device, object) :
                                                   activate_directsound(device, iid, object);
    }
    if (IsEqualIID(iid, &IID_IAudioSystemEffectsPropertyStore))
        return effects_store_create(&endpoint, params, object);
    if (IsEqualIID(iid, &IID_IDeviceTopology))
    {
        if (params && params->vt != VT_EMPTY)
            return E_INVALIDARG;
        return reactos_device_topology_create(device, (IDeviceTopology **)object);
    }

    if (endpoint_get_state(&endpoint) != DEVICE_STATE_ACTIVE)
        return AUDCLNT_E_DEVICE_INVALIDATED;
    if (!InitOnceExecuteOnce(&activator_once, load_activator, NULL, NULL))
        return HRESULT_FROM_WIN32(GetLastError());
    return IMMDeviceActivator_Activate(activator, iid, iface, params, object);
}

static HRESULT WINAPI device_OpenPropertyStore(IMMDevice *iface, DWORD access, IPropertyStore **store)
{
    struct endpoint endpoint = get_endpoint(device_from_interface(iface));

    if (!store)
        return E_POINTER;
    return endpoint_open_store(&endpoint, access, store);
}

static HRESULT WINAPI device_GetId(IMMDevice *iface, LPWSTR *id)
{
    struct endpoint endpoint = get_endpoint(device_from_interface(iface));

    if (!id)
        return E_POINTER;
    if (!(*id = CoTaskMemAlloc(ENDPOINT_ID_LENGTH * sizeof(WCHAR))))
        return E_OUTOFMEMORY;
    endpoint_format_id(&endpoint, *id);
    return S_OK;
}

static HRESULT WINAPI device_GetState(IMMDevice *iface, DWORD *state)
{
    struct endpoint endpoint = get_endpoint(device_from_interface(iface));

    if (!state)
        return E_POINTER;
    *state = endpoint_get_state(&endpoint);
    return S_OK;
}

static const IMMDeviceVtbl device_vtbl =
{
    device_QueryInterface,
    device_AddRef,
    device_Release,
    device_Activate,
    device_OpenPropertyStore,
    device_GetId,
    device_GetState
};

static MMDevice *device_from_endpoint(IMMEndpoint *iface)
{
    return CONTAINING_RECORD(iface, MMDevice, IMMEndpoint_iface);
}

static HRESULT WINAPI endpoint_QueryInterface(IMMEndpoint *iface, REFIID iid, void **object)
{
    return IMMDevice_QueryInterface(&device_from_endpoint(iface)->IMMDevice_iface, iid, object);
}

static ULONG WINAPI endpoint_AddRef(IMMEndpoint *iface)
{
    return IMMDevice_AddRef(&device_from_endpoint(iface)->IMMDevice_iface);
}

static ULONG WINAPI endpoint_Release(IMMEndpoint *iface)
{
    return IMMDevice_Release(&device_from_endpoint(iface)->IMMDevice_iface);
}

static HRESULT WINAPI endpoint_GetDataFlow(IMMEndpoint *iface, EDataFlow *flow)
{
    if (!flow)
        return E_POINTER;
    *flow = device_from_endpoint(iface)->flow;
    return S_OK;
}

static const IMMEndpointVtbl endpoint_vtbl =
{
    endpoint_QueryInterface,
    endpoint_AddRef,
    endpoint_Release,
    endpoint_GetDataFlow
};

HRESULT device_create(const struct endpoint *endpoint, IMMDevice **result)
{
    MMDevice *device;

    *result = NULL;
    if (!(device = calloc(1, sizeof(*device))))
        return E_OUTOFMEMORY;
    device->IMMDevice_iface.lpVtbl = &device_vtbl;
    device->IMMEndpoint_iface.lpVtbl = &endpoint_vtbl;
    device->references = 1;
    device->devguid = endpoint->guid;
    device->flow = endpoint->flow;
    device->state = endpoint_get_state(endpoint);
    *result = &device->IMMDevice_iface;
    return S_OK;
}

void device_set_calls(IMMDevice *device)
{
    device_from_interface(device)->calls = TRUE;
}

static struct collection *collection_from_interface(IMMDeviceCollection *iface)
{
    return CONTAINING_RECORD(iface, struct collection, IMMDeviceCollection_iface);
}

static HRESULT WINAPI collection_QueryInterface(IMMDeviceCollection *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IMMDeviceCollection))
        return E_NOINTERFACE;
    IMMDeviceCollection_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI collection_AddRef(IMMDeviceCollection *iface)
{
    return InterlockedIncrement(&collection_from_interface(iface)->references);
}

static ULONG WINAPI collection_Release(IMMDeviceCollection *iface)
{
    struct collection *collection = collection_from_interface(iface);
    ULONG references = InterlockedDecrement(&collection->references);

    if (!references)
        free(collection);
    return references;
}

static HRESULT WINAPI collection_GetCount(IMMDeviceCollection *iface, UINT *count)
{
    if (!count)
        return E_POINTER;
    *count = collection_from_interface(iface)->count;
    return S_OK;
}

static HRESULT WINAPI collection_Item(IMMDeviceCollection *iface, UINT index, IMMDevice **device)
{
    struct collection *collection = collection_from_interface(iface);

    if (!device)
        return E_POINTER;
    *device = NULL;
    if (index >= collection->count)
        return E_INVALIDARG;
    return device_create(&collection->endpoints[index], device);
}

static const IMMDeviceCollectionVtbl collection_vtbl =
{
    collection_QueryInterface,
    collection_AddRef,
    collection_Release,
    collection_GetCount,
    collection_Item
};

HRESULT device_collection_create(EDataFlow flow, DWORD states, IMMDeviceCollection **result)
{
    struct collection *collection;
    struct endpoint_state *list;
    UINT count, i;
    HRESULT hr;

    if (!result)
        return E_POINTER;
    *result = NULL;
    if ((UINT)flow >= EDataFlow_enum_count || !states || (states & ~DEVICE_STATES))
        return E_INVALIDARG;
    if (FAILED(hr = endpoints_list(&list, &count)))
        return hr;
    if (!(collection = calloc(1, FIELD_OFFSET(struct collection, endpoints) + max(count, 1) * sizeof(struct endpoint))))
    {
        free(list);
        return E_OUTOFMEMORY;
    }
    collection->IMMDeviceCollection_iface.lpVtbl = &collection_vtbl;
    collection->references = 1;
    for (i = 0; i < count; i++)
    {
        if ((flow == eAll || flow == list[i].endpoint.flow) && (states & list[i].state))
            collection->endpoints[collection->count++] = list[i].endpoint;
    }
    free(list);
    *result = &collection->IMMDeviceCollection_iface;
    return S_OK;
}
