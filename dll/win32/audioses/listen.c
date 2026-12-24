/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Plays what a capture endpoint records, for "Listen to this device"
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <mmreg.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <libernt/audioenginehost.h>

#include "wine/debug.h"
#include "endpoint.h"
#include "backend.h"

WINE_DEFAULT_DEBUG_CHANNEL(mmdevapi);

#define LISTEN_BUFFER 2000000 /* 200 ms */
#define LISTEN_LEAD_MS 20
#define LISTEN_LIMIT_MS 100

static const PROPERTYKEY key_listen_target = { { 0x24dbb0fc, 0x9311, 0x4b3d, { 0x9c, 0xf0, 0x18, 0xff, 0x15, 0x56, 0x39, 0xd4 } }, 0 };

struct listener
{
    IMMNotificationClient IMMNotificationClient_iface;
    HANDLE changed;
    HANDLE recorded;
    IAudioClient *recorder;
    IAudioClient *player;
    IAudioCaptureClient *capture;
    IAudioRenderClient *render;
    WAVEFORMATEX *format;
    UINT32 size;
};

static HRESULT WINAPI notify_QueryInterface(IMMNotificationClient *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IMMNotificationClient))
        return E_NOINTERFACE;
    *object = iface;
    return S_OK;
}

static ULONG WINAPI notify_AddRef(IMMNotificationClient *iface)
{
    return 2;
}

static ULONG WINAPI notify_Release(IMMNotificationClient *iface)
{
    return 1;
}

static HRESULT signal_change(IMMNotificationClient *iface)
{
    SetEvent(CONTAINING_RECORD(iface, struct listener, IMMNotificationClient_iface)->changed);
    return S_OK;
}

static HRESULT WINAPI notify_OnDeviceStateChanged(IMMNotificationClient *iface, LPCWSTR id, DWORD state)
{
    return signal_change(iface);
}

static HRESULT WINAPI notify_OnDeviceAdded(IMMNotificationClient *iface, LPCWSTR id)
{
    return signal_change(iface);
}

static HRESULT WINAPI notify_OnDeviceRemoved(IMMNotificationClient *iface, LPCWSTR id)
{
    return signal_change(iface);
}

static HRESULT WINAPI notify_OnDefaultDeviceChanged(IMMNotificationClient *iface, EDataFlow flow, ERole role, LPCWSTR id)
{
    return flow == eRender && role == eConsole ? signal_change(iface) : S_OK;
}

static HRESULT WINAPI notify_OnPropertyValueChanged(IMMNotificationClient *iface, LPCWSTR id, const PROPERTYKEY key)
{
    return S_OK;
}

static const IMMNotificationClientVtbl notify_vtbl =
{
    notify_QueryInterface,
    notify_AddRef,
    notify_Release,
    notify_OnDeviceStateChanged,
    notify_OnDeviceAdded,
    notify_OnDeviceRemoved,
    notify_OnDefaultDeviceChanged,
    notify_OnPropertyValueChanged
};

static HRESULT find_player(IMMDeviceEnumerator *enumerator, IMMDevice *source, IMMDevice **device)
{
    IPropertyStore *store;
    PROPVARIANT target;
    HRESULT hr;

    if (FAILED(hr = IMMDevice_OpenPropertyStore(source, STGM_READ, &store)))
        return hr;
    PropVariantInit(&target);
    hr = IPropertyStore_GetValue(store, &key_listen_target, &target);
    IPropertyStore_Release(store);
    if (FAILED(hr))
        return hr;
    if (target.vt == VT_LPWSTR && target.pwszVal[0])
        hr = IMMDeviceEnumerator_GetDevice(enumerator, target.pwszVal, device);
    else
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, device);
    PropVariantClear(&target);
    return hr;
}

static void name_session(IMMDevice *player, IMMDevice *source, const GUID *session)
{
    IAudioSessionManager *manager;
    IAudioSessionControl *control;
    IPropertyStore *store;
    PROPVARIANT name;

    if (FAILED(IMMDevice_OpenPropertyStore(source, STGM_READ, &store)))
        return;
    PropVariantInit(&name);
    IPropertyStore_GetValue(store, &key_friendly_name, &name);
    IPropertyStore_Release(store);
    if (name.vt == VT_LPWSTR && SUCCEEDED(IMMDevice_Activate(player, &IID_IAudioSessionManager, CLSCTX_INPROC_SERVER, NULL, (void **)&manager)))
    {
        if (SUCCEEDED(IAudioSessionManager_GetAudioSessionControl(manager, session, 0, &control)))
        {
            IAudioSessionControl_SetDisplayName(control, name.pwszVal, NULL);
            IAudioSessionControl_Release(control);
        }
        IAudioSessionManager_Release(manager);
    }
    PropVariantClear(&name);
}

static void close_streams(struct listener *listener)
{
    if (listener->player)
        IAudioClient_Stop(listener->player);
    if (listener->recorder)
        IAudioClient_Stop(listener->recorder);
    if (listener->render)
        IAudioRenderClient_Release(listener->render);
    if (listener->capture)
        IAudioCaptureClient_Release(listener->capture);
    if (listener->player)
        IAudioClient_Release(listener->player);
    if (listener->recorder)
        IAudioClient_Release(listener->recorder);
    CoTaskMemFree(listener->format);
    listener->render = NULL;
    listener->capture = NULL;
    listener->player = listener->recorder = NULL;
    listener->format = NULL;
}

