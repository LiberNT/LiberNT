/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Cross-process shared-mode render engine
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "mmreg.h"
#include "audioclient.h"
#include "ks.h"
#include "ksmedia.h"

#include "wine/debug.h"

#include "reactos_capture_engine.h"
#include "reactos_render_engine.h"

WINE_DEFAULT_DEBUG_CHANNEL(mmdevapi);

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))
#endif

#define RENDER_REGION_MAGIC 0x52415352 /* RSAR */
#define RENDER_REGION_VERSION 4
#define RENDER_CLIENT_CAPACITY 16
#define RENDER_RING_FRAMES 8192
#define RENDER_MAX_CHANNELS 16
#define RENDER_MAX_FRAME_SIZE (RENDER_MAX_CHANNELS * sizeof(float))
#define RENDER_MAX_SAMPLE 1.0e6f
/* Measured on Windows 11 */
#define RENDER_LIMITER_CEILING 0.985f
#define RENDER_LIMITER_RELEASE_DB 19.0f
#define RENDER_LIMITER_ATTACK_DB 20000.0f
#define RENDER_PENDING_CHUNK_CAPACITY 64
#define RENDER_WORKER_INTERVAL_MS 5
#define RENDER_OWNER_RETRY_MS 100
#define RENDER_PREEMPT_TIMEOUT_MS 2000
#define RENDER_PREEMPT_POLL_MS 5
#define RENDER_CLOCK_READ_ATTEMPTS 64
#define RENDER_HOST_RETRY_MS 1000
#define RENDER_HOST_IDLE_MS 1000
#define RENDER_HOST_IDLE_ROUNDS 2

struct shared_render_slot
{
    LONG occupied;
    DWORD token;
    DWORD process_id;
    FILETIME process_start_time;
    LONG started;
    UINT32 capacity_frames;
    UINT32 read_frame;
    UINT32 write_frame;
    UINT32 queued_frames;
    UINT32 pending_frames;
    LONG clock_sequence;
    UINT64 position;
    UINT64 qpc_time;
    BYTE data[RENDER_RING_FRAMES * RENDER_MAX_FRAME_SIZE];
};

struct shared_render_region
{
    DWORD magic;
    DWORD version;
    DWORD size;
    DWORD endpoint_index;
    WAVEFORMATEXTENSIBLE format;
    DWORD token_seed;
    DWORD owner_process_id;
    FILETIME owner_process_start_time;
    LONG owner_ready;
    DWORD exclusive_process_id;
    FILETIME exclusive_process_start_time;
    LONG exclusive_generation;
    struct shared_render_slot clients[RENDER_CLIENT_CAPACITY];
};

struct local_render_endpoint
{
    struct local_render_endpoint *next;
    DWORD endpoint_index;
    WAVEFORMATEXTENSIBLE format;
    DWORD reference_count;
    FILETIME process_start_time;
    HANDLE mapping;
    HANDLE mutex;
    HANDLE wake_event;
    HANDLE completion_event;
    HANDLE stop_event;
    HANDLE worker_thread;
    struct shared_render_region *region;
    struct reactos_render_transport_ops transport_ops;
    struct reactos_shared_capture_sink *loopback_sink;
    void *transport;
    BOOL transport_started;
    BYTE *mix_buffer;
    float *float_buffer;
    float *gain_buffer;
    float *loopback_buffer;
    UINT32 mix_buffer_frames;
    float limiter_gain;
    /* The period of a cyclic device that still takes data: the sum of the streams, and what loopback will hear of it */
    BOOL period_open;
    UINT64 period_number;
    UINT32 period_frames;
    UINT32 period_client_frames[RENDER_CLIENT_CAPACITY];
    float *period_sum;
    float *period_loopback;
    float period_end_gain;
    UINT64 completed_frames;
    UINT32 pending_chunk_head;
    UINT32 pending_chunk_count;
    struct pending_render_chunk *pending_chunks;
    HANDLE client_events[RENDER_CLIENT_CAPACITY];
    DWORD event_tokens[RENDER_CLIENT_CAPACITY];
    /* The device refused this process: the audio service plays the endpoint for it */
    BOOL owner_denied;
    DWORD host_request_tick;
};

struct reactos_shared_render_client
{
    struct local_render_endpoint *endpoint;
    DWORD slot_index;
    DWORD token;
    LONG exclusive_generation;
    HANDLE event;
};

struct render_slot_queue
{
    UINT32 capacity_frames;
    UINT32 read_frame;
    UINT32 write_frame;
    UINT32 queued_frames;
};

struct pending_consumption
{
    DWORD token;
    UINT32 capacity_frames;
    UINT32 read_frame;
    UINT32 frames;
};

struct pending_render_chunk
{
    UINT32 frames;
    UINT32 played_frames;
    struct pending_consumption clients[RENDER_CLIENT_CAPACITY];
};

static INIT_ONCE endpoint_list_init_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION endpoint_list_lock;
static struct local_render_endpoint *endpoint_list;

static BOOL WINAPI
initialize_endpoint_list(INIT_ONCE *once, void *parameter, void **context)
{
    UNREFERENCED_PARAMETER(once);
    UNREFERENCED_PARAMETER(parameter);
    UNREFERENCED_PARAMETER(context);

    InitializeCriticalSection(&endpoint_list_lock);
    return TRUE;
}

static HRESULT
ensure_endpoint_list(void)
{
    DWORD error;

    if (InitOnceExecuteOnce(&endpoint_list_init_once, initialize_endpoint_list, NULL, NULL))
        return S_OK;

    error = GetLastError();
    return error ? HRESULT_FROM_WIN32(error) : E_FAIL;
}

static BOOL
file_times_equal(const FILETIME *left, const FILETIME *right)
{
    return left->dwLowDateTime == right->dwLowDateTime && left->dwHighDateTime == right->dwHighDateTime;
}

static BOOL
get_current_process_start_time(FILETIME *creation_time)
{
    FILETIME exit_time, kernel_time, user_time;

    return GetProcessTimes(GetCurrentProcess(), creation_time, &exit_time, &kernel_time, &user_time);
}

static BOOL
query_process_start_time(DWORD process_id, FILETIME *creation_time, BOOL *terminated)
{
    FILETIME exit_time, kernel_time, user_time;
    HANDLE process;
    DWORD wait;

    *terminated = FALSE;
    process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (!process)
        process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, process_id);
    if (!process)
    {
        process = OpenProcess(SYNCHRONIZE, FALSE, process_id);
        if (!process)
        {
            if (GetLastError() == ERROR_INVALID_PARAMETER)
                *terminated = TRUE;
            return FALSE;
        }
    }

    wait = WaitForSingleObject(process, 0);
    if (wait == WAIT_OBJECT_0)
    {
        *terminated = TRUE;
        CloseHandle(process);
        return FALSE;
    }

    if (!GetProcessTimes(process, creation_time, &exit_time, &kernel_time, &user_time))
    {
        CloseHandle(process);
        return FALSE;
    }

    CloseHandle(process);
    return TRUE;
}

static BOOL
process_record_is_alive(
    DWORD process_id,
    const FILETIME *process_start_time,
    const FILETIME *current_process_start_time)
{
    FILETIME creation_time;
    BOOL terminated;

    if (!process_id)
        return FALSE;

    if (process_id == GetCurrentProcessId())
        return file_times_equal(process_start_time, current_process_start_time);

    if (query_process_start_time(process_id, &creation_time, &terminated))
        return file_times_equal(process_start_time, &creation_time);

    return !terminated;
}

static BOOL
lock_endpoint(struct local_render_endpoint *endpoint)
{
    DWORD wait;

    wait = WaitForSingleObject(endpoint->mutex, INFINITE);
    return wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
}

static void
unlock_endpoint(struct local_render_endpoint *endpoint)
{
    ReleaseMutex(endpoint->mutex);
}

static UINT64
query_performance_time_100ns(void)
{
    LARGE_INTEGER counter, frequency;
    ULONGLONG quotient, remainder;

    if (!QueryPerformanceCounter(&counter) || !QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0)
        return GetTickCount64() * 10000ULL;

    quotient = (ULONGLONG)counter.QuadPart / (ULONGLONG)frequency.QuadPart;
    remainder = (ULONGLONG)counter.QuadPart % (ULONGLONG)frequency.QuadPart;
    return quotient * 10000000ULL + remainder * 10000000ULL / (ULONGLONG)frequency.QuadPart;
}

static BOOL
formats_equal(const WAVEFORMATEXTENSIBLE *left, const WAVEFORMATEXTENSIBLE *right)
{
    return left->Format.wFormatTag == right->Format.wFormatTag && left->Format.nChannels == right->Format.nChannels &&
           left->Format.nSamplesPerSec == right->Format.nSamplesPerSec &&
           left->Format.nAvgBytesPerSec == right->Format.nAvgBytesPerSec &&
           left->Format.nBlockAlign == right->Format.nBlockAlign &&
           left->Format.wBitsPerSample == right->Format.wBitsPerSample &&
           left->Samples.wValidBitsPerSample == right->Samples.wValidBitsPerSample &&
           left->dwChannelMask == right->dwChannelMask && IsEqualGUID(&left->SubFormat, &right->SubFormat);
}

