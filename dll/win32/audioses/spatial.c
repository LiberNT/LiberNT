/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ISpatialAudioClient: objects mixed into the channels of the endpoint or placed around the listener of headphones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <assert.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <ks.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <devicetopology.h>
#include <spatialaudioclient.h>

#include "endpoint.h"
#include "services.h"
#include "channelmix.h"

#define OBJECT_RATE 48000
#define PASSES_PER_SECOND 100
#define BUFFER_DURATION 300000 /* three passes of 10 ms */
#define CENTER_GAIN 0.70710678f
#define DYNAMIC_OBJECTS 128
#define EVERY_STATIC_OBJECT 0xffffe

static const WAVEFORMATEX object_format =
{
    WAVE_FORMAT_IEEE_FLOAT, 1, OBJECT_RATE, OBJECT_RATE * sizeof(float), sizeof(float), 8 * sizeof(float), 0
};

/* Positions of ISpatialAudioClient::GetStaticObjectPosition of Windows 11 */
static const struct
{
    AudioObjectType type;
    DWORD speakers[3];
    float position[3];
    float around[3];
} placements[] =
{
    { AudioObjectType_FrontLeft, { SPEAKER_FRONT_LEFT },
      { -1.44338f, 0.0f, -2.5f }, { -1.44338f, 0.0f, -2.5f } },
    { AudioObjectType_FrontRight, { SPEAKER_FRONT_RIGHT },
      { 1.44338f, 0.0f, -2.5f }, { 1.44338f, 0.0f, -2.5f } },
    { AudioObjectType_FrontCenter, { SPEAKER_FRONT_CENTER, SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT },
      { 0.0f, 0.0f, -2.5f }, { 0.0f, 0.0f, -2.5f } },
    { AudioObjectType_LowFrequency, { SPEAKER_LOW_FREQUENCY, SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT },
      { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } },
    { AudioObjectType_SideLeft, { SPEAKER_SIDE_LEFT, SPEAKER_BACK_LEFT, SPEAKER_FRONT_LEFT },
      { -2.5f, 0.0f, 0.44082f }, { -1.82875f, 0.0f, 0.0f } },
    { AudioObjectType_SideRight, { SPEAKER_SIDE_RIGHT, SPEAKER_BACK_RIGHT, SPEAKER_FRONT_RIGHT },
      { 2.5f, 0.0f, 0.44082f }, { 1.82875f, 0.0f, 0.0f } },
    { AudioObjectType_BackLeft, { SPEAKER_BACK_LEFT, SPEAKER_SIDE_LEFT, SPEAKER_FRONT_LEFT },
      { -1.44338f, 0.0f, 2.5f }, { -1.524f, 0.0f, 1.524f } },
    { AudioObjectType_BackRight, { SPEAKER_BACK_RIGHT, SPEAKER_SIDE_RIGHT, SPEAKER_FRONT_RIGHT },
      { 1.44338f, 0.0f, 2.5f }, { 1.524f, 0.0f, 1.524f } },
    { AudioObjectType_TopFrontLeft, { SPEAKER_TOP_FRONT_LEFT, SPEAKER_FRONT_LEFT },
      { -0.72169f, 2.5f, -1.25f }, { -1.02498f, 1.2384f, -0.69501f } },
    { AudioObjectType_TopFrontRight, { SPEAKER_TOP_FRONT_RIGHT, SPEAKER_FRONT_RIGHT },
      { 0.72169f, 2.5f, -1.25f }, { 1.02498f, 1.2384f, -0.69501f } },
    { AudioObjectType_TopBackLeft, { SPEAKER_TOP_BACK_LEFT, SPEAKER_BACK_LEFT | SPEAKER_SIDE_LEFT, SPEAKER_FRONT_LEFT },
      { -0.72169f, 2.5f, 1.25f }, { -1.02498f, 1.2384f, 0.69501f } },
    { AudioObjectType_TopBackRight, { SPEAKER_TOP_BACK_RIGHT, SPEAKER_BACK_RIGHT | SPEAKER_SIDE_RIGHT, SPEAKER_FRONT_RIGHT },
      { 0.72169f, 2.5f, 1.25f }, { 1.02498f, 1.2384f, 0.69501f } },
    { AudioObjectType_BottomFrontLeft, { SPEAKER_FRONT_LEFT },
      { -0.72169f, -2.5f, -1.25f }, { -1.02498f, -1.2384f, -0.69501f } },
    { AudioObjectType_BottomFrontRight, { SPEAKER_FRONT_RIGHT },
      { 0.72169f, -2.5f, -1.25f }, { 1.02498f, -1.2384f, -0.69501f } },
    { AudioObjectType_BottomBackLeft, { SPEAKER_BACK_LEFT | SPEAKER_SIDE_LEFT, SPEAKER_FRONT_LEFT },
      { -0.72169f, -2.5f, 1.25f }, { -1.02498f, -1.2384f, 0.69501f } },
    { AudioObjectType_BottomBackRight, { SPEAKER_BACK_RIGHT | SPEAKER_SIDE_RIGHT, SPEAKER_FRONT_RIGHT },
      { 0.72169f, -2.5f, 1.25f }, { 1.02498f, -1.2384f, 0.69501f } },
    { AudioObjectType_BackCenter, { SPEAKER_BACK_CENTER, SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT, SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT },
      { 0.0f, 0.0f, 2.5f }, { 0.0f, 0.0f, 1.524f } },
    { AudioObjectType_StereoLeft, { SPEAKER_FRONT_LEFT },
      { -1.44338f, 0.0f, -2.5f }, { -1.44338f, 0.0f, -2.5f } },
    { AudioObjectType_StereoRight, { SPEAKER_FRONT_RIGHT },
      { 1.44338f, 0.0f, -2.5f }, { 1.44338f, 0.0f, -2.5f } },
};

