/*
 * PROJECT:     LiberNT Windows Media Audio decoder
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wine's decoder transform interface implemented with the WMA codecs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gst_private.h"

#include <assert.h>
#include <math.h>

#include "mfapi.h"
#include "mferror.h"

#include "wmacodec.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmadec);

#define MF_TIME_BASE 10000000

struct transform
{
    CRITICAL_SECTION cs;
    struct wma_codec *codec;
    unsigned int channels;
    unsigned int rate;
    unsigned int block_align;
    BOOL float_output;

    BYTE *input;
    UINT32 input_size;
    BOOL input_pending;
    BOOL input_has_pts;
    INT64 input_pts;
    BOOL started;
    BOOL draining;

    INT64 base;
    INT64 position;

    BOOL stamp_pending;
    unsigned int stamp_start;
    INT64 stamp_base;
    INT64 stamp_position;

    float *samples;
    unsigned int samples_capacity;
};

UINT32 wma_transform_get_frame_length(wg_transform_t handle);

static INIT_ONCE init_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK init_tables(INIT_ONCE *once, void *param, void **context)
{
    wma_codec_init_tables();
    return TRUE;
}

static struct transform *get_transform(wg_transform_t handle)
{
    return (struct transform *)(UINT_PTR)handle;
}

static void free_transform(struct transform *transform)
{
    wma_codec_destroy(transform->codec);
    free(transform->samples);
    free(transform->input);
    DeleteCriticalSection(&transform->cs);
    free(transform);
}

static HRESULT create_codec(struct transform *transform, const WAVEFORMATEX *input, const WAVEFORMATEX *output)
{
    struct wma_codec_format format = {0};
    GUID subtype;

    switch (input->wFormatTag)
    {
        case WAVE_FORMAT_MSAUDIO1:
            format.version = WMA_CODEC_V1;
            break;
        case WAVE_FORMAT_WMAUDIO2:
            format.version = WMA_CODEC_V2;
            break;
        case WAVE_FORMAT_WMAUDIO3:
            format.version = WMA_CODEC_PRO;
            break;
        /* TODO: WMA 9 Lossless */
        default:
            FIXME("Unsupported input format %#x.\n", input->wFormatTag);
            return MF_E_INVALIDMEDIATYPE;
    }

    if (output->wFormatTag == WAVE_FORMAT_EXTENSIBLE
            && output->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
        subtype = ((const WAVEFORMATEXTENSIBLE *)output)->SubFormat;
    else if (output->wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
        subtype = MFAudioFormat_Float;
    else
        subtype = MFAudioFormat_PCM;

    if (IsEqualGUID(&subtype, &MFAudioFormat_Float) && output->wBitsPerSample == 32)
        transform->float_output = TRUE;
    else if (!IsEqualGUID(&subtype, &MFAudioFormat_PCM) || output->wBitsPerSample != 16)
        return MF_E_INVALIDMEDIATYPE;
    if (output->nChannels != input->nChannels || output->nSamplesPerSec != input->nSamplesPerSec)
        return MF_E_INVALIDMEDIATYPE;

    transform->channels = output->nChannels;
    transform->rate = output->nSamplesPerSec;
    transform->block_align = output->nChannels * output->wBitsPerSample / 8;
    transform->input_size = input->nBlockAlign;

    format.sample_rate = input->nSamplesPerSec;
    format.channels = input->nChannels;
    format.bytes_per_second = input->nAvgBytesPerSec;
    format.block_align = input->nBlockAlign;
    format.user_data = (const BYTE *)(input + 1);
    format.user_data_size = input->cbSize;

    InitOnceExecuteOnce(&init_once, init_tables, NULL, NULL);
    if (wma_codec_create(&format, &transform->codec) < 0)
        return MF_E_INVALIDMEDIATYPE;
    if (!(transform->input = malloc(transform->input_size)))
        return E_OUTOFMEMORY;
    return S_OK;
}

HRESULT wg_transform_create_quartz(const AM_MEDIA_TYPE *input_format, const AM_MEDIA_TYPE *output_format,
        const struct wg_transform_attrs *attrs, wg_transform_t *out)
{
    const WAVEFORMATEX *input = (const WAVEFORMATEX *)input_format->pbFormat;
    const WAVEFORMATEX *output = (const WAVEFORMATEX *)output_format->pbFormat;
    struct transform *transform;
    HRESULT hr;

    TRACE("input_format %p, output_format %p.\n", input_format, output_format);

    *out = 0;
    if (!IsEqualGUID(&input_format->formattype, &FORMAT_WaveFormatEx) || !input
            || input_format->cbFormat < sizeof(*input) || input_format->cbFormat - sizeof(*input) < input->cbSize)
        return MF_E_INVALIDMEDIATYPE;
    if (!IsEqualGUID(&output_format->formattype, &FORMAT_WaveFormatEx) || !output
            || output_format->cbFormat < sizeof(*output) || output_format->cbFormat - sizeof(*output) < output->cbSize)
        return MF_E_INVALIDMEDIATYPE;

    if (!(transform = calloc(1, sizeof(*transform))))
        return E_OUTOFMEMORY;
    InitializeCriticalSection(&transform->cs);

    if (FAILED(hr = create_codec(transform, input, output)))
    {
        WARN("Failed to create transform, hr %#lx.\n", hr);
        free_transform(transform);
        return hr;
    }

    *out = (wg_transform_t)(UINT_PTR)transform;
    return S_OK;
}

void wg_transform_destroy(wg_transform_t handle)
{
    free_transform(get_transform(handle));
}

UINT32 wma_transform_get_frame_length(wg_transform_t handle)
{
    return wma_codec_get_frame_length(get_transform(handle)->codec);
}

static BOOL accepts_input(const struct transform *transform)
{
    return !transform->input_pending && !transform->draining && !wma_codec_get_available(transform->codec);
}

HRESULT wg_transform_push_data(wg_transform_t handle, struct wg_sample *sample)
{
    struct transform *transform = get_transform(handle);
    HRESULT hr = S_OK;

    TRACE("transform %p, sample %p, size %u, flags %#x.\n", transform, sample, sample->size, sample->flags);

    EnterCriticalSection(&transform->cs);
    if (!accepts_input(transform))
        hr = MF_E_NOTACCEPTING;
    else if (sample->size >= transform->input_size)
    {
        memcpy(transform->input, (const BYTE *)(UINT_PTR)sample->data, transform->input_size);
        transform->input_pending = TRUE;
        transform->input_has_pts = !!(sample->flags & WG_SAMPLE_FLAG_HAS_PTS);
        transform->input_pts = sample->pts;
        transform->started = TRUE;
    }
    LeaveCriticalSection(&transform->cs);
    return hr;
}

static INT64 get_time(const struct transform *transform)
{
    INT64 scaled = transform->position * MF_TIME_BASE;

    if (scaled < 0)
        scaled -= transform->rate - 1;
    return transform->base + scaled / transform->rate;
}

static void reset_transform(struct transform *transform)
{
    wma_codec_flush(transform->codec);
    transform->input_pending = FALSE;
    transform->started = FALSE;
    transform->draining = FALSE;
    transform->stamp_pending = FALSE;
    transform->base = 0;
    transform->position = 0;
}

static void decode_input(struct transform *transform)
{
    struct wma_codec_timing timing;
    int ret;

    if ((ret = wma_codec_decode(transform->codec, transform->input, transform->input_size, &timing)) < 0)
        WARN("Failed to decode, error %d.\n", ret);
    transform->input_pending = FALSE;

    transform->position += timing.lost_samples;
    transform->stamp_pending = transform->input_has_pts;
    transform->stamp_start = timing.stamp_start;
    transform->stamp_base = transform->input_pts;
    transform->stamp_position = (INT64)timing.stamp_start - timing.stamp_offset;
}

static void apply_stamp(struct transform *transform)
{
    if (!transform->stamp_pending || transform->stamp_start)
        return;
    transform->base = transform->stamp_base;
    transform->position = transform->stamp_position;
    transform->stamp_pending = FALSE;
}

HRESULT wg_transform_read_data(wg_transform_t handle, struct wg_sample *sample)
{
    struct transform *transform = get_transform(handle);
    unsigned int count, available, i, max_count;
    HRESULT hr = S_OK;
    float *samples;
    INT16 *output;
    float value;

    TRACE("transform %p, sample %p, max_size %u.\n", transform, sample, sample->max_size);

    EnterCriticalSection(&transform->cs);

    sample->size = 0;
    if (transform->input_pending)
        decode_input(transform);
    apply_stamp(transform);

    available = wma_codec_get_available(transform->codec);
    max_count = sample->max_size / transform->block_align;
    count = min(available, max_count);
    if (transform->stamp_pending)
        count = min(count, transform->stamp_start);

    if (!available)
    {
        if (transform->draining)
            reset_transform(transform);
        hr = MF_E_TRANSFORM_NEED_MORE_INPUT;
    }
    else if (!count)
        hr = MF_E_BUFFERTOOSMALL;
    else if (transform->float_output)
        wma_codec_read(transform->codec, (float *)(UINT_PTR)sample->data, count);
    else if (count > transform->samples_capacity
            && !(samples = realloc(transform->samples, count * transform->channels * sizeof(*samples))))
        hr = E_OUTOFMEMORY;
    else
    {
        if (count > transform->samples_capacity)
        {
            transform->samples = samples;
            transform->samples_capacity = count;
        }
        wma_codec_read(transform->codec, transform->samples, count);
        output = (INT16 *)(UINT_PTR)sample->data;
        for (i = 0; i < count * transform->channels; ++i)
        {
            value = transform->samples[i] * 32768.0f;
            output[i] = value >= 32767.0f ? 32767 : value <= -32768.0f ? -32768 : (INT16)lrintf(value);
        }
    }

    if (hr == S_OK)
    {
        sample->size = count * transform->block_align;
        sample->pts = get_time(transform);
        sample->duration = ((UINT64)count * MF_TIME_BASE + transform->rate / 2) / transform->rate;
        sample->flags |= WG_SAMPLE_FLAG_HAS_PTS | WG_SAMPLE_FLAG_HAS_DURATION | WG_SAMPLE_FLAG_SYNC_POINT;
        if (count < available)
            sample->flags |= WG_SAMPLE_FLAG_INCOMPLETE;
        transform->position += count;
        if (transform->stamp_pending)
        {
            transform->stamp_start -= count;
            apply_stamp(transform);
        }
    }

    LeaveCriticalSection(&transform->cs);
    return hr;
}

bool wg_transform_get_status(wg_transform_t handle, bool *accepts)
{
    struct transform *transform = get_transform(handle);

    EnterCriticalSection(&transform->cs);
    *accepts = accepts_input(transform);
    LeaveCriticalSection(&transform->cs);
    return true;
}

HRESULT wg_transform_drain(wg_transform_t handle)
{
    struct transform *transform = get_transform(handle);

    /* A drain only starts a new stream once the output of the last complete block was read */
    EnterCriticalSection(&transform->cs);
    if (transform->started)
        transform->draining = TRUE;
    LeaveCriticalSection(&transform->cs);
    return S_OK;
}

HRESULT wg_transform_flush(wg_transform_t handle)
{
    struct transform *transform = get_transform(handle);

    EnterCriticalSection(&transform->cs);
    reset_transform(transform);
    LeaveCriticalSection(&transform->cs);
    return S_OK;
}

HRESULT check_audio_transform_support(const WAVEFORMATEX *input, const WAVEFORMATEX *output)
{
    return S_OK;
}