static BOOL
region_has_clients(const struct shared_render_region *region)
{
    UINT32 i;

    for (i = 0; i < RENDER_CLIENT_CAPACITY; ++i)
    {
        if (region->clients[i].occupied)
            return TRUE;
    }
    return FALSE;
}

static void
clear_slot(struct shared_render_slot *slot)
{
    ZeroMemory(slot, sizeof(*slot));
}

static void
begin_clock_update_locked(struct shared_render_slot *slot)
{
    if (!(InterlockedCompareExchange(&slot->clock_sequence, 0, 0) & 1))
        InterlockedIncrement(&slot->clock_sequence);
}

static void
end_clock_update_locked(struct shared_render_slot *slot)
{
    InterlockedIncrement(&slot->clock_sequence);
}

static BOOL
read_client_clock(struct shared_render_slot *slot, UINT64 *position, UINT64 *qpc_time)
{
    UINT32 attempt;

    for (attempt = 0; attempt < RENDER_CLOCK_READ_ATTEMPTS; ++attempt)
    {
        LONG sequence = InterlockedCompareExchange(&slot->clock_sequence, 0, 0);

        if (!(sequence & 1))
        {
            *position = slot->position;
            *qpc_time = slot->qpc_time;
            if (InterlockedCompareExchange(&slot->clock_sequence, 0, 0) == sequence)
                return TRUE;
        }
        YieldProcessor();
    }
    return FALSE;
}

static void
discard_pending_chunks_locked(struct local_render_endpoint *endpoint)
{
    UINT32 i;

    endpoint->pending_chunk_head = 0;
    endpoint->pending_chunk_count = 0;
    endpoint->period_open = FALSE;
    ZeroMemory(endpoint->pending_chunks,
               RENDER_PENDING_CHUNK_CAPACITY * sizeof(*endpoint->pending_chunks));

    for (i = 0; i < RENDER_CLIENT_CAPACITY; ++i)
        endpoint->region->clients[i].pending_frames = 0;
}

static void
remove_stale_clients_locked(struct local_render_endpoint *endpoint)
{
    UINT32 i;

    for (i = 0; i < RENDER_CLIENT_CAPACITY; ++i)
    {
        struct shared_render_slot *slot = &endpoint->region->clients[i];

        if (slot->occupied &&
            !process_record_is_alive(slot->process_id, &slot->process_start_time, &endpoint->process_start_time))
            clear_slot(slot);
    }
}

static BOOL
owner_is_current_process_locked(const struct local_render_endpoint *endpoint)
{
    return endpoint->region->owner_process_id == GetCurrentProcessId() &&
           file_times_equal(&endpoint->region->owner_process_start_time, &endpoint->process_start_time);
}

static BOOL
owner_is_alive_locked(const struct local_render_endpoint *endpoint)
{
    return process_record_is_alive(
        endpoint->region->owner_process_id, &endpoint->region->owner_process_start_time, &endpoint->process_start_time);
}

static BOOL
exclusive_is_alive_locked(const struct local_render_endpoint *endpoint)
{
    return process_record_is_alive(endpoint->region->exclusive_process_id,
                                   &endpoint->region->exclusive_process_start_time, &endpoint->process_start_time);
}

static BOOL
client_preempted_locked(const struct reactos_shared_render_client *client)
{
    return client->endpoint->region->exclusive_generation != client->exclusive_generation;
}

static void
clear_owner_locked(struct local_render_endpoint *endpoint)
{
    endpoint->region->owner_ready = FALSE;
    endpoint->region->owner_process_id = 0;
    ZeroMemory(&endpoint->region->owner_process_start_time, sizeof(endpoint->region->owner_process_start_time));
}

static void
initialize_region_locked(struct local_render_endpoint *endpoint)
{
    ZeroMemory(endpoint->region, sizeof(*endpoint->region));
    endpoint->region->version = RENDER_REGION_VERSION;
    endpoint->region->size = sizeof(*endpoint->region);
    endpoint->region->endpoint_index = endpoint->endpoint_index;
    endpoint->region->format = endpoint->format;
    MemoryBarrier();
    endpoint->region->magic = RENDER_REGION_MAGIC;
}

static HRESULT
validate_region_locked(struct local_render_endpoint *endpoint)
{
    struct shared_render_region *region = endpoint->region;

    if (region->magic != RENDER_REGION_MAGIC || region->version != RENDER_REGION_VERSION ||
        region->size != sizeof(*region) || region->endpoint_index != endpoint->endpoint_index)
    {
        initialize_region_locked(endpoint);
        return S_OK;
    }

    remove_stale_clients_locked(endpoint);
    if (region->owner_process_id && !owner_is_alive_locked(endpoint))
        clear_owner_locked(endpoint);
    if (region->exclusive_process_id && !exclusive_is_alive_locked(endpoint))
    {
        region->exclusive_process_id = 0;
        ZeroMemory(&region->exclusive_process_start_time, sizeof(region->exclusive_process_start_time));
    }

    if (!formats_equal(&region->format, &endpoint->format))
    {
        if (region_has_clients(region) || region->owner_process_id || region->exclusive_process_id)
            return AUDCLNT_E_UNSUPPORTED_FORMAT;
        initialize_region_locked(endpoint);
    }

    return S_OK;
}

static struct shared_render_slot *
find_client_slot_locked(const struct reactos_shared_render_client *client)
{
    struct shared_render_slot *slot;

    if (!client || client->slot_index >= RENDER_CLIENT_CAPACITY)
        return NULL;

    slot = &client->endpoint->region->clients[client->slot_index];
    if (!slot->occupied || slot->token != client->token)
        return NULL;

    return slot;
}

static BOOL
read_slot_queue(const struct shared_render_slot *slot, struct render_slot_queue *queue)
{
    queue->capacity_frames = *(const volatile UINT32 *)&slot->capacity_frames;
    queue->read_frame = *(const volatile UINT32 *)&slot->read_frame;
    queue->write_frame = *(const volatile UINT32 *)&slot->write_frame;
    queue->queued_frames = *(const volatile UINT32 *)&slot->queued_frames;
    return queue->capacity_frames && queue->capacity_frames <= RENDER_RING_FRAMES &&
           queue->read_frame < queue->capacity_frames && queue->write_frame < queue->capacity_frames &&
           queue->queued_frames <= queue->capacity_frames;
}

static HRESULT
allocate_client_slot_locked(
    struct local_render_endpoint *endpoint,
    UINT32 capacity_frames,
    DWORD *slot_index,
    DWORD *token)
{
    struct shared_render_slot *slot;
    UINT32 i;

    remove_stale_clients_locked(endpoint);
    for (i = 0; i < RENDER_CLIENT_CAPACITY; ++i)
    {
        if (!endpoint->region->clients[i].occupied)
            break;
    }
    if (i == RENDER_CLIENT_CAPACITY)
        return AUDCLNT_E_ENDPOINT_CREATE_FAILED;

    slot = &endpoint->region->clients[i];
    clear_slot(slot);
    if (!++endpoint->region->token_seed)
        ++endpoint->region->token_seed;
    slot->token = endpoint->region->token_seed;
    slot->process_id = GetCurrentProcessId();
    slot->process_start_time = endpoint->process_start_time;
    slot->capacity_frames = capacity_frames;
    MemoryBarrier();
    slot->occupied = TRUE;

    *slot_index = i;
    *token = slot->token;
    return S_OK;
}

static HRESULT
request_host(struct local_render_endpoint *endpoint, BOOL require_success)
{
    HRESULT hr;

    if (!endpoint->transport_ops.request_host)
        return require_success ? AUDCLNT_E_ENDPOINT_CREATE_FAILED : S_OK;
    if (!require_success && endpoint->host_request_tick &&
        GetTickCount() - endpoint->host_request_tick < RENDER_HOST_RETRY_MS)
        return S_OK;
    endpoint->host_request_tick = GetTickCount();
    if (!endpoint->host_request_tick)
        endpoint->host_request_tick = 1;

    hr = endpoint->transport_ops.request_host(endpoint->endpoint_index, &endpoint->format);
    if (FAILED(hr))
        hr = AUDCLNT_E_ENDPOINT_CREATE_FAILED;
    return require_success ? hr : S_OK;
}

