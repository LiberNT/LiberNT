/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Controls, volumes, meter, events and manager of the audio sessions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <rpc.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <devicetopology.h>
#include <spatialaudioclient.h>

#include "endpoint.h"
#include "services.h"
#include "backend.h"
#include "sessions.h"

/* Windows makes these calls to its audio service, and the remote call refuses the null pointer */
#define NULL_REFERENCE HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER)

/* A writer of another thread or process holds a record only for a few copies */

struct event_client
{
    struct event_client *next;
    IAudioSessionEvents *events;
};

/* The registry holds the state of a session, so there is no copy of it here. One of each session in this process. */
struct audio_session
{
    UINT references;
    struct audio_session *next;
    struct reactos_audio_session_id id;
    IMMDevice *device;
    INT running;
    INT calls;
    struct event_client *clients;
};

/* What a program holds of a session. One that comes from a stream keeps the stream alive. */
struct session_control
{
    IAudioSessionControl2 IAudioSessionControl2_iface;
    ISimpleAudioVolume ISimpleAudioVolume_iface;
    IChannelAudioVolume IChannelAudioVolume_iface;
    IAudioMeterInformation IAudioMeterInformation_iface;
    UINT references;
    struct audio_session *session;
    IUnknown *owner;
    struct session_control **slot;
};

struct creation_client
{
    struct creation_client *next;
    IAudioSessionNotification *notification;
};

struct session_manager
{
    IAudioSessionManager2 IAudioSessionManager2_iface;
    LONG references;
    struct session_manager *next;
    IMMDevice *device;
    struct creation_client *clients;
};

struct session_list
{
    IAudioSessionEnumerator IAudioSessionEnumerator_iface;
    LONG references;
    int count;
    IAudioSessionControl *controls[ANYSIZE_ARRAY];
};

struct session_event
{
    enum session_event_kind kind;
    const WCHAR *text;
    const struct reactos_audio_session_snapshot *snapshot;
    DWORD channel;
    const GUID *grouping;
    AudioSessionState state;
    const GUID *context;
};

/* Protects the lists of sessions and managers, the references of sessions and controls, the clients and the running streams */
static SRWLOCK sessions_lock = SRWLOCK_INIT;
static struct audio_session *sessions;
static struct session_manager *managers;

static HRESULT copy_text(const WCHAR *text, WCHAR **copy)
{
    SIZE_T size = (lstrlenW(text) + 1) * sizeof(WCHAR);

    if (!(*copy = CoTaskMemAlloc(size)))
        return E_OUTOFMEMORY;
    CopyMemory(*copy, text, size);
    return S_OK;
}

static BOOL same_device(IMMDevice *left, IMMDevice *right)
{
    WCHAR *first, *second;
    BOOL same = FALSE;

    if (left == right)
        return TRUE;
    if (FAILED(IMMDevice_GetId(left, &first)))
        return FALSE;
    if (SUCCEEDED(IMMDevice_GetId(right, &second)))
    {
        same = !lstrcmpW(first, second);
        CoTaskMemFree(second);
    }
    CoTaskMemFree(first);
    return same;
}

static void call_events(IAudioSessionEvents *events, const struct session_event *event)
{
    const struct reactos_audio_session_snapshot *snapshot = event->snapshot;

    switch (event->kind)
    {
        case NAME_CHANGED:
            IAudioSessionEvents_OnDisplayNameChanged(events, event->text, event->context);
            break;
        case ICON_CHANGED:
            IAudioSessionEvents_OnIconPathChanged(events, event->text, event->context);
            break;
        case VOLUME_CHANGED:
            IAudioSessionEvents_OnSimpleVolumeChanged(events, snapshot->master_volume, snapshot->mute, event->context);
            break;
        case CHANNELS_CHANGED:
            IAudioSessionEvents_OnChannelVolumeChanged(events, snapshot->channel_count, (float *)snapshot->channel_volumes,
                                                       event->channel, event->context);
            break;
        case GROUPING_CHANGED:
            IAudioSessionEvents_OnGroupingParamChanged(events, event->grouping, event->context);
            break;
        case STATE_CHANGED:
            IAudioSessionEvents_OnStateChanged(events, event->state);
            break;
        case SESSION_CREATED:
            assert(FALSE);
            break;
    }
}

static void deliver_event(struct audio_session *session, const struct session_event *event)
{
    IAudioSessionEvents **targets = NULL;
    struct event_client *client;
    UINT count = 0, i = 0;

    AcquireSRWLockShared(&sessions_lock);
    for (client = session->clients; client; client = client->next)
        count++;
    if (count && (targets = malloc(count * sizeof(*targets))))
    {
        for (client = session->clients; client; client = client->next)
        {
            targets[i] = client->events;
            IAudioSessionEvents_AddRef(targets[i]);
            i++;
        }
        assert(i == count);
    }
    ReleaseSRWLockShared(&sessions_lock);
    if (!targets)
        return;
    for (i = 0; i < count; i++)
    {
        call_events(targets[i], event);
        IAudioSessionEvents_Release(targets[i]);
    }
    free(targets);
}

static void announce_event(struct audio_session *session, const struct session_event *event)
{
    struct shared_session_event *shared = calloc(1, sizeof(*shared));
    WCHAR *endpoint;

    if (!shared)
        return;
    if (FAILED(IMMDevice_GetId(session->device, &endpoint)))
    {
        free(shared);
        return;
    }
    lstrcpynW(shared->endpoint, endpoint, ARRAYSIZE(shared->endpoint));
    CoTaskMemFree(endpoint);
    shared->kind = event->kind;
    shared->id = session->id;
    if (event->text)
        lstrcpynW(shared->text, event->text, ARRAYSIZE(shared->text));
    if (event->snapshot)
    {
        shared->master = event->snapshot->master_volume;
        shared->mute = event->snapshot->mute;
        shared->levels = event->snapshot->channel_count;
        CopyMemory(shared->channel_levels, event->snapshot->channel_volumes, sizeof(shared->channel_levels));
    }
    shared->channel = event->channel;
    shared->state = event->state;
    if (event->grouping)
        shared->grouping = *event->grouping;
    if (event->context)
    {
        shared->context = *event->context;
        shared->has_context = TRUE;
    }
    session_notify_announce(shared);
    free(shared);
}