/* TODO: count the dynamic objects of other processes */
static LONG dynamic_held;

struct spatial_client
{
    ISpatialAudioClient ISpatialAudioClient_iface;
    LONG references;
    IMMDevice *device;
    GUID endpoint;
};

struct format_list
{
    IAudioFormatEnumerator IAudioFormatEnumerator_iface;
    LONG references;
};

struct spatial_stream
{
    ISpatialAudioObjectRenderStream ISpatialAudioObjectRenderStream_iface;
    LONG references;
    ISpatialAudioObjectRenderStreamNotify *notify;
    IAudioClient *client;
    IAudioRenderClient *render;
    AudioObjectType mask;
    UINT channels;
    DWORD speakers;
    UINT32 buffer_frames;
    UINT32 pass_frames; /* the most frames of one pass */
    BOOL headphones;
    UINT32 dynamic_objects;

    SRWLOCK lock; /* what follows, and the objects */
    struct spatial_object *objects;
    BOOL running;
    BOOL updating;
    UINT32 frames;
};

struct spatial_object
{
    ISpatialAudioObject ISpatialAudioObject_iface;
    LONG references;
    struct spatial_object *next;
    struct spatial_stream *stream;
    AudioObjectType type;
    float volume;
    BOOL active;
    BOOL filled; /* GetBuffer was called in this pass */
    BOOL begun;
    UINT32 last_frames; /* how many frames of the pass are heard */
    float *samples;
    float position[3];
    struct headphone_voice voice;
};

static UINT placement_index(AudioObjectType type)
{
    UINT i;

    for (i = 0; i < ARRAYSIZE(placements) && placements[i].type != type; i++)
        ;
    return i;
}

static struct spatial_object *object_from_interface(ISpatialAudioObject *iface)
{
    return CONTAINING_RECORD(iface, struct spatial_object, ISpatialAudioObject_iface);
}

static HRESULT WINAPI object_QueryInterface(ISpatialAudioObject *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ISpatialAudioObjectBase) && !IsEqualIID(iid, &IID_ISpatialAudioObject))
        return E_NOINTERFACE;
    ISpatialAudioObject_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI object_AddRef(ISpatialAudioObject *iface)
{
    return InterlockedIncrement(&object_from_interface(iface)->references);
}

static ULONG WINAPI object_Release(ISpatialAudioObject *iface)
{
    struct spatial_object *object = object_from_interface(iface), **link;
    struct spatial_stream *stream = object->stream;
    ULONG references = InterlockedDecrement(&object->references);

    if (references)
        return references;
    AcquireSRWLockExclusive(&stream->lock);
    for (link = &stream->objects; *link != object; link = &(*link)->next)
        assert(*link);
    *link = object->next;
    ReleaseSRWLockExclusive(&stream->lock);
    free(object->samples);
    free(object);
    ISpatialAudioObjectRenderStream_Release(&stream->ISpatialAudioObjectRenderStream_iface);
    return 0;
}

/* The caller holds the lock of the stream. Every change of an object belongs between the begin and the end of a pass. */
static HRESULT check_object(const struct spatial_object *object)
{
    if (!object->stream->updating)
        return SPTLAUDCLNT_E_OUT_OF_ORDER;
    return object->active ? S_OK : SPTLAUDCLNT_E_RESOURCES_INVALIDATED;
}