static HRESULT
create_transport(struct local_render_endpoint *endpoint, BOOL require_success)
{
    void *transport = NULL;
    BOOL create_here = FALSE, host_needed = FALSE;
    HRESULT hr;

    if (!lock_endpoint(endpoint))
        return E_FAIL;

    if (FAILED(hr = validate_region_locked(endpoint)))
    {
        unlock_endpoint(endpoint);
        return hr;
    }

    if (exclusive_is_alive_locked(endpoint))
    {
        unlock_endpoint(endpoint);
        return require_success ? AUDCLNT_E_DEVICE_IN_USE : S_OK;
    }

    if (!endpoint->region->owner_process_id && endpoint->owner_denied)
    {
        host_needed = TRUE;
    }
    else if (!endpoint->region->owner_process_id)
    {
        endpoint->region->owner_process_id = GetCurrentProcessId();
        endpoint->region->owner_process_start_time = endpoint->process_start_time;
        endpoint->region->owner_ready = FALSE;
        discard_pending_chunks_locked(endpoint);
        create_here = TRUE;
    }
    else if (owner_is_current_process_locked(endpoint) && !endpoint->transport)
    {
        discard_pending_chunks_locked(endpoint);
        create_here = TRUE;
    }
    unlock_endpoint(endpoint);

    if (host_needed)
        return request_host(endpoint, require_success);
    if (!create_here)
        return S_OK;

    hr = endpoint->transport_ops.create(endpoint->endpoint_index, &endpoint->format, endpoint->completion_event, &transport);
    if (SUCCEEDED(hr) && !endpoint->transport_ops.completed_frames(transport, &endpoint->completed_frames, NULL))
    {
        endpoint->transport_ops.destroy(transport);
        transport = NULL;
        hr = E_FAIL;
    }

    if (!lock_endpoint(endpoint))
    {
        if (transport)
            endpoint->transport_ops.destroy(transport);
        return E_FAIL;
    }

    if (!owner_is_current_process_locked(endpoint))
    {
        unlock_endpoint(endpoint);
        if (transport)
            endpoint->transport_ops.destroy(transport);
        return S_OK;
    }

    if (FAILED(hr))
    {
        clear_owner_locked(endpoint);
        if (hr == E_ACCESSDENIED && endpoint->transport_ops.request_host)
            endpoint->owner_denied = TRUE;
        unlock_endpoint(endpoint);
        SetEvent(endpoint->wake_event);
        if (endpoint->owner_denied)
            return request_host(endpoint, require_success);
        return require_success ? hr : S_OK;
    }

    endpoint->transport = transport;
    endpoint->region->owner_ready = TRUE;
    unlock_endpoint(endpoint);
    SetEvent(endpoint->wake_event);
    return S_OK;
}

static BOOL
any_started_clients_locked(const struct local_render_endpoint *endpoint)
{
    UINT32 i;

    for (i = 0; i < RENDER_CLIENT_CAPACITY; ++i)
    {
        const struct shared_render_slot *slot = &endpoint->region->clients[i];

        if (slot->occupied && slot->started)
            return TRUE;
    }
    return FALSE;
}

static void
write_pcm_sample(BYTE *data, WORD bits, WORD valid_bits, INT32 value)
{
    UINT32 raw = (UINT32)value;
    WORD byte_index = 0;
    WORD unused_bits;

    if (!valid_bits || valid_bits > bits)
        valid_bits = bits;
    unused_bits = bits - valid_bits;

    switch (bits)
    {
        case 8:
            data[0] = (BYTE)(raw >> 24) ^ 0x80;
            break;
        case 16:
            data[0] = (BYTE)(raw >> 16);
            data[1] = (BYTE)(raw >> 24);
            break;
        case 24:
            data[0] = (BYTE)(raw >> 8);
            data[1] = (BYTE)(raw >> 16);
            data[2] = (BYTE)(raw >> 24);
            break;
        case 32:
            memcpy(data, &raw, sizeof(raw));
            break;
        default:
            return;
    }

    while (unused_bits >= 8)
    {
        data[byte_index++] = 0;
        unused_bits -= 8;
    }
    if (unused_bits)
        data[byte_index] &= (BYTE)(0xffu << unused_bits);
}

static float
finite_sample(float sample)
{
    return sample >= -RENDER_MAX_SAMPLE && sample <= RENDER_MAX_SAMPLE ? sample : 0.0f;
}

/* Turns the mix down where it exceeds the ceiling and lets it recover at a constant rate in dB.
 * The gain ramps down ahead of a peak as far as the chunk reaches, and no sample passes the ceiling. */
static void
limit_mix(float *samples, float *gains, UINT32 frames, WORD channels, UINT32 rate, float *gain)
{
    float release = powf(10.0f, RENDER_LIMITER_RELEASE_DB / (20.0f * rate));
    float attack = powf(10.0f, RENDER_LIMITER_ATTACK_DB / (20.0f * rate));
    float current = *gain;
    BOOL limited = current < 1.0f;
    UINT32 frame;
    WORD channel;

    for (frame = 0; frame < frames; ++frame)
    {
        float peak = 0.0f;

        for (channel = 0; channel < channels; ++channel)
            peak = max(peak, fabsf(samples[(SIZE_T)frame * channels + channel]));
        current = min(current * release, 1.0f);
        if (peak * current > RENDER_LIMITER_CEILING)
        {
            current = RENDER_LIMITER_CEILING / peak;
            limited = TRUE;
        }
        gains[frame] = current;
    }
    *gain = current;
    if (!limited)
        return;

    for (frame = frames - 1; frame-- > 0;)
        gains[frame] = min(gains[frame], gains[frame + 1] * attack);
    for (frame = 0; frame < frames; ++frame)
    {
        for (channel = 0; channel < channels; ++channel)
            samples[(SIZE_T)frame * channels + channel] *= gains[frame];
    }
}

static void
apply_gains(float *samples, UINT32 frames, WORD channels, const float *volumes)
{
    UINT32 frame;
    WORD channel;

    for (frame = 0; frame < frames; ++frame)
    {
        for (channel = 0; channel < channels; ++channel)
            samples[(SIZE_T)frame * channels + channel] *= volumes[channel];
    }
}

/* Windows 11 limits the mix before loopback when the device has a volume control. Without one, loopback gets
 * the mix as the streams made it, and the software volume comes before the limiter. */
static void
finish_mix(struct local_render_endpoint *endpoint, UINT32 frames, const float *volumes, BOOL hardware_volume,
           float *limiter_gain)
{
    WORD channels = endpoint->format.Format.nChannels;
    float *samples = endpoint->float_buffer;

    if (!hardware_volume)
    {
        CopyMemory(endpoint->loopback_buffer, samples, (SIZE_T)frames * channels * sizeof(*samples));
        apply_gains(samples, frames, channels, volumes);
    }
    limit_mix(samples, endpoint->gain_buffer, frames, channels, endpoint->format.Format.nSamplesPerSec, limiter_gain);
    if (hardware_volume)
    {
        CopyMemory(endpoint->loopback_buffer, samples, (SIZE_T)frames * channels * sizeof(*samples));
        apply_gains(samples, frames, channels, volumes);
    }
}

static INT32
float_to_sample(float value)
{
    double sample = (double)value * 2147483648.0;

    if (sample >= 2147483647.0)
        return 0x7fffffff;
    if (sample <= -2147483648.0)
        return -0x7fffffff - 1;
    return (INT32)sample;
}

void
reactos_render_engine_format(const WAVEFORMATEXTENSIBLE *device_format, WAVEFORMATEXTENSIBLE *format)
{
    *format = *device_format;
    format->Format.wBitsPerSample = 8 * sizeof(float);
    format->Format.nBlockAlign = format->Format.nChannels * sizeof(float);
    format->Format.nAvgBytesPerSec = format->Format.nSamplesPerSec * format->Format.nBlockAlign;
    format->Samples.wValidBitsPerSample = format->Format.wBitsPerSample;
    format->SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
}

static BOOL
ensure_mix_buffer(struct local_render_endpoint *endpoint, UINT32 frames)
{
    BYTE *buffer;
    float *samples;

    if (endpoint->mix_buffer_frames >= frames)
        return TRUE;
    if ((SIZE_T)frames > ~(SIZE_T)0 / RENDER_MAX_FRAME_SIZE)
        return FALSE;

    buffer = realloc(endpoint->mix_buffer, (SIZE_T)frames * endpoint->format.Format.nBlockAlign);
    if (!buffer)
        return FALSE;
    endpoint->mix_buffer = buffer;

    samples = realloc(endpoint->float_buffer, (SIZE_T)frames * endpoint->format.Format.nChannels * sizeof(*samples));
    if (!samples)
        return FALSE;
    endpoint->float_buffer = samples;

    samples = realloc(endpoint->gain_buffer, (SIZE_T)frames * sizeof(*samples));
    if (!samples)
        return FALSE;
    endpoint->gain_buffer = samples;

    samples = realloc(endpoint->loopback_buffer, (SIZE_T)frames * endpoint->format.Format.nChannels * sizeof(*samples));
    if (!samples)
        return FALSE;
    endpoint->loopback_buffer = samples;

    samples = realloc(endpoint->period_sum, (SIZE_T)frames * endpoint->format.Format.nChannels * sizeof(*samples));
    if (!samples)
        return FALSE;
    endpoint->period_sum = samples;

    samples = realloc(endpoint->period_loopback, (SIZE_T)frames * endpoint->format.Format.nChannels * sizeof(*samples));
    if (!samples)
        return FALSE;
    endpoint->period_loopback = samples;
    endpoint->mix_buffer_frames = frames;
    return TRUE;
}