static void send_event(struct audio_session *session, const struct session_event *event)
{
    deliver_event(session, event);
    announce_event(session, event);
}

static struct session_control *control_from_interface(IAudioSessionControl2 *iface)
{
    return CONTAINING_RECORD(iface, struct session_control, IAudioSessionControl2_iface);
}

static struct audio_session *session_from_control(IAudioSessionControl2 *iface)
{
    return control_from_interface(iface)->session;
}

static HRESULT WINAPI control_QueryInterface(IAudioSessionControl2 *iface, REFIID iid, void **object)
{
    struct session_control *control = control_from_interface(iface);

    if (!object)
        return E_POINTER;
    *object = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IAudioSessionControl) || IsEqualIID(iid, &IID_IAudioSessionControl2))
        *object = &control->IAudioSessionControl2_iface;
    else if (IsEqualIID(iid, &IID_ISimpleAudioVolume))
        *object = &control->ISimpleAudioVolume_iface;
    else if (IsEqualIID(iid, &IID_IChannelAudioVolume))
        *object = &control->IChannelAudioVolume_iface;
    else if (IsEqualIID(iid, &IID_IAudioMeterInformation))
        *object = &control->IAudioMeterInformation_iface;
    else
        return E_NOINTERFACE;
    IAudioSessionControl2_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI control_AddRef(IAudioSessionControl2 *iface)
{
    ULONG references;

    AcquireSRWLockExclusive(&sessions_lock);
    references = ++control_from_interface(iface)->references;
    ReleaseSRWLockExclusive(&sessions_lock);
    return references;
}

static ULONG WINAPI control_Release(IAudioSessionControl2 *iface)
{
    struct session_control *control = control_from_interface(iface);
    ULONG references;

    /* A stream finds its control again through the slot, so the last reference goes under the lock */
    AcquireSRWLockExclusive(&sessions_lock);
    assert(control->references);
    references = --control->references;
    if (!references && control->slot)
        *control->slot = NULL;
    ReleaseSRWLockExclusive(&sessions_lock);
    if (references)
        return references;
    session_release(control->session);
    if (control->owner)
        IUnknown_Release(control->owner);
    free(control);
    return 0;
}

static HRESULT WINAPI control_GetState(IAudioSessionControl2 *iface, AudioSessionState *state)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!state)
        return NULL_REFERENCE;
    hr = reactos_audio_session_read(&session_from_control(iface)->id, 0, &snapshot);
    if (hr == AUDCLNT_E_DEVICE_INVALIDATED)
    {
        /* The process of the session is gone */
        *state = AudioSessionStateExpired;
        return S_OK;
    }
    if (SUCCEEDED(hr))
        *state = snapshot.state;
    return hr;
}

static HRESULT WINAPI control_GetDisplayName(IAudioSessionControl2 *iface, WCHAR **name)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!name)
        return E_POINTER;
    *name = NULL;
    if (FAILED(hr = reactos_audio_session_read(&session_from_control(iface)->id, 0, &snapshot)))
        return hr;
    return copy_text(snapshot.display_name, name);
}

static HRESULT set_text(struct audio_session *session, const WCHAR *text, BOOL icon, const GUID *context)
{
    struct reactos_audio_session_snapshot snapshot;
    struct session_event event = { icon ? ICON_CHANGED : NAME_CHANGED };
    HRESULT hr;

    /* Windows sends the text over a remote call */
    if (!text)
        return NULL_REFERENCE;
    if (FAILED(hr = reactos_audio_session_read(&session->id, 0, &snapshot)) ||
        FAILED(hr = reactos_audio_session_set_strings(&session->id, icon ? NULL : text, icon ? text : NULL)))
        return hr;
    if (lstrcmpW(icon ? snapshot.icon_path : snapshot.display_name, text))
    {
        event.text = text;
        event.context = context;
        send_event(session, &event);
    }
    return S_OK;
}

static HRESULT WINAPI control_SetDisplayName(IAudioSessionControl2 *iface, const WCHAR *name, const GUID *context)
{
    return set_text(session_from_control(iface), name, FALSE, context);
}

static HRESULT WINAPI control_GetIconPath(IAudioSessionControl2 *iface, WCHAR **path)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!path)
        return E_POINTER;
    *path = NULL;
    if (FAILED(hr = reactos_audio_session_read(&session_from_control(iface)->id, 0, &snapshot)))
        return hr;
    return copy_text(snapshot.icon_path, path);
}

static HRESULT WINAPI control_SetIconPath(IAudioSessionControl2 *iface, const WCHAR *path, const GUID *context)
{
    return set_text(session_from_control(iface), path, TRUE, context);
}

static HRESULT WINAPI control_GetGroupingParam(IAudioSessionControl2 *iface, GUID *grouping)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!grouping)
        return NULL_REFERENCE;
    if (SUCCEEDED(hr = reactos_audio_session_read(&session_from_control(iface)->id, 0, &snapshot)))
        *grouping = snapshot.grouping_param;
    return hr;
}

static HRESULT WINAPI control_SetGroupingParam(IAudioSessionControl2 *iface, const GUID *grouping, const GUID *context)
{
    struct audio_session *session = session_from_control(iface);
    struct reactos_audio_session_snapshot snapshot;
    struct session_event event = { GROUPING_CHANGED };
    HRESULT hr;

    if (!grouping)
        return NULL_REFERENCE;
    if (FAILED(hr = reactos_audio_session_read(&session->id, 0, &snapshot)) ||
        FAILED(hr = reactos_audio_session_set_grouping(&session->id, grouping)))
        return hr;
    if (!IsEqualGUID(&snapshot.grouping_param, grouping))
    {
        event.grouping = grouping;
        event.context = context;
        send_event(session, &event);
    }
    return S_OK;
}

