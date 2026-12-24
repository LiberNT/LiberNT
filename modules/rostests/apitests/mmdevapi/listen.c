/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     "Listen to this device" plays a capture endpoint as long as its setting is on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#define COBJMACROS
#include <apitest.h>
#include <wchar.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <propsys.h>

#define LISTEN_SETTINGS { 0x24dbb0fc, 0x9311, 0x4b3d, { 0x9c, 0xf0, 0x18, 0xff, 0x15, 0x56, 0x39, 0xd4 } }
static const PROPERTYKEY listen_target = { LISTEN_SETTINGS, 0 };
static const PROPERTYKEY listen_enabled = { LISTEN_SETTINGS, 1 };

static WCHAR capture_guid[39];
static HANDLE created, active, inactive;
static IAudioSessionControl *listener;

static HRESULT WINAPI events_QueryInterface(IAudioSessionEvents *iface, REFIID iid, void **object)
{
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAudioSessionEvents))
        return E_NOINTERFACE;
    *object = iface;
    return S_OK;
}

static ULONG WINAPI events_AddRef(IAudioSessionEvents *iface)
{
    return 2;
}

static ULONG WINAPI events_Release(IAudioSessionEvents *iface)
{
    return 1;
}

static HRESULT WINAPI events_OnText(IAudioSessionEvents *iface, LPCWSTR text, LPCGUID context)
{
    return S_OK;
}

static HRESULT WINAPI events_OnSimpleVolumeChanged(IAudioSessionEvents *iface, float volume, BOOL mute, LPCGUID context)
{
    return S_OK;
}

static HRESULT WINAPI events_OnChannelVolumeChanged(IAudioSessionEvents *iface, DWORD count, float *volumes, DWORD channel, LPCGUID context)
{
    return S_OK;
}

static HRESULT WINAPI events_OnGroupingParamChanged(IAudioSessionEvents *iface, LPCGUID parameter, LPCGUID context)
{
    return S_OK;
}

static HRESULT WINAPI events_OnStateChanged(IAudioSessionEvents *iface, AudioSessionState state)
{
    SetEvent(state == AudioSessionStateActive ? active : inactive);
    return S_OK;
}

static HRESULT WINAPI events_OnSessionDisconnected(IAudioSessionEvents *iface, AudioSessionDisconnectReason reason)
{
    SetEvent(inactive);
    return S_OK;
}

static IAudioSessionEventsVtbl events_vtbl =
{
    events_QueryInterface, events_AddRef, events_Release, events_OnText, events_OnText, events_OnSimpleVolumeChanged,
    events_OnChannelVolumeChanged, events_OnGroupingParamChanged, events_OnStateChanged, events_OnSessionDisconnected
};
static IAudioSessionEvents events = { &events_vtbl };

static HRESULT WINAPI notification_QueryInterface(IAudioSessionNotification *iface, REFIID iid, void **object)
{
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAudioSessionNotification))
        return E_NOINTERFACE;
    *object = iface;
    return S_OK;
}

static ULONG WINAPI notification_AddRef(IAudioSessionNotification *iface)
{
    return 2;
}

static ULONG WINAPI notification_Release(IAudioSessionNotification *iface)
{
    return 1;
}

static BOOL is_listener(IAudioSessionControl *control)
{
    IAudioSessionControl2 *control2;
    WCHAR *id = NULL;
    BOOL match = FALSE;

    if (FAILED(IAudioSessionControl_QueryInterface(control, &IID_IAudioSessionControl2, (void **)&control2)))
        return FALSE;
    if (SUCCEEDED(IAudioSessionControl2_GetSessionIdentifier(control2, &id)))
        match = wcslen(id) > 38 && !_wcsicmp(id + wcslen(id) - 38, capture_guid);
    CoTaskMemFree(id);
    IAudioSessionControl2_Release(control2);
    return match;
}

static HRESULT WINAPI notification_OnSessionCreated(IAudioSessionNotification *iface, IAudioSessionControl *control)
{
    if (is_listener(control) && !InterlockedCompareExchangePointer((void **)&listener, control, NULL))
    {
        IAudioSessionControl_AddRef(control);
        SetEvent(created);
    }
    return S_OK;
}

static IAudioSessionNotificationVtbl notification_vtbl =
{
    notification_QueryInterface, notification_AddRef, notification_Release, notification_OnSessionCreated
};
static IAudioSessionNotification notification = { &notification_vtbl };

static void write_setting(IPropertyStore *store, const PROPERTYKEY *key, const PROPVARIANT *value)
{
    HRESULT hr = IPropertyStore_SetValue(store, key, value);

    ok(hr == S_OK, "SetValue %lu: %#lx\n", key->pid, hr);
    hr = IPropertyStore_Commit(store);
    ok(hr == S_OK, "Commit %lu: %#lx\n", key->pid, hr);
}