static HRESULT WINAPI object_GetBuffer(ISpatialAudioObject *iface, BYTE **buffer, UINT32 *size)
{
    struct spatial_object *object = object_from_interface(iface);
    struct spatial_stream *stream = object->stream;
    HRESULT hr;

    if (!buffer || !size)
        return E_POINTER;
    *buffer = NULL;
    *size = 0;
    AcquireSRWLockExclusive(&stream->lock);
    if (SUCCEEDED(hr = check_object(object)))
    {
        if (!object->filled)
            ZeroMemory(object->samples, stream->frames * sizeof(float));
        object->filled = TRUE;
        object->begun = TRUE;
        object->last_frames = stream->frames;
        *buffer = (BYTE *)object->samples;
        *size = stream->frames * sizeof(float);
    }
    ReleaseSRWLockExclusive(&stream->lock);
    return hr;
}

static HRESULT WINAPI object_SetEndOfStream(ISpatialAudioObject *iface, UINT32 frames)
{
    struct spatial_object *object = object_from_interface(iface);
    struct spatial_stream *stream = object->stream;
    HRESULT hr;

    AcquireSRWLockExclusive(&stream->lock);
    if (SUCCEEDED(hr = check_object(object)))
    {
        if (frames > stream->frames)
            hr = E_INVALIDARG;
        else
        {
            object->active = FALSE;
            object->last_frames = frames;
        }
    }
    ReleaseSRWLockExclusive(&stream->lock);
    return hr;
}

static HRESULT WINAPI object_IsActive(ISpatialAudioObject *iface, BOOL *active)
{
    struct spatial_object *object = object_from_interface(iface);

    if (!active)
        return E_POINTER;
    AcquireSRWLockShared(&object->stream->lock);
    *active = object->active;
    ReleaseSRWLockShared(&object->stream->lock);
    return S_OK;
}

static HRESULT WINAPI object_GetAudioObjectType(ISpatialAudioObject *iface, AudioObjectType *type)
{
    if (!type)
        return E_POINTER;
    *type = object_from_interface(iface)->type;
    return S_OK;
}

static HRESULT WINAPI object_SetPosition(ISpatialAudioObject *iface, float x, float y, float z)
{
    struct spatial_object *object = object_from_interface(iface);
    HRESULT hr;

    AcquireSRWLockExclusive(&object->stream->lock);
    if (SUCCEEDED(hr = check_object(object)))
    {
        /* A static object stays at its speaker */
        if (object->type != AudioObjectType_Dynamic)
            hr = SPTLAUDCLNT_E_PROPERTY_NOT_SUPPORTED;
        else
        {
            object->position[0] = x;
            object->position[1] = y;
            object->position[2] = z;
        }
    }
    ReleaseSRWLockExclusive(&object->stream->lock);
    return hr;
}

static HRESULT WINAPI object_SetVolume(ISpatialAudioObject *iface, float volume)
{
    struct spatial_object *object = object_from_interface(iface);
    HRESULT hr;

    if (!(volume >= 0.0f && volume <= 1.0f))
        return E_INVALIDARG;
    AcquireSRWLockExclusive(&object->stream->lock);
    if (SUCCEEDED(hr = check_object(object)))
        object->volume = volume;
    ReleaseSRWLockExclusive(&object->stream->lock);
    return hr;
}

static const ISpatialAudioObjectVtbl object_vtbl =
{
    object_QueryInterface,
    object_AddRef,
    object_Release,
    object_GetBuffer,
    object_SetEndOfStream,
    object_IsActive,
    object_GetAudioObjectType,
    object_SetPosition,
    object_SetVolume
};

static struct spatial_stream *stream_from_interface(ISpatialAudioObjectRenderStream *iface)
{
    return CONTAINING_RECORD(iface, struct spatial_stream, ISpatialAudioObjectRenderStream_iface);
}

static HRESULT WINAPI stream_QueryInterface(ISpatialAudioObjectRenderStream *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ISpatialAudioObjectRenderStreamBase) &&
        !IsEqualIID(iid, &IID_ISpatialAudioObjectRenderStream))
        return E_NOINTERFACE;
    ISpatialAudioObjectRenderStream_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI stream_AddRef(ISpatialAudioObjectRenderStream *iface)
{
    return InterlockedIncrement(&stream_from_interface(iface)->references);
}

static ULONG WINAPI stream_Release(ISpatialAudioObjectRenderStream *iface)
{
    struct spatial_stream *stream = stream_from_interface(iface);
    ULONG references = InterlockedDecrement(&stream->references);

    if (references)
        return references;
    assert(!stream->objects);
    InterlockedExchangeAdd(&dynamic_held, -(LONG)stream->dynamic_objects);
    if (stream->render)
        IAudioRenderClient_Release(stream->render);
    IAudioClient_Release(stream->client);
    if (stream->notify)
        ISpatialAudioObjectRenderStreamNotify_Release(stream->notify);
    free(stream);
    return 0;
}