static HRESULT WINAPI control_RegisterAudioSessionNotification(IAudioSessionControl2 *iface, IAudioSessionEvents *events)
{
    struct audio_session *session = session_from_control(iface);
    struct event_client *client;

    if (!events)
        return E_POINTER;
    if (!(client = malloc(sizeof(*client))))
        return E_OUTOFMEMORY;
    client->events = events;
    IAudioSessionEvents_AddRef(events);
    AcquireSRWLockExclusive(&sessions_lock);
    client->next = session->clients;
    session->clients = client;
    ReleaseSRWLockExclusive(&sessions_lock);
    session_notify_listen();
    return S_OK;
}

static HRESULT WINAPI control_UnregisterAudioSessionNotification(IAudioSessionControl2 *iface, IAudioSessionEvents *events)
{
    struct audio_session *session = session_from_control(iface);
    struct event_client **link, *client;

    if (!events)
        return E_POINTER;
    AcquireSRWLockExclusive(&sessions_lock);
    for (link = &session->clients; *link && (*link)->events != events; link = &(*link)->next)
        ;
    if ((client = *link))
        *link = client->next;
    ReleaseSRWLockExclusive(&sessions_lock);
    if (!client)
        return E_NOTFOUND;
    IAudioSessionEvents_Release(client->events);
    free(client);
    return S_OK;
}

/* The path of a program from the root of the object manager, which is what Windows puts into the identifiers */
static void get_program(const struct reactos_audio_session_snapshot *snapshot, WCHAR *path, DWORD length)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, snapshot->process_id);
    BOOL found = process && QueryFullProcessImageNameW(process, PROCESS_NAME_NATIVE, path, &length);

    if (process)
        CloseHandle(process);
    if (!found)
        lstrcpyW(path, snapshot->process_path);
}

/* The endpoint, the program and the session GUID; an instance adds the process */
static HRESULT get_identifier(struct audio_session *session, BOOL instance, WCHAR **identifier)
{
    struct reactos_audio_session_snapshot snapshot;
    WCHAR *endpoint, guid[39], *text, program[2 * MAX_PATH];
    SIZE_T length;
    HRESULT hr;

    if (!identifier)
        return E_POINTER;
    *identifier = NULL;
    if (FAILED(hr = reactos_audio_session_read(&session->id, 0, &snapshot)) || FAILED(hr = IMMDevice_GetId(session->device, &endpoint)))
        return hr;
    StringFromGUID2(&snapshot.session_guid, guid, ARRAYSIZE(guid));
    get_program(&snapshot, program, ARRAYSIZE(program));
    length = lstrlenW(endpoint) + lstrlenW(program) + ARRAYSIZE(guid) + 24;
    if ((text = CoTaskMemAlloc(length * sizeof(WCHAR))))
    {
        _snwprintf(text, length, instance ? L"%ls|%ls%%b%ls|1%%b%lu" : L"%ls|%ls%%b%ls", endpoint, program, guid,
                   snapshot.process_id);
        text[length - 1] = 0;
        *identifier = text;
    }
    CoTaskMemFree(endpoint);
    return text ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI control_GetSessionIdentifier(IAudioSessionControl2 *iface, WCHAR **identifier)
{
    return get_identifier(session_from_control(iface), FALSE, identifier);
}

static HRESULT WINAPI control_GetSessionInstanceIdentifier(IAudioSessionControl2 *iface, WCHAR **identifier)
{
    return get_identifier(session_from_control(iface), TRUE, identifier);
}

static HRESULT WINAPI control_GetProcessId(IAudioSessionControl2 *iface, DWORD *process)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!process)
        return E_POINTER;
    if (FAILED(hr = reactos_audio_session_read(&session_from_control(iface)->id, 0, &snapshot)))
        return hr;
    *process = snapshot.process_id;
    return S_OK;
}

static HRESULT WINAPI control_IsSystemSoundsSession(IAudioSessionControl2 *iface)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr = reactos_audio_session_read(&session_from_control(iface)->id, 0, &snapshot);

    if (FAILED(hr))
        return hr;
    /* TODO: play the system sounds in a session of their own */
    return snapshot.process_id ? S_FALSE : S_OK;
}

static HRESULT WINAPI control_SetDuckingPreference(IAudioSessionControl2 *iface, BOOL opt_out)
{
    /* Windows 11 lowers the session during a call either way */
    return S_OK;
}

static const IAudioSessionControl2Vtbl control_vtbl =
{
    control_QueryInterface,
    control_AddRef,
    control_Release,
    control_GetState,
    control_GetDisplayName,
    control_SetDisplayName,
    control_GetIconPath,
    control_SetIconPath,
    control_GetGroupingParam,
    control_SetGroupingParam,
    control_RegisterAudioSessionNotification,
    control_UnregisterAudioSessionNotification,
    control_GetSessionIdentifier,
    control_GetSessionInstanceIdentifier,
    control_GetProcessId,
    control_IsSystemSoundsSession,
    control_SetDuckingPreference
};

static struct session_control *control_from_simple(ISimpleAudioVolume *iface)
{
    return CONTAINING_RECORD(iface, struct session_control, ISimpleAudioVolume_iface);
}

static struct audio_session *session_from_simple(ISimpleAudioVolume *iface)
{
    return control_from_simple(iface)->session;
}

static HRESULT WINAPI simple_QueryInterface(ISimpleAudioVolume *iface, REFIID iid, void **object)
{
    return IAudioSessionControl2_QueryInterface(&control_from_simple(iface)->IAudioSessionControl2_iface, iid, object);
}

static ULONG WINAPI simple_AddRef(ISimpleAudioVolume *iface)
{
    return IAudioSessionControl2_AddRef(&control_from_simple(iface)->IAudioSessionControl2_iface);
}