static HANDLE
open_client_event(DWORD endpoint_index, DWORD process_id, DWORD slot_index, BOOL create)
{
    WCHAR name[112];

    /* The slot identity survives Reset, which changes the queued-data token. */
    swprintf(name, ARRAY_SIZE(name), L"%sLiberNT.CoreAudio.Render.%lu.v2.Client.%lu.%lu", reactos_audio_namespace(),
             endpoint_index, process_id, slot_index);
    return create ? CreateEventW(reactos_shared_object_security(), FALSE, FALSE, name)
                  : OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
}

static void
notify_render_client(struct local_render_endpoint *endpoint, UINT32 index)
{
    const struct shared_render_slot *slot = &endpoint->region->clients[index];

    if (endpoint->event_tokens[index] != slot->token)
    {
        if (endpoint->client_events[index])
            CloseHandle(endpoint->client_events[index]);
        endpoint->client_events[index] = NULL;
        endpoint->event_tokens[index] = slot->token;
    }
    if (!endpoint->client_events[index])
        endpoint->client_events[index] = open_client_event(endpoint->endpoint_index, slot->process_id, index, FALSE);
    if (endpoint->client_events[index])
        SetEvent(endpoint->client_events[index]);
}

static void
notify_started_clients(struct local_render_endpoint *endpoint)
{
    UINT32 client_index;

    if (!lock_endpoint(endpoint))
        return;
    if (owner_is_current_process_locked(endpoint))
    {
        for (client_index = 0; client_index < RENDER_CLIENT_CAPACITY; ++client_index)
        {
            const struct shared_render_slot *slot = &endpoint->region->clients[client_index];

            if (slot->occupied && slot->started)
                notify_render_client(endpoint, client_index);
        }
    }
    unlock_endpoint(endpoint);
}

static void
retire_completed_chunks(struct local_render_endpoint *endpoint)
{
    UINT64 completed_frames, completed_qpc, remaining;

    if (!endpoint->transport ||
        !endpoint->transport_ops.completed_frames(endpoint->transport, &completed_frames, &completed_qpc))
    {
        return;
    }

    if (completed_frames <= endpoint->completed_frames)
    {
        if (completed_frames < endpoint->completed_frames)
        {
            if (lock_endpoint(endpoint))
            {
                discard_pending_chunks_locked(endpoint);
                endpoint->completed_frames = completed_frames;
                unlock_endpoint(endpoint);
            }
        }
        return;
    }

    remaining = completed_frames - endpoint->completed_frames;
    if (!lock_endpoint(endpoint))
        return;

    while (remaining && endpoint->pending_chunk_count)
    {
        struct pending_render_chunk *chunk =
            &endpoint->pending_chunks[endpoint->pending_chunk_head];
        UINT32 old_played = chunk->played_frames;
        UINT32 advance = (UINT32)min(remaining, chunk->frames - old_played);
        UINT32 new_played = old_played + advance;
        UINT32 client_index;

        for (client_index = 0; client_index < RENDER_CLIENT_CAPACITY; ++client_index)
        {
            const struct pending_consumption *entry = &chunk->clients[client_index];
            struct shared_render_slot *slot = &endpoint->region->clients[client_index];
            UINT32 old_client_played, new_client_played, client_advance;

            if (!entry->frames || !slot->occupied || slot->token != entry->token)
                continue;

            old_client_played = min(old_played, entry->frames);
            new_client_played = min(new_played, entry->frames);
            client_advance = new_client_played - old_client_played;
            if (!client_advance)
                continue;

            slot->pending_frames = slot->pending_frames > client_advance ?
                                       slot->pending_frames - client_advance : 0;
            begin_clock_update_locked(slot);
            slot->position += client_advance;
            slot->qpc_time = completed_qpc;
            end_clock_update_locked(slot);
        }

        chunk->played_frames = new_played;
        remaining -= advance;
        if (new_played == chunk->frames)
        {
            ZeroMemory(chunk, sizeof(*chunk));
            endpoint->pending_chunk_head =
                (endpoint->pending_chunk_head + 1) % RENDER_PENDING_CHUNK_CAPACITY;
            --endpoint->pending_chunk_count;
        }
    }

    endpoint->completed_frames = completed_frames;
    unlock_endpoint(endpoint);
}

/* Data can be added to a period until the device gets to it, so loopback hears it only then */
static void
close_period(struct local_render_endpoint *endpoint, UINT32 period)
{
    if (!endpoint->period_open)
        return;
    endpoint->period_open = FALSE;
    if (!endpoint->period_frames)
        return;
    endpoint->limiter_gain = endpoint->period_end_gain;
    if (endpoint->loopback_sink)
        reactos_shared_capture_write(endpoint->loopback_sink, (const BYTE *)endpoint->period_loopback, period);
}

static BOOL
follow_period(struct local_render_endpoint *endpoint, UINT64 number, UINT32 period)
{
    SIZE_T size = (SIZE_T)period * endpoint->format.Format.nChannels * sizeof(float);
    UINT64 silent = 0;
    BOOL record;

    if (endpoint->period_open && endpoint->period_number == number)
        return TRUE;
    if (!ensure_mix_buffer(endpoint, period))
        return FALSE;
    if (endpoint->period_open)
        silent = number - endpoint->period_number - (endpoint->period_frames != 0);
    close_period(endpoint, period);

    ZeroMemory(endpoint->period_sum, size);
    ZeroMemory(endpoint->period_loopback, size);
    ZeroMemory(endpoint->period_client_frames, sizeof(endpoint->period_client_frames));
    endpoint->period_frames = 0;
    endpoint->period_number = number;
    endpoint->period_open = TRUE;
    if (!silent)
        return TRUE;

    endpoint->limiter_gain *= powf(10.0f, RENDER_LIMITER_RELEASE_DB * silent * period /
                                              (20.0f * endpoint->format.Format.nSamplesPerSec));
    endpoint->limiter_gain = min(endpoint->limiter_gain, 1.0f);
    if (!endpoint->loopback_sink || !lock_endpoint(endpoint))
        return TRUE;
    record = any_started_clients_locked(endpoint);
    unlock_endpoint(endpoint);
    for (; record && silent; --silent)
        reactos_shared_capture_write(endpoint->loopback_sink, (const BYTE *)endpoint->period_loopback, period);
    return TRUE;
}

static void
add_clients_locked(struct local_render_endpoint *endpoint, const struct pending_consumption *consumed, BOOL cyclic, float *samples)
{
    WORD channels = endpoint->format.Format.nChannels, channel;
    UINT32 client_index, frame;

    for (client_index = 0; client_index < RENDER_CLIENT_CAPACITY; ++client_index)
    {
        const struct shared_render_slot *slot = &endpoint->region->clients[client_index];
        UINT32 offset = cyclic ? endpoint->period_client_frames[client_index] : 0;

        for (frame = 0; frame < consumed[client_index].frames; ++frame)
        {
            float *destination = samples + (SIZE_T)(offset + frame) * channels;
            UINT32 source_frame = (consumed[client_index].read_frame + frame) % consumed[client_index].capacity_frames;

            for (channel = 0; channel < channels; ++channel)
            {
                float sample;

                memcpy(&sample, slot->data + ((SIZE_T)source_frame * channels + channel) * sizeof(sample), sizeof(sample));
                destination[channel] += finite_sample(sample);
            }
        }
    }
}