static HRESULT WINAPI stream_GetAvailableDynamicObjectCount(ISpatialAudioObjectRenderStream *iface, UINT32 *count)
{
    if (!count)
        return E_POINTER;
    *count = stream_from_interface(iface)->dynamic_objects;
    return S_OK;
}

static HRESULT WINAPI stream_GetService(ISpatialAudioObjectRenderStream *iface, REFIID iid, void **service)
{
    IAudioClock *clock;
    HRESULT hr;

    if (!service)
        return E_POINTER;
    *service = NULL;
    if (IsEqualIID(iid, &IID_IAudioClock) || IsEqualIID(iid, &IID_IAudioStreamVolume))
        return IAudioClient_GetService(stream_from_interface(iface)->client, iid, service);
    if (!IsEqualIID(iid, &IID_IAudioClock2))
        return E_NOINTERFACE;
    if (FAILED(hr = IAudioClient_GetService(stream_from_interface(iface)->client, &IID_IAudioClock, (void **)&clock)))
        return hr;
    hr = IAudioClock_QueryInterface(clock, iid, service);
    IAudioClock_Release(clock);
    return hr;
}

static HRESULT WINAPI stream_Start(ISpatialAudioObjectRenderStream *iface)
{
    struct spatial_stream *stream = stream_from_interface(iface);
    HRESULT hr = SPTLAUDCLNT_E_STREAM_NOT_STOPPED;

    AcquireSRWLockExclusive(&stream->lock);
    if (!stream->running && SUCCEEDED(hr = IAudioClient_Start(stream->client)))
        stream->running = TRUE;
    ReleaseSRWLockExclusive(&stream->lock);
    return hr;
}

static HRESULT WINAPI stream_Stop(ISpatialAudioObjectRenderStream *iface)
{
    struct spatial_stream *stream = stream_from_interface(iface);
    HRESULT hr = S_OK;

    AcquireSRWLockExclusive(&stream->lock);
    if (stream->running && SUCCEEDED(hr = IAudioClient_Stop(stream->client)))
        stream->running = FALSE;
    ReleaseSRWLockExclusive(&stream->lock);
    return hr;
}

static HRESULT WINAPI stream_Reset(ISpatialAudioObjectRenderStream *iface)
{
    struct spatial_stream *stream = stream_from_interface(iface);
    HRESULT hr = SPTLAUDCLNT_E_STREAM_NOT_STOPPED;
    struct spatial_object *object;

    AcquireSRWLockExclusive(&stream->lock);
    if (!stream->running && SUCCEEDED(hr = IAudioClient_Reset(stream->client)))
    {
        /* A pass that has begun still has its end */
        for (object = stream->objects; object; object = object->next)
            object->active = FALSE;
    }
    ReleaseSRWLockExclusive(&stream->lock);
    return hr;
}

static HRESULT WINAPI stream_BeginUpdatingAudioObjects(ISpatialAudioObjectRenderStream *iface, UINT32 *dynamic, UINT32 *frames)
{
    struct spatial_stream *stream = stream_from_interface(iface);
    struct spatial_object *object;
    UINT32 padding;
    HRESULT hr;

    if (!dynamic || !frames)
        return E_POINTER;
    *dynamic = 0;
    *frames = 0;
    AcquireSRWLockExclusive(&stream->lock);
    if (stream->updating)
        hr = SPTLAUDCLNT_E_OUT_OF_ORDER;
    else if (SUCCEEDED(hr = IAudioClient_GetCurrentPadding(stream->client, &padding)))
    {
        stream->frames = padding < stream->buffer_frames ? min(stream->buffer_frames - padding, stream->pass_frames) : 0;
        stream->updating = TRUE;
        for (object = stream->objects; object; object = object->next)
        {
            object->filled = FALSE;
            object->last_frames = 0;
        }
        *frames = stream->frames;
        *dynamic = stream->dynamic_objects;
    }
    ReleaseSRWLockExclusive(&stream->lock);
    return hr;
}