static ULONG WINAPI simple_Release(ISimpleAudioVolume *iface)
{
    return IAudioSessionControl2_Release(&control_from_simple(iface)->IAudioSessionControl2_iface);
}

static void report_volume(struct audio_session *session, struct reactos_audio_session_snapshot *snapshot, const GUID *context)
{
    struct session_event event = { VOLUME_CHANGED };

    event.snapshot = snapshot;
    event.context = context;
    send_event(session, &event);
}

static HRESULT WINAPI simple_SetMasterVolume(ISimpleAudioVolume *iface, float level, const GUID *context)
{
    struct audio_session *session = session_from_simple(iface);
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!(level >= 0.0f && level <= 1.0f))
        return E_INVALIDARG;
    if (FAILED(hr = reactos_audio_session_read(&session->id, 0, &snapshot)) || snapshot.master_volume == level)
        return hr;
    if (FAILED(hr = reactos_audio_session_set_master(&session->id, level)))
        return hr;
    snapshot.master_volume = level;
    report_volume(session, &snapshot, context);
    return S_OK;
}

static HRESULT WINAPI simple_GetMasterVolume(ISimpleAudioVolume *iface, float *level)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!level)
        return NULL_REFERENCE;
    if (SUCCEEDED(hr = reactos_audio_session_read(&session_from_simple(iface)->id, 0, &snapshot)))
        *level = snapshot.master_volume;
    return hr;
}

static HRESULT WINAPI simple_SetMute(ISimpleAudioVolume *iface, BOOL mute, const GUID *context)
{
    struct audio_session *session = session_from_simple(iface);
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (FAILED(hr = reactos_audio_session_read(&session->id, 0, &snapshot)) || !snapshot.mute == !mute)
        return hr;
    if (FAILED(hr = reactos_audio_session_set_mute(&session->id, mute)))
        return hr;
    snapshot.mute = mute != FALSE;
    report_volume(session, &snapshot, context);
    return S_OK;
}

static HRESULT WINAPI simple_GetMute(ISimpleAudioVolume *iface, BOOL *mute)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!mute)
        return NULL_REFERENCE;
    if (SUCCEEDED(hr = reactos_audio_session_read(&session_from_simple(iface)->id, 0, &snapshot)))
        *mute = snapshot.mute;
    return hr;
}

static const ISimpleAudioVolumeVtbl simple_vtbl =
{
    simple_QueryInterface,
    simple_AddRef,
    simple_Release,
    simple_SetMasterVolume,
    simple_GetMasterVolume,
    simple_SetMute,
    simple_GetMute
};

static struct session_control *control_from_channels(IChannelAudioVolume *iface)
{
    return CONTAINING_RECORD(iface, struct session_control, IChannelAudioVolume_iface);
}

static struct audio_session *session_from_channels(IChannelAudioVolume *iface)
{
    return control_from_channels(iface)->session;
}

static HRESULT WINAPI channels_QueryInterface(IChannelAudioVolume *iface, REFIID iid, void **object)
{
    return IAudioSessionControl2_QueryInterface(&control_from_channels(iface)->IAudioSessionControl2_iface, iid, object);
}

static ULONG WINAPI channels_AddRef(IChannelAudioVolume *iface)
{
    return IAudioSessionControl2_AddRef(&control_from_channels(iface)->IAudioSessionControl2_iface);
}

static ULONG WINAPI channels_Release(IChannelAudioVolume *iface)
{
    return IAudioSessionControl2_Release(&control_from_channels(iface)->IAudioSessionControl2_iface);
}

static HRESULT WINAPI channels_GetChannelCount(IChannelAudioVolume *iface, UINT32 *count)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!count)
        return NULL_REFERENCE;
    if (SUCCEEDED(hr = reactos_audio_session_read(&session_from_channels(iface)->id, 0, &snapshot)))
        *count = snapshot.channel_count;
    return hr;
}

static HRESULT set_channels(struct audio_session *session, UINT32 count, const float *levels, DWORD channel, const GUID *context)
{
    struct reactos_audio_session_snapshot snapshot;
    struct session_event event = { CHANNELS_CHANGED };
    BOOL changed = FALSE;
    HRESULT hr;
    UINT32 i;

    if (FAILED(hr = reactos_audio_session_read(&session->id, 0, &snapshot)))
        return hr;
    if (channel == MAXDWORD ? count != snapshot.channel_count : channel >= snapshot.channel_count)
        return E_INVALIDARG;
    for (i = 0; i < count; i++)
    {
        UINT32 target = channel == MAXDWORD ? i : channel;

        if (!(levels[i] >= 0.0f && levels[i] <= 1.0f))
            return E_INVALIDARG;
        changed |= snapshot.channel_volumes[target] != levels[i];
        snapshot.channel_volumes[target] = levels[i];
    }
    if (!changed)
        return S_OK;
    hr = channel == MAXDWORD ? reactos_audio_session_set_channels(&session->id, count, levels) :
                               reactos_audio_session_set_channel(&session->id, channel, levels[0]);
    if (FAILED(hr))
        return hr;
    event.snapshot = &snapshot;
    event.channel = channel;
    event.context = context;
    send_event(session, &event);
    return S_OK;
}

static HRESULT WINAPI channels_SetChannelVolume(IChannelAudioVolume *iface, UINT32 channel, float level, const GUID *context)
{
    return channel == MAXDWORD ? E_INVALIDARG : set_channels(session_from_channels(iface), 1, &level, channel, context);
}

static HRESULT WINAPI channels_GetChannelVolume(IChannelAudioVolume *iface, UINT32 channel, float *level)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!level)
        return NULL_REFERENCE;
    if (FAILED(hr = reactos_audio_session_read(&session_from_channels(iface)->id, 0, &snapshot)))
        return hr;
    if (channel >= snapshot.channel_count)
        return E_INVALIDARG;
    *level = snapshot.channel_volumes[channel];
    return S_OK;
}