static BOOL
mix_one_chunk(struct local_render_endpoint *endpoint)
{
    struct pending_consumption consumed[RENDER_CLIENT_CAPACITY];
    UINT32 period, frames, sample, client_index;
    BOOL started = FALSE, available = FALSE, cyclic, added, queued, hardware_volume;
    float gain, volumes[RENDER_MAX_CHANNELS];
    struct pending_render_chunk *chunk;
    WORD sample_size, channels;
    UINT64 number = 0;

    period = max(endpoint->transport_ops.period_frames(endpoint->transport), 1);
    cyclic = endpoint->transport_ops.open_period && endpoint->transport_ops.open_period(endpoint->transport, &number);
    if (cyclic ? !follow_period(endpoint, number, period) :
                 endpoint->transport_ops.writable_frames(endpoint->transport) < period)
        return FALSE;

    if (!lock_endpoint(endpoint))
        return FALSE;
    added = cyclic && endpoint->period_frames;
    if (!owner_is_current_process_locked(endpoint) || !endpoint->region->owner_ready ||
        (!added && endpoint->pending_chunk_count == RENDER_PENDING_CHUNK_CAPACITY))
    {
        unlock_endpoint(endpoint);
        return FALSE;
    }

    ZeroMemory(consumed, sizeof(consumed));
    frames = cyclic ? endpoint->period_frames : period;
    for (client_index = 0; client_index < RENDER_CLIENT_CAPACITY; ++client_index)
    {
        const struct shared_render_slot *slot = &endpoint->region->clients[client_index];
        UINT32 offset = cyclic ? endpoint->period_client_frames[client_index] : 0;
        struct render_slot_queue queue;

        if (!slot->occupied || !slot->started)
            continue;
        started = TRUE;
        if (!read_slot_queue(slot, &queue) || !queue.queued_frames || offset >= period)
            continue;
        available = TRUE;
        consumed[client_index].token = slot->token;
        consumed[client_index].capacity_frames = queue.capacity_frames;
        consumed[client_index].read_frame = queue.read_frame;
        consumed[client_index].frames = min(period - offset, queue.queued_frames);
        frames = max(frames, offset + consumed[client_index].frames);
    }

    if (!started ||
        (!available && (cyclic || endpoint->pending_chunk_count > endpoint->transport_ops.lead_periods(endpoint->transport))) ||
        !ensure_mix_buffer(endpoint, period))
    {
        unlock_endpoint(endpoint);
        return FALSE;
    }

    sample_size = endpoint->format.Format.wBitsPerSample / 8;
    channels = endpoint->format.Format.nChannels;
    if (cyclic)
        CopyMemory(endpoint->float_buffer, endpoint->period_sum, (SIZE_T)period * channels * sizeof(float));
    else
        ZeroMemory(endpoint->float_buffer, (SIZE_T)period * channels * sizeof(float));
    add_clients_locked(endpoint, consumed, cyclic, endpoint->float_buffer);

    hardware_volume = endpoint->transport_ops.software_gains(endpoint->transport, volumes, channels);
    gain = endpoint->limiter_gain;
    finish_mix(endpoint, period, volumes, hardware_volume, &gain);
    for (sample = 0; sample < frames * channels; ++sample)
    {
        write_pcm_sample(endpoint->mix_buffer + (SIZE_T)sample * sample_size, endpoint->format.Format.wBitsPerSample,
                         endpoint->format.Samples.wValidBitsPerSample, float_to_sample(endpoint->float_buffer[sample]));
    }
    queued = cyclic ? endpoint->transport_ops.write_period(endpoint->transport, number, endpoint->mix_buffer, frames) :
                      endpoint->transport_ops.queue_frames(endpoint->transport, endpoint->mix_buffer, frames);
    if (!queued)
    {
        unlock_endpoint(endpoint);
        return FALSE;
    }

    if (cyclic)
    {
        float *loopback = endpoint->loopback_buffer;

        endpoint->loopback_buffer = endpoint->period_loopback;
        endpoint->period_loopback = loopback;
        add_clients_locked(endpoint, consumed, TRUE, endpoint->period_sum);
        for (client_index = 0; client_index < RENDER_CLIENT_CAPACITY; ++client_index)
            endpoint->period_client_frames[client_index] += consumed[client_index].frames;
        endpoint->period_frames = frames;
        endpoint->period_end_gain = gain;
    }
    else
    {
        endpoint->limiter_gain = gain;
    }

    if (!added)
        ++endpoint->pending_chunk_count;
    chunk = &endpoint->pending_chunks[(endpoint->pending_chunk_head + endpoint->pending_chunk_count - 1) %
                                      RENDER_PENDING_CHUNK_CAPACITY];
    if (!added)
        ZeroMemory(chunk, sizeof(*chunk));
    chunk->frames = frames;

    for (client_index = 0; client_index < RENDER_CLIENT_CAPACITY; ++client_index)
    {
        struct shared_render_slot *slot = &endpoint->region->clients[client_index];
        const struct pending_consumption *entry = &consumed[client_index];

        if (!slot->occupied || !slot->started)
            continue;
        if (entry->frames)
        {
            if (chunk->clients[client_index].token != entry->token)
                ZeroMemory(&chunk->clients[client_index], sizeof(chunk->clients[client_index]));
            chunk->clients[client_index].token = entry->token;
            chunk->clients[client_index].frames += entry->frames;
            slot->read_frame = (entry->read_frame + entry->frames) % entry->capacity_frames;
            slot->queued_frames -= entry->frames;
            slot->pending_frames += entry->frames;
        }
        if (entry->frames || !added)
            notify_render_client(endpoint, client_index);
    }
    unlock_endpoint(endpoint);
    if (!cyclic && endpoint->loopback_sink)
        reactos_shared_capture_write(endpoint->loopback_sink, (const BYTE *)endpoint->loopback_buffer, frames);
    SetEvent(endpoint->wake_event);
    return TRUE;
}

/* Silence belongs to no client; it only keeps its place in the order in which the device plays */
static void
queue_lead(struct local_render_endpoint *endpoint)
{
    UINT32 periods = endpoint->transport_ops.lead_periods(endpoint->transport), period, sample, i;
    struct pending_render_chunk *chunk;
    WORD sample_size;

    period = max(endpoint->transport_ops.period_frames(endpoint->transport), 1);
    if (!periods || !lock_endpoint(endpoint))
        return;
    if (ensure_mix_buffer(endpoint, period))
    {
        sample_size = endpoint->format.Format.wBitsPerSample / 8;
        for (sample = 0; sample < period * endpoint->format.Format.nChannels; ++sample)
        {
            write_pcm_sample(endpoint->mix_buffer + (SIZE_T)sample * sample_size, endpoint->format.Format.wBitsPerSample,
                             endpoint->format.Samples.wValidBitsPerSample, 0);
        }
        for (i = 0; i < periods && endpoint->pending_chunk_count < RENDER_PENDING_CHUNK_CAPACITY; ++i)
        {
            if (!endpoint->transport_ops.queue_frames(endpoint->transport, endpoint->mix_buffer, period))
                break;
            chunk = &endpoint->pending_chunks[(endpoint->pending_chunk_head + endpoint->pending_chunk_count) % RENDER_PENDING_CHUNK_CAPACITY];
            ZeroMemory(chunk, sizeof(*chunk));
            chunk->frames = period;
            ++endpoint->pending_chunk_count;
        }
    }
    unlock_endpoint(endpoint);
}

static void
stop_and_destroy_transport(struct local_render_endpoint *endpoint)
{
    void *transport = endpoint->transport;

    if (!transport)
        return;

    retire_completed_chunks(endpoint);
    if (endpoint->transport_started)
    {
        endpoint->transport_ops.stop(transport);
        endpoint->transport_started = FALSE;
        retire_completed_chunks(endpoint);
        close_period(endpoint, endpoint->transport_ops.period_frames(transport));
    }

    endpoint->transport = NULL;
    endpoint->transport_ops.destroy(transport);
    if (lock_endpoint(endpoint))
    {
        discard_pending_chunks_locked(endpoint);
        unlock_endpoint(endpoint);
    }
}

static DWORD WINAPI
render_worker(void *parameter)
{
    struct local_render_endpoint *endpoint = parameter;
    HANDLE wait_handles[3] = {endpoint->stop_event, endpoint->wake_event, endpoint->completion_event};
    DWORD wait, owner_retry = 0;

    SetThreadDescription(GetCurrentThread(), L"shared_audio_engine");
    for (;;)
    {
        BOOL active = FALSE;
        UINT32 submits;

        /* Only the owner consumes producer wakes. Hardware completions are
         * local to it, so a non-owner cannot steal a completion notification. */
        wait = WaitForMultipleObjects(endpoint->transport ? 3 : 1, wait_handles, FALSE, RENDER_WORKER_INTERVAL_MS);
        if (wait == WAIT_OBJECT_0)
            break;

        if (!endpoint->transport && (!owner_retry || !endpoint->region->owner_process_id || GetTickCount() - owner_retry >= RENDER_OWNER_RETRY_MS))
        {
            create_transport(endpoint, FALSE);
            owner_retry = GetTickCount();
        }

        if (!endpoint->transport)
            continue;

        if (lock_endpoint(endpoint))
        {
            BOOL preempted = exclusive_is_alive_locked(endpoint);

            unlock_endpoint(endpoint);
            if (preempted)
            {
                stop_and_destroy_transport(endpoint);
                if (lock_endpoint(endpoint))
                {
                    if (owner_is_current_process_locked(endpoint))
                        clear_owner_locked(endpoint);
                    unlock_endpoint(endpoint);
                }
                continue;
            }
        }

        retire_completed_chunks(endpoint);

        if (lock_endpoint(endpoint))
        {
            active = owner_is_current_process_locked(endpoint) && endpoint->region->owner_ready &&
                     (any_started_clients_locked(endpoint) || endpoint->pending_chunk_count);
            unlock_endpoint(endpoint);
        }

        if (active && !endpoint->transport_started)
        {
            if (FAILED(endpoint->transport_ops.start(endpoint->transport)))
            {
                if (lock_endpoint(endpoint))
                {
                    if (owner_is_current_process_locked(endpoint))
                        clear_owner_locked(endpoint);
                    unlock_endpoint(endpoint);
                }
                stop_and_destroy_transport(endpoint);
                continue;
            }
            endpoint->transport_started = TRUE;
            queue_lead(endpoint);
        }
        else if (!active && endpoint->transport_started)
        {
            endpoint->transport_ops.stop(endpoint->transport);
            endpoint->transport_started = FALSE;
            retire_completed_chunks(endpoint);
            close_period(endpoint, endpoint->transport_ops.period_frames(endpoint->transport));
        }

        if (!endpoint->transport_started)
            continue;

        for (submits = 0; submits < 8; ++submits)
        {
            if (!mix_one_chunk(endpoint))
                break;
        }
        if (!submits && wait == WAIT_OBJECT_0 + 2)
            notify_started_clients(endpoint);
    }

    stop_and_destroy_transport(endpoint);
    return 0;
}

