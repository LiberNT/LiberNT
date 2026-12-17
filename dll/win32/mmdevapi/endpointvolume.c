/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IAudioEndpointVolumeEx and IAudioMeterInformation of an audio endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <assert.h>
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

#include "endpoint.h"
#include "activate.h"
#include "backend.h"
#include "volumecurve.h"

struct volume_client
{
    struct volume_client *next;
    IAudioEndpointVolumeCallback *callback;
};

struct endpoint_volume
{
    IAudioEndpointVolumeEx IAudioEndpointVolumeEx_iface;
    LONG references;
    struct endpoint_volume *next;
    GUID endpoint;
    struct reactos_endpoint_volume_state state;
    struct volume_client *clients;
};

struct endpoint_meter
{
    IAudioMeterInformation IAudioMeterInformation_iface;
    LONG references;
    IMMDevice *device;
};

/* Protects the list of objects, their clients, and a level between its read and its write */
static SRWLOCK volume_lock = SRWLOCK_INIT;
static struct endpoint_volume *volumes;

static struct endpoint_volume *volume_from_interface(IAudioEndpointVolumeEx *iface)
{
    return CONTAINING_RECORD(iface, struct endpoint_volume, IAudioEndpointVolumeEx_iface);
}

static float highest_level(const float *levels, UINT count)
{
    float highest = levels[0];
    UINT i;

    for (i = 1; i < count; i++)
    {
        if (levels[i] > highest)
            highest = levels[i];
    }
    return highest;
}

/* Tells the clients of every object of this endpoint. The caller holds the lock exclusively; it is released. */
static void notify_and_unlock(struct endpoint_volume *changed, const GUID *context)
{
    const struct reactos_endpoint_volume_state *state = &changed->state;
    IAudioEndpointVolumeCallback **callbacks = NULL;
    AUDIO_VOLUME_NOTIFICATION_DATA *data = NULL;
    struct endpoint_volume *volume;
    struct volume_client *client;
    UINT count = 0, i;
    BOOL mute = FALSE;
    float *levels;

    /* TODO: tell the clients in other processes */
    for (volume = volumes; volume; volume = volume->next)
    {
        for (client = IsEqualGUID(&volume->endpoint, &changed->endpoint) ? volume->clients : NULL; client; client = client->next)
            count++;
    }
    if (!count)
    {
        ReleaseSRWLockExclusive(&volume_lock);
        return;
    }
    data = malloc(FIELD_OFFSET(AUDIO_VOLUME_NOTIFICATION_DATA, afChannelVolumes) + state->channel_count * sizeof(float));
    callbacks = malloc(count * sizeof(*callbacks));
    levels = malloc(state->channel_count * sizeof(*levels));
    if (!data || !callbacks || !levels || FAILED(reactos_endpoint_volume_get(state, levels, state->channel_count)))
    {
        ReleaseSRWLockExclusive(&volume_lock);
        free(data);
        free(callbacks);
        free(levels);
        return;
    }
    reactos_endpoint_mute_get(state, &mute);
    data->guidEventContext = context ? *context : GUID_NULL;
    data->bMuted = mute;
    data->fMasterVolume = volume_position_from_level(highest_level(levels, state->channel_count), state->min_db, state->max_db);
    data->nChannels = state->channel_count;
    for (i = 0; i < state->channel_count; i++)
        data->afChannelVolumes[i] = volume_position_from_level(levels[i], state->min_db, state->max_db);
    i = 0;
    for (volume = volumes; volume; volume = volume->next)
    {
        for (client = IsEqualGUID(&volume->endpoint, &changed->endpoint) ? volume->clients : NULL; client; client = client->next)
        {
            callbacks[i] = client->callback;
            IAudioEndpointVolumeCallback_AddRef(callbacks[i]);
            i++;
        }
    }
    assert(i == count);
    ReleaseSRWLockExclusive(&volume_lock);

    for (i = 0; i < count; i++)
    {
        IAudioEndpointVolumeCallback_OnNotify(callbacks[i], data);
        IAudioEndpointVolumeCallback_Release(callbacks[i]);
    }
    free(data);
    free(callbacks);
    free(levels);
}

