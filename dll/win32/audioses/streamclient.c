/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IAudioClient3 and the services of a stream
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <devicetopology.h>
#include <spatialaudioclient.h>
#include <wine/debug.h>

#include "endpoint.h"
#include "activate.h"
#include "services.h"
#include "sessions.h"
#include "streams.h"

WINE_DEFAULT_DEBUG_CHANNEL(audioses);

#define STREAM_FLAGS (AUDCLNT_STREAMFLAGS_CROSSPROCESS | AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK | \
                      AUDCLNT_STREAMFLAGS_NOPERSIST | AUDCLNT_STREAMFLAGS_RATEADJUST | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | \
                      AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY | AUDCLNT_SESSIONFLAGS_EXPIREWHENUNOWNED | \
                      AUDCLNT_SESSIONFLAGS_DISPLAY_HIDE | AUDCLNT_SESSIONFLAGS_DISPLAY_HIDEWHENEXPIRED)

#define SETTING_ALLOWED 3
#define SETTING_PRIORITY 4

struct stream_client
{
    IAudioClient3 IAudioClient3_iface;
    IAudioRenderClient IAudioRenderClient_iface;
    IAudioCaptureClient IAudioCaptureClient_iface;
    IAudioClock IAudioClock_iface;
    IAudioClock2 IAudioClock2_iface;
    IAudioClockAdjustment IAudioClockAdjustment_iface;
    IAudioStreamVolume IAudioStreamVolume_iface;
    LONG references;
    IUnknown *marshaler;
    IMMDevice *device;
    GUID endpoint;
    EDataFlow flow;

    /* Initialize sets these once, stream last and with a barrier; nothing changes them until the client is gone */
    struct audio_stream *volatile stream;
    struct audio_session *session;
    struct session_control *control;
    DWORD flags;
    UINT channels;
    UINT block_align;
    UINT32 aligned_frames; /* the size that an Initialize with a size between two possible ones asks for */
    float *volumes;
    float *session_volumes;

    SRWLOCK state_lock; /* one Initialize, and the running state */
    BOOL running;
    BOOL call_device;
    BOOL call;
    BOOL call_running;
    SRWLOCK volume_lock; /* the volumes and the generation of the session's */
    LONG generation;
    UINT64 written;
    float loudest;
};

static struct stream_client *client_from_interface(IAudioClient3 *iface)
{
    return CONTAINING_RECORD(iface, struct stream_client, IAudioClient3_iface);
}

static struct audio_stream *get_stream(struct stream_client *client)
{
    return ReadPointerAcquire((void *volatile *)&client->stream);
}

/* Gives the stream the product of its own volumes and the session's, if one of them changed */
static void update_volumes(struct stream_client *client, struct audio_stream *stream, BOOL changed)
{
    float master;
    BOOL mute;

    AcquireSRWLockExclusive(&client->volume_lock);
    if (changed)
        client->generation = 0;
    if (session_get_levels(client->session, &client->generation, &master, &mute, client->session_volumes, client->channels) == S_OK)
        stream_set_volumes(stream, mute ? 0.0f : master, client->volumes, client->session_volumes);
    ReleaseSRWLockExclusive(&client->volume_lock);
}

static void report_stream(struct stream_client *client, const char *event)
{
    WCHAR path[MAX_PATH] = L"";

    GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    ERR("%s: %s, %I64u frames written, loudest sample %u of 1000\n", debugstr_w(path), event, client->written,
        (UINT)(client->loudest * 1000));
}

static HRESULT WINAPI client_QueryInterface(IAudioClient3 *iface, REFIID iid, void **object)
{
    struct stream_client *client = client_from_interface(iface);

    if (!object)
        return E_POINTER;
    *object = NULL;
    if (IsEqualIID(iid, &IID_IMarshal))
        return IUnknown_QueryInterface(client->marshaler, iid, object);
    /* Windows gives this one here too, without a stream */
    if (IsEqualIID(iid, &IID_IAudioClockAdjustment))
        iface = NULL;
    else if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAudioClient) && !IsEqualIID(iid, &IID_IAudioClient2) &&
        !IsEqualIID(iid, &IID_IAudioClient3))
        return E_NOINTERFACE;
    IAudioClient3_AddRef(&client->IAudioClient3_iface);
    *object = iface ? (void *)iface : &client->IAudioClockAdjustment_iface;
    return S_OK;
}

static ULONG WINAPI client_AddRef(IAudioClient3 *iface)
{
    return InterlockedIncrement(&client_from_interface(iface)->references);
}

static ULONG WINAPI client_Release(IAudioClient3 *iface)
{
    struct stream_client *client = client_from_interface(iface);
    ULONG references = InterlockedDecrement(&client->references);

    if (references)
        return references;
    if (client->stream)
    {
        stream_stop(client->stream);
        if (client->running)
            session_stream_stopped(client->session, client->call_running);
        if (client->flow == eRender)
            report_stream(client, "stream released");
        stream_destroy(client->stream);
        session_release(client->session);
    }
    free(client->volumes);
    IUnknown_Release(client->marshaler);
    IMMDevice_Release(client->device);
    free(client);
    return 0;
}