static void
destroy_local_endpoint(struct local_render_endpoint *endpoint)
{
    UINT32 i;

    if (!endpoint)
        return;

    if (endpoint->stop_event)
        SetEvent(endpoint->stop_event);
    if (endpoint->worker_thread)
    {
        WaitForSingleObject(endpoint->worker_thread, INFINITE);
        CloseHandle(endpoint->worker_thread);
    }
    else
    {
        stop_and_destroy_transport(endpoint);
    }

    if (endpoint->region && endpoint->mutex && lock_endpoint(endpoint))
    {
        if (owner_is_current_process_locked(endpoint))
            clear_owner_locked(endpoint);
        unlock_endpoint(endpoint);
    }
    if (endpoint->wake_event)
        SetEvent(endpoint->wake_event);
    if (endpoint->loopback_sink)
        reactos_shared_capture_close_sink(endpoint->loopback_sink);
    if (endpoint->region)
        UnmapViewOfFile(endpoint->region);
    if (endpoint->mapping)
        CloseHandle(endpoint->mapping);
    if (endpoint->mutex)
        CloseHandle(endpoint->mutex);
    if (endpoint->wake_event)
        CloseHandle(endpoint->wake_event);
    if (endpoint->completion_event)
        CloseHandle(endpoint->completion_event);
    if (endpoint->stop_event)
        CloseHandle(endpoint->stop_event);
    free(endpoint->mix_buffer);
    free(endpoint->float_buffer);
    free(endpoint->gain_buffer);
    free(endpoint->loopback_buffer);
    free(endpoint->period_sum);
    free(endpoint->period_loopback);
    for (i = 0; i < RENDER_CLIENT_CAPACITY; ++i)
        if (endpoint->client_events[i])
            CloseHandle(endpoint->client_events[i]);
    free(endpoint->pending_chunks);
    free(endpoint);
}

static HRESULT
create_local_endpoint(
    DWORD endpoint_index,
    const WAVEFORMATEXTENSIBLE *format,
    const struct reactos_render_transport_ops *transport_ops,
    struct local_render_endpoint **created)
{
    WAVEFORMATEXTENSIBLE engine_format;
    WCHAR mapping_name[96], mutex_name[104], wake_name[104];
    struct local_render_endpoint *endpoint;
    HRESULT hr = E_FAIL;

    endpoint = calloc(1, sizeof(*endpoint));
    if (!endpoint)
        return E_OUTOFMEMORY;
    endpoint->pending_chunks = calloc(RENDER_PENDING_CHUNK_CAPACITY, sizeof(*endpoint->pending_chunks));
    if (!endpoint->pending_chunks)
    {
        free(endpoint);
        return E_OUTOFMEMORY;
    }

    endpoint->endpoint_index = endpoint_index;
    endpoint->format = *format;
    endpoint->limiter_gain = 1.0f;
    endpoint->transport_ops = *transport_ops;
    if (!get_current_process_start_time(&endpoint->process_start_time))
        ZeroMemory(&endpoint->process_start_time, sizeof(endpoint->process_start_time));

    swprintf(mapping_name, ARRAY_SIZE(mapping_name), L"%sLiberNT.CoreAudio.Render.%lu.v4", reactos_audio_namespace(),
             endpoint_index);
    swprintf(mutex_name, ARRAY_SIZE(mutex_name), L"%s.Lock", mapping_name);
    swprintf(wake_name, ARRAY_SIZE(wake_name), L"%s.Wake", mapping_name);

    endpoint->mutex = CreateMutexW(reactos_shared_object_security(), FALSE, mutex_name);
    endpoint->wake_event = CreateEventW(reactos_shared_object_security(), FALSE, FALSE, wake_name);
    endpoint->completion_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    endpoint->stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    endpoint->mapping =
        CreateFileMappingW(INVALID_HANDLE_VALUE, reactos_shared_object_security(), PAGE_READWRITE, 0,
                           sizeof(*endpoint->region), mapping_name);
    if (!endpoint->mutex || !endpoint->wake_event || !endpoint->completion_event || !endpoint->stop_event || !endpoint->mapping)
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        goto failed;
    }

    endpoint->region =
        MapViewOfFile(endpoint->mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(*endpoint->region));
    if (!endpoint->region)
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        goto failed;
    }

    if (!lock_endpoint(endpoint))
        goto failed;
    hr = validate_region_locked(endpoint);
    unlock_endpoint(endpoint);
    if (FAILED(hr))
        goto failed;
    reactos_render_engine_format(format, &engine_format);
    if (FAILED(reactos_shared_capture_open_loopback_sink(endpoint_index, &engine_format, &endpoint->loopback_sink)))
        endpoint->loopback_sink = NULL;

    *created = endpoint;
    return S_OK;

failed:
    destroy_local_endpoint(endpoint);
    return hr;
}

static struct local_render_endpoint *
find_local_endpoint(DWORD endpoint_index, const WAVEFORMATEXTENSIBLE *format)
{
    struct local_render_endpoint *endpoint;

    for (endpoint = endpoint_list; endpoint; endpoint = endpoint->next)
    {
        if (endpoint->endpoint_index == endpoint_index && formats_equal(&endpoint->format, format))
            return endpoint;
    }
    return NULL;
}

static BOOL
slot_is_alive(const struct shared_render_slot *slot, const FILETIME *current_process_start_time)
{
    return slot->occupied && process_record_is_alive(slot->process_id, &slot->process_start_time, current_process_start_time);
}

HRESULT
reactos_shared_render_live_format(DWORD endpoint_index, WAVEFORMATEXTENSIBLE *format)
{
    WCHAR mapping_name[96], mutex_name[104];
    struct local_render_endpoint *endpoint = NULL;
    struct shared_render_region *region = NULL;
    FILETIME process_start_time;
    HANDLE mapping = NULL, mutex = NULL;
    HRESULT hr = S_FALSE;
    BOOL locked = FALSE, live = FALSE;
    UINT32 i;

    if (!format || FAILED(ensure_endpoint_list()))
        return E_FAIL;
    ZeroMemory(&process_start_time, sizeof(process_start_time));
    get_current_process_start_time(&process_start_time);

    EnterCriticalSection(&endpoint_list_lock);
    for (endpoint = endpoint_list; endpoint; endpoint = endpoint->next)
    {
        if (endpoint->endpoint_index == endpoint_index)
            break;
    }
    if (endpoint)
    {
        region = endpoint->region;
        if (lock_endpoint(endpoint))
        {
            locked = TRUE;
            remove_stale_clients_locked(endpoint);
        }
    }
    else
    {
        LeaveCriticalSection(&endpoint_list_lock);
    }

    if (!region)
    {
        swprintf(mapping_name, ARRAY_SIZE(mapping_name), L"%sLiberNT.CoreAudio.Render.%lu.v4", reactos_audio_namespace(),
                 endpoint_index);
        swprintf(mutex_name, ARRAY_SIZE(mutex_name), L"%s.Lock", mapping_name);
        mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, mapping_name);
        mutex = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, mutex_name);
        if (mapping && mutex)
            region = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(*region));
        if (region)
        {
            DWORD wait = WaitForSingleObject(mutex, 200);

            locked = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        }
    }

    if (region && locked && region->magic == RENDER_REGION_MAGIC && region->version == RENDER_REGION_VERSION)
    {
        for (i = 0; i < RENDER_CLIENT_CAPACITY; ++i)
        {
            if (slot_is_alive(&region->clients[i], &process_start_time))
            {
                live = TRUE;
                break;
            }
        }
        live = live || (region->owner_process_id &&
                        process_record_is_alive(region->owner_process_id, &region->owner_process_start_time,
                                                &process_start_time));
        if (live)
        {
            *format = region->format;
            hr = S_OK;
        }
    }

    if (endpoint)
    {
        if (locked)
            unlock_endpoint(endpoint);
        LeaveCriticalSection(&endpoint_list_lock);
    }
    else if (region && locked)
        ReleaseMutex(mutex);
    if (region && !endpoint)
        UnmapViewOfFile(region);
    if (mapping)
        CloseHandle(mapping);
    if (mutex)
        CloseHandle(mutex);
    return hr;
}