static HRESULT WINAPI volume_QueryInterface(IAudioEndpointVolumeEx *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAudioEndpointVolume) &&
        !IsEqualIID(iid, &IID_IAudioEndpointVolumeEx))
        return E_NOINTERFACE;
    IAudioEndpointVolumeEx_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI volume_AddRef(IAudioEndpointVolumeEx *iface)
{
    return InterlockedIncrement(&volume_from_interface(iface)->references);
}

static ULONG WINAPI volume_Release(IAudioEndpointVolumeEx *iface)
{
    struct endpoint_volume *volume = volume_from_interface(iface), **link;
    ULONG references = InterlockedDecrement(&volume->references);
    struct volume_client *client;

    if (references)
        return references;
    AcquireSRWLockExclusive(&volume_lock);
    for (link = &volumes; *link != volume; link = &(*link)->next)
        assert(*link);
    *link = volume->next;
    ReleaseSRWLockExclusive(&volume_lock);
    while ((client = volume->clients))
    {
        volume->clients = client->next;
        IAudioEndpointVolumeCallback_Release(client->callback);
        free(client);
    }
    reactos_endpoint_volume_release(&volume->state);
    free(volume);
    return 0;
}

static HRESULT WINAPI volume_RegisterControlChangeNotify(IAudioEndpointVolumeEx *iface, IAudioEndpointVolumeCallback *callback)
{
    struct endpoint_volume *volume = volume_from_interface(iface);
    struct volume_client *client;

    if (!callback)
        return E_POINTER;
    if (!(client = malloc(sizeof(*client))))
        return E_OUTOFMEMORY;
    client->callback = callback;
    IAudioEndpointVolumeCallback_AddRef(callback);
    AcquireSRWLockExclusive(&volume_lock);
    client->next = volume->clients;
    volume->clients = client;
    ReleaseSRWLockExclusive(&volume_lock);
    return S_OK;
}

static HRESULT WINAPI volume_UnregisterControlChangeNotify(IAudioEndpointVolumeEx *iface, IAudioEndpointVolumeCallback *callback)
{
    struct endpoint_volume *volume = volume_from_interface(iface);
    struct volume_client **link, *client;

    if (!callback)
        return E_POINTER;
    AcquireSRWLockExclusive(&volume_lock);
    for (link = &volume->clients; *link && (*link)->callback != callback; link = &(*link)->next)
        ;
    if ((client = *link))
        *link = client->next;
    ReleaseSRWLockExclusive(&volume_lock);
    if (!client)
        return S_FALSE;
    IAudioEndpointVolumeCallback_Release(client->callback);
    free(client);
    return S_OK;
}

static HRESULT WINAPI volume_GetChannelCount(IAudioEndpointVolumeEx *iface, UINT *count)
{
    if (!count)
        return E_POINTER;
    *count = volume_from_interface(iface)->state.channel_count;
    return S_OK;
}

/* Reads the level of one channel, or of the loudest with channel MAXUINT */
static HRESULT read_level(struct endpoint_volume *volume, UINT channel, float *level)
{
    UINT count = volume->state.channel_count;
    float *levels;
    HRESULT hr;

    if (channel != MAXUINT && channel >= count)
        return E_INVALIDARG;
    if (!(levels = malloc(count * sizeof(*levels))))
        return E_OUTOFMEMORY;
    AcquireSRWLockShared(&volume_lock);
    hr = reactos_endpoint_volume_get(&volume->state, levels, count);
    ReleaseSRWLockShared(&volume_lock);
    if (SUCCEEDED(hr))
        *level = channel == MAXUINT ? highest_level(levels, count) : levels[channel];
    free(levels);
    return hr;
}