static HRESULT write_silence(struct listener *listener, UINT32 milliseconds)
{
    UINT32 frames = min(listener->format->nSamplesPerSec * milliseconds / 1000, listener->size);
    BYTE *data;
    HRESULT hr;

    if (SUCCEEDED(hr = IAudioRenderClient_GetBuffer(listener->render, frames, &data)))
        hr = IAudioRenderClient_ReleaseBuffer(listener->render, frames, AUDCLNT_BUFFERFLAGS_SILENT);
    return hr;
}

static HRESULT open_streams(struct listener *listener, IMMDeviceEnumerator *enumerator, const WCHAR *id, const GUID *session)
{
    IMMDevice *source = NULL, *target = NULL;
    HRESULT hr;

    hr = IMMDeviceEnumerator_GetDevice(enumerator, id, &source);
    if (SUCCEEDED(hr))
        hr = find_player(enumerator, source, &target);
    if (SUCCEEDED(hr))
        hr = IMMDevice_Activate(source, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&listener->recorder);
    if (SUCCEEDED(hr))
        hr = IMMDevice_Activate(target, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&listener->player);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetMixFormat(listener->player, &listener->format);
    if (SUCCEEDED(hr))
        hr = IAudioClient_Initialize(listener->player, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_NOPERSIST, LISTEN_BUFFER, 0,
                                     listener->format, session);
    if (SUCCEEDED(hr))
        hr = IAudioClient_Initialize(listener->recorder, AUDCLNT_SHAREMODE_SHARED,
                                     AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_NOPERSIST,
                                     LISTEN_BUFFER, 0, listener->format, NULL);
    if (SUCCEEDED(hr))
        hr = IAudioClient_SetEventHandle(listener->recorder, listener->recorded);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetBufferSize(listener->player, &listener->size);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetService(listener->player, &IID_IAudioRenderClient, (void **)&listener->render);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetService(listener->recorder, &IID_IAudioCaptureClient, (void **)&listener->capture);
    if (SUCCEEDED(hr))
    {
        name_session(target, source, session);
        hr = write_silence(listener, LISTEN_LEAD_MS);
    }
    if (SUCCEEDED(hr))
        hr = IAudioClient_Start(listener->player);
    if (SUCCEEDED(hr))
        hr = IAudioClient_Start(listener->recorder);
    if (source)
        IMMDevice_Release(source);
    if (target)
        IMMDevice_Release(target);
    if (FAILED(hr))
        close_streams(listener);
    return hr;
}

static HRESULT play_recorded(struct listener *listener)
{
    const UINT32 limit = listener->format->nSamplesPerSec * LISTEN_LIMIT_MS / 1000;
    UINT32 frames, padding;
    BYTE *input, *output;
    DWORD flags;
    HRESULT hr;

    while ((hr = IAudioCaptureClient_GetBuffer(listener->capture, &input, &frames, &flags, NULL, NULL)) == S_OK)
    {
        if (SUCCEEDED(hr = IAudioClient_GetCurrentPadding(listener->player, &padding)) && !padding)
        {
            if (SUCCEEDED(hr = write_silence(listener, LISTEN_LEAD_MS)))
                hr = IAudioClient_GetCurrentPadding(listener->player, &padding);
        }
        if (SUCCEEDED(hr) && padding <= limit && frames <= listener->size - padding &&
            SUCCEEDED(hr = IAudioRenderClient_GetBuffer(listener->render, frames, &output)))
        {
            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT))
                memcpy(output, input, (SIZE_T)frames * listener->format->nBlockAlign);
            hr = IAudioRenderClient_ReleaseBuffer(listener->render, frames, flags & AUDCLNT_BUFFERFLAGS_SILENT);
        }
        IAudioCaptureClient_ReleaseBuffer(listener->capture, frames);
        if (FAILED(hr))
            return hr;
    }
    return hr;
}

HRESULT WINAPI ReactOSAudioListen(const GUID *endpoint_guid, const HANDLE stop[2])
{
    struct endpoint endpoint = { *endpoint_guid, eCapture };
    struct listener listener = { { &notify_vtbl } };
    IMMDeviceEnumerator *enumerator = NULL;
    WCHAR id[ENDPOINT_ID_LENGTH];
    HANDLE waits[4];
    DWORD wait;
    HRESULT hr;

    endpoint_format_id(&endpoint, id);
    if (FAILED(hr = CoInitializeEx(NULL, COINIT_MULTITHREADED)))
        return hr;
    listener.changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    listener.recorded = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!listener.changed || !listener.recorded)
        hr = E_OUTOFMEMORY;
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    if (SUCCEEDED(hr))
        hr = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(enumerator, &listener.IMMNotificationClient_iface);
    if (SUCCEEDED(hr))
    {
        waits[0] = stop[0];
        waits[1] = stop[1];
        waits[2] = listener.changed;
        waits[3] = listener.recorded;
        do
        {
            if (!listener.render && FAILED(hr = open_streams(&listener, enumerator, id, endpoint_guid)))
                WARN("Cannot listen to %s: 0x%08lx\n", debugstr_w(id), hr);
            wait = WaitForMultipleObjects(ARRAYSIZE(waits), waits, FALSE, INFINITE);
            if (wait == WAIT_OBJECT_0 + 2 || (wait == WAIT_OBJECT_0 + 3 && listener.render && FAILED(play_recorded(&listener))))
                close_streams(&listener);
        }
        while (wait == WAIT_OBJECT_0 + 2 || wait == WAIT_OBJECT_0 + 3);
        close_streams(&listener);
        IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(enumerator, &listener.IMMNotificationClient_iface);
        hr = S_OK;
    }
    if (enumerator)
        IMMDeviceEnumerator_Release(enumerator);
    if (listener.changed)
        CloseHandle(listener.changed);
    if (listener.recorded)
        CloseHandle(listener.recorded);
    CoUninitialize();
    return hr;
}