HRESULT
reactos_shared_render_create(
    DWORD endpoint_index,
    const WAVEFORMATEXTENSIBLE *format,
    UINT32 requested_buffer_frames,
    const struct reactos_render_transport_ops *transport_ops,
    struct reactos_shared_render_client **client,
    UINT32 *buffer_frames)
{
    struct reactos_shared_render_client *new_client = NULL;
    struct local_render_endpoint *endpoint;
    DWORD slot_index = 0, token = 0;
    UINT32 capacity_frames;
    BOOL new_endpoint = FALSE;
    HRESULT hr;

    if (!format || !transport_ops || !transport_ops->create || !transport_ops->destroy || !transport_ops->start ||
        !transport_ops->stop || !transport_ops->writable_frames || !transport_ops->period_frames ||
        !transport_ops->completed_frames || !transport_ops->queue_frames || !transport_ops->software_gains || !client || !buffer_frames ||
        !format->Format.nBlockAlign ||
        format->Format.nChannels > RENDER_MAX_CHANNELS || !requested_buffer_frames)
        return E_INVALIDARG;

    if (FAILED(hr = ensure_endpoint_list()))
        return hr;

    capacity_frames = min(requested_buffer_frames, (UINT32)RENDER_RING_FRAMES);
    new_client = calloc(1, sizeof(*new_client));
    if (!new_client)
        return E_OUTOFMEMORY;

    EnterCriticalSection(&endpoint_list_lock);
    endpoint = find_local_endpoint(endpoint_index, format);
    if (!endpoint)
    {
        hr = create_local_endpoint(endpoint_index, format, transport_ops, &endpoint);
        if (FAILED(hr))
            goto failed_locked;
        endpoint->next = endpoint_list;
        endpoint_list = endpoint;
        new_endpoint = TRUE;
    }

    if (!lock_endpoint(endpoint))
    {
        hr = E_FAIL;
        goto failed_locked;
    }
    hr = validate_region_locked(endpoint);
    if (SUCCEEDED(hr) && exclusive_is_alive_locked(endpoint))
        hr = AUDCLNT_E_DEVICE_IN_USE;
    if (SUCCEEDED(hr))
        hr = allocate_client_slot_locked(endpoint, capacity_frames, &slot_index, &token);
    new_client->exclusive_generation = endpoint->region->exclusive_generation;
    unlock_endpoint(endpoint);
    if (FAILED(hr))
        goto failed_locked;

    ++endpoint->reference_count;
    new_client->endpoint = endpoint;
    new_client->slot_index = slot_index;
    new_client->token = token;
    new_client->event = open_client_event(endpoint_index, GetCurrentProcessId(), slot_index, TRUE);
    if (!new_client->event)
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        goto failed_client_locked;
    }

    if (!endpoint->worker_thread)
    {
        hr = create_transport(endpoint, TRUE);
        if (FAILED(hr))
            goto failed_client_locked;

        endpoint->worker_thread = CreateThread(NULL, 0, render_worker, endpoint, 0, NULL);
        if (!endpoint->worker_thread)
        {
            hr = HRESULT_FROM_WIN32(GetLastError());
            goto failed_client_locked;
        }
        SetThreadPriority(endpoint->worker_thread, THREAD_PRIORITY_TIME_CRITICAL);
    }

    LeaveCriticalSection(&endpoint_list_lock);
    *client = new_client;
    *buffer_frames = capacity_frames;
    SetEvent(endpoint->wake_event);
    return S_OK;

failed_client_locked:
    if (lock_endpoint(endpoint))
    {
        struct shared_render_slot *slot = &endpoint->region->clients[slot_index];

        if (slot->occupied && slot->token == token)
            clear_slot(slot);
        unlock_endpoint(endpoint);
    }
    --endpoint->reference_count;

failed_locked:
    if (new_endpoint && endpoint && !endpoint->reference_count)
    {
        struct local_render_endpoint **link = &endpoint_list;

        while (*link && *link != endpoint)
            link = &(*link)->next;
        if (*link)
            *link = endpoint->next;
        destroy_local_endpoint(endpoint);
    }
    LeaveCriticalSection(&endpoint_list_lock);
    if (new_client->event)
        CloseHandle(new_client->event);
    free(new_client);
    return hr;
}

void
reactos_shared_render_release(struct reactos_shared_render_client *client)
{
    struct local_render_endpoint *endpoint;
    BOOL destroy = FALSE;

    if (!client)
        return;
    endpoint = client->endpoint;

    if (lock_endpoint(endpoint))
    {
        struct shared_render_slot *slot = find_client_slot_locked(client);

        if (slot)
            clear_slot(slot);
        unlock_endpoint(endpoint);
    }
    SetEvent(endpoint->wake_event);

    if (SUCCEEDED(ensure_endpoint_list()))
    {
        EnterCriticalSection(&endpoint_list_lock);
        if (endpoint->reference_count && !--endpoint->reference_count)
        {
            struct local_render_endpoint **link = &endpoint_list;

            while (*link && *link != endpoint)
                link = &(*link)->next;
            if (*link)
                *link = endpoint->next;
            destroy = TRUE;
        }
        LeaveCriticalSection(&endpoint_list_lock);
    }

    CloseHandle(client->event);
    free(client);
    if (destroy)
        destroy_local_endpoint(endpoint);
}

static void
release_local_endpoint(struct local_render_endpoint *endpoint)
{
    BOOL destroy = FALSE;

    EnterCriticalSection(&endpoint_list_lock);
    if (endpoint->reference_count && !--endpoint->reference_count)
    {
        struct local_render_endpoint **link = &endpoint_list;

        while (*link && *link != endpoint)
            link = &(*link)->next;
        if (*link)
            *link = endpoint->next;
        destroy = TRUE;
    }
    LeaveCriticalSection(&endpoint_list_lock);
    if (destroy)
        destroy_local_endpoint(endpoint);
}

HRESULT
reactos_shared_render_open_exclusive(
    DWORD endpoint_index,
    const WAVEFORMATEXTENSIBLE *format,
    const struct reactos_render_transport_ops *transport_ops,
    struct reactos_shared_render_exclusive **exclusive)
{
    struct local_render_endpoint *endpoint;
    ULONGLONG deadline;
    UINT32 i;
    HRESULT hr;

    if (!format || !transport_ops || !exclusive || !format->Format.nBlockAlign ||
        format->Format.nChannels > RENDER_MAX_CHANNELS)
        return E_INVALIDARG;
    if (FAILED(hr = ensure_endpoint_list()))
        return hr;

    EnterCriticalSection(&endpoint_list_lock);
    endpoint = find_local_endpoint(endpoint_index, format);
    if (!endpoint)
    {
        hr = create_local_endpoint(endpoint_index, format, transport_ops, &endpoint);
        if (FAILED(hr))
        {
            LeaveCriticalSection(&endpoint_list_lock);
            return hr;
        }
        endpoint->next = endpoint_list;
        endpoint_list = endpoint;
    }
    ++endpoint->reference_count;
    LeaveCriticalSection(&endpoint_list_lock);

    if (!lock_endpoint(endpoint))
    {
        release_local_endpoint(endpoint);
        return E_FAIL;
    }
    hr = validate_region_locked(endpoint);
    if (SUCCEEDED(hr) && exclusive_is_alive_locked(endpoint))
        hr = AUDCLNT_E_DEVICE_IN_USE;
    if (FAILED(hr))
    {
        unlock_endpoint(endpoint);
        release_local_endpoint(endpoint);
        return hr;
    }
    InterlockedIncrement(&endpoint->region->exclusive_generation);
    endpoint->region->exclusive_process_id = GetCurrentProcessId();
    endpoint->region->exclusive_process_start_time = endpoint->process_start_time;
    for (i = 0; i < RENDER_CLIENT_CAPACITY; ++i)
        endpoint->region->clients[i].started = FALSE;
    unlock_endpoint(endpoint);
    SetEvent(endpoint->wake_event);

    deadline = GetTickCount64() + RENDER_PREEMPT_TIMEOUT_MS;
    for (;;)
    {
        BOOL owned;

        if (!lock_endpoint(endpoint))
        {
            hr = E_FAIL;
            break;
        }
        owned = endpoint->region->owner_process_id && owner_is_alive_locked(endpoint);
        unlock_endpoint(endpoint);
        if (!owned)
        {
            *exclusive = (struct reactos_shared_render_exclusive *)endpoint;
            return S_OK;
        }
        if (GetTickCount64() >= deadline)
        {
            hr = AUDCLNT_E_DEVICE_IN_USE;
            break;
        }
        Sleep(RENDER_PREEMPT_POLL_MS);
    }
    reactos_shared_render_close_exclusive((struct reactos_shared_render_exclusive *)endpoint);
    return hr;
}