static HRESULT WINAPI channels_SetAllVolumes(IChannelAudioVolume *iface, UINT32 count, const float *levels, const GUID *context)
{
    return levels ? set_channels(session_from_channels(iface), count, levels, MAXDWORD, context) : NULL_REFERENCE;
}

static HRESULT WINAPI channels_GetAllVolumes(IChannelAudioVolume *iface, UINT32 count, float *levels)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr;

    if (!levels)
        return NULL_REFERENCE;
    if (FAILED(hr = reactos_audio_session_read(&session_from_channels(iface)->id, 0, &snapshot)))
        return hr;
    if (count != snapshot.channel_count)
        return E_INVALIDARG;
    CopyMemory(levels, snapshot.channel_volumes, count * sizeof(*levels));
    return S_OK;
}

static const IChannelAudioVolumeVtbl channels_vtbl =
{
    channels_QueryInterface,
    channels_AddRef,
    channels_Release,
    channels_GetChannelCount,
    channels_SetChannelVolume,
    channels_GetChannelVolume,
    channels_SetAllVolumes,
    channels_GetAllVolumes
};

static struct session_control *control_from_meter(IAudioMeterInformation *iface)
{
    return CONTAINING_RECORD(iface, struct session_control, IAudioMeterInformation_iface);
}

static struct audio_session *session_from_meter(IAudioMeterInformation *iface)
{
    return control_from_meter(iface)->session;
}

static HRESULT WINAPI meter_QueryInterface(IAudioMeterInformation *iface, REFIID iid, void **object)
{
    return IAudioSessionControl2_QueryInterface(&control_from_meter(iface)->IAudioSessionControl2_iface, iid, object);
}

static ULONG WINAPI meter_AddRef(IAudioMeterInformation *iface)
{
    return IAudioSessionControl2_AddRef(&control_from_meter(iface)->IAudioSessionControl2_iface);
}

static ULONG WINAPI meter_Release(IAudioMeterInformation *iface)
{
    return IAudioSessionControl2_Release(&control_from_meter(iface)->IAudioSessionControl2_iface);
}

static HRESULT WINAPI meter_GetPeakValue(IAudioMeterInformation *iface, float *peak)
{
    DWORD tick;
    HRESULT hr;

    if (!peak)
        return E_POINTER;
    hr = reactos_audio_session_read_peak(&session_from_meter(iface)->id, peak, &tick);
    /* A stream that stopped leaves its last value */
    if (SUCCEEDED(hr) && GetTickCount() - tick > 400)
        *peak = 0.0f;
    return hr;
}

static HRESULT WINAPI meter_GetMeteringChannelCount(IAudioMeterInformation *iface, UINT *count)
{
    return channels_GetChannelCount(&control_from_meter(iface)->IChannelAudioVolume_iface, count);
}

static HRESULT WINAPI meter_GetChannelsPeakValues(IAudioMeterInformation *iface, UINT32 count, float *peaks)
{
    UINT channels, i;
    float peak;
    HRESULT hr;

    if (!peaks)
        return E_POINTER;
    if (FAILED(hr = meter_GetMeteringChannelCount(iface, &channels)))
        return hr;
    if (count != channels)
        return E_INVALIDARG;
    if (FAILED(hr = meter_GetPeakValue(iface, &peak)))
        return hr;
    /* FIXME: every channel gets the peak of the loudest */
    for (i = 0; i < count; i++)
        peaks[i] = peak;
    return S_OK;
}

static HRESULT WINAPI meter_QueryHardwareSupport(IAudioMeterInformation *iface, DWORD *mask)
{
    if (!mask)
        return E_POINTER;
    *mask = 0;
    return S_OK;
}

static const IAudioMeterInformationVtbl meter_vtbl =
{
    meter_QueryInterface,
    meter_AddRef,
    meter_Release,
    meter_GetPeakValue,
    meter_GetMeteringChannelCount,
    meter_GetChannelsPeakValues,
    meter_QueryHardwareSupport
};

static HRESULT get_session(IMMDevice *device, const struct reactos_audio_session_id *id, struct audio_session **result)
{
    struct audio_session *session, *fresh;

    *result = NULL;
    if (!(fresh = calloc(1, sizeof(*fresh))))
        return E_OUTOFMEMORY;
    AcquireSRWLockExclusive(&sessions_lock);
    for (session = sessions; session; session = session->next)
    {
        if (session->id.slot == id->slot && IsEqualGUID(&session->id.instance_guid, &id->instance_guid))
            break;
    }
    if (session)
        session->references++;
    else
    {
        session = fresh;
        fresh = NULL;
        session->references = 1;
        session->id = *id;
        session->device = device;
        IMMDevice_AddRef(device);
        session->next = sessions;
        sessions = session;
    }
    ReleaseSRWLockExclusive(&sessions_lock);
    free(fresh);
    *result = session;
    return S_OK;
}

/* The caller holds the lock and gives a reference to the session and to the owner with a successful call */
static struct session_control *make_control(struct audio_session *session, IUnknown *owner, struct session_control **slot)
{
    struct session_control *control = calloc(1, sizeof(*control));

    if (!control)
        return NULL;
    control->IAudioSessionControl2_iface.lpVtbl = &control_vtbl;
    control->ISimpleAudioVolume_iface.lpVtbl = &simple_vtbl;
    control->IChannelAudioVolume_iface.lpVtbl = &channels_vtbl;
    control->IAudioMeterInformation_iface.lpVtbl = &meter_vtbl;
    control->references = 1;
    control->session = session;
    control->owner = owner;
    control->slot = slot;
    if (slot)
        *slot = control;
    session->references++;
    return control;
}

HRESULT session_get_control(struct audio_session *session, REFIID iid, void **object)
{
    struct session_control *control;
    HRESULT hr;

    *object = NULL;
    AcquireSRWLockExclusive(&sessions_lock);
    control = make_control(session, NULL, NULL);
    ReleaseSRWLockExclusive(&sessions_lock);
    if (!control)
        return E_OUTOFMEMORY;
    hr = IAudioSessionControl2_QueryInterface(&control->IAudioSessionControl2_iface, iid, object);
    IAudioSessionControl2_Release(&control->IAudioSessionControl2_iface);
    return hr;
}