/* The master level is the one of the loudest channel: setting it moves all channels and keeps their distances */
static HRESULT write_level(struct endpoint_volume *volume, UINT channel, float level, const GUID *context)
{
    const struct reactos_endpoint_volume_state *state = &volume->state;
    UINT count = state->channel_count, i;
    BOOL changed = FALSE;
    float *levels, *before, shift;
    HRESULT hr;

    if ((channel != MAXUINT && channel >= count) || !(level >= state->min_db && level <= state->max_db))
        return E_INVALIDARG;
    if (!(levels = malloc(2 * count * sizeof(*levels))))
        return E_OUTOFMEMORY;
    before = levels + count;
    AcquireSRWLockExclusive(&volume_lock);
    if (FAILED(hr = reactos_endpoint_volume_get(state, levels, count)))
    {
        ReleaseSRWLockExclusive(&volume_lock);
        free(levels);
        return hr;
    }
    CopyMemory(before, levels, count * sizeof(*levels));
    if (channel == MAXUINT)
    {
        shift = level - highest_level(levels, count);
        for (i = 0; i < count; i++)
        {
            /* The loudest channel gets exactly the level that was asked for */
            levels[i] = levels[i] + shift > level || levels[i] == level - shift ? level : levels[i] + shift;
            /* TODO: keep the distance of a channel that reaches the lowest level */
            if (levels[i] < state->min_db)
                levels[i] = state->min_db;
        }
    }
    else
        levels[channel] = level;
    for (i = 0; i < count; i++)
        changed |= levels[i] != before[i];
    hr = changed ? reactos_endpoint_volume_set(&volume->state, levels, count) : S_OK;
    free(levels);
    if (SUCCEEDED(hr) && changed)
        notify_and_unlock(volume, context);
    else
        ReleaseSRWLockExclusive(&volume_lock);
    return hr;
}

static HRESULT write_position(struct endpoint_volume *volume, UINT channel, float position, const GUID *context)
{
    if (!(position >= 0.0f && position <= 1.0f))
        return E_INVALIDARG;
    return write_level(volume, channel, volume_level_from_position(position, volume->state.min_db, volume->state.max_db), context);
}

static HRESULT read_position(struct endpoint_volume *volume, UINT channel, float *position)
{
    HRESULT hr = read_level(volume, channel, position);

    if (SUCCEEDED(hr))
        *position = volume_position_from_level(*position, volume->state.min_db, volume->state.max_db);
    return hr;
}

static HRESULT WINAPI volume_SetMasterVolumeLevel(IAudioEndpointVolumeEx *iface, float level, const GUID *context)
{
    return write_level(volume_from_interface(iface), MAXUINT, level, context);
}

static HRESULT WINAPI volume_SetMasterVolumeLevelScalar(IAudioEndpointVolumeEx *iface, float position, const GUID *context)
{
    return write_position(volume_from_interface(iface), MAXUINT, position, context);
}

static HRESULT WINAPI volume_GetMasterVolumeLevel(IAudioEndpointVolumeEx *iface, float *level)
{
    return level ? read_level(volume_from_interface(iface), MAXUINT, level) : E_POINTER;
}

static HRESULT WINAPI volume_GetMasterVolumeLevelScalar(IAudioEndpointVolumeEx *iface, float *position)
{
    return position ? read_position(volume_from_interface(iface), MAXUINT, position) : E_POINTER;
}

static HRESULT WINAPI volume_SetChannelVolumeLevel(IAudioEndpointVolumeEx *iface, UINT channel, float level, const GUID *context)
{
    return channel == MAXUINT ? E_INVALIDARG : write_level(volume_from_interface(iface), channel, level, context);
}

static HRESULT WINAPI volume_SetChannelVolumeLevelScalar(IAudioEndpointVolumeEx *iface, UINT channel, float position,
                                                         const GUID *context)
{
    return channel == MAXUINT ? E_INVALIDARG : write_position(volume_from_interface(iface), channel, position, context);
}

static HRESULT WINAPI volume_GetChannelVolumeLevel(IAudioEndpointVolumeEx *iface, UINT channel, float *level)
{
    if (!level)
        return E_POINTER;
    return channel == MAXUINT ? E_INVALIDARG : read_level(volume_from_interface(iface), channel, level);
}