static void mix_around(struct spatial_object *object, float *output)
{
    const AudioObjectType type = object->type;
    UINT32 frame;

    if (type == AudioObjectType_LowFrequency || type == AudioObjectType_StereoLeft || type == AudioObjectType_StereoRight)
    {
        const float left = type == AudioObjectType_LowFrequency ? HEADPHONE_LFE_GAIN : type == AudioObjectType_StereoLeft;
        const float right = type == AudioObjectType_LowFrequency ? HEADPHONE_LFE_GAIN : type == AudioObjectType_StereoRight;

        for (frame = 0; frame < object->last_frames; frame++)
        {
            output[2 * frame] += object->samples[frame] * object->volume * left;
            output[2 * frame + 1] += object->samples[frame] * object->volume * right;
        }
        return;
    }
    if (type == AudioObjectType_Dynamic)
        headphone_move(&object->voice, object->position[0], object->position[1], object->position[2]);
    headphone_play(&object->voice, object->samples, 1, object->last_frames, object->volume, output);
}

static void mix_object(const struct spatial_stream *stream, const struct spatial_object *object, float *output)
{
    UINT index = placement_index(object->type), channel, targets = 0, i;
    float gains[32] = { 0 }, sample;
    DWORD speakers = 0, bit;
    UINT32 frame;

    for (i = 0; i < ARRAYSIZE(placements[index].speakers) && !speakers; i++)
        speakers = placements[index].speakers[i] & stream->speakers;
    for (bit = 1, channel = 0; bit && channel < stream->channels; bit <<= 1)
    {
        if (!(stream->speakers & bit))
            continue;
        if (speakers & bit)
        {
            gains[channel] = object->volume;
            targets++;
        }
        channel++;
    }
    /* An endpoint without those speakers plays the object on its first channel */
    if (!targets)
        gains[0] = object->volume;
    for (channel = 0; targets > 1 && channel < stream->channels; channel++)
        gains[channel] *= CENTER_GAIN;

    for (channel = 0; channel < stream->channels; channel++)
    {
        if (gains[channel] == 0.0f)
            continue;
        for (frame = 0; frame < object->last_frames; frame++)
        {
            sample = object->samples[frame] * gains[channel];
            output[frame * stream->channels + channel] += sample;
        }
    }
}

static HRESULT WINAPI stream_EndUpdatingAudioObjects(ISpatialAudioObjectRenderStream *iface)
{
    struct spatial_stream *stream = stream_from_interface(iface);
    struct spatial_object *object;
    BYTE *buffer = NULL;
    HRESULT hr;

    AcquireSRWLockExclusive(&stream->lock);
    if (!stream->updating)
    {
        ReleaseSRWLockExclusive(&stream->lock);
        return SPTLAUDCLNT_E_OUT_OF_ORDER;
    }
    stream->updating = FALSE;
    hr = stream->frames ? IAudioRenderClient_GetBuffer(stream->render, stream->frames, &buffer) : S_OK;
    if (SUCCEEDED(hr) && buffer)
        ZeroMemory(buffer, stream->frames * stream->channels * sizeof(float));
    for (object = stream->objects; object; object = object->next)
    {
        if (SUCCEEDED(hr) && buffer && object->filled)
        {
            if (stream->headphones)
                mix_around(object, (float *)buffer);
            else
                mix_object(stream, object, (float *)buffer);
        }
        if (!object->filled && object->begun)
            object->active = FALSE;
    }
    if (SUCCEEDED(hr) && buffer)
        hr = IAudioRenderClient_ReleaseBuffer(stream->render, stream->frames, 0);
    ReleaseSRWLockExclusive(&stream->lock);
    return hr;
}

static HRESULT WINAPI stream_ActivateSpatialAudioObject(ISpatialAudioObjectRenderStream *iface, AudioObjectType type, ISpatialAudioObject **result)
{
    struct spatial_stream *stream = stream_from_interface(iface);
    struct spatial_object *object, *other;
    UINT32 same = 0;
    BOOL added;
    UINT index;

    if (!result)
        return E_POINTER;
    *result = NULL;
    index = placement_index(type);
    if (type != AudioObjectType_Dynamic)
    {
        if (index == ARRAYSIZE(placements))
            return E_INVALIDARG;
        if (!(stream->mask & type))
            return SPTLAUDCLNT_E_STATIC_OBJECT_NOT_AVAILABLE;
    }
    if (!(object = calloc(1, sizeof(*object))) || !(object->samples = calloc(stream->pass_frames, sizeof(float))))
    {
        free(object);
        return E_OUTOFMEMORY;
    }
    object->ISpatialAudioObject_iface.lpVtbl = &object_vtbl;
    object->references = 1;
    object->stream = stream;
    object->type = type;
    object->volume = 1.0f;
    object->active = TRUE;
    if (type != AudioObjectType_Dynamic)
        CopyMemory(object->position, placements[index].around, sizeof(object->position));
    headphone_start(&object->voice, OBJECT_RATE, object->position[0], object->position[1], object->position[2]);
    AcquireSRWLockExclusive(&stream->lock);
    for (other = stream->objects; other; other = other->next)
        same += other->type == type;
    if ((added = same < (type == AudioObjectType_Dynamic ? stream->dynamic_objects : 1)))
    {
        object->next = stream->objects;
        stream->objects = object;
    }
    ReleaseSRWLockExclusive(&stream->lock);
    if (!added)
    {
        free(object->samples);
        free(object);
        return type == AudioObjectType_Dynamic ? SPTLAUDCLNT_E_NO_MORE_OBJECTS : SPTLAUDCLNT_E_OBJECT_ALREADY_ACTIVE;
    }
    ISpatialAudioObjectRenderStream_AddRef(iface);
    *result = &object->ISpatialAudioObject_iface;
    return S_OK;
}

