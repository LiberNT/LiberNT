/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entry points of audioses.dll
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
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <devicetopology.h>
#include <spatialaudioclient.h>
#include <activation.h>
#include <ks.h>
#include <ksmedia.h>

#include "endpoint.h"
#include "ksdevice.h"
#include "activate.h"
#include "backend.h"
#include "services.h"

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(instance);
    else if (reason == DLL_PROCESS_DETACH)
        reactos_audio_sessions_shutdown();
    return TRUE;
}

static HRESULT WINAPI activator_QueryInterface(IMMDeviceActivator *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IMMDeviceActivator))
        return E_NOINTERFACE;
    *object = iface;
    return S_OK;
}

/* The activator and its factory are static */
static ULONG WINAPI activator_AddRef(IMMDeviceActivator *iface)
{
    return 2;
}

static ULONG WINAPI activator_Release(IMMDeviceActivator *iface)
{
    return 1;
}

static HRESULT get_endpoint(IMMDevice *device, struct endpoint *endpoint)
{
    EDataFlow flow;
    HRESULT hr;
    DWORD index;
    LPWSTR id;

    if (FAILED(hr = IMMDevice_GetId(device, &id)))
        return hr;
    hr = endpoint_parse_id(id, endpoint) ? S_OK : E_INVALIDARG;
    CoTaskMemFree(id);
    /* mmdevapi.dll found the endpoint active; the devices that this library knows may be older */
    if (SUCCEEDED(hr) && (!endpoint_find_device(&endpoint->guid, &flow, &index) || ks_endpoint_state(flow, index) != DEVICE_STATE_ACTIVE))
        ks_refresh_endpoints();
    return hr;
}

static HRESULT WINAPI activator_Activate(IMMDeviceActivator *iface, REFIID iid, IMMDevice *device, PROPVARIANT *params, void **object)
{
    BOOL has_params = params && params->vt != VT_EMPTY;
    struct endpoint endpoint;
    IUnknown *created = NULL;
    HRESULT hr;

    if (!object || !device)
        return E_POINTER;
    *object = NULL;
    if (FAILED(hr = get_endpoint(device, &endpoint)))
        return hr;
    if (IsEqualIID(iid, &IID_IAudioClient) || IsEqualIID(iid, &IID_IAudioClient2) || IsEqualIID(iid, &IID_IAudioClient3))
        /* TODO: process loopback, AUDIOCLIENT_ACTIVATION_PARAMS */
        hr = AudioClient_Create(&endpoint, device, (IAudioClient **)&created);
    else if (IsEqualIID(iid, &IID_ISpatialAudioClient))
        hr = SpatialAudioClient_Create(device, (ISpatialAudioClient **)&created);
    else if (IsEqualIID(iid, &IID_IAudioEndpointVolume) || IsEqualIID(iid, &IID_IAudioEndpointVolumeEx))
        hr = has_params ? E_INVALIDARG : AudioEndpointVolume_Create(&endpoint, (IAudioEndpointVolumeEx **)&created);
    else if (IsEqualIID(iid, &IID_IAudioMeterInformation))
        hr = has_params ? E_INVALIDARG : AudioEndpointMeter_Create(device, (void **)&created);
    else if (IsEqualIID(iid, &IID_IAudioSessionManager) || IsEqualIID(iid, &IID_IAudioSessionManager2))
        hr = has_params ? E_INVALIDARG : AudioSessionManager_Create(device, (IAudioSessionManager2 **)&created);
    else
        return E_NOINTERFACE;
    if (FAILED(hr))
        return hr;
    hr = IUnknown_QueryInterface(created, iid, object);
    IUnknown_Release(created);
    return hr;
}

static const IMMDeviceActivatorVtbl activator_vtbl =
{
    activator_QueryInterface,
    activator_AddRef,
    activator_Release,
    activator_Activate
};

static IMMDeviceActivator device_activator = { &activator_vtbl };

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
    return outer ? CLASS_E_NOAGGREGATION : IMMDeviceActivator_QueryInterface(&device_activator, iid, object);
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

static IClassFactory activator_factory = { &factory_vtbl };

HRESULT WINAPI DllGetClassObject(REFCLSID class_id, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    /* TODO: {870AF99C-171D-4F9E-AF0D-E63DF40C2BC9}, with which programs choose the default endpoint */
    if (!IsEqualCLSID(class_id, &CLSID_AudioClientBinder))
        return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&activator_factory, iid, object);
}

HRESULT WINAPI DllGetActivationFactory(HSTRING class_id, IActivationFactory **factory)
{
    if (!factory)
        return E_POINTER;
    *factory = NULL;
    /* TODO: Windows.Media.Internal.AudioPolicyConfig, MediaManager and ActiveMediaAppManager */
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    /* Streams and sessions have threads in this library, and mmdevapi.dll keeps the activator */
    return S_FALSE;
}

#define CLASS_KEY L"Software\\Classes\\CLSID\\{41FCCC3A-1FA1-4949-953A-6EE61C46A4D1}"

static LSTATUS write_class_value(const WCHAR *key, const WCHAR *name, const WCHAR *text)
{
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, key, name, REG_SZ, text, (lstrlenW(text) + 1) * sizeof(WCHAR));
}

HRESULT WINAPI DllRegisterServer(void)
{
    WCHAR path[MAX_PATH];
    HMODULE module;
    LSTATUS error;
    DWORD length;

    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (const WCHAR *)DllRegisterServer, &module))
        return HRESULT_FROM_WIN32(GetLastError());
    length = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path))
        return E_FAIL;
    if ((error = write_class_value(CLASS_KEY, NULL, L"Microsoft.Audio.AudioClient Binder")) ||
        (error = write_class_value(CLASS_KEY L"\\InprocServer32", NULL, path)) ||
        (error = write_class_value(CLASS_KEY L"\\InprocServer32", L"ThreadingModel", L"Both")))
        return HRESULT_FROM_WIN32(error);
    return S_OK;
}

HRESULT WINAPI DllUnregisterServer(void)
{
    LSTATUS error = RegDeleteTreeW(HKEY_LOCAL_MACHINE, CLASS_KEY);

    return error == ERROR_FILE_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(error);
}