HRESULT session_get_stream_control(struct audio_session *session, IUnknown *owner, struct session_control **slot, REFIID iid, void **object)
{
    struct session_control *control;
    BOOL made = FALSE;
    HRESULT hr;

    *object = NULL;
    IUnknown_AddRef(owner);
    AcquireSRWLockExclusive(&sessions_lock);
    if ((control = *slot))
        control->references++;
    else
        made = (control = make_control(session, owner, slot)) != NULL;
    ReleaseSRWLockExclusive(&sessions_lock);
    if (!made)
        IUnknown_Release(owner);
    if (!control)
        return E_OUTOFMEMORY;
    hr = IAudioSessionControl2_QueryInterface(&control->IAudioSessionControl2_iface, iid, object);
    IAudioSessionControl2_Release(&control->IAudioSessionControl2_iface);
    return hr;
}

static void report_new_session(struct audio_session *session)
{
    IAudioSessionNotification **targets = NULL;
    IAudioSessionControl *control = NULL;
    struct session_manager *manager;
    struct creation_client *client;
    UINT count = 0, i = 0;

    AcquireSRWLockShared(&sessions_lock);
    for (manager = managers; manager; manager = manager->next)
    {
        for (client = manager->clients; client; client = client->next)
            count++;
    }
    if (count && (targets = malloc(count * sizeof(*targets))))
    {
        for (manager = managers; manager; manager = manager->next)
        {
            if (!same_device(manager->device, session->device))
                continue;
            for (client = manager->clients; client; client = client->next)
            {
                targets[i] = client->notification;
                IAudioSessionNotification_AddRef(targets[i]);
                i++;
            }
        }
    }
    ReleaseSRWLockShared(&sessions_lock);
    if (i)
        session_get_control(session, &IID_IAudioSessionControl, (void **)&control);
    while (i--)
    {
        if (control)
            IAudioSessionNotification_OnSessionCreated(targets[i], control);
        IAudioSessionNotification_Release(targets[i]);
    }
    if (control)
        IAudioSessionControl_Release(control);
    free(targets);
}

static void deliver_new_session(const struct shared_session_event *event)
{
    struct session_manager *manager;
    struct audio_session *session;
    IMMDevice *device = NULL;
    WCHAR *endpoint;

    AcquireSRWLockShared(&sessions_lock);
    for (manager = managers; manager && !device; manager = manager->next)
    {
        if (!manager->clients || FAILED(IMMDevice_GetId(manager->device, &endpoint)))
            continue;
        if (!lstrcmpW(endpoint, event->endpoint))
        {
            device = manager->device;
            IMMDevice_AddRef(device);
        }
        CoTaskMemFree(endpoint);
    }
    ReleaseSRWLockShared(&sessions_lock);
    if (!device)
        return;
    if (SUCCEEDED(get_session(device, &event->id, &session)))
    {
        report_new_session(session);
        session_release(session);
    }
    IMMDevice_Release(device);
}

void session_deliver_event(const struct shared_session_event *shared)
{
    struct reactos_audio_session_snapshot snapshot;
    struct session_event event = { shared->kind };
    struct audio_session *session;

    if (shared->kind == SESSION_CREATED)
    {
        deliver_new_session(shared);
        return;
    }
    if (shared->kind < NAME_CHANGED || shared->kind > STATE_CHANGED)
        return;
    AcquireSRWLockExclusive(&sessions_lock);
    for (session = sessions; session; session = session->next)
    {
        if (session->id.slot == shared->id.slot && IsEqualGUID(&session->id.instance_guid, &shared->id.instance_guid))
        {
            session->references++;
            break;
        }
    }
    ReleaseSRWLockExclusive(&sessions_lock);
    if (!session)
        return;
    ZeroMemory(&snapshot, sizeof(snapshot));
    snapshot.master_volume = shared->master;
    snapshot.mute = shared->mute;
    snapshot.channel_count = shared->levels;
    CopyMemory(snapshot.channel_volumes, shared->channel_levels, sizeof(snapshot.channel_volumes));
    event.text = shared->text;
    event.snapshot = &snapshot;
    event.channel = shared->channel;
    event.grouping = &shared->grouping;
    event.state = shared->state;
    event.context = shared->has_context ? &shared->context : NULL;
    deliver_event(session, &event);
    session_release(session);
}

HRESULT session_open(IMMDevice *device, const GUID *guid, UINT32 channels, DWORD flags, struct audio_session **session)
{
    struct reactos_audio_session_snapshot snapshot;
    struct reactos_audio_session_id id;
    HRESULT hr;

    *session = NULL;
    if (FAILED(hr = reactos_audio_session_register_flags(device, guid ? guid : &GUID_NULL, channels, flags, &id, &snapshot)) ||
        FAILED(hr = get_session(device, &id, session)))
        return hr;
    if (snapshot.fresh)
    {
        struct session_event event = { SESSION_CREATED };

        report_new_session(*session);
        announce_event(*session, &event);
    }
    return S_OK;
}

void session_release(struct audio_session *session)
{
    struct audio_session **link;
    struct event_client *client;
    UINT references;

    AcquireSRWLockExclusive(&sessions_lock);
    assert(session->references);
    references = --session->references;
    if (!references)
    {
        for (link = &sessions; *link != session; link = &(*link)->next)
            assert(*link);
        *link = session->next;
    }
    ReleaseSRWLockExclusive(&sessions_lock);
    if (references)
        return;
    assert(!session->running);
    assert(!session->calls);
    while ((client = session->clients))
    {
        session->clients = client->next;
        IAudioSessionEvents_Release(client->events);
        free(client);
    }
    IMMDevice_Release(session->device);
    free(session);
}