static const ISpatialAudioObjectRenderStreamVtbl stream_vtbl =
{
    stream_QueryInterface,
    stream_AddRef,
    stream_Release,
    stream_GetAvailableDynamicObjectCount,
    stream_GetService,
    stream_Start,
    stream_Stop,
    stream_Reset,
    stream_BeginUpdatingAudioObjects,
    stream_EndUpdatingAudioObjects,
    stream_ActivateSpatialAudioObject
};

static HRESULT WINAPI formats_QueryInterface(IAudioFormatEnumerator *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAudioFormatEnumerator))
        return E_NOINTERFACE;
    IAudioFormatEnumerator_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI formats_AddRef(IAudioFormatEnumerator *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, struct format_list, IAudioFormatEnumerator_iface)->references);
}

static ULONG WINAPI formats_Release(IAudioFormatEnumerator *iface)
{
    struct format_list *list = CONTAINING_RECORD(iface, struct format_list, IAudioFormatEnumerator_iface);
    ULONG references = InterlockedDecrement(&list->references);

    if (!references)
        free(list);
    return references;
}

static HRESULT WINAPI formats_GetCount(IAudioFormatEnumerator *iface, UINT32 *count)
{
    if (!count)
        return E_POINTER;
    *count = 1;
    return S_OK;
}

/* The format belongs to the enumerator */
static HRESULT WINAPI formats_GetFormat(IAudioFormatEnumerator *iface, UINT32 index, WAVEFORMATEX **format)
{
    if (!format)
        return E_POINTER;
    *format = NULL;
    if (index)
        return E_INVALIDARG;
    *format = (WAVEFORMATEX *)&object_format;
    return S_OK;
}

static const IAudioFormatEnumeratorVtbl formats_vtbl =
{
    formats_QueryInterface, formats_AddRef, formats_Release, formats_GetCount, formats_GetFormat
};

static struct spatial_client *spatial_from_interface(ISpatialAudioClient *iface)
{
    return CONTAINING_RECORD(iface, struct spatial_client, ISpatialAudioClient_iface);
}

static HRESULT WINAPI spatial_QueryInterface(ISpatialAudioClient *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    /* TODO: ISpatialAudioClient2 */
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ISpatialAudioClient))
        return E_NOINTERFACE;
    ISpatialAudioClient_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI spatial_AddRef(ISpatialAudioClient *iface)
{
    return InterlockedIncrement(&spatial_from_interface(iface)->references);
}

static ULONG WINAPI spatial_Release(ISpatialAudioClient *iface)
{
    struct spatial_client *client = spatial_from_interface(iface);
    ULONG references = InterlockedDecrement(&client->references);

    if (!references)
    {
        IMMDevice_Release(client->device);
        free(client);
    }
    return references;
}

static HRESULT WINAPI spatial_GetStaticObjectPosition(ISpatialAudioClient *iface, AudioObjectType type, float *x, float *y, float *z)
{
    const float *position;
    UINT index;

    if (!x || !y || !z)
        return E_POINTER;
    if ((index = placement_index(type)) == ARRAYSIZE(placements))
        return E_INVALIDARG;
    position = headphone_sound_enabled(&spatial_from_interface(iface)->endpoint) ? placements[index].around : placements[index].position;
    *x = position[0];
    *y = position[1];
    *z = position[2];
    return S_OK;
}

static HRESULT get_mix(IMMDevice *device, UINT *channels, DWORD *speakers)
{
    WAVEFORMATEX *format;
    IAudioClient *client;
    HRESULT hr;

    if (FAILED(hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&client)))
        return hr;
    if (SUCCEEDED(hr = IAudioClient_GetMixFormat(client, &format)))
    {
        *channels = format->nChannels;
        *speakers = format->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? ((WAVEFORMATEXTENSIBLE *)format)->dwChannelMask : 0;
        if (!*speakers)
            *speakers = *channels == 1 ? SPEAKER_FRONT_CENTER : SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
        CoTaskMemFree(format);
    }
    IAudioClient_Release(client);
    return hr;
}