static HRESULT WINAPI volume_GetChannelVolumeLevelScalar(IAudioEndpointVolumeEx *iface, UINT channel, float *position)
{
    if (!position)
        return E_POINTER;
    return channel == MAXUINT ? E_INVALIDARG : read_position(volume_from_interface(iface), channel, position);
}

static HRESULT WINAPI volume_SetMute(IAudioEndpointVolumeEx *iface, BOOL mute, const GUID *context)
{
    struct endpoint_volume *volume = volume_from_interface(iface);
    BOOL before = FALSE;
    HRESULT hr;

    AcquireSRWLockExclusive(&volume_lock);
    if (SUCCEEDED(hr = reactos_endpoint_mute_get(&volume->state, &before)) && !before != !mute)
        hr = reactos_endpoint_mute_set(&volume->state, mute);
    else if (SUCCEEDED(hr))
        hr = S_FALSE;
    if (hr == S_OK)
        notify_and_unlock(volume, context);
    else
        ReleaseSRWLockExclusive(&volume_lock);
    return hr;
}

static HRESULT WINAPI volume_GetMute(IAudioEndpointVolumeEx *iface, BOOL *mute)
{
    struct endpoint_volume *volume = volume_from_interface(iface);
    HRESULT hr;

    if (!mute)
        return E_POINTER;
    AcquireSRWLockShared(&volume_lock);
    hr = reactos_endpoint_mute_get(&volume->state, mute);
    ReleaseSRWLockShared(&volume_lock);
    return hr;
}

static HRESULT WINAPI volume_GetVolumeStepInfo(IAudioEndpointVolumeEx *iface, UINT *step, UINT *count)
{
    float position;
    HRESULT hr;

    if (!step && !count)
        return E_POINTER;
    if (FAILED(hr = read_position(volume_from_interface(iface), MAXUINT, &position)))
        return hr;
    if (step)
        *step = volume_step_from_position(position);
    if (count)
        *count = VOLUME_STEPS;
    return S_OK;
}

static HRESULT move_step(struct endpoint_volume *volume, INT direction, const GUID *context)
{
    float position;
    HRESULT hr;
    INT step;

    if (FAILED(hr = read_position(volume, MAXUINT, &position)))
        return hr;
    step = (INT)volume_step_from_position(position) + direction;
    if (step < 0 || step >= VOLUME_STEPS)
        return S_OK;
    return write_position(volume, MAXUINT, (float)step / (VOLUME_STEPS - 1), context);
}

static HRESULT WINAPI volume_VolumeStepUp(IAudioEndpointVolumeEx *iface, const GUID *context)
{
    return move_step(volume_from_interface(iface), 1, context);
}

static HRESULT WINAPI volume_VolumeStepDown(IAudioEndpointVolumeEx *iface, const GUID *context)
{
    return move_step(volume_from_interface(iface), -1, context);
}

static HRESULT WINAPI volume_QueryHardwareSupport(IAudioEndpointVolumeEx *iface, DWORD *mask)
{
    struct endpoint_volume *volume = volume_from_interface(iface);

    if (!mask)
        return E_POINTER;
    *mask = ENDPOINT_HARDWARE_SUPPORT_VOLUME;
    if (volume->state.mute_supported)
        *mask |= ENDPOINT_HARDWARE_SUPPORT_MUTE;
    return S_OK;
}

static HRESULT WINAPI volume_GetVolumeRange(IAudioEndpointVolumeEx *iface, float *min_db, float *max_db, float *increment_db)
{
    const struct reactos_endpoint_volume_state *state = &volume_from_interface(iface)->state;

    if (!min_db || !max_db || !increment_db)
        return E_POINTER;
    *min_db = state->min_db;
    *max_db = state->max_db;
    *increment_db = state->increment_db;
    return S_OK;
}

static HRESULT WINAPI volume_GetVolumeRangeChannel(IAudioEndpointVolumeEx *iface, UINT channel, float *min_db, float *max_db,
                                                   float *increment_db)
{
    if (channel >= volume_from_interface(iface)->state.channel_count)
        return E_INVALIDARG;
    return volume_GetVolumeRange(iface, min_db, max_db, increment_db);
}