/* What the user leaves to the other sounds during a call; Windows 11 takes 18 and 6 dB */
static float read_call_level(void)
{
    enum { DUCK_MUTE, DUCK_MOST, DUCK_HALF, DUCK_NOTHING };
    DWORD preference = DUCK_MOST, size = sizeof(preference);

    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Multimedia\\Audio", L"UserDuckingPreference", RRF_RT_REG_DWORD, NULL,
                 &preference, &size);
    return preference == DUCK_MUTE ? 0.0f : preference == DUCK_HALF ? 0.501187f : preference == DUCK_NOTHING ? 1.0f : 0.125893f;
}

static void change_call(struct audio_session *session, BOOL start)
{
    WCHAR *identifier;
    UINT32 count;

    if (FAILED(reactos_audio_session_set_call(&session->id, start, start ? read_call_level() : 1.0f, &count)) ||
        FAILED(get_identifier(session, TRUE, &identifier)))
        return;
    assert(!start || count);
    duck_notify_announce(identifier, start ? count : 0);
    CoTaskMemFree(identifier);
}

static void change_running(struct audio_session *session, BOOL start, BOOL call)
{
    struct session_event event = { STATE_CHANGED };
    BOOL changed, call_changed = FALSE;

    event.state = start ? AudioSessionStateActive : AudioSessionStateInactive;
    AcquireSRWLockExclusive(&sessions_lock);
    /* A stop on one thread can arrive before the start that it follows on another: the sum is right in the end */
    changed = start ? ++session->running == 1 : --session->running == 0;
    if (changed)
        reactos_audio_session_set_state(&session->id, event.state);
    if (call)
        call_changed = start ? ++session->calls == 1 : --session->calls == 0;
    ReleaseSRWLockExclusive(&sessions_lock);
    if (changed)
        send_event(session, &event);
    if (call_changed)
        change_call(session, start);
}

void session_stream_started(struct audio_session *session, BOOL call)
{
    change_running(session, TRUE, call);
}

void session_stream_stopped(struct audio_session *session, BOOL call)
{
    change_running(session, FALSE, call);
}

HRESULT session_get_levels(struct audio_session *session, LONG *generation, float *master, BOOL *mute, float *channels, UINT32 count)
{
    struct reactos_audio_session_snapshot snapshot;
    HRESULT hr = reactos_audio_session_read(&session->id, *generation, &snapshot);
    UINT32 i;

    if (hr != S_OK)
        return hr;
    *generation = snapshot.generation;
    *master = snapshot.master_volume;
    *mute = snapshot.mute;
    for (i = 0; i < count; i++)
        channels[i] = i < snapshot.channel_count ? snapshot.channel_volumes[i] : 1.0f;
    return S_OK;
}

UINT32 session_get_slot(const struct audio_session *session)
{
    return session->id.slot;
}

void session_report_peak(struct audio_session *session, float peak)
{
    reactos_audio_session_set_peak(&session->id, peak);
}

static struct session_list *list_from_interface(IAudioSessionEnumerator *iface)
{
    return CONTAINING_RECORD(iface, struct session_list, IAudioSessionEnumerator_iface);
}

static HRESULT WINAPI list_QueryInterface(IAudioSessionEnumerator *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAudioSessionEnumerator))
        return E_NOINTERFACE;
    IAudioSessionEnumerator_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI list_AddRef(IAudioSessionEnumerator *iface)
{
    return InterlockedIncrement(&list_from_interface(iface)->references);
}

static ULONG WINAPI list_Release(IAudioSessionEnumerator *iface)
{
    struct session_list *list = list_from_interface(iface);
    ULONG references = InterlockedDecrement(&list->references);
    int i;

    if (references)
        return references;
    /* The macro uses its argument twice */
    for (i = 0; i < list->count; i++)
        IAudioSessionControl_Release(list->controls[i]);
    free(list);
    return 0;
}

static HRESULT WINAPI list_GetCount(IAudioSessionEnumerator *iface, int *count)
{
    if (!count)
        return E_POINTER;
    *count = list_from_interface(iface)->count;
    return S_OK;
}

static HRESULT WINAPI list_GetSession(IAudioSessionEnumerator *iface, int index, IAudioSessionControl **control)
{
    struct session_list *list = list_from_interface(iface);

    if (!control)
        return E_POINTER;
    *control = NULL;
    if (index < 0 || index >= list->count)
        return E_INVALIDARG;
    *control = list->controls[index];
    IAudioSessionControl_AddRef(*control);
    return S_OK;
}

static const IAudioSessionEnumeratorVtbl list_vtbl = { list_QueryInterface, list_AddRef, list_Release, list_GetCount, list_GetSession };

static struct session_manager *manager_from_interface(IAudioSessionManager2 *iface)
{
    return CONTAINING_RECORD(iface, struct session_manager, IAudioSessionManager2_iface);
}

static HRESULT WINAPI manager_QueryInterface(IAudioSessionManager2 *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAudioSessionManager) && !IsEqualIID(iid, &IID_IAudioSessionManager2))
        return E_NOINTERFACE;
    IAudioSessionManager2_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI manager_AddRef(IAudioSessionManager2 *iface)
{
    return InterlockedIncrement(&manager_from_interface(iface)->references);
}

static ULONG WINAPI manager_Release(IAudioSessionManager2 *iface)
{
    struct session_manager *manager = manager_from_interface(iface), **link;
    ULONG references = InterlockedDecrement(&manager->references);
    struct creation_client *client;

    if (references)
        return references;
    AcquireSRWLockExclusive(&sessions_lock);
    for (link = &managers; *link != manager; link = &(*link)->next)
        assert(*link);
    *link = manager->next;
    ReleaseSRWLockExclusive(&sessions_lock);
    while ((client = manager->clients))
    {
        manager->clients = client->next;
        IAudioSessionNotification_Release(client->notification);
        free(client);
    }
    duck_notify_unregister_all(manager);
    IMMDevice_Release(manager->device);
    free(manager);
    return 0;
}