/* What Windows 11 refuses before it asks the device, and with which code */
static HRESULT check_format(const WAVEFORMATEX *format)
{
    const WAVEFORMATEXTENSIBLE *extended = (const WAVEFORMATEXTENSIBLE *)format;
    UINT bits = format->wBitsPerSample, valid_bits = bits;
    BOOL is_pcm, is_float;

    if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
    {
        if (format->cbSize < sizeof(*extended) - sizeof(*format))
            return E_INVALIDARG;
        is_pcm = IsEqualGUID(&extended->SubFormat, &KSDATAFORMAT_SUBTYPE_PCM);
        is_float = IsEqualGUID(&extended->SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
        valid_bits = extended->Samples.wValidBitsPerSample;
    }
    else
    {
        is_pcm = format->wFormatTag == WAVE_FORMAT_PCM;
        is_float = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
        if (!is_pcm && !is_float)
            return AUDCLNT_E_UNSUPPORTED_FORMAT;
        /* Without a channel mask there is only mono and stereo */
        if (format->nChannels > 2)
            return E_INVALIDARG;
    }

    if (!format->nChannels || !format->nSamplesPerSec || !valid_bits || valid_bits > bits ||
        format->nBlockAlign != format->nChannels * bits / 8 || format->nAvgBytesPerSec != format->nBlockAlign * format->nSamplesPerSec)
        return E_INVALIDARG;
    if (is_pcm)
    {
        if (bits != 8 && bits != 16 && bits != 24 && bits != 32)
            return E_INVALIDARG;
        return valid_bits == bits || (bits == 32 && valid_bits == 24) ? S_OK : AUDCLNT_E_UNSUPPORTED_FORMAT;
    }
    if (is_float)
    {
        if (bits != 32 && bits != 64)
            return E_INVALIDARG;
        return bits == 32 && valid_bits == 32 ? S_OK : AUDCLNT_E_UNSUPPORTED_FORMAT;
    }
    return AUDCLNT_E_UNSUPPORTED_FORMAT;
}

/* In shared mode only the sample type can differ from the engine's format, unless the program asks for a conversion */
static HRESULT check_shared_format(struct stream_client *client, DWORD flags, const WAVEFORMATEX *format)
{
    WAVEFORMATEXTENSIBLE mix;
    HRESULT hr;

    if (flags & AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM)
        return S_OK;
    if (FAILED(hr = stream_get_mix_format(&client->endpoint, client->flow, &mix)))
        return hr;
    if ((format->nChannels != mix.Format.nChannels && ((flags & AUDCLNT_STREAMFLAGS_LOOPBACK) || !stream_takes_channels(&client->endpoint, client->flow, format->nChannels))) ||
        (format->nSamplesPerSec != mix.Format.nSamplesPerSec && !(flags & AUDCLNT_STREAMFLAGS_RATEADJUST)))
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    return S_OK;
}

/* The settings of the Advanced page of the Sound control panel; without a value exclusive streams are allowed and go first */
static BOOL read_exclusive_setting(struct stream_client *client, DWORD id)
{
    static const GUID settings = { 0xb3f8fa53, 0x0004, 0x438e, { 0x90, 0x03, 0x51, 0xa4, 0x6e, 0x13, 0x9b, 0xfc } };
    struct endpoint endpoint = { client->endpoint, client->flow };
    PROPERTYKEY property = { settings, id };
    PROPVARIANT value;
    BOOL set = TRUE;
    HKEY key;

    if (FAILED(endpoint_open_key(&endpoint, L"Properties", KEY_QUERY_VALUE, &key)))
        return TRUE;
    PropVariantInit(&value);
    if (SUCCEEDED(property_read(key, &property, &value)))
    {
        set = value.vt != VT_UI4 || value.ulVal;
        PropVariantClear(&value);
    }
    RegCloseKey(key);
    return set;
}

static HRESULT initialize(struct stream_client *client, AUDCLNT_SHAREMODE share, DWORD flags, REFERENCE_TIME duration,
                          REFERENCE_TIME period, const WAVEFORMATEX *format, const GUID *session)
{
    struct stream_request request;
    struct audio_stream *stream;
    HRESULT hr;
    UINT i;

    request.endpoint = client->endpoint;
    request.flow = client->flow;
    request.share = share;
    request.flags = flags;
    request.duration = duration;
    request.period = period;
    request.format = format;
    request.priority = read_exclusive_setting(client, SETTING_PRIORITY);
    if (FAILED(hr = session_open(client->device, session, format->nChannels, flags, &client->session)))
        return hr;
    request.session = session_get_slot(client->session);
    if (!(client->volumes = malloc(2 * format->nChannels * sizeof(*client->volumes))))
        hr = E_OUTOFMEMORY;
    else
        hr = stream_create(&request, &stream, &client->aligned_frames);
    if (FAILED(hr))
    {
        ERR("no stream for format %#x, %lu Hz, %u channels, %u bits, share mode %u: %#lx\n", format->wFormatTag, format->nSamplesPerSec,
            format->nChannels, format->wBitsPerSample, share, hr);
        free(client->volumes);
        client->volumes = NULL;
        session_release(client->session);
        client->session = NULL;
        return hr;
    }
    client->session_volumes = client->volumes + format->nChannels;
    for (i = 0; i < format->nChannels; i++)
        client->volumes[i] = 1.0f;
    client->channels = format->nChannels;
    client->block_align = format->nBlockAlign;
    client->flags = flags;
    update_volumes(client, stream, TRUE);
    WritePointerRelease((void *volatile *)&client->stream, stream);
    return S_OK;
}

static HRESULT WINAPI client_Initialize(IAudioClient3 *iface, AUDCLNT_SHAREMODE share, DWORD flags, REFERENCE_TIME duration,
                                        REFERENCE_TIME period, const WAVEFORMATEX *format, const GUID *session)
{
    struct stream_client *client = client_from_interface(iface);
    HRESULT hr;

    if (!format)
        return E_POINTER;
    if (share != AUDCLNT_SHAREMODE_SHARED && share != AUDCLNT_SHAREMODE_EXCLUSIVE)
        return E_INVALIDARG;
    if (flags & ~(DWORD)STREAM_FLAGS)
        return AUDCLNT_E_INVALID_STREAM_FLAG;
    if ((flags & AUDCLNT_STREAMFLAGS_LOOPBACK) && client->flow != eRender)
        return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
    if (share == AUDCLNT_SHAREMODE_EXCLUSIVE)
    {
        if (!read_exclusive_setting(client, SETTING_ALLOWED))
            return AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED;
        if (flags & (AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_CROSSPROCESS | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM))
            return E_INVALIDARG;
        if ((flags & AUDCLNT_STREAMFLAGS_EVENTCALLBACK) && (!period || period != duration))
            return AUDCLNT_E_BUFDURATION_PERIOD_NOT_EQUAL;
    }
    if (FAILED(hr = check_format(format)) ||
        (share == AUDCLNT_SHAREMODE_SHARED && FAILED(hr = check_shared_format(client, flags, format))))
        return hr;
    AcquireSRWLockExclusive(&client->state_lock);
    hr = client->stream ? AUDCLNT_E_ALREADY_INITIALIZED : initialize(client, share, flags, duration, period, format, session);
    ReleaseSRWLockExclusive(&client->state_lock);
    return hr;
}

static HRESULT WINAPI client_GetBufferSize(IAudioClient3 *iface, UINT32 *frames)
{
    struct stream_client *client = client_from_interface(iface);
    struct audio_stream *stream = get_stream(client);

    if (!frames)
        return E_POINTER;
    *frames = client->aligned_frames;
    if (!stream && *frames)
        return S_OK;
    return stream ? stream_get_buffer_size(stream, frames) : AUDCLNT_E_NOT_INITIALIZED;
}

static HRESULT WINAPI client_GetStreamLatency(IAudioClient3 *iface, REFERENCE_TIME *latency)
{
    struct audio_stream *stream = get_stream(client_from_interface(iface));

    if (!latency)
        return E_POINTER;
    return stream ? stream_get_latency(stream, latency) : AUDCLNT_E_NOT_INITIALIZED;
}

static HRESULT WINAPI client_GetCurrentPadding(IAudioClient3 *iface, UINT32 *frames)
{
    struct audio_stream *stream = get_stream(client_from_interface(iface));

    if (!frames)
        return E_POINTER;
    return stream ? stream_get_padding(stream, frames) : AUDCLNT_E_NOT_INITIALIZED;
}

static HRESULT copy_format(const WAVEFORMATEXTENSIBLE *format, WAVEFORMATEX **copy)
{
    if (!(*copy = CoTaskMemAlloc(sizeof(*format))))
        return E_OUTOFMEMORY;
    CopyMemory(*copy, format, sizeof(*format));
    return S_OK;
}

static HRESULT WINAPI client_IsFormatSupported(IAudioClient3 *iface, AUDCLNT_SHAREMODE share, const WAVEFORMATEX *format,
                                               WAVEFORMATEX **closest)
{
    struct stream_client *client = client_from_interface(iface);
    WAVEFORMATEXTENSIBLE mix;
    HRESULT hr;

    if (closest)
        *closest = NULL;
    if (!format || (share == AUDCLNT_SHAREMODE_SHARED && !closest))
        return E_POINTER;
    if (share != AUDCLNT_SHAREMODE_SHARED && share != AUDCLNT_SHAREMODE_EXCLUSIVE)
        return E_INVALIDARG;
    if (share == AUDCLNT_SHAREMODE_EXCLUSIVE && !read_exclusive_setting(client, SETTING_ALLOWED))
        return AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED;
    if (FAILED(hr = check_format(format)))
        return hr;
    if (share != AUDCLNT_SHAREMODE_SHARED || SUCCEEDED(hr = check_shared_format(client, 0, format)))
        hr = stream_supports_format(&client->endpoint, client->flow, share, format);
    if (hr != AUDCLNT_E_UNSUPPORTED_FORMAT || share != AUDCLNT_SHAREMODE_SHARED)
        return hr;
    /* In shared mode the engine's own format is the closest match */
    if (FAILED(hr = stream_get_mix_format(&client->endpoint, client->flow, &mix)) || FAILED(hr = copy_format(&mix, closest)))
        return hr;
    return S_FALSE;
}

static HRESULT WINAPI client_GetMixFormat(IAudioClient3 *iface, WAVEFORMATEX **format)
{
    struct stream_client *client = client_from_interface(iface);
    WAVEFORMATEXTENSIBLE mix;
    HRESULT hr;

    if (!format)
        return E_POINTER;
    *format = NULL;
    if (FAILED(hr = stream_get_mix_format(&client->endpoint, client->flow, &mix)))
        return hr;
    return copy_format(&mix, format);
}

static HRESULT WINAPI client_GetDevicePeriod(IAudioClient3 *iface, REFERENCE_TIME *normal, REFERENCE_TIME *minimum)
{
    struct stream_client *client = client_from_interface(iface);
    REFERENCE_TIME periods[2];
    HRESULT hr;

    if (!normal && !minimum)
        return E_POINTER;
    if (FAILED(hr = stream_get_periods(&client->endpoint, client->flow, &periods[0], &periods[1])))
        return hr;
    if (normal)
        *normal = periods[0];
    if (minimum)
        *minimum = periods[1];
    return S_OK;
}

static HRESULT WINAPI client_Start(IAudioClient3 *iface)
{
    struct stream_client *client = client_from_interface(iface);
    struct audio_stream *stream = get_stream(client);
    BOOL changed, call;
    HRESULT hr;

    if (!stream)
        return AUDCLNT_E_NOT_INITIALIZED;
    update_volumes(client, stream, FALSE);
    AcquireSRWLockExclusive(&client->state_lock);
    hr = stream_start(stream);
    if ((changed = SUCCEEDED(hr) && !client->running))
    {
        client->running = TRUE;
        client->call_running = client->call && !(client->flags & AUDCLNT_STREAMFLAGS_LOOPBACK);
    }
    call = client->call_running;
    ReleaseSRWLockExclusive(&client->state_lock);
    /* This calls the program, which may call the client */
    if (changed)
        session_stream_started(client->session, call);
    if (changed && client->flow == eRender)
        report_stream(client, "stream started");
    return hr;
}

static HRESULT WINAPI client_Stop(IAudioClient3 *iface)
{
    struct stream_client *client = client_from_interface(iface);
    struct audio_stream *stream = get_stream(client);
    BOOL changed, call;
    HRESULT hr;

    if (!stream)
        return AUDCLNT_E_NOT_INITIALIZED;
    AcquireSRWLockExclusive(&client->state_lock);
    hr = stream_stop(stream);
    /* A stream whose device is gone does not run any more either */
    changed = client->running;
    client->running = FALSE;
    call = client->call_running;
    ReleaseSRWLockExclusive(&client->state_lock);
    if (changed)
        session_stream_stopped(client->session, call);
    return hr;
}

static HRESULT WINAPI client_Reset(IAudioClient3 *iface)
{
    struct audio_stream *stream = get_stream(client_from_interface(iface));

    return stream ? stream_reset(stream) : AUDCLNT_E_NOT_INITIALIZED;
}

static HRESULT WINAPI client_SetEventHandle(IAudioClient3 *iface, HANDLE event)
{
    struct audio_stream *stream = get_stream(client_from_interface(iface));

    if (!event)
        return E_INVALIDARG;
    return stream ? stream_set_event(stream, event) : AUDCLNT_E_NOT_INITIALIZED;
}

static HRESULT WINAPI client_GetService(IAudioClient3 *iface, REFIID iid, void **service)
{
    struct stream_client *client = client_from_interface(iface);
    struct audio_stream *stream = get_stream(client);
    UINT32 padding;
    BOOL renders;

    if (!service)
        return E_POINTER;
    *service = NULL;
    if (!stream)
        return AUDCLNT_E_NOT_INITIALIZED;
    if (stream_get_padding(stream, &padding) == AUDCLNT_E_DEVICE_INVALIDATED)
        return AUDCLNT_E_DEVICE_INVALIDATED;
    if (IsEqualIID(iid, &IID_IAudioSessionControl) || IsEqualIID(iid, &IID_ISimpleAudioVolume) || IsEqualIID(iid, &IID_IChannelAudioVolume))
        return session_get_stream_control(client->session, (IUnknown *)iface, &client->control, iid, service);

    renders = client->flow == eRender && !(client->flags & AUDCLNT_STREAMFLAGS_LOOPBACK);
    if (IsEqualIID(iid, &IID_IAudioRenderClient))
    {
        if (!renders)
            return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
        *service = &client->IAudioRenderClient_iface;
    }
    else if (IsEqualIID(iid, &IID_IAudioCaptureClient))
    {
        if (renders)
            return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
        *service = &client->IAudioCaptureClient_iface;
    }
    else if (IsEqualIID(iid, &IID_IAudioClock))
        *service = &client->IAudioClock_iface;
    else if (IsEqualIID(iid, &IID_IAudioStreamVolume))
        *service = &client->IAudioStreamVolume_iface;
    else if (IsEqualIID(iid, &IID_IAudioClockAdjustment))
    {
        if (!(client->flags & AUDCLNT_STREAMFLAGS_RATEADJUST))
            return E_INVALIDARG;
        *service = &client->IAudioClockAdjustment_iface;
    }
    else
        return E_NOINTERFACE;
    IAudioClient3_AddRef(iface);
    return S_OK;
}

static HRESULT WINAPI client_IsOffloadCapable(IAudioClient3 *iface, AUDIO_STREAM_CATEGORY category, BOOL *capable)
{
    if (!capable)
        return E_INVALIDARG;
    *capable = FALSE;
    return S_OK;
}

static HRESULT WINAPI client_SetClientProperties(IAudioClient3 *iface, const AudioClientProperties *properties)
{
    struct stream_client *client = client_from_interface(iface);

    if (!properties)
        return E_POINTER;
    /* The structure of Windows 8 ends before Options */
    if (properties->cbSize != sizeof(*properties) && properties->cbSize != FIELD_OFFSET(AudioClientProperties, Options))
        return E_INVALIDARG;
    /* TODO: use the raw option */
    if (properties->bIsOffload)
        return AUDCLNT_E_ENDPOINT_OFFLOAD_NOT_CAPABLE;
    if (client->flow == eRender)
        client->call = client->call_device || properties->eCategory == AudioCategory_Communications;
    return S_OK;
}

static HRESULT WINAPI client_GetBufferSizeLimits(IAudioClient3 *iface, const WAVEFORMATEX *format, BOOL event, REFERENCE_TIME *minimum,
                                                 REFERENCE_TIME *maximum)
{
    if (!format || !minimum || !maximum)
        return E_POINTER;
    /* The limits are those of a hardware engine */
    return AUDCLNT_E_OFFLOAD_MODE_ONLY;
}

static UINT32 frames_from_time(REFERENCE_TIME time, UINT32 rate)
{
    return (UINT32)((time * rate + 5000000) / 10000000);
}

static HRESULT get_engine_period(struct stream_client *client, WAVEFORMATEXTENSIBLE *mix, UINT32 *frames)
{
    REFERENCE_TIME normal, minimum;
    HRESULT hr;

    if (FAILED(hr = stream_get_mix_format(&client->endpoint, client->flow, mix)) ||
        FAILED(hr = stream_get_periods(&client->endpoint, client->flow, &normal, &minimum)))
        return hr;
    *frames = frames_from_time(normal, mix->Format.nSamplesPerSec);
    return S_OK;
}

static HRESULT WINAPI client_GetSharedModeEnginePeriod(IAudioClient3 *iface, const WAVEFORMATEX *format, UINT32 *normal, UINT32 *fundamental,
                                                       UINT32 *minimum, UINT32 *maximum)
{
    WAVEFORMATEXTENSIBLE mix;
    UINT32 frames;
    HRESULT hr;

    if (!format || !normal || !fundamental || !minimum || !maximum)
        return E_POINTER;
    if (FAILED(hr = get_engine_period(client_from_interface(iface), &mix, &frames)))
        return hr;
    if (format->nSamplesPerSec != mix.Format.nSamplesPerSec || format->nChannels != mix.Format.nChannels)
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    /* TODO: periods below the default one */
    *normal = *fundamental = *minimum = *maximum = frames;
    return S_OK;
}

static HRESULT WINAPI client_GetCurrentSharedModeEnginePeriod(IAudioClient3 *iface, WAVEFORMATEX **format, UINT32 *period)
{
    WAVEFORMATEXTENSIBLE mix;
    HRESULT hr;

    if (!format || !period)
        return E_POINTER;
    *format = NULL;
    if (FAILED(hr = get_engine_period(client_from_interface(iface), &mix, period)))
        return hr;
    return copy_format(&mix, format);
}

static HRESULT WINAPI client_InitializeSharedAudioStream(IAudioClient3 *iface, DWORD flags, UINT32 period, const WAVEFORMATEX *format,
                                                         const GUID *session)
{
    WAVEFORMATEXTENSIBLE mix;
    UINT32 frames;
    HRESULT hr;

    if (!format)
        return E_POINTER;
    /* The documentation names only the event flag; browsers also give AUDCLNT_STREAMFLAGS_NOPERSIST */
    if (flags & (AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_RATEADJUST))
        return AUDCLNT_E_INVALID_STREAM_FLAG;
    if (FAILED(hr = get_engine_period(client_from_interface(iface), &mix, &frames)))
        return hr;
    if (period != frames)
        return AUDCLNT_E_INVALID_DEVICE_PERIOD;
    return client_Initialize(iface, AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, format, session);
}

static const IAudioClient3Vtbl client_vtbl =
{
    client_QueryInterface,
    client_AddRef,
    client_Release,
    client_Initialize,
    client_GetBufferSize,
    client_GetStreamLatency,
    client_GetCurrentPadding,
    client_IsFormatSupported,
    client_GetMixFormat,
    client_GetDevicePeriod,
    client_Start,
    client_Stop,
    client_Reset,
    client_SetEventHandle,
    client_GetService,
    client_IsOffloadCapable,
    client_SetClientProperties,
    client_GetBufferSizeLimits,
    client_GetSharedModeEnginePeriod,
    client_GetCurrentSharedModeEnginePeriod,
    client_InitializeSharedAudioStream
};

/* The services share the references of the client */
#define SERVICE(type, name) \
static struct stream_client *client_from_##name(type *iface) \
{ \
    return CONTAINING_RECORD(iface, struct stream_client, type##_iface); \
} \
static ULONG WINAPI name##_AddRef(type *iface) \
{ \
    return IAudioClient3_AddRef(&client_from_##name(iface)->IAudioClient3_iface); \
} \
static ULONG WINAPI name##_Release(type *iface) \
{ \
    return IAudioClient3_Release(&client_from_##name(iface)->IAudioClient3_iface); \
}

static HRESULT query_service(struct stream_client *client, REFIID iid, const IID *const *known, UINT count, void *iface, void **object)
{
    UINT i;

    if (!object)
        return E_POINTER;
    *object = NULL;
    if (IsEqualIID(iid, &IID_IMarshal))
        return IUnknown_QueryInterface(client->marshaler, iid, object);
    for (i = 0; i < count; i++)
    {
        if (!IsEqualIID(iid, known[i]))
            continue;
        IAudioClient3_AddRef(&client->IAudioClient3_iface);
        *object = iface;
        return S_OK;
    }
    return E_NOINTERFACE;
}

SERVICE(IAudioRenderClient, render)

static HRESULT WINAPI render_QueryInterface(IAudioRenderClient *iface, REFIID iid, void **object)
{
    static const IID *const known[] = { &IID_IUnknown, &IID_IAudioRenderClient };

    return query_service(client_from_render(iface), iid, known, ARRAYSIZE(known), iface, object);
}

static HRESULT WINAPI render_GetBuffer(IAudioRenderClient *iface, UINT32 frames, BYTE **data)
{
    if (!data)
        return E_POINTER;
    *data = NULL;
    return stream_get_render_buffer(client_from_render(iface)->stream, frames, data);
}

static HRESULT WINAPI render_ReleaseBuffer(IAudioRenderClient *iface, UINT32 frames, DWORD flags)
{
    struct stream_client *client = client_from_render(iface);
    float peak = 0.0f;
    HRESULT hr;

    if (flags & ~(DWORD)AUDCLNT_BUFFERFLAGS_SILENT)
        return E_INVALIDARG;
    update_volumes(client, client->stream, FALSE);
    hr = stream_release_render_buffer(client->stream, frames, flags, &peak);
    if (SUCCEEDED(hr) && frames)
    {
        session_report_peak(client->session, peak);
        if (peak > client->loudest)
        {
            BOOL first = client->loudest == 0.0f;

            client->loudest = peak;
            if (first)
                report_stream(client, "first sound");
        }
        client->written += frames;
    }
    return hr;
}

static const IAudioRenderClientVtbl render_vtbl = { render_QueryInterface, render_AddRef, render_Release, render_GetBuffer, render_ReleaseBuffer };

SERVICE(IAudioCaptureClient, capture)

static HRESULT WINAPI capture_QueryInterface(IAudioCaptureClient *iface, REFIID iid, void **object)
{
    static const IID *const known[] = { &IID_IUnknown, &IID_IAudioCaptureClient };

    return query_service(client_from_capture(iface), iid, known, ARRAYSIZE(known), iface, object);
}

static HRESULT WINAPI capture_GetBuffer(IAudioCaptureClient *iface, BYTE **data, UINT32 *frames, DWORD *flags, UINT64 *position, UINT64 *time)
{
    struct stream_client *client = client_from_capture(iface);

    if (data)
        *data = NULL;
    if (!data || !frames || !flags)
        return E_POINTER;
    *frames = 0;
    update_volumes(client, client->stream, FALSE);
    return stream_get_capture_buffer(client->stream, data, frames, flags, position, time);
}

static HRESULT WINAPI capture_ReleaseBuffer(IAudioCaptureClient *iface, UINT32 frames)
{
    return stream_release_capture_buffer(client_from_capture(iface)->stream, frames);
}

static HRESULT WINAPI capture_GetNextPacketSize(IAudioCaptureClient *iface, UINT32 *frames)
{
    return frames ? stream_get_next_packet(client_from_capture(iface)->stream, frames) : E_POINTER;
}

static const IAudioCaptureClientVtbl capture_vtbl =
{
    capture_QueryInterface, capture_AddRef, capture_Release, capture_GetBuffer, capture_ReleaseBuffer, capture_GetNextPacketSize
};

SERVICE(IAudioClock, clock)
SERVICE(IAudioClock2, clock2)

static HRESULT query_clock(struct stream_client *client, REFIID iid, void **object)
{
    static const IID *const first[] = { &IID_IUnknown, &IID_IAudioClock };
    static const IID *const second[] = { &IID_IAudioClock2 };

    if (IsEqualIID(iid, &IID_IAudioClock2))
        return query_service(client, iid, second, ARRAYSIZE(second), &client->IAudioClock2_iface, object);
    return query_service(client, iid, first, ARRAYSIZE(first), &client->IAudioClock_iface, object);
}

static HRESULT WINAPI clock_QueryInterface(IAudioClock *iface, REFIID iid, void **object)
{
    return query_clock(client_from_clock(iface), iid, object);
}

static HRESULT WINAPI clock_GetFrequency(IAudioClock *iface, UINT64 *frequency)
{
    return frequency ? stream_get_frequency(client_from_clock(iface)->stream, frequency) : E_POINTER;
}

static HRESULT WINAPI clock_GetPosition(IAudioClock *iface, UINT64 *position, UINT64 *time)
{
    return position ? stream_get_position(client_from_clock(iface)->stream, position, time) : E_POINTER;
}

static HRESULT WINAPI clock_GetCharacteristics(IAudioClock *iface, DWORD *characteristics)
{
    if (!characteristics)
        return E_POINTER;
    *characteristics = AUDIOCLOCK_CHARACTERISTIC_FIXED_FREQ;
    return S_OK;
}

static const IAudioClockVtbl clock_vtbl =
{
    clock_QueryInterface, clock_AddRef, clock_Release, clock_GetFrequency, clock_GetPosition, clock_GetCharacteristics
};

static HRESULT WINAPI clock2_QueryInterface(IAudioClock2 *iface, REFIID iid, void **object)
{
    return query_clock(client_from_clock2(iface), iid, object);
}

static HRESULT WINAPI clock2_GetDevicePosition(IAudioClock2 *iface, UINT64 *position, UINT64 *time)
{
    struct stream_client *client = client_from_clock2(iface);
    UINT64 frequency, units, rate;
    WAVEFORMATEXTENSIBLE mix;
    HRESULT hr;

    if (!position)
        return E_POINTER;
    /* FIXME: this is the position of the client's stream in frames of the engine, not the one of the hardware */
    if (FAILED(hr = stream_get_position(client->stream, &units, time)) || FAILED(hr = stream_get_frequency(client->stream, &frequency)) ||
        FAILED(hr = stream_get_mix_format(&client->endpoint, client->flow, &mix)))
        return hr;
    rate = mix.Format.nSamplesPerSec;
    *position = frequency ? units / frequency * rate + units % frequency * rate / frequency : 0;
    return S_OK;
}

static const IAudioClock2Vtbl clock2_vtbl = { clock2_QueryInterface, clock2_AddRef, clock2_Release, clock2_GetDevicePosition };

SERVICE(IAudioClockAdjustment, adjustment)

static HRESULT WINAPI adjustment_QueryInterface(IAudioClockAdjustment *iface, REFIID iid, void **object)
{
    static const IID *const known[] = { &IID_IUnknown, &IID_IAudioClockAdjustment };

    return query_service(client_from_adjustment(iface), iid, known, ARRAYSIZE(known), iface, object);
}

static HRESULT WINAPI adjustment_SetSampleRate(IAudioClockAdjustment *iface, float rate)
{
    if (!get_stream(client_from_adjustment(iface)))
        return AUDCLNT_E_NOT_INITIALIZED;
    if (!(rate > 0.0f))
        return E_INVALIDARG;
    /* FIXME: the rate of a running stream does not change */
    return S_OK;
}

static const IAudioClockAdjustmentVtbl adjustment_vtbl = { adjustment_QueryInterface, adjustment_AddRef, adjustment_Release, adjustment_SetSampleRate };

SERVICE(IAudioStreamVolume, volume)

static HRESULT WINAPI volume_QueryInterface(IAudioStreamVolume *iface, REFIID iid, void **object)
{
    static const IID *const known[] = { &IID_IUnknown, &IID_IAudioStreamVolume };

    return query_service(client_from_volume(iface), iid, known, ARRAYSIZE(known), iface, object);
}

static HRESULT WINAPI volume_GetChannelCount(IAudioStreamVolume *iface, UINT32 *count)
{
    if (!count)
        return E_POINTER;
    *count = client_from_volume(iface)->channels;
    return S_OK;
}

static HRESULT set_levels(struct stream_client *client, UINT32 first, UINT32 count, const float *levels)
{
    UINT32 i;

    for (i = 0; i < count; i++)
    {
        if (!(levels[i] >= 0.0f && levels[i] <= 1.0f))
            return E_INVALIDARG;
    }
    AcquireSRWLockExclusive(&client->volume_lock);
    CopyMemory(client->volumes + first, levels, count * sizeof(*levels));
    ReleaseSRWLockExclusive(&client->volume_lock);
    update_volumes(client, client->stream, TRUE);
    return S_OK;
}

static HRESULT WINAPI volume_SetChannelVolume(IAudioStreamVolume *iface, UINT32 channel, const float level)
{
    struct stream_client *client = client_from_volume(iface);

    return channel < client->channels ? set_levels(client, channel, 1, &level) : E_INVALIDARG;
}

static HRESULT WINAPI volume_GetChannelVolume(IAudioStreamVolume *iface, UINT32 channel, float *level)
{
    struct stream_client *client = client_from_volume(iface);

    if (!level)
        return E_POINTER;
    if (channel >= client->channels)
        return E_INVALIDARG;
    AcquireSRWLockShared(&client->volume_lock);
    *level = client->volumes[channel];
    ReleaseSRWLockShared(&client->volume_lock);
    return S_OK;
}

static HRESULT WINAPI volume_SetAllVolumes(IAudioStreamVolume *iface, UINT32 count, const float *levels)
{
    struct stream_client *client = client_from_volume(iface);

    if (!levels)
        return E_POINTER;
    return count == client->channels ? set_levels(client, 0, count, levels) : E_INVALIDARG;
}

static HRESULT WINAPI volume_GetAllVolumes(IAudioStreamVolume *iface, UINT32 count, float *levels)
{
    struct stream_client *client = client_from_volume(iface);

    if (!levels)
        return E_POINTER;
    if (count != client->channels)
        return E_INVALIDARG;
    AcquireSRWLockShared(&client->volume_lock);
    CopyMemory(levels, client->volumes, count * sizeof(*levels));
    ReleaseSRWLockShared(&client->volume_lock);
    return S_OK;
}

static const IAudioStreamVolumeVtbl volume_vtbl =
{
    volume_QueryInterface, volume_AddRef, volume_Release, volume_GetChannelCount, volume_SetChannelVolume, volume_GetChannelVolume,
    volume_SetAllVolumes, volume_GetAllVolumes
};

HRESULT AudioClient_Create(const struct endpoint *endpoint, IMMDevice *device, IAudioClient **result)
{
    struct stream_client *client;
    IUnknown *unknown;
    HRESULT hr;

    *result = NULL;
    if (!(client = calloc(1, sizeof(*client))))
        return E_OUTOFMEMORY;
    client->IAudioClient3_iface.lpVtbl = &client_vtbl;
    client->IAudioRenderClient_iface.lpVtbl = &render_vtbl;
    client->IAudioCaptureClient_iface.lpVtbl = &capture_vtbl;
    client->IAudioClock_iface.lpVtbl = &clock_vtbl;
    client->IAudioClock2_iface.lpVtbl = &clock2_vtbl;
    client->IAudioClockAdjustment_iface.lpVtbl = &adjustment_vtbl;
    client->IAudioStreamVolume_iface.lpVtbl = &volume_vtbl;
    client->references = 1;
    client->endpoint = endpoint->guid;
    client->flow = endpoint->flow;
    InitializeSRWLock(&client->state_lock);
    InitializeSRWLock(&client->volume_lock);
    if (FAILED(hr = CoCreateFreeThreadedMarshaler((IUnknown *)&client->IAudioClient3_iface, &client->marshaler)))
    {
        free(client);
        return hr;
    }
    client->device = device;
    IMMDevice_AddRef(device);
    if (endpoint->flow == eRender && SUCCEEDED(IMMDevice_QueryInterface(device, &IID_CallDevice, (void **)&unknown)))
    {
        client->call = client->call_device = TRUE;
        IUnknown_Release(unknown);
    }
    *result = (IAudioClient *)&client->IAudioClient3_iface;
    return S_OK;
}