static void switch_listening(IPropertyStore *store, BOOL enable)
{
    PROPVARIANT value;

    PropVariantInit(&value);
    value.vt = VT_BOOL;
    value.boolVal = enable ? VARIANT_TRUE : VARIANT_FALSE;
    write_setting(store, &listen_enabled, &value);
}

static void expect_state(const char *when, AudioSessionState expected)
{
    AudioSessionState state = (AudioSessionState)-1;
    HRESULT hr = IAudioSessionControl_GetState(listener, &state);

    ok(hr == S_OK, "%s: GetState %#lx\n", when, hr);
    ok(expected == AudioSessionStateActive ? state == expected : state != AudioSessionStateActive, "%s: state %d\n", when, state);
}

START_TEST(listen)
{
    IAudioSessionManager2 *manager = NULL;
    IAudioSessionEnumerator *sessions;
    IMMDeviceEnumerator *enumerator;
    IMMDevice *render = NULL, *capture = NULL;
    IPropertyStore *store = NULL;
    PROPVARIANT old_target, old_enabled, value;
    WCHAR *id;
    HRESULT hr;
    int count;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx: %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "MMDeviceEnumerator: %#lx\n", hr);
    if (FAILED(hr))
        return;
    IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &render);
    IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eCapture, eConsole, &capture);
    if (!render || !capture || FAILED(IMMDevice_OpenPropertyStore(capture, STGM_READWRITE, &store)))
    {
        skip("no endpoints whose settings can be changed\n");
        return;
    }
    IMMDevice_GetId(capture, &id);
    lstrcpynW(capture_guid, wcsrchr(id, '{'), ARRAYSIZE(capture_guid));
    CoTaskMemFree(id);
    created = CreateEventW(NULL, FALSE, FALSE, NULL);
    active = CreateEventW(NULL, FALSE, FALSE, NULL);
    inactive = CreateEventW(NULL, FALSE, FALSE, NULL);
    IPropertyStore_GetValue(store, &listen_target, &old_target);
    IPropertyStore_GetValue(store, &listen_enabled, &old_enabled);
    if (old_enabled.vt == VT_BOOL && old_enabled.boolVal)
    {
        skip("the user already listens to the device\n");
        return;
    }

    hr = IMMDevice_Activate(render, &IID_IAudioSessionManager2, CLSCTX_INPROC_SERVER, NULL, (void **)&manager);
    ok(hr == S_OK, "IAudioSessionManager2: %#lx\n", hr);
    hr = IAudioSessionManager2_RegisterSessionNotification(manager, &notification);
    ok(hr == S_OK, "RegisterSessionNotification: %#lx\n", hr);
    /* The notifications start with the first enumeration */
    hr = IAudioSessionManager2_GetSessionEnumerator(manager, &sessions);
    ok(hr == S_OK, "GetSessionEnumerator: %#lx\n", hr);
    IAudioSessionEnumerator_GetCount(sessions, &count);
    IAudioSessionEnumerator_Release(sessions);

    PropVariantInit(&value);
    write_setting(store, &listen_target, &value);
    switch_listening(store, TRUE);
    WaitForSingleObject(created, INFINITE);
    hr = IAudioSessionControl_RegisterAudioSessionNotification(listener, &events);
    ok(hr == S_OK, "RegisterAudioSessionNotification: %#lx\n", hr);
    for (;;)
    {
        AudioSessionState state;

        if (FAILED(IAudioSessionControl_GetState(listener, &state)) || state == AudioSessionStateActive)
            break;
        WaitForSingleObject(active, INFINITE);
    }
    expect_state("listening", AudioSessionStateActive);

    ResetEvent(inactive);
    switch_listening(store, FALSE);
    WaitForSingleObject(inactive, INFINITE);
    expect_state("not listening", AudioSessionStateInactive);

    IPropertyStore_SetValue(store, &listen_target, &old_target);
    IPropertyStore_SetValue(store, &listen_enabled, &old_enabled);
    IPropertyStore_Commit(store);
    PropVariantClear(&old_target);
    IAudioSessionControl_UnregisterAudioSessionNotification(listener, &events);
    IAudioSessionManager2_UnregisterSessionNotification(manager, &notification);
    IAudioSessionControl_Release(listener);
    IAudioSessionManager2_Release(manager);
    IPropertyStore_Release(store);
    IMMDevice_Release(render);
    IMMDevice_Release(capture);
    IMMDeviceEnumerator_Release(enumerator);
}