void
reactos_shared_render_close_exclusive(struct reactos_shared_render_exclusive *exclusive)
{
    struct local_render_endpoint *endpoint = (struct local_render_endpoint *)exclusive;

    if (!endpoint)
        return;
    if (lock_endpoint(endpoint))
    {
        if (endpoint->region->exclusive_process_id == GetCurrentProcessId() &&
            file_times_equal(&endpoint->region->exclusive_process_start_time, &endpoint->process_start_time))
        {
            endpoint->region->exclusive_process_id = 0;
            ZeroMemory(&endpoint->region->exclusive_process_start_time,
                       sizeof(endpoint->region->exclusive_process_start_time));
        }
        unlock_endpoint(endpoint);
    }
    SetEvent(endpoint->wake_event);
    release_local_endpoint(endpoint);
}

HRESULT
reactos_shared_render_start(struct reactos_shared_render_client *client)
{
    struct shared_render_slot *slot;

    if (!client || !lock_endpoint(client->endpoint))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    slot = find_client_slot_locked(client);
    if (!slot || client_preempted_locked(client))
    {
        unlock_endpoint(client->endpoint);
        return AUDCLNT_E_DEVICE_INVALIDATED;
    }
    if (slot->started)
    {
        unlock_endpoint(client->endpoint);
        return AUDCLNT_E_NOT_STOPPED;
    }
    slot->started = TRUE;
    unlock_endpoint(client->endpoint);
    SetEvent(client->endpoint->wake_event);
    return S_OK;
}

HRESULT
reactos_shared_render_stop(struct reactos_shared_render_client *client)
{
    struct shared_render_slot *slot;

    if (!client || !lock_endpoint(client->endpoint))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    slot = find_client_slot_locked(client);
    if (!slot)
    {
        unlock_endpoint(client->endpoint);
        return AUDCLNT_E_DEVICE_INVALIDATED;
    }
    if (!slot->started)
    {
        unlock_endpoint(client->endpoint);
        return S_FALSE;
    }
    slot->started = FALSE;
    unlock_endpoint(client->endpoint);
    SetEvent(client->endpoint->wake_event);
    return S_OK;
}

HRESULT
reactos_shared_render_reset(struct reactos_shared_render_client *client)
{
    struct shared_render_slot *slot;

    if (!client || !lock_endpoint(client->endpoint))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    slot = find_client_slot_locked(client);
    if (!slot)
    {
        unlock_endpoint(client->endpoint);
        return AUDCLNT_E_DEVICE_INVALIDATED;
    }
    if (slot->started)
    {
        unlock_endpoint(client->endpoint);
        return AUDCLNT_E_NOT_STOPPED;
    }

    slot->read_frame = 0;
    slot->write_frame = 0;
    slot->queued_frames = 0;
    slot->pending_frames = 0;
    begin_clock_update_locked(slot);
    slot->position = 0;
    slot->qpc_time = query_performance_time_100ns();
    end_clock_update_locked(slot);
    if (!++client->endpoint->region->token_seed)
        ++client->endpoint->region->token_seed;
    slot->token = client->endpoint->region->token_seed;
    client->token = slot->token;
    unlock_endpoint(client->endpoint);
    SetEvent(client->endpoint->wake_event);
    return S_OK;
}

HRESULT
reactos_shared_render_write(struct reactos_shared_render_client *client, const BYTE *data, UINT32 frames)
{
    struct shared_render_slot *slot;
    struct render_slot_queue queue;
    UINT32 first_frames;
    WORD frame_size;

    if (!client || (!data && frames) || !lock_endpoint(client->endpoint))
        return E_INVALIDARG;
    slot = find_client_slot_locked(client);
    if (!slot || client_preempted_locked(client))
    {
        unlock_endpoint(client->endpoint);
        return AUDCLNT_E_DEVICE_INVALIDATED;
    }
    if (!read_slot_queue(slot, &queue) || frames > queue.capacity_frames - queue.queued_frames)
    {
        unlock_endpoint(client->endpoint);
        return AUDCLNT_E_BUFFER_TOO_LARGE;
    }

    frame_size = client->endpoint->format.Format.nChannels * sizeof(float);
    first_frames = min(frames, queue.capacity_frames - queue.write_frame);
    if (first_frames)
    {
        CopyMemory(slot->data + (SIZE_T)queue.write_frame * frame_size, data, (SIZE_T)first_frames * frame_size);
    }
    if (frames > first_frames)
    {
        CopyMemory(slot->data, data + (SIZE_T)first_frames * frame_size, (SIZE_T)(frames - first_frames) * frame_size);
    }
    if (frames)
    {
        slot->write_frame = (queue.write_frame + frames) % queue.capacity_frames;
        slot->queued_frames = queue.queued_frames + frames;
    }
    unlock_endpoint(client->endpoint);
    if (frames)
        SetEvent(client->endpoint->wake_event);
    return S_OK;
}

HRESULT
reactos_shared_render_get_padding(struct reactos_shared_render_client *client, UINT32 *padding)
{
    struct shared_render_slot *slot;

    if (!client || !padding)
        return E_INVALIDARG;
    /* Client queries never take the endpoint lock: the real-time mixer waits on it. */
    slot = find_client_slot_locked(client);
    if (!slot || client_preempted_locked(client))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    /* Padding is unread data in the client buffer. Frames already copied to
     * the transport remain pending for the clock, but no longer occupy it. */
    *padding = (UINT32)InterlockedCompareExchange((LONG *)&slot->queued_frames, 0, 0);
    return S_OK;
}

HRESULT
reactos_shared_render_get_position(struct reactos_shared_render_client *client, UINT64 *position, UINT64 *qpc_time)
{
    struct shared_render_slot *slot;
    UINT64 clock_position, clock_time;

    if (!client || !position)
        return E_INVALIDARG;
    slot = find_client_slot_locked(client);
    if (!slot || client_preempted_locked(client))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    if (!read_client_clock(slot, &clock_position, &clock_time))
    {
        if (!lock_endpoint(client->endpoint))
            return E_INVALIDARG;
        slot = find_client_slot_locked(client);
        if (!slot || client_preempted_locked(client))
        {
            unlock_endpoint(client->endpoint);
            return AUDCLNT_E_DEVICE_INVALIDATED;
        }
        clock_position = slot->position;
        clock_time = slot->qpc_time;
        unlock_endpoint(client->endpoint);
    }
    *position = clock_position;
    if (qpc_time)
        *qpc_time = clock_time ? clock_time : query_performance_time_100ns();
    return S_OK;
}

HANDLE
reactos_shared_render_get_event(struct reactos_shared_render_client *client)
{
    return client->event;
}

HRESULT
reactos_shared_render_host(
    DWORD endpoint_index,
    const WAVEFORMATEXTENSIBLE *format,
    const struct reactos_render_transport_ops *transport_ops,
    HANDLE ready_event)
{
    struct local_render_endpoint *endpoint;
    UINT32 idle_rounds = 0;
    BOOL owner;
    HRESULT hr;

    if (!format || !transport_ops || !transport_ops->create || !transport_ops->destroy || !transport_ops->start ||
        !transport_ops->stop || !transport_ops->writable_frames || !transport_ops->period_frames ||
        !transport_ops->completed_frames || !transport_ops->queue_frames || !transport_ops->software_gains ||
        transport_ops->request_host || !format->Format.nBlockAlign || format->Format.nChannels > RENDER_MAX_CHANNELS)
        return E_INVALIDARG;

    hr = create_local_endpoint(endpoint_index, format, transport_ops, &endpoint);
    if (FAILED(hr))
    {
        ERR("Cannot open the shared objects of endpoint %lu: 0x%08lx\n", endpoint_index, hr);
        return hr;
    }

    hr = create_transport(endpoint, TRUE);
    if (FAILED(hr))
        ERR("Cannot open endpoint %lu: 0x%08lx\n", endpoint_index, hr);
    if (SUCCEEDED(hr) && lock_endpoint(endpoint))
    {
        owner = owner_is_current_process_locked(endpoint);
        unlock_endpoint(endpoint);
        if (!owner)
            hr = S_FALSE;
    }
    if (hr == S_OK)
    {
        endpoint->worker_thread = CreateThread(NULL, 0, render_worker, endpoint, 0, NULL);
        if (!endpoint->worker_thread)
            hr = HRESULT_FROM_WIN32(GetLastError());
    }
    if (hr != S_OK)
    {
        destroy_local_endpoint(endpoint);
        return hr;
    }
    SetThreadPriority(endpoint->worker_thread, THREAD_PRIORITY_TIME_CRITICAL);
    SetEvent(endpoint->wake_event);
    if (ready_event)
        SetEvent(ready_event);

    while (idle_rounds < RENDER_HOST_IDLE_ROUNDS &&
           WaitForSingleObject(endpoint->worker_thread, RENDER_HOST_IDLE_MS) == WAIT_TIMEOUT)
    {
        BOOL clients = FALSE;

        if (lock_endpoint(endpoint))
        {
            remove_stale_clients_locked(endpoint);
            clients = region_has_clients(endpoint->region);
            unlock_endpoint(endpoint);
        }
        idle_rounds = clients ? 0 : idle_rounds + 1;
    }

    destroy_local_endpoint(endpoint);
    return S_OK;
}