/* Windows 11 gives every static type, whatever speakers the endpoint has */
static HRESULT WINAPI spatial_GetNativeStaticObjectTypeMask(ISpatialAudioClient *iface, AudioObjectType *mask)
{
    if (!mask)
        return E_POINTER;
    *mask = (AudioObjectType)EVERY_STATIC_OBJECT;
    return S_OK;
}

static UINT32 dynamic_objects(const struct spatial_client *client)
{
    return headphone_sound_enabled(&client->endpoint) ? DYNAMIC_OBJECTS : 0;
}

static HRESULT WINAPI spatial_GetMaxDynamicObjectCount(ISpatialAudioClient *iface, UINT32 *count)
{
    if (!count)
        return E_POINTER;
    *count = dynamic_objects(spatial_from_interface(iface));
    return S_OK;
}

static HRESULT WINAPI spatial_GetSupportedAudioObjectFormatEnumerator(ISpatialAudioClient *iface, IAudioFormatEnumerator **enumerator)
{
    struct format_list *list;

    if (!enumerator)
        return E_POINTER;
    *enumerator = NULL;
    if (!(list = calloc(1, sizeof(*list))))
        return E_OUTOFMEMORY;
    list->IAudioFormatEnumerator_iface.lpVtbl = &formats_vtbl;
    list->references = 1;
    *enumerator = &list->IAudioFormatEnumerator_iface;
    return S_OK;
}

/* Windows does not look at the block size here */
static HRESULT check_object_format(const WAVEFORMATEX *format)
{
    if (!format)
        return E_POINTER;
    if (format->wFormatTag != WAVE_FORMAT_IEEE_FLOAT || format->nChannels != 1 || format->wBitsPerSample != object_format.wBitsPerSample)
        return E_INVALIDARG;
    return format->nSamplesPerSec == OBJECT_RATE ? S_OK : AUDCLNT_E_UNSUPPORTED_FORMAT;
}

static HRESULT WINAPI spatial_GetMaxFrameCount(ISpatialAudioClient *iface, const WAVEFORMATEX *format, UINT32 *count)
{
    HRESULT hr;

    if (!count)
        return E_POINTER;
    *count = 0;
    if (SUCCEEDED(hr = check_object_format(format)))
        *count = OBJECT_RATE / PASSES_PER_SECOND;
    return hr;
}

static HRESULT WINAPI spatial_IsAudioObjectFormatSupported(ISpatialAudioClient *iface, const WAVEFORMATEX *format)
{
    return check_object_format(format);
}

static HRESULT WINAPI spatial_IsSpatialAudioStreamAvailable(ISpatialAudioClient *iface, REFIID stream, const PROPVARIANT *information)
{
    /* TODO: ISpatialAudioObjectRenderStreamForMetadata and ISpatialAudioObjectRenderStreamForHrtf */
    return IsEqualIID(stream, &IID_ISpatialAudioObjectRenderStream) ? S_OK : SPTLAUDCLNT_E_STREAM_NOT_AVAILABLE;
}

static HRESULT open_stream(struct spatial_stream *stream, IMMDevice *device, HANDLE event)
{
    WAVEFORMATEXTENSIBLE format = { { WAVE_FORMAT_EXTENSIBLE } };
    HRESULT hr;

    if (FAILED(hr = get_mix(device, &stream->channels, &stream->speakers)))
        return hr;
    if (!stream->channels || stream->channels > 32)
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    format.Format.nChannels = (WORD)stream->channels;
    format.Format.nSamplesPerSec = OBJECT_RATE;
    format.Format.wBitsPerSample = 8 * sizeof(float);
    format.Format.nBlockAlign = (WORD)(stream->channels * sizeof(float));
    format.Format.nAvgBytesPerSec = OBJECT_RATE * format.Format.nBlockAlign;
    format.Format.cbSize = sizeof(format) - sizeof(format.Format);
    format.Samples.wValidBitsPerSample = format.Format.wBitsPerSample;
    format.dwChannelMask = stream->speakers;
    format.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    if (FAILED(hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&stream->client)) ||
        FAILED(hr = IAudioClient_Initialize(stream->client, AUDCLNT_SHAREMODE_SHARED,
                                            AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, BUFFER_DURATION, 0,
                                            &format.Format, NULL)) ||
        FAILED(hr = IAudioClient_SetEventHandle(stream->client, event)) ||
        FAILED(hr = IAudioClient_GetBufferSize(stream->client, &stream->buffer_frames)))
        return hr;
    stream->pass_frames = min(stream->buffer_frames, OBJECT_RATE / PASSES_PER_SECOND);
    return IAudioClient_GetService(stream->client, &IID_IAudioRenderClient, (void **)&stream->render);
}