static HRESULT open_for_manager(struct session_manager *manager, const GUID *guid, REFIID iid, void **object)
{
    struct audio_session *session;
    IAudioClient *client;
    WAVEFORMATEX *format;
    UINT32 channels = 2;
    HRESULT hr;

    if (!object)
        return E_POINTER;
    *object = NULL;
    if (SUCCEEDED(IMMDevice_Activate(manager->device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&client)))
    {
        if (SUCCEEDED(IAudioClient_GetMixFormat(client, &format)))
        {
            channels = format->nChannels;
            CoTaskMemFree(format);
        }
        IAudioClient_Release(client);
    }
    if (FAILED(hr = session_open(manager->device, guid, channels, 0, &session)))
        return hr;
    hr = session_get_control(session, iid, object);
    session_release(session);
    return hr;
}

/* TODO: sessions across processes, AUDCLNT_STREAMFLAGS_CROSSPROCESS */
static HRESULT WINAPI manager_GetAudioSessionControl(IAudioSessionManager2 *iface, const GUID *guid, DWORD flags, IAudioSessionControl **control)
{
    return open_for_manager(manager_from_interface(iface), guid, &IID_IAudioSessionControl, (void **)control);
}

static HRESULT WINAPI manager_GetSimpleAudioVolume(IAudioSessionManager2 *iface, const GUID *guid, DWORD flags, ISimpleAudioVolume **volume)
{
    return open_for_manager(manager_from_interface(iface), guid, &IID_ISimpleAudioVolume, (void **)volume);
}

static HRESULT WINAPI manager_GetSessionEnumerator(IAudioSessionManager2 *iface, IAudioSessionEnumerator **enumerator)
{
    struct session_manager *manager = manager_from_interface(iface);
    struct reactos_audio_session_id *ids = NULL;
    struct audio_session *session;
    struct session_list *list;
    int count = 0, i;
    HRESULT hr;

    if (!enumerator)
        return E_POINTER;
    *enumerator = NULL;
    if (FAILED(hr = reactos_audio_session_enumerate(manager->device, &ids, &count)))
        return hr;
    if (!(list = calloc(1, FIELD_OFFSET(struct session_list, controls) + max(count, 1) * sizeof(list->controls[0]))))
    {
        free(ids);
        return E_OUTOFMEMORY;
    }
    list->IAudioSessionEnumerator_iface.lpVtbl = &list_vtbl;
    list->references = 1;
    for (i = 0; i < count && SUCCEEDED(hr); i++)
    {
        if (FAILED(hr = get_session(manager->device, &ids[i], &session)))
            break;
        if (SUCCEEDED(hr = session_get_control(session, &IID_IAudioSessionControl, (void **)&list->controls[list->count])))
            list->count++;
        session_release(session);
    }
    free(ids);
    if (FAILED(hr))
    {
        IAudioSessionEnumerator_Release(&list->IAudioSessionEnumerator_iface);
        return hr;
    }
    *enumerator = &list->IAudioSessionEnumerator_iface;
    return S_OK;
}

static HRESULT WINAPI manager_RegisterSessionNotification(IAudioSessionManager2 *iface, IAudioSessionNotification *notification)
{
    struct session_manager *manager = manager_from_interface(iface);
    struct creation_client *client;

    if (!notification)
        return E_POINTER;
    if (!(client = malloc(sizeof(*client))))
        return E_OUTOFMEMORY;
    client->notification = notification;
    IAudioSessionNotification_AddRef(notification);
    AcquireSRWLockExclusive(&sessions_lock);
    client->next = manager->clients;
    manager->clients = client;
    ReleaseSRWLockExclusive(&sessions_lock);
    session_notify_listen();
    return S_OK;
}

static HRESULT WINAPI manager_UnregisterSessionNotification(IAudioSessionManager2 *iface, IAudioSessionNotification *notification)
{
    struct session_manager *manager = manager_from_interface(iface);
    struct creation_client **link, *client;

    if (!notification)
        return E_POINTER;
    AcquireSRWLockExclusive(&sessions_lock);
    for (link = &manager->clients; *link && (*link)->notification != notification; link = &(*link)->next)
        ;
    if ((client = *link))
        *link = client->next;
    ReleaseSRWLockExclusive(&sessions_lock);
    if (!client)
        return E_NOTFOUND;
    IAudioSessionNotification_Release(client->notification);
    free(client);
    return S_OK;
}

/* Every client hears of every call, whatever the session is */
static HRESULT WINAPI manager_RegisterDuckNotification(IAudioSessionManager2 *iface, const WCHAR *session, IAudioVolumeDuckNotification *notification)
{
    return notification ? duck_notify_register(manager_from_interface(iface), notification) : E_POINTER;
}

static HRESULT WINAPI manager_UnregisterDuckNotification(IAudioSessionManager2 *iface, IAudioVolumeDuckNotification *notification)
{
    return notification ? duck_notify_unregister(manager_from_interface(iface), notification) : E_POINTER;
}

static const IAudioSessionManager2Vtbl manager_vtbl =
{
    manager_QueryInterface,
    manager_AddRef,
    manager_Release,
    manager_GetAudioSessionControl,
    manager_GetSimpleAudioVolume,
    manager_GetSessionEnumerator,
    manager_RegisterSessionNotification,
    manager_UnregisterSessionNotification,
    manager_RegisterDuckNotification,
    manager_UnregisterDuckNotification
};

HRESULT AudioSessionManager_Create(IMMDevice *device, IAudioSessionManager2 **result)
{
    struct session_manager *manager;

    *result = NULL;
    if (!(manager = calloc(1, sizeof(*manager))))
        return E_OUTOFMEMORY;
    manager->IAudioSessionManager2_iface.lpVtbl = &manager_vtbl;
    manager->references = 1;
    manager->device = device;
    IMMDevice_AddRef(device);
    AcquireSRWLockExclusive(&sessions_lock);
    manager->next = managers;
    managers = manager;
    ReleaseSRWLockExclusive(&sessions_lock);
    *result = &manager->IAudioSessionManager2_iface;
    return S_OK;
}