static const IAudioEndpointVolumeExVtbl volume_vtbl =
{
    volume_QueryInterface,
    volume_AddRef,
    volume_Release,
    volume_RegisterControlChangeNotify,
    volume_UnregisterControlChangeNotify,
    volume_GetChannelCount,
    volume_SetMasterVolumeLevel,
    volume_SetMasterVolumeLevelScalar,
    volume_GetMasterVolumeLevel,
    volume_GetMasterVolumeLevelScalar,
    volume_SetChannelVolumeLevel,
    volume_SetChannelVolumeLevelScalar,
    volume_GetChannelVolumeLevel,
    volume_GetChannelVolumeLevelScalar,
    volume_SetMute,
    volume_GetMute,
    volume_GetVolumeStepInfo,
    volume_VolumeStepUp,
    volume_VolumeStepDown,
    volume_QueryHardwareSupport,
    volume_GetVolumeRange,
    volume_GetVolumeRangeChannel
};

HRESULT AudioEndpointVolume_Create(MMDevice *device, IAudioEndpointVolumeEx **result)
{
    struct endpoint_volume *volume;
    HRESULT hr;

    *result = NULL;
    if (!(volume = calloc(1, sizeof(*volume))))
        return E_OUTOFMEMORY;
    volume->IAudioEndpointVolumeEx_iface.lpVtbl = &volume_vtbl;
    volume->references = 1;
    volume->endpoint = device->devguid;
    if (FAILED(hr = reactos_endpoint_volume_initialize(&device->devguid, &volume->state)))
    {
        free(volume);
        return hr;
    }
    AcquireSRWLockExclusive(&volume_lock);
    volume->next = volumes;
    volumes = volume;
    ReleaseSRWLockExclusive(&volume_lock);
    *result = &volume->IAudioEndpointVolumeEx_iface;
    return S_OK;
}

static struct endpoint_meter *meter_from_interface(IAudioMeterInformation *iface)
{
    return CONTAINING_RECORD(iface, struct endpoint_meter, IAudioMeterInformation_iface);
}

static HRESULT WINAPI meter_QueryInterface(IAudioMeterInformation *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAudioMeterInformation))
        return E_NOINTERFACE;
    IAudioMeterInformation_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI meter_AddRef(IAudioMeterInformation *iface)
{
    return InterlockedIncrement(&meter_from_interface(iface)->references);
}

static ULONG WINAPI meter_Release(IAudioMeterInformation *iface)
{
    struct endpoint_meter *meter = meter_from_interface(iface);
    ULONG references = InterlockedDecrement(&meter->references);

    if (!references)
    {
        IMMDevice_Release(meter->device);
        free(meter);
    }
    return references;
}

static HRESULT WINAPI meter_GetPeakValue(IAudioMeterInformation *iface, float *peak)
{
    return peak ? reactos_audio_session_max_peak(meter_from_interface(iface)->device, peak) : E_POINTER;
}

static HRESULT WINAPI meter_GetMeteringChannelCount(IAudioMeterInformation *iface, UINT *count)
{
    WAVEFORMATEX *format;
    IAudioClient *client;
    HRESULT hr;

    if (!count)
        return E_POINTER;
    *count = 0;
    if (FAILED(hr = IMMDevice_Activate(meter_from_interface(iface)->device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL,
                                       (void **)&client)))
        return hr;
    if (SUCCEEDED(hr = IAudioClient_GetMixFormat(client, &format)))
    {
        *count = format->nChannels;
        CoTaskMemFree(format);
    }
    IAudioClient_Release(client);
    return hr;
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

HRESULT AudioEndpointMeter_Create(IMMDevice *device, void **result)
{
    struct endpoint_meter *meter;

    *result = NULL;
    if (!(meter = calloc(1, sizeof(*meter))))
        return E_OUTOFMEMORY;
    meter->IAudioMeterInformation_iface.lpVtbl = &meter_vtbl;
    meter->references = 1;
    meter->device = device;
    IMMDevice_AddRef(device);
    *result = &meter->IAudioMeterInformation_iface;
    return S_OK;
}