static BOOL hold_dynamic_objects(struct spatial_stream *stream, UINT32 least, UINT32 most)
{
    LONG held = ReadNoFence(&dynamic_held), before;
    UINT32 taken;

    for (;; held = before)
    {
        assert(held >= 0 && held <= DYNAMIC_OBJECTS);
        taken = min(most, (UINT32)(DYNAMIC_OBJECTS - held));
        if (taken < least)
            return FALSE;
        if ((before = InterlockedCompareExchange(&dynamic_held, held + (LONG)taken, held)) == held)
            break;
    }
    stream->dynamic_objects = taken;
    return TRUE;
}

static HRESULT WINAPI spatial_ActivateSpatialAudioStream(ISpatialAudioClient *iface, const PROPVARIANT *value, REFIID iid, void **result)
{
    const SpatialAudioObjectRenderStreamActivationParams *params;
    struct spatial_stream *stream;
    HRESULT hr;

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!value)
        return E_POINTER;
    if (value->vt != VT_BLOB || value->blob.cbSize < sizeof(*params) || !value->blob.pBlobData)
        return E_INVALIDARG;
    params = (const SpatialAudioObjectRenderStreamActivationParams *)value->blob.pBlobData;
    if (!params->EventHandle || params->EventHandle == INVALID_HANDLE_VALUE || (params->StaticObjectTypeMask & AudioObjectType_Dynamic) ||
        (!params->StaticObjectTypeMask && !params->MaxDynamicObjectCount) || params->MinDynamicObjectCount > params->MaxDynamicObjectCount ||
        params->MaxDynamicObjectCount > dynamic_objects(spatial_from_interface(iface)))
        return E_INVALIDARG;
    if (FAILED(hr = check_object_format(params->ObjectFormat)))
        return hr;
    if (!IsEqualIID(iid, &IID_ISpatialAudioObjectRenderStream))
        return E_NOINTERFACE;

    if (!(stream = calloc(1, sizeof(*stream))))
        return E_OUTOFMEMORY;
    if (!hold_dynamic_objects(stream, params->MinDynamicObjectCount, params->MaxDynamicObjectCount))
    {
        free(stream);
        return SPTLAUDCLNT_E_NO_MORE_OBJECTS;
    }
    stream->ISpatialAudioObjectRenderStream_iface.lpVtbl = &stream_vtbl;
    stream->references = 1;
    stream->mask = params->StaticObjectTypeMask;
    InitializeSRWLock(&stream->lock);
    if (FAILED(hr = open_stream(stream, spatial_from_interface(iface)->device, params->EventHandle)))
    {
        if (stream->client)
            IAudioClient_Release(stream->client);
        InterlockedExchangeAdd(&dynamic_held, -(LONG)stream->dynamic_objects);
        free(stream);
        return hr;
    }
    stream->headphones = stream->channels == 2 && headphone_sound_enabled(&spatial_from_interface(iface)->endpoint);
    if ((stream->notify = params->NotifyObject))
        ISpatialAudioObjectRenderStreamNotify_AddRef(stream->notify);
    *result = &stream->ISpatialAudioObjectRenderStream_iface;
    return S_OK;
}

static const ISpatialAudioClientVtbl spatial_vtbl =
{
    spatial_QueryInterface,
    spatial_AddRef,
    spatial_Release,
    spatial_GetStaticObjectPosition,
    spatial_GetNativeStaticObjectTypeMask,
    spatial_GetMaxDynamicObjectCount,
    spatial_GetSupportedAudioObjectFormatEnumerator,
    spatial_GetMaxFrameCount,
    spatial_IsAudioObjectFormatSupported,
    spatial_IsSpatialAudioStreamAvailable,
    spatial_ActivateSpatialAudioStream
};

HRESULT SpatialAudioClient_Create(const struct endpoint *endpoint, IMMDevice *device, ISpatialAudioClient **result)
{
    struct spatial_client *client;

    *result = NULL;
    if (!(client = calloc(1, sizeof(*client))))
        return E_OUTOFMEMORY;
    client->ISpatialAudioClient_iface.lpVtbl = &spatial_vtbl;
    client->references = 1;
    client->device = device;
    client->endpoint = endpoint->guid;
    IMMDevice_AddRef(device);
    *result = &client->ISpatialAudioClient_iface;
    return S_OK;
}
