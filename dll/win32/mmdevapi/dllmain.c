/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entry points of mmdevapi.dll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>

#include "endpoint.h"
#include "backend.h"

struct activation
{
    IActivateAudioInterfaceAsyncOperation IActivateAudioInterfaceAsyncOperation_iface;
    LONG references;
    IActivateAudioInterfaceCompletionHandler *handler;
    IUnknown *object;
    HRESULT result;
    LONG complete;
};

/* Two device interface classes stand for the default endpoints */
static const GUID render_class = { 0xe6327cad, 0xdcec, 0x4949, { 0xae, 0x8a, 0x99, 0x1e, 0x97, 0x6a, 0x79, 0xd2 } };
static const GUID capture_class = { 0x2eef81be, 0x33fa, 0x4800, { 0x96, 0x70, 0x1c, 0xd4, 0x74, 0x97, 0x2c, 0x3f } };

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(instance);
    else if (reason == DLL_PROCESS_DETACH)
        reactos_audio_sessions_shutdown();
    return TRUE;
}

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IClassFactory))
        return E_NOINTERFACE;
    *object = iface;
    return S_OK;
}

/* The factory is static */
static ULONG WINAPI factory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI factory_Release(IClassFactory *iface)
{
    return 1;
}

static HRESULT WINAPI factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    return outer ? CLASS_E_NOAGGREGATION : enumerator_create(iid, object);
}

static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock)
{
    return S_OK;
}

static const IClassFactoryVtbl factory_vtbl =
{
    factory_QueryInterface,
    factory_AddRef,
    factory_Release,
    factory_CreateInstance,
    factory_LockServer
};

static IClassFactory enumerator_factory = { &factory_vtbl };

HRESULT WINAPI DllGetClassObject(REFCLSID class_id, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualCLSID(class_id, &CLSID_MMDeviceEnumerator))
        return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&enumerator_factory, iid, object);
}

static struct activation *activation_from_interface(IActivateAudioInterfaceAsyncOperation *iface)
{
    return CONTAINING_RECORD(iface, struct activation, IActivateAudioInterfaceAsyncOperation_iface);
}

static HRESULT WINAPI activation_QueryInterface(IActivateAudioInterfaceAsyncOperation *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IActivateAudioInterfaceAsyncOperation) &&
        !IsEqualIID(iid, &IID_IAgileObject))
        return E_NOINTERFACE;
    IActivateAudioInterfaceAsyncOperation_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI activation_AddRef(IActivateAudioInterfaceAsyncOperation *iface)
{
    return InterlockedIncrement(&activation_from_interface(iface)->references);
}

static ULONG WINAPI activation_Release(IActivateAudioInterfaceAsyncOperation *iface)
{
    struct activation *activation = activation_from_interface(iface);
    ULONG references = InterlockedDecrement(&activation->references);

    if (references)
        return references;
    if (activation->object)
        IUnknown_Release(activation->object);
    IActivateAudioInterfaceCompletionHandler_Release(activation->handler);
    free(activation);
    return 0;
}

static HRESULT WINAPI activation_GetActivateResult(IActivateAudioInterfaceAsyncOperation *iface, HRESULT *result, IUnknown **object)
{
    struct activation *activation = activation_from_interface(iface);

    if (!result || !object)
        return E_POINTER;
    *object = NULL;
    if (!ReadAcquire(&activation->complete))
        return E_ILLEGAL_METHOD_CALL;
    *result = activation->result;
    if ((*object = activation->object))
        IUnknown_AddRef(*object);
    return S_OK;
}

static const IActivateAudioInterfaceAsyncOperationVtbl activation_vtbl =
{
    activation_QueryInterface,
    activation_AddRef,
    activation_Release,
    activation_GetActivateResult
};

static DWORD WINAPI finish_activation(void *context)
{
    struct activation *activation = context;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    WriteRelease(&activation->complete, TRUE);
    IActivateAudioInterfaceCompletionHandler_ActivateCompleted(activation->handler,
                                                               &activation->IActivateAudioInterfaceAsyncOperation_iface);
    IActivateAudioInterfaceAsyncOperation_Release(&activation->IActivateAudioInterfaceAsyncOperation_iface);
    if (SUCCEEDED(hr))
        CoUninitialize();
    return 0;
}

static HRESULT activate_path(const WCHAR *path, REFIID iid, PROPVARIANT *params, void **object)
{
    IMMDeviceEnumerator *enumerator;
    IMMDevice *device = NULL;
    GUID class_id;
    HRESULT hr;

    if (FAILED(hr = enumerator_create(&IID_IMMDeviceEnumerator, (void **)&enumerator)))
        return hr;
    /* TODO: VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, and paths of device interfaces */
    if (FAILED(CLSIDFromString(path, &class_id)))
        hr = IMMDeviceEnumerator_GetDevice(enumerator, path, &device);
    else if (IsEqualGUID(&class_id, &render_class))
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eMultimedia, &device);
    else if (IsEqualGUID(&class_id, &capture_class))
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eCapture, eMultimedia, &device);
    else
        hr = E_NOTFOUND;
    if (SUCCEEDED(hr))
    {
        hr = IMMDevice_Activate(device, iid, CLSCTX_INPROC_SERVER, params, object);
        IMMDevice_Release(device);
    }
    IMMDeviceEnumerator_Release(enumerator);
    return hr;
}

HRESULT WINAPI ActivateAudioInterfaceAsync(LPCWSTR path, REFIID iid, PROPVARIANT *params,
                                           IActivateAudioInterfaceCompletionHandler *handler,
                                           IActivateAudioInterfaceAsyncOperation **operation)
{
    struct activation *activation;
    IAgileObject *agile;
    HANDLE thread;

    if (!path || !handler || !operation)
        return E_POINTER;
    *operation = NULL;
    if (FAILED(IActivateAudioInterfaceCompletionHandler_QueryInterface(handler, &IID_IAgileObject, (void **)&agile)))
        return E_ILLEGAL_METHOD_CALL;
    IAgileObject_Release(agile);
    if (!(activation = calloc(1, sizeof(*activation))))
        return E_OUTOFMEMORY;
    activation->IActivateAudioInterfaceAsyncOperation_iface.lpVtbl = &activation_vtbl;
    activation->references = 2; /* the caller's and the thread's */
    activation->handler = handler;
    IActivateAudioInterfaceCompletionHandler_AddRef(handler);
    activation->result = activate_path(path, iid, params, (void **)&activation->object);
    if (!(thread = CreateThread(NULL, 0, finish_activation, activation, 0, NULL)))
    {
        activation->references = 1;
        IActivateAudioInterfaceAsyncOperation_Release(&activation->IActivateAudioInterfaceAsyncOperation_iface);
        return E_OUTOFMEMORY;
    }
    CloseHandle(thread);
    *operation = &activation->IActivateAudioInterfaceAsyncOperation_iface;
    return S_OK;
}
