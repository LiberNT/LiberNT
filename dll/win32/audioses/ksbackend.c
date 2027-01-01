/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Audio streams on the pins of the kernel streaming filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ntstatus.h"
#define COBJMACROS
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "winternl.h"
#include "winioctl.h"
#include "winreg.h"
#include "devpropdef.h"
#include "mmsystem.h"
#include "mmreg.h"
#include "mmdeviceapi.h"
#include "propsys.h"
#include "audioclient.h"
#include "audiopolicy.h"
#include "endpointvolume.h"
#include "cfgmgr32.h"
#include "setupapi.h"
#include "ks.h"
#include "ksmedia.h"

#include "wine/debug.h"

#include "libernt/mmdevdefault.h"

#include "endpoint.h"
#include "backend.h"
#include "streams.h"
#include "ksdevice.h"
#include "reactos_capture_engine.h"
#include "reactos_render_engine.h"
#include "reactos_oem_format.h"
#include "reactos_wavert.h"
#include <libernt/audioenginehost.h>

WINE_DEFAULT_DEBUG_CHANNEL(mmdevapi);

#define REACTOS_MMDEV_MAGIC 0x524d4d44
#define REACTOS_DEFAULT_PERIOD 100000
#define REACTOS_MIN_PERIOD 30000
#define REACTOS_DEFAULT_BUFFER_FRAMES 4096
#define REACTOS_SHARED_BUFFER_MARGIN 20000
#define REACTOS_MAX_PACKET_ALIGNMENT 0x1ff
#define REACTOS_RENDER_PACKET_COUNT 16
/* A device that takes packets holds up to two periods and gives a packet back only when all of it is played */
#define REACTOS_PACKET_QUEUE_PERIODS 4
#define REACTOS_RT_START_TIME 200000
#define REACTOS_RT_EARLY_SIGNAL_TIME 10000

struct reactos_render_packet
{
    KSSTREAM_HEADER header;
    OVERLAPPED overlapped;
    BYTE *data;
    UINT32 capacity_frames;
    UINT32 client_frames;
    UINT32 device_frames;
    BOOL pending;
};

struct audio_stream
{
    DWORD magic;
    volatile LONG closing;
    EDataFlow flow;
    DWORD index;
    HANDLE pin;
    HANDLE event;
    BOOL owns_event;
    HANDLE rt_event;
    HANDLE stop_event;
    HANDLE render_wake_event;
    HANDLE timer_thread;
    CRITICAL_SECTION lock;
    WAVEFORMATEXTENSIBLE format;
    WAVEFORMATEXTENSIBLE device_format;
    UINT32 frame_size;
    UINT32 device_frame_size;
    UINT32 buffer_frames;
    UINT32 period_frames;
    UINT32 device_period_frames;
    UINT32 padding;
    UINT32 capture_frames;
    BYTE *capture_ring;
    UINT32 capture_ring_capacity;
    UINT32 capture_ring_read_frame;
    UINT32 capture_ring_frames;
    BOOL capture_discontinuity;
    BOOL capture_streamed;
    struct reactos_shared_capture_client *shared_capture;
    struct reactos_shared_capture_sink *capture_sink;
    struct reactos_shared_capture_sink *exclusive_capture;
    struct reactos_shared_render_exclusive *exclusive_render;
    UINT64 capture_clock_base;
    UINT32 capture_packet_flags;
    UINT64 capture_packet_position;
    UINT64 capture_packet_qpc_100ns;
    UINT64 capture_ring_qpc_100ns;
    BYTE *capture_conversion_buffer;
    UINT32 capture_conversion_alloc_frames;
    UINT64 position;
    UINT64 completed_render_frames;
    UINT64 resample_offset;
    UINT64 render_client_frames;
    UINT64 render_device_frames;
    BYTE *rt_buffer;
    UINT32 rt_buffer_frames;
    UINT32 rt_period_frames;
    UINT32 rt_period_index;
    UINT32 rt_capture_frame;
    BOOL rt_refill_ready;
    BOOL rt_next_writable;
    BOOL rt_client_writes;
    BOOL rt_client_reads;
    BOOL rt_early_signal;
    BOOL rt_end_signalled;
    UINT64 rt_client_read_position;
    UINT32 rt_write_period;
    UINT32 rt_locked_period;
    BOOL rt_early_period;
    INT64 rt_unanswered_ends;
    BOOL rt_dma_moving;
    UINT32 rt_dma_offset;
    UINT32 rt_fifo_bytes;
    struct reactos_wavert_signals rt_signals;
    DWORD rt_wait_ms;
    UINT64 rt_dma_qpc_100ns;
    ULONG rt_next_packet_number;
    UINT32 rt_period_queued_frames[REACTOS_RT_NOTIFICATION_COUNT];
    UINT64 position_qpc_100ns;
    BYTE *render_ring;
    UINT32 render_ring_read_frame;
    UINT32 render_ring_write_frame;
    UINT32 render_ring_frames;
    BYTE *render_conversion_buffer;
    UINT32 render_conversion_buffer_alloc_frames;
    DWORD render_error;
    struct reactos_render_packet render_packets[REACTOS_RENDER_PACKET_COUNT];
    BYTE *buffer;
    BYTE *device_buffer;
    UINT32 buffer_alloc_frames;
    UINT32 device_buffer_alloc_frames;
    BOOL capture_conversion;
    BOOL render_conversion;
    BOOL client_float;
    BOOL engine_float;
    BOOL capture_locked;
    BOOL render_locked;
    UINT32 render_locked_frames;
    float *channel_volumes;
    double *render_history;
    BOOL render_history_valid;
    BOOL volume_passthrough;
    struct reactos_endpoint_volume_state endpoint_volume;
    LONG endpoint_volume_generation;
    float endpoint_gains[REACTOS_SOFTWARE_VOLUME_MAX_CHANNELS];
    BOOL rt_enabled;
    BOOL rt_packet_mode;
    BOOL started;
    BOOL event_callback;
    REFERENCE_TIME latency;
    UINT64 position_floor;
    UINT32 engine_capacity_frames;
    BYTE *overflow;
    UINT32 overflow_capacity_frames;
    UINT32 overflow_read_frame;
    UINT32 overflow_frames;
    struct reactos_shared_render_client *shared_render;
};

static DWORD WINAPI reactos_timer_thread(void *param);

static const GUID rt_audio_property_set = {STATIC_KSPROPSETID_RtAudio};
static const GUID audio_property_set = {STATIC_KSPROPSETID_Audio};
static const GUID topology_property_set = {STATIC_KSPROPSETID_Topology};
static const GUID volume_node_type = {STATIC_KSNODETYPE_VOLUME};
static const GUID mute_node_type = {STATIC_KSNODETYPE_MUTE};

static HRESULT last_error_hresult(void)
{
    DWORD error = GetLastError();

    return HRESULT_FROM_WIN32(error ? error : ERROR_GEN_FAILURE);
}

static HRESULT wave_connector(EDataFlow flow, DWORD index, WCHAR **path, ULONG *pin)
{
    assert(path && pin);
    *pin = ~0u;
    *path = ks_connector_filter(flow, index, pin);
    return *path ? S_OK : AUDCLNT_E_DEVICE_INVALIDATED;
}

static BOOL topology_property(HANDLE filter, void *request, ULONG request_size, void *data, ULONG data_size,
                              ULONG *returned);

static BOOL topology_property(HANDLE filter, void *request, ULONG request_size, void *data, ULONG data_size,
                              ULONG *returned)
{
    DWORD bytes = 0;
    BOOL ret;

    ret = DeviceIoControl(filter, IOCTL_KS_PROPERTY, request, request_size, data, data_size, &bytes, NULL);
    if (returned)
        *returned = bytes;
    return ret;
}

static KSMULTIPLE_ITEM *topology_list(HANDLE filter, ULONG id, ULONG item_size)
{
    KSMULTIPLE_ITEM *items;
    KSPROPERTY request;
    ULONG size = 0;

    request.Set = topology_property_set;
    request.Id = id;
    request.Flags = KSPROPERTY_TYPE_GET;
    if (!topology_property(filter, &request, sizeof(request), NULL, 0, &size) && GetLastError() != ERROR_MORE_DATA)
        size = 0;
    if (size < sizeof(KSMULTIPLE_ITEM))
        size = sizeof(KSMULTIPLE_ITEM) + 256 * item_size;
    if (!(items = malloc(size)))
        return NULL;
    if (!topology_property(filter, &request, sizeof(request), items, size, &size) || size < sizeof(*items) ||
        items->Size > size || items->Count > (items->Size - sizeof(*items)) / item_size)
    {
        free(items);
        return NULL;
    }
    return items;
}

/* Follows the data path from the endpoint's jack pin: upstream for render, downstream for capture */
static void find_path_nodes(const KSMULTIPLE_ITEM *nodes, const KSMULTIPLE_ITEM *connections, EDataFlow flow,
                            ULONG pin, ULONG *volume, ULONG *mute)
{
    const KSTOPOLOGY_CONNECTION *conn = (const KSTOPOLOGY_CONNECTION *)(connections + 1);
    const GUID *types = (const GUID *)(nodes + 1);
    ULONG node = KSFILTER_NODE, node_pin = pin, steps, i;

    *volume = *mute = ~0u;
    for (steps = 0; steps <= nodes->Count; ++steps)
    {
        for (i = 0; i < connections->Count; ++i)
        {
            if (flow == eCapture && conn[i].FromNode == node && (node != KSFILTER_NODE || conn[i].FromNodePin == node_pin))
                break;
            if (flow == eRender && conn[i].ToNode == node && (node != KSFILTER_NODE || conn[i].ToNodePin == node_pin))
                break;
        }
        if (i == connections->Count)
            return;
        node = flow == eCapture ? conn[i].ToNode : conn[i].FromNode;
        if (node == KSFILTER_NODE || node >= nodes->Count)
            return;
        if (*volume == ~0u && IsEqualGUID(&types[node], &volume_node_type))
            *volume = node;
        if (*mute == ~0u && IsEqualGUID(&types[node], &mute_node_type))
            *mute = node;
    }
}

static HANDLE open_volume_filter(const struct reactos_endpoint_volume_state *state)
{
    assert(state->path);
    /* The sandboxed process of a browser may only read the device; its properties need no more */
    return CreateFileW(state->path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
}

static BOOL node_property(HANDLE filter, ULONG node, ULONG id, ULONG flags, LONG channel, void *data, ULONG size,
                          ULONG *returned)
{
    KSNODEPROPERTY_AUDIO_CHANNEL request;

    ZeroMemory(&request, sizeof(request));
    request.NodeProperty.Property.Set = audio_property_set;
    request.NodeProperty.Property.Id = id;
    request.NodeProperty.Property.Flags = flags | KSPROPERTY_TYPE_TOPOLOGY;
    request.NodeProperty.NodeId = node;
    request.Channel = channel;
    return topology_property(filter, &request, sizeof(request), data, size, returned);
}

static void fill_mix_format(EDataFlow flow, DWORD index, WAVEFORMATEXTENSIBLE *fmt);

/* A driver that does not tell the number of channels is asked for one channel after the other until it refuses */
static UINT count_volume_channels(HANDLE filter, ULONG node)
{
    UINT channel;
    LONG level;

    for (channel = 1; channel < 8 * sizeof(DWORD); ++channel)
    {
        if (!node_property(filter, node, KSPROPERTY_AUDIO_VOLUMELEVEL, KSPROPERTY_TYPE_GET, channel, &level, sizeof(level), NULL))
            break;
    }
    return channel;
}

static HRESULT query_volume_range(HANDLE filter, struct reactos_endpoint_volume_state *state)
{
    BYTE buffer[sizeof(KSPROPERTY_DESCRIPTION) + sizeof(KSPROPERTY_MEMBERSHEADER) + 8 * sizeof(KSPROPERTY_STEPPING_LONG)];
    KSPROPERTY_DESCRIPTION *desc = (KSPROPERTY_DESCRIPTION *)buffer;
    KSPROPERTY_MEMBERSHEADER *members = (KSPROPERTY_MEMBERSHEADER *)(desc + 1);
    KSPROPERTY_STEPPING_LONG *range = (KSPROPERTY_STEPPING_LONG *)(members + 1);
    ULONG returned = 0;

    if (!node_property(filter, state->volume_node, KSPROPERTY_AUDIO_VOLUMELEVEL, KSPROPERTY_TYPE_BASICSUPPORT, 0,
                       buffer, sizeof(buffer), &returned))
        return last_error_hresult();
    if (returned < sizeof(*desc) + sizeof(*members) + sizeof(*range) || !desc->MembersListCount ||
        members->MembersSize != sizeof(*range) || !members->MembersCount ||
        !(members->MembersFlags & KSPROPERTY_MEMBER_STEPPEDRANGES) ||
        range->Bounds.SignedMinimum >= range->Bounds.SignedMaximum || range->SteppingDelta <= 0)
        return E_UNEXPECTED;

    state->channel_count = (members->Flags & KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL) ? members->MembersCount :
                           count_volume_channels(filter, state->volume_node);
    state->min_db = range->Bounds.SignedMinimum / 65536.0f;
    state->max_db = range->Bounds.SignedMaximum / 65536.0f;
    state->increment_db = range->SteppingDelta / 65536.0f;
    return S_OK;
}

/* A driver with one mute for all channels knows only channel -1 */
static BOOL read_mute(HANDLE filter, ULONG node, BOOL *mute)
{
    return node_property(filter, node, KSPROPERTY_AUDIO_MUTE, KSPROPERTY_TYPE_GET, 0, mute, sizeof(*mute), NULL) ||
           node_property(filter, node, KSPROPERTY_AUDIO_MUTE, KSPROPERTY_TYPE_GET, -1, mute, sizeof(*mute), NULL);
}

HRESULT reactos_endpoint_volume_initialize(
    const GUID *guid, struct reactos_endpoint_volume_state *state)
{
    KSMULTIPLE_ITEM *nodes = NULL, *connections = NULL;
    WAVEFORMATEXTENSIBLE mix;
    EDataFlow flow;
    HANDLE filter;
    DWORD index;
    ULONG pin;
    BOOL mute;
    HRESULT hr;

    if (!guid || !state)
        return E_POINTER;

    ZeroMemory(state, sizeof(*state));
    if (!endpoint_find_device(guid, &flow, &index))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    fill_mix_format(flow, index, &mix);
    if (FAILED(hr = wave_connector(flow, index, &state->path, &pin)))
        return hr;
    if (state->path[0] == '\\' && state->path[1] == '?' && state->path[2] == '?' && state->path[3] == '\\')
        state->path[1] = '\\';
    /* No handle stays open on the filter: one would keep its device from being removed */
    filter = open_volume_filter(state);
    if (filter == INVALID_HANDLE_VALUE)
    {
        hr = last_error_hresult();
        reactos_endpoint_volume_release(state);
        return hr;
    }

    nodes = topology_list(filter, KSPROPERTY_TOPOLOGY_NODES, sizeof(GUID));
    connections = topology_list(filter, KSPROPERTY_TOPOLOGY_CONNECTIONS, sizeof(KSTOPOLOGY_CONNECTION));
    if (nodes && connections)
        find_path_nodes(nodes, connections, flow, pin, &state->volume_node, &state->mute_node);
    free(nodes);
    free(connections);
    if (!nodes || !connections)
    {
        CloseHandle(filter);
        reactos_endpoint_volume_release(state);
        return E_UNEXPECTED;
    }
    state->volume_supported = state->volume_node != ~0u && SUCCEEDED(query_volume_range(filter, state));
    state->mute_supported = state->mute_node != ~0u &&
                            read_mute(filter, state->mute_node, &mute);
    CloseHandle(filter);
    if (!state->volume_supported)
    {
        state->channel_count = min(mix.Format.nChannels, REACTOS_SOFTWARE_VOLUME_MAX_CHANNELS);
        state->min_db = REACTOS_SOFTWARE_VOLUME_MIN_DB;
        state->max_db = REACTOS_SOFTWARE_VOLUME_MAX_DB;
        state->increment_db = REACTOS_SOFTWARE_VOLUME_STEP_DB;
    }
    if ((!state->volume_supported || !state->mute_supported) &&
        FAILED(hr = reactos_software_volume_open(guid, &state->software)))
    {
        reactos_endpoint_volume_release(state);
        return hr;
    }
    if (!(state->levels = calloc(state->channel_count, sizeof(*state->levels))))
    {
        reactos_endpoint_volume_release(state);
        return E_OUTOFMEMORY;
    }
    assert(state->channel_count && state->min_db < state->max_db && state->increment_db > 0.0f);
    return S_OK;
}

void reactos_endpoint_volume_release(struct reactos_endpoint_volume_state *state)
{
    free(state->path);
    state->path = NULL;
    free(state->levels);
    state->levels = NULL;
    reactos_software_volume_close(state->software);
    state->software = NULL;
}

HRESULT reactos_endpoint_volume_get(
    const struct reactos_endpoint_volume_state *state, float *levels,
    UINT count)
{
    HRESULT hr = S_OK;
    HANDLE filter;
    LONG level;
    UINT i;

    if (!state || !levels)
        return E_POINTER;
    if (count != state->channel_count)
        return E_INVALIDARG;
    if (!state->volume_supported)
        return reactos_software_volume_get(state->software, levels, count, NULL);

    if ((filter = open_volume_filter(state)) == INVALID_HANDLE_VALUE)
        return last_error_hresult();
    for (i = 0; i < count; ++i)
    {
        if (!node_property(filter, state->volume_node, KSPROPERTY_AUDIO_VOLUMELEVEL, KSPROPERTY_TYPE_GET, i,
                           &level, sizeof(level), NULL))
        {
            hr = last_error_hresult();
            break;
        }
        /* the node holds 16.16 dB: keep the caller's own float while the node still has it */
        levels[i] = level == (LONG)(state->levels[i] * 65536.0f) ? state->levels[i] : level / 65536.0f;
    }
    CloseHandle(filter);
    return hr;
}

HRESULT reactos_endpoint_volume_set(
    struct reactos_endpoint_volume_state *state, const float *levels,
    UINT count)
{
    HRESULT hr = S_OK;
    HANDLE filter;
    LONG level;
    UINT i;

    if (!state || !levels)
        return E_POINTER;
    if (count != state->channel_count)
        return E_INVALIDARG;

    for (i = 0; i < count; ++i)
    {
        if (levels[i] < state->min_db || levels[i] > state->max_db)
            return E_INVALIDARG;
    }
    if (!state->volume_supported)
        return reactos_software_volume_set(state->software, levels, count, NULL);
    if ((filter = open_volume_filter(state)) == INVALID_HANDLE_VALUE)
        return last_error_hresult();
    for (i = 0; i < count; ++i)
    {
        level = (LONG)(levels[i] * 65536.0f);
        if (!node_property(filter, state->volume_node, KSPROPERTY_AUDIO_VOLUMELEVEL, KSPROPERTY_TYPE_SET, i,
                           &level, sizeof(level), NULL))
        {
            hr = last_error_hresult();
            break;
        }
        state->levels[i] = levels[i];
    }
    CloseHandle(filter);
    return hr;
}

HRESULT reactos_endpoint_mute_get(
    const struct reactos_endpoint_volume_state *state, BOOL *mute)
{
    BOOL value = FALSE;
    HRESULT hr = S_OK;
    HANDLE filter;

    if (!state || !mute)
        return E_POINTER;
    if (!state->mute_supported)
        return reactos_software_volume_get(state->software, NULL, 0, mute);
    if ((filter = open_volume_filter(state)) == INVALID_HANDLE_VALUE)
        return last_error_hresult();
    if (read_mute(filter, state->mute_node, &value))
        *mute = value ? TRUE : FALSE;
    else
        hr = last_error_hresult();
    CloseHandle(filter);
    return hr;
}

HRESULT reactos_endpoint_mute_set(
    const struct reactos_endpoint_volume_state *state, BOOL mute)
{
    BOOL value = mute ? TRUE : FALSE;
    HRESULT hr = S_OK;
    HANDLE filter;
    LONG channel;

    if (!state)
        return E_POINTER;
    if (!state->mute_supported)
        return reactos_software_volume_set(state->software, NULL, 0, &value);
    if ((filter = open_volume_filter(state)) == INVALID_HANDLE_VALUE)
        return last_error_hresult();
    /* Every channel has a mute of its own; only a driver without that takes them all at once */
    for (channel = 0; channel < 8 * sizeof(DWORD); ++channel)
    {
        if (!node_property(filter, state->mute_node, KSPROPERTY_AUDIO_MUTE, KSPROPERTY_TYPE_SET, channel,
                           &value, sizeof(value), NULL))
            break;
    }
    if (!channel && !node_property(filter, state->mute_node, KSPROPERTY_AUDIO_MUTE, KSPROPERTY_TYPE_SET, -1,
                                   &value, sizeof(value), NULL))
        hr = last_error_hresult();
    CloseHandle(filter);
    return hr;
}

static DWORD channel_mask_from_count(WORD channels)
{
    switch (channels)
    {
        case 1:
            return KSAUDIO_SPEAKER_MONO;
        case 2:
            return KSAUDIO_SPEAKER_STEREO;
        case 4:
            return KSAUDIO_SPEAKER_QUAD;
        case 6:
            return KSAUDIO_SPEAKER_5POINT1;
        case 8:
            return KSAUDIO_SPEAKER_7POINT1;
        default:
            return KSAUDIO_SPEAKER_DIRECTOUT;
    }
}

static void copy_wave_format(WAVEFORMATEXTENSIBLE *dst, const WAVEFORMATEX *src);
static HRESULT validate_pcm_format(const WAVEFORMATEX *fmt);

static BOOL get_connector_category(const WCHAR *path, ULONG pin, GUID *category)
{
    static const GUID pin_property_set = {STATIC_KSPROPSETID_Pin};
    KSP_PIN request;
    HANDLE filter;
    ULONG returned = 0;
    BOOL ret;

    filter = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (filter == INVALID_HANDLE_VALUE)
        return FALSE;
    ZeroMemory(&request, sizeof(request));
    request.Property.Set = pin_property_set;
    request.Property.Id = KSPROPERTY_PIN_CATEGORY;
    request.Property.Flags = KSPROPERTY_TYPE_GET;
    request.PinId = pin;
    ret = topology_property(filter, &request, sizeof(request), category, sizeof(*category), &returned) &&
          returned == sizeof(*category);
    CloseHandle(filter);
    return ret;
}

/* The INF keeps its endpoint defaults in EP\\<n> of the interface that has the connector; each of them
 * is for the connectors of one category, or for all with KSNODETYPE_ANY */
static BOOL query_oem_format(EDataFlow flow, DWORD index, WAVEFORMATEXTENSIBLE *format)
{
    SP_DEVICE_INTERFACE_DATA iface;
    WAVEFORMATEXTENSIBLE oem;
    GUID association, category;
    HKEY parameters = INVALID_HANDLE_VALUE, endpoints = NULL;
    BOOL found = FALSE, have_category = FALSE;
    WCHAR *path, name[16], text[64];
    BYTE data[256];
    HDEVINFO set;
    DWORD i, size;
    ULONG pin;

    if (FAILED(wave_connector(flow, index, &path, &pin)))
        return FALSE;
    set = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (set != INVALID_HANDLE_VALUE)
    {
        iface.cbSize = sizeof(iface);
        if (SetupDiOpenDeviceInterfaceW(set, path, 0, &iface))
            parameters = SetupDiOpenDeviceInterfaceRegKey(set, &iface, 0, KEY_READ);
        SetupDiDestroyDeviceInfoList(set);
    }
    if (parameters != INVALID_HANDLE_VALUE && RegOpenKeyExW(parameters, L"EP", 0, KEY_READ, &endpoints))
        endpoints = NULL;

    for (i = 0; endpoints && !found; ++i)
    {
        size = ARRAYSIZE(name);
        if (RegEnumKeyExW(endpoints, i, name, &size, NULL, NULL, NULL, NULL))
            break;
        size = sizeof(data);
        if (RegGetValueW(endpoints, name, L"{E4870E26-3CC5-4CD2-BA46-CA0A9A70ED04},3", RRF_RT_REG_BINARY, NULL, data, &size) ||
            !reactos_parse_oem_format(data, size, &oem))
            continue;
        size = sizeof(text);
        if (RegGetValueW(endpoints, name, L"{1DA5D803-D492-4EDD-8C23-E0C0FFEE7F0E},2", RRF_RT_REG_SZ, NULL, text, &size) ||
            FAILED(CLSIDFromString(text, &association)))
            continue;
        if (!IsEqualGUID(&association, &GUID_NULL))
        {
            if (!have_category && !(have_category = get_connector_category(path, pin, &category)))
                continue;
            if (!IsEqualGUID(&association, &category))
                continue;
        }
        found = SUCCEEDED(validate_pcm_format(&oem.Format)) && ks_supports_format(flow, index, &oem.Format);
        if (!found)
            WARN("The device does not take the driver's default of %lu Hz, %u bits.\n", oem.Format.nSamplesPerSec, oem.Format.wBitsPerSample);
    }
    if (endpoints)
        RegCloseKey(endpoints);
    if (parameters != INVALID_HANDLE_VALUE)
        RegCloseKey(parameters);
    free(path);
    if (found)
        copy_wave_format(format, &oem.Format);
    return found;
}

static void fill_driver_format(EDataFlow flow, DWORD index, WAVEFORMATEXTENSIBLE *fmt)
{
    if (query_oem_format(flow, index, fmt) || ks_default_format(flow, index, fmt))
        return;

    ZeroMemory(fmt, sizeof(*fmt));
    fmt->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    fmt->Format.nChannels = 2;
    fmt->Format.nSamplesPerSec = 48000;
    fmt->Format.wBitsPerSample = 16;
    fmt->Format.nBlockAlign = 4;
    fmt->Format.nAvgBytesPerSec = 192000;
    fmt->Format.cbSize = sizeof(*fmt) - sizeof(fmt->Format);
    fmt->Samples.wValidBitsPerSample = fmt->Format.wBitsPerSample;
    fmt->dwChannelMask = KSAUDIO_SPEAKER_STEREO;
    fmt->SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
}

/* The format that the user chose, or the default of the driver */
static void fill_mix_format(EDataFlow flow, DWORD index, WAVEFORMATEXTENSIBLE *fmt)
{
    struct endpoint endpoint = { { 0 }, flow };
    WCHAR id[ENDPOINT_ID_LENGTH];
    WAVEFORMATEXTENSIBLE user;

    if (endpoint_device_guid(flow, index, &endpoint.guid))
    {
        endpoint_format_id(&endpoint, id);
        if (MMDevGetDeviceFormat(id, &user) == ERROR_SUCCESS && user.Format.cbSize <= sizeof(user) - sizeof(user.Format) &&
            SUCCEEDED(validate_pcm_format(&user.Format)) && ks_supports_format(flow, index, &user.Format))
        {
            copy_wave_format(fmt, &user.Format);
            return;
        }
    }
    fill_driver_format(flow, index, fmt);
}

/* FIXME: a new format waits until the running engine of the endpoint ends, instead of invalidating its streams */
static void fill_shared_mix_format(EDataFlow flow, DWORD index, WAVEFORMATEXTENSIBLE *fmt)
{
    WAVEFORMATEXTENSIBLE live = { { 0 } };
    HRESULT hr;

    if (flow == eRender)
        hr = reactos_shared_render_live_format(index, &live);
    else
        hr = reactos_shared_capture_live_format(index, &live);
    if (hr == S_OK && SUCCEEDED(validate_pcm_format(&live.Format)))
        *fmt = live;
    else
        fill_mix_format(flow, index, fmt);
}

static BOOL query_packet_constraints(EDataFlow flow, DWORD index, KSAUDIO_PACKETSIZE_CONSTRAINTS *constraints)
{
    SP_DEVICE_INTERFACE_DATA iface;
    DEVPROPTYPE type = 0;
    DWORD size = 0;
    BYTE *data = NULL;
    HDEVINFO set;
    WCHAR *path;
    BOOL ret = FALSE;
    ULONG pin;

    assert(constraints);
    if (!(path = ks_wave_filter(flow, index, &pin)))
        return FALSE;
    set = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (set == INVALID_HANDLE_VALUE)
    {
        free(path);
        return FALSE;
    }
    iface.cbSize = sizeof(iface);
    if (SetupDiOpenDeviceInterfaceW(set, path, 0, &iface) &&
        !SetupDiGetDeviceInterfacePropertyW(set, &iface, &DEVPKEY_KsAudio_PacketSize_Constraints, &type,
                                            NULL, 0, &size, 0) &&
        GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
        size >= FIELD_OFFSET(KSAUDIO_PACKETSIZE_CONSTRAINTS, ProcessingModeConstraints) &&
        (data = malloc(size)) &&
        SetupDiGetDeviceInterfacePropertyW(set, &iface, &DEVPKEY_KsAudio_PacketSize_Constraints, &type,
                                           data, size, &size, 0) &&
        type == DEVPROP_TYPE_BINARY &&
        size >= FIELD_OFFSET(KSAUDIO_PACKETSIZE_CONSTRAINTS, ProcessingModeConstraints))
    {
        ZeroMemory(constraints, sizeof(*constraints));
        memcpy(constraints, data, FIELD_OFFSET(KSAUDIO_PACKETSIZE_CONSTRAINTS, ProcessingModeConstraints));
        ret = constraints->MinPacketPeriodInHns &&
              constraints->PacketSizeFileAlignment <= REACTOS_MAX_PACKET_ALIGNMENT &&
              !(constraints->PacketSizeFileAlignment & (constraints->PacketSizeFileAlignment + 1));
    }
    if (!ret)
        TRACE("No packet size constraints on %s, error %lu\n", debugstr_w(path), GetLastError());
    free(data);
    SetupDiDestroyDeviceInfoList(set);
    free(path);
    return ret;
}

static UINT32 align_packet_frames(UINT64 frames, ULONG alignment, UINT32 block_align)
{
    UINT64 bytes = (frames * block_align + alignment) & ~(UINT64)alignment;

    return (UINT32)min((bytes + block_align - 1) / block_align, (UINT64)MAXDWORD);
}

static REFERENCE_TIME packet_frames_to_hns(UINT32 frames, UINT32 rate)
{
    return ((REFERENCE_TIME)frames * 10000000 + rate / 2) / rate;
}

static void get_packet_periods(EDataFlow flow, DWORD index, const WAVEFORMATEX *device_format,
                               REFERENCE_TIME *def_period, REFERENCE_TIME *min_period)
{
    KSAUDIO_PACKETSIZE_CONSTRAINTS constraints;
    UINT32 rate = device_format->nSamplesPerSec;
    UINT32 block_align = device_format->nBlockAlign;
    UINT64 min_frames;

    assert(def_period && min_period);
    *def_period = REACTOS_DEFAULT_PERIOD;
    *min_period = REACTOS_MIN_PERIOD;
    if (!rate || !block_align || !query_packet_constraints(flow, index, &constraints))
        return;

    min_frames = ((UINT64)constraints.MinPacketPeriodInHns * rate + 10000000 - 1) / 10000000;
    *def_period = packet_frames_to_hns(
        align_packet_frames((UINT64)rate * REACTOS_DEFAULT_PERIOD / 10000000, constraints.PacketSizeFileAlignment,
                            block_align),
        rate);
    *min_period = packet_frames_to_hns(align_packet_frames(min_frames, constraints.PacketSizeFileAlignment, block_align),
                                       rate);
    *min_period = min(*min_period, *def_period);
    assert(*min_period > 0 && *min_period <= *def_period);
}

static REFERENCE_TIME get_default_packet_period(EDataFlow flow, DWORD index, const WAVEFORMATEX *device_format)
{
    REFERENCE_TIME def_period, min_period;

    get_packet_periods(flow, index, device_format, &def_period, &min_period);
    return def_period;
}

static UINT32 period_hns_to_frames(REFERENCE_TIME period, UINT32 rate)
{
    UINT32 frames = (UINT32)(((UINT64)period * rate + 5000000) / 10000000);

    return frames ? frames : 1;
}

static WORD valid_bits_from_format(const WAVEFORMATEX *fmt)
{
    const WAVEFORMATEXTENSIBLE *ext;

    if (fmt->wFormatTag != WAVE_FORMAT_EXTENSIBLE)
        return fmt->wBitsPerSample;

    ext = (const WAVEFORMATEXTENSIBLE *)fmt;
    return ext->Samples.wValidBitsPerSample;
}

static BOOL format_fields_match(const WAVEFORMATEX *left, const WAVEFORMATEX *right)
{
    return left->nChannels == right->nChannels &&
           left->nSamplesPerSec == right->nSamplesPerSec &&
           left->wBitsPerSample == right->wBitsPerSample &&
           left->nBlockAlign == right->nBlockAlign &&
           left->nAvgBytesPerSec == right->nAvgBytesPerSec &&
           valid_bits_from_format(left) == valid_bits_from_format(right);
}

static BOOL is_pcm_format(const WAVEFORMATEX *fmt)
{
    const WAVEFORMATEXTENSIBLE *ext;

    if (!fmt)
        return FALSE;

    if (fmt->wFormatTag == WAVE_FORMAT_PCM)
        return TRUE;

    if (fmt->wFormatTag != WAVE_FORMAT_EXTENSIBLE ||
        fmt->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
        return FALSE;

    ext = (const WAVEFORMATEXTENSIBLE *)fmt;
    return IsEqualGUID(&ext->SubFormat, &KSDATAFORMAT_SUBTYPE_PCM);
}

static BOOL is_float_format(const WAVEFORMATEX *fmt)
{
    const WAVEFORMATEXTENSIBLE *ext;

    if (!fmt)
        return FALSE;

    if (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
        return TRUE;

    if (fmt->wFormatTag != WAVE_FORMAT_EXTENSIBLE ||
        fmt->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
        return FALSE;

    ext = (const WAVEFORMATEXTENSIBLE *)fmt;
    return IsEqualGUID(&ext->SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
}

BOOL reactos_is_passthrough_format(const WAVEFORMATEX *fmt, GUID *subtype)
{
    const WAVEFORMATEXTENSIBLE *ext = (const WAVEFORMATEXTENSIBLE *)fmt;
    GUID base = KSDATAFORMAT_SUBTYPE_PCM, format;

    assert(fmt);
    if (fmt->wFormatTag == WAVE_FORMAT_DOLBY_AC3_SPDIF || fmt->wFormatTag == WAVE_FORMAT_WMASPDIF)
    {
        format = base;
        format.Data1 = fmt->wFormatTag;
    }
    else if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= sizeof(*ext) - sizeof(ext->Format))
    {
        format = ext->SubFormat;
    }
    else
    {
        return FALSE;
    }

    /* IEC 61937 subtypes are wave tags or the 0cea family of ksmedia.h */
    if (format.Data2 != 0x0cea &&
        (format.Data2 || (format.Data1 != WAVE_FORMAT_DOLBY_AC3_SPDIF && format.Data1 != WAVE_FORMAT_WMASPDIF &&
                          format.Data1 != WAVE_FORMAT_DTS)))
        return FALSE;
    base.Data1 = format.Data1;
    base.Data2 = format.Data2;
    if (!IsEqualGUID(&base, &format) || fmt->wBitsPerSample != 16 || (fmt->nChannels != 2 && fmt->nChannels != 8) ||
        !fmt->nSamplesPerSec || fmt->nSamplesPerSec > 192000 || fmt->nBlockAlign != fmt->nChannels * 2 ||
        fmt->nAvgBytesPerSec != fmt->nSamplesPerSec * fmt->nBlockAlign)
        return FALSE;
    if (subtype)
        *subtype = format;
    return TRUE;
}

static HRESULT validate_pcm_format(const WAVEFORMATEX *fmt)
{
    WORD valid_bits;
    UINT block_align;

    if (!is_pcm_format(fmt))
        return AUDCLNT_E_UNSUPPORTED_FORMAT;

    valid_bits = valid_bits_from_format(fmt);
    if (!fmt->nChannels || !fmt->nSamplesPerSec ||
        fmt->nSamplesPerSec > 192000 || !valid_bits ||
        valid_bits > fmt->wBitsPerSample ||
        (fmt->wBitsPerSample != 8 && fmt->wBitsPerSample != 16 &&
         fmt->wBitsPerSample != 24 && fmt->wBitsPerSample != 32))
        return AUDCLNT_E_UNSUPPORTED_FORMAT;

    block_align = (fmt->nChannels * fmt->wBitsPerSample) / 8;
    if (!block_align || fmt->nBlockAlign != block_align ||
        fmt->nAvgBytesPerSec !=
            (UINT64)fmt->nSamplesPerSec * fmt->nBlockAlign)
        return AUDCLNT_E_UNSUPPORTED_FORMAT;

    return S_OK;
}

static HRESULT validate_render_client_format(const WAVEFORMATEX *fmt)
{
    UINT block_align;

    if (is_pcm_format(fmt))
        return validate_pcm_format(fmt);

    if (!is_float_format(fmt) || fmt->wBitsPerSample != 32 ||
        valid_bits_from_format(fmt) != 32 || !fmt->nChannels ||
        !fmt->nSamplesPerSec || fmt->nSamplesPerSec > 192000)
    {
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }

    block_align = fmt->nChannels * sizeof(float);
    if (!block_align || fmt->nBlockAlign != block_align ||
        fmt->nAvgBytesPerSec !=
            (UINT64)fmt->nSamplesPerSec * fmt->nBlockAlign)
    {
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }

    return S_OK;
}

static BOOL shared_render_conversion_supported(const WAVEFORMATEX *client,
                                               const WAVEFORMATEX *device,
                                               BOOL convert_channels)
{
    return SUCCEEDED(validate_render_client_format(client)) &&
           SUCCEEDED(validate_pcm_format(device)) &&
           (client->nChannels == device->nChannels || convert_channels);
}

static HRESULT shared_render_client_padding(struct audio_stream *stream, UINT32 *padding)
{
    HRESULT hr;

    EnterCriticalSection(&stream->lock);
    hr = reactos_shared_render_get_padding(stream->shared_render, padding);
    if (SUCCEEDED(hr))
        *padding += stream->overflow_frames;
    LeaveCriticalSection(&stream->lock);
    if (SUCCEEDED(hr))
    {
        *padding = ((UINT64)*padding * stream->format.Format.nSamplesPerSec + stream->device_format.Format.nSamplesPerSec - 1) / stream->device_format.Format.nSamplesPerSec;
        *padding = min(*padding, stream->buffer_frames);
    }
    return hr;
}

static HRESULT validate_format(EDataFlow flow, DWORD index, const WAVEFORMATEX *fmt)
{
    HRESULT hr;

    if (!reactos_is_passthrough_format(fmt, NULL) && FAILED(hr = validate_pcm_format(fmt)))
        return hr;
    if (ks_endpoint_state(flow, index) == DEVICE_STATE_NOTPRESENT)
        return AUDCLNT_E_DEVICE_INVALIDATED;
    return ks_supports_format(flow, index, fmt) ? S_OK : AUDCLNT_E_UNSUPPORTED_FORMAT;
}

static void copy_wave_format(WAVEFORMATEXTENSIBLE *dst,
                               const WAVEFORMATEX *src)
{
    ZeroMemory(dst, sizeof(*dst));
    dst->Format = *src;
    dst->Samples.wValidBitsPerSample = src->wBitsPerSample;
    dst->dwChannelMask = channel_mask_from_count(src->nChannels);
    if (src->wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
        dst->SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    else
        dst->SubFormat = KSDATAFORMAT_SUBTYPE_PCM;

    if (src->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
        src->cbSize >= sizeof(*dst) - sizeof(dst->Format))
    {
        const WAVEFORMATEXTENSIBLE *src_ext =
            (const WAVEFORMATEXTENSIBLE *)src;

        dst->Samples = src_ext->Samples;
        dst->dwChannelMask = src_ext->dwChannelMask;
        dst->SubFormat = src_ext->SubFormat;
        dst->Format.cbSize = sizeof(*dst) - sizeof(dst->Format);
    }
    else if (reactos_is_passthrough_format(src, &dst->SubFormat))
    {
        dst->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        dst->Format.cbSize = sizeof(*dst) - sizeof(dst->Format);
    }
}

static void close_stream_pin(struct audio_stream *stream);

/* The driver signals the client itself, and the calls of the client ask the device for its position */
static BOOL is_client_driven(const struct audio_stream *stream)
{
    return stream->rt_client_writes || stream->rt_client_reads;
}

static void fill_rt_silence(const struct audio_stream *stream, BYTE *data, UINT32 frames)
{
    FillMemory(data, (SIZE_T)frames * stream->device_frame_size,
               is_pcm_format(&stream->device_format.Format) &&
                   stream->device_format.Format.wBitsPerSample == 8 ? 0x80 : 0);
}

static BOOL set_notification_event(struct audio_stream *stream, HANDLE event, ULONG id)
{
    KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY property;
    DWORD returned;

    ZeroMemory(&property, sizeof(property));
    property.Property.Set = rt_audio_property_set;
    property.Property.Id = id;
    property.Property.Flags = KSPROPERTY_TYPE_GET;
    property.NotificationEvent = event;
    return ks_ioctl(stream->pin, IOCTL_KS_PROPERTY, &property, sizeof(property), NULL, 0, &returned);
}

static BOOL initialize_wavert(struct audio_stream *stream)
{
    KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION property;
    KSPROPERTY packet_property;
    KSRTAUDIO_BUFFER buffer;
    UINT64 requested_size;
    DWORD returned, error;
    ULONG packet_count;

    requested_size = (UINT64)stream->device_period_frames *
                     stream->device_frame_size *
                     REACTOS_RT_NOTIFICATION_COUNT;
    if (!requested_size || requested_size > MAXDWORD)
    {
        SetLastError(ERROR_ARITHMETIC_OVERFLOW);
        return FALSE;
    }

    ZeroMemory(&property, sizeof(property));
    property.Property.Set = rt_audio_property_set;
    property.Property.Id = KSPROPERTY_RTAUDIO_BUFFER_WITH_NOTIFICATION;
    property.Property.Flags = KSPROPERTY_TYPE_GET;
    property.RequestedBufferSize = (ULONG)requested_size;
    property.NotificationCount = REACTOS_RT_NOTIFICATION_COUNT;
    ZeroMemory(&buffer, sizeof(buffer));

    if (!ks_ioctl(stream->pin, IOCTL_KS_PROPERTY,
                   &property, sizeof(property), &buffer, sizeof(buffer), &returned))
        return FALSE;
    if (returned < sizeof(buffer) || !buffer.BufferAddress ||
        !buffer.ActualBufferSize ||
        buffer.ActualBufferSize %
            (stream->device_frame_size * REACTOS_RT_NOTIFICATION_COUNT))
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    stream->rt_buffer = buffer.BufferAddress;
    stream->rt_buffer_frames = buffer.ActualBufferSize / stream->device_frame_size;
    stream->rt_period_frames = stream->rt_buffer_frames / REACTOS_RT_NOTIFICATION_COUNT;
    ZeroMemory(stream->rt_period_queued_frames, sizeof(stream->rt_period_queued_frames));
    fill_rt_silence(stream, stream->rt_buffer, stream->rt_buffer_frames);
    MemoryBarrier();

    /* Some drivers take only one event, and stream_set_event gives them the client's */
    if (!is_client_driven(stream))
    {
        stream->rt_event = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (!stream->rt_event ||
            !set_notification_event(stream, stream->rt_event, KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT))
            return FALSE;
    }

    stream->rt_enabled = TRUE;

    /* Notification-capable WaveRT miniports need not implement the newer
     * IMiniportWaveRTOutputStream packet protocol. Their cyclic DMA buffer
     * runs directly when the pin enters KSSTATE_RUN. */
    ZeroMemory(&packet_property, sizeof(packet_property));
    packet_property.Set = rt_audio_property_set;
    packet_property.Id = KSPROPERTY_RTAUDIO_PACKETCOUNT;
    packet_property.Flags = KSPROPERTY_TYPE_GET;
    if (ks_ioctl(stream->pin, IOCTL_KS_PROPERTY, &packet_property, sizeof(packet_property), &packet_count, sizeof(packet_count), &returned))
    {
        if (returned < sizeof(packet_count))
        {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        stream->rt_packet_mode = TRUE;
    }
    else
    {
        error = GetLastError();
        if (error != ERROR_NOT_FOUND && error != ERROR_NOT_SUPPORTED && error != ERROR_INVALID_FUNCTION && error != ERROR_CALL_NOT_IMPLEMENTED)
            return FALSE;
    }
    return TRUE;
}

static void cleanup_wavert(struct audio_stream *stream)
{
    if (stream->rt_enabled && stream->pin)
    {
        if (is_client_driven(stream) && stream->event)
            set_notification_event(stream, stream->event, KSPROPERTY_RTAUDIO_UNREGISTER_NOTIFICATION_EVENT);
        if (stream->rt_event)
            set_notification_event(stream, stream->rt_event, KSPROPERTY_RTAUDIO_UNREGISTER_NOTIFICATION_EVENT);
    }

    stream->rt_enabled = FALSE;
    stream->rt_packet_mode = FALSE;
    stream->rt_buffer = NULL;
    stream->rt_buffer_frames = 0;
    stream->rt_period_frames = 0;
    stream->rt_period_index = 0;
    ZeroMemory(&stream->rt_signals, sizeof(stream->rt_signals));
    stream->rt_refill_ready = FALSE;
    stream->rt_client_writes = FALSE;
    stream->rt_client_reads = FALSE;
    stream->rt_next_packet_number = 0;
    ZeroMemory(stream->rt_period_queued_frames, sizeof(stream->rt_period_queued_frames));
    if (stream->rt_event)
    {
        CloseHandle(stream->rt_event);
        stream->rt_event = NULL;
    }
}

static HRESULT open_stream_pin(struct audio_stream *stream)
{
    HRESULT hr = ks_open_pin(stream->flow, stream->index, &stream->device_format, &stream->pin);

    if (FAILED(hr) || initialize_wavert(stream))
        return hr;
    if (!stream->rt_buffer)
        return S_OK;
    WARN("Failed to initialize WaveRT stream for flow %u index %lu, error %lu.\n", stream->flow, stream->index, GetLastError());
    close_stream_pin(stream);
    return AUDCLNT_E_ENDPOINT_CREATE_FAILED;
}

static void close_stream_pin(struct audio_stream *stream)
{
    cleanup_wavert(stream);
    if (stream->pin)
        CloseHandle(stream->pin);
    stream->pin = NULL;
}

static HRESULT set_stream_state(struct audio_stream *stream, KSSTATE state)
{
    if (!stream->pin || ks_set_pin_state(stream->pin, state))
        return S_OK;
    WARN("State %u failed for flow %u index %lu, error %lu.\n", state, stream->flow, stream->index, GetLastError());
    return AUDCLNT_E_DEVICE_INVALIDATED;
}

static void reset_stream_pin(struct audio_stream *stream)
{
    KSRESET reset = KSRESET_BEGIN;

    if (!stream->pin)
        return;
    ks_ioctl(stream->pin, IOCTL_KS_RESET_STATE, &reset, sizeof(reset), NULL, 0, NULL);
    reset = KSRESET_END;
    ks_ioctl(stream->pin, IOCTL_KS_RESET_STATE, &reset, sizeof(reset), NULL, 0, NULL);
}

/* The pin counts bytes; IAudioClock counts frames here, because GetFrequency returns the sample rate of these streams */
static UINT64 query_stream_position(struct audio_stream *stream)
{
    KSAUDIO_POSITION position;

    if (stream->rt_enabled || stream->capture_conversion || stream->render_conversion || !stream->pin ||
        !stream->device_frame_size || !ks_pin_position(stream->pin, &position))
        return stream->position;
    return position.PlayOffset / stream->device_frame_size;
}

static UINT64 query_performance_time_100ns(void)
{
    LARGE_INTEGER counter;
    LARGE_INTEGER frequency;
    ULONGLONG quotient;
    ULONGLONG remainder;

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    quotient = (ULONGLONG)counter.QuadPart / (ULONGLONG)frequency.QuadPart;
    remainder = (ULONGLONG)counter.QuadPart % (ULONGLONG)frequency.QuadPart;
    return quotient * 10000000ULL +
           remainder * 10000000ULL / (ULONGLONG)frequency.QuadPart;
}

static BOOL stream_io_wait(struct audio_stream *stream, BOOL read, BYTE *buffer, UINT32 bytes, UINT32 *used)
{
    KSSTREAM_HEADER header;
    OVERLAPPED overlapped;
    HANDLE wait_handles[2];
    DWORD transferred;
    DWORD wait;
    BOOL ret;

    if (used)
        *used = 0;

    ZeroMemory(&header, sizeof(header));
    header.Size = sizeof(header);
    header.FrameExtent = bytes;
    header.Data = buffer;
    header.PresentationTime.Numerator = 1;
    header.PresentationTime.Denominator = 1;
    if (!read)
        header.DataUsed = bytes;

    ZeroMemory(&overlapped, sizeof(overlapped));
    overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!overlapped.hEvent)
        return FALSE;

    ret = DeviceIoControl(stream->pin, read ? IOCTL_KS_READ_STREAM : IOCTL_KS_WRITE_STREAM, NULL, 0, &header, sizeof(header),
                          &transferred, &overlapped);

    if (!ret && GetLastError() == ERROR_IO_PENDING)
    {
        wait_handles[0] = overlapped.hEvent;
        wait_handles[1] = stream->stop_event;
        wait = WaitForMultipleObjects(stream->stop_event ? 2 : 1, wait_handles, FALSE, INFINITE);
        if (wait == WAIT_OBJECT_0 + 1)
        {
            CancelIoEx(stream->pin, &overlapped);
            GetOverlappedResult(stream->pin, &overlapped, &transferred, TRUE);
            CloseHandle(overlapped.hEvent);
            SetLastError(ERROR_OPERATION_ABORTED);
            return FALSE;
        }

        ret = GetOverlappedResult(stream->pin, &overlapped, &transferred, FALSE);
    }

    if (used)
        *used = header.DataUsed;

    CloseHandle(overlapped.hEvent);
    return ret;
}

static void cancel_render_packets(struct audio_stream *stream)
{
    UINT i;

    if (!stream->pin)
        return;

    CancelIoEx(stream->pin, NULL);
    for (i = 0; i < REACTOS_RENDER_PACKET_COUNT; ++i)
    {
        struct reactos_render_packet *packet = &stream->render_packets[i];
        DWORD transferred;

        if (!packet->pending)
            continue;

        GetOverlappedResult(stream->pin, &packet->overlapped,
                            &transferred, TRUE);
        packet->pending = FALSE;
        packet->client_frames = 0;
        packet->device_frames = 0;
        ResetEvent(packet->overlapped.hEvent);
    }
}

static void cleanup_render_queue(struct audio_stream *stream)
{
    UINT i;

    cancel_render_packets(stream);
    for (i = 0; i < REACTOS_RENDER_PACKET_COUNT; ++i)
    {
        struct reactos_render_packet *packet = &stream->render_packets[i];

        free(packet->data);
        packet->data = NULL;
        packet->capacity_frames = 0;
        if (packet->overlapped.hEvent)
        {
            CloseHandle(packet->overlapped.hEvent);
            packet->overlapped.hEvent = NULL;
        }
    }

    free(stream->render_ring);
    stream->render_ring = NULL;
    free(stream->render_conversion_buffer);
    stream->render_conversion_buffer = NULL;
    stream->render_conversion_buffer_alloc_frames = 0;
    if (stream->render_wake_event)
    {
        CloseHandle(stream->render_wake_event);
        stream->render_wake_event = NULL;
    }
}

static BOOL initialize_render_queue(struct audio_stream *stream)
{
    SIZE_T ring_bytes;
    UINT i;

    if (!stream->frame_size ||
        (SIZE_T)stream->buffer_frames > ~(SIZE_T)0 / stream->frame_size)
    {
        SetLastError(ERROR_ARITHMETIC_OVERFLOW);
        return FALSE;
    }

    ring_bytes = (SIZE_T)stream->buffer_frames * stream->frame_size;
    stream->render_ring = malloc(ring_bytes);
    if (!stream->render_ring)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    stream->render_wake_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!stream->render_wake_event)
        goto failed;

    if (stream->rt_enabled)
        return TRUE;

    for (i = 0; i < REACTOS_RENDER_PACKET_COUNT; ++i)
    {
        stream->render_packets[i].overlapped.hEvent =
            CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!stream->render_packets[i].overlapped.hEvent)
            goto failed;
    }

    return TRUE;

failed:
    cleanup_render_queue(stream);
    return FALSE;
}

static INT32 read_pcm_sample(const BYTE *data, WORD bits, WORD valid_bits);
static void write_pcm_sample(BYTE *data, WORD bits, WORD valid_bits,
                             INT32 value);

/* Grows one of the stream's frame buffers in place. Shared by every buffer the
   stream owns so the overflow guard and growth policy exist in one place. */
static BOOL ensure_frame_buffer(BYTE **buffer, UINT32 *alloc_frames, UINT32 frames, UINT stride)
{
    BYTE *grown;

    if (*alloc_frames >= frames)
        return TRUE;

    if (!stride || (SIZE_T)frames > ~(SIZE_T)0 / stride)
        return FALSE;

    grown = realloc(*buffer, (SIZE_T)frames * stride);
    if (!grown)
        return FALSE;

    *buffer = grown;
    *alloc_frames = frames;
    return TRUE;
}

static BOOL ensure_render_conversion_buffer(struct audio_stream *stream, UINT32 frames)
{
    return ensure_frame_buffer(&stream->render_conversion_buffer, &stream->render_conversion_buffer_alloc_frames, frames, stream->frame_size);
}

static double read_render_sample(const struct audio_stream *stream,
                                 const BYTE *data)
{
    float sample;

    if (!stream->client_float)
        return read_pcm_sample(data, stream->format.Format.wBitsPerSample,
                               stream->format.Samples.wValidBitsPerSample) / 2147483648.0;

    memcpy(&sample, data, sizeof(sample));
    return sample == sample ? sample : 0.0;
}

static void write_stream_sample(const WAVEFORMATEXTENSIBLE *format, BOOL is_float, BYTE *data, double value)
{
    float sample = (float)value;

    if (is_float)
    {
        memcpy(data, &sample, sizeof(sample));
        return;
    }
    value *= 2147483648.0;
    write_pcm_sample(data, format->Format.wBitsPerSample, format->Samples.wValidBitsPerSample,
                     value >= 2147483647.0 ? 0x7fffffff :
                     value <= -2147483648.0 ? -2147483647 - 1 : (INT32)value);
}

static UINT render_output_sample_size(const struct audio_stream *stream)
{
    return stream->engine_float ? sizeof(float) : stream->device_format.Format.wBitsPerSample / 8;
}

static void apply_render_volume(struct audio_stream *stream, BYTE *data,
                                UINT32 frames)
{
    UINT sample_size = stream->format.Format.wBitsPerSample / 8;
    UINT32 frame;
    WORD channel;

    if (stream->volume_passthrough)
        return;

    for (frame = 0; frame < frames; ++frame)
    {
        BYTE *frame_data = data + (SIZE_T)frame * stream->frame_size;

        for (channel = 0; channel < stream->format.Format.nChannels; ++channel)
        {
            BYTE *sample_data = frame_data + channel * sample_size;
            float gain = stream->channel_volumes[channel];

            if (stream->client_float)
            {
                float sample;

                memcpy(&sample, sample_data, sizeof(sample));
                sample *= gain;
                memcpy(sample_data, &sample, sizeof(sample));
            }
            else
            {
                INT32 sample = read_pcm_sample(sample_data,
                                               stream->format.Format.wBitsPerSample,
                                               stream->format.Samples.wValidBitsPerSample);

                sample = (INT32)((double)sample * gain);
                write_pcm_sample(sample_data,
                                 stream->format.Format.wBitsPerSample,
                                 stream->format.Samples.wValidBitsPerSample,
                                 sample);
            }
        }
    }
}

static UINT render_channel_sources(const struct audio_stream *stream,
                                   WORD device_channel, WORD *first,
                                   WORD *second)
{
    WORD source_channels = stream->format.Format.nChannels;
    WORD device_channels = stream->device_format.Format.nChannels;

    if (device_channels == 1 && source_channels >= 2)
    {
        *first = 0;
        *second = 1;
        return 2;
    }
    if (source_channels == 1 && device_channel < 2)
    {
        *first = 0;
        return 1;
    }
    if (device_channel < source_channels)
    {
        *first = device_channel;
        return 1;
    }
    return 0;
}

static void convert_render_frames(const struct audio_stream *stream,
                                  const BYTE *source, UINT32 frames,
                                  BYTE *destination)
{
    UINT source_sample_size = stream->format.Format.wBitsPerSample / 8;
    UINT destination_sample_size = render_output_sample_size(stream);
    UINT32 frame;
    WORD channel;

    for (frame = 0; frame < frames; ++frame)
    {
        const BYTE *source_frame =
            source + (SIZE_T)frame * stream->frame_size;
        BYTE *destination_frame =
            destination + (SIZE_T)frame * stream->device_frame_size;

        for (channel = 0;
             channel < stream->device_format.Format.nChannels;
             ++channel)
        {
            WORD first = 0, second = 0;
            UINT count = render_channel_sources(stream, channel, &first, &second);
            double sample = 0;

            if (count == 1)
                sample = read_render_sample(stream, source_frame + first * source_sample_size);
            else if (count == 2)
                sample = (read_render_sample(stream, source_frame + first * source_sample_size) +
                          read_render_sample(stream, source_frame + second * source_sample_size)) / 2;

            write_stream_sample(&stream->device_format, stream->engine_float,
                                destination_frame + channel * destination_sample_size, sample);
        }
    }
}

/* Linear interpolation with a rational phase accumulator. Retaining the last
 * frame and phase across ReleaseBuffer calls avoids discontinuities and rate
 * drift when clients submit small or unevenly sized buffers. */
static UINT32 resample_render_frames(struct audio_stream *stream, const BYTE *source, UINT32 frames, BYTE *destination)
{
    UINT32 source_rate = stream->format.Format.nSamplesPerSec;
    UINT32 destination_rate = stream->device_format.Format.nSamplesPerSec;
    UINT source_sample_size = stream->format.Format.wBitsPerSample / 8;
    UINT destination_sample_size = render_output_sample_size(stream);
    UINT32 frame, output = 0;
    WORD channel;
    UINT64 phase = stream->resample_offset;

    for (frame = 0; frame < frames; ++frame)
    {
        const BYTE *input = source + (SIZE_T)frame * stream->frame_size;

        if (!stream->render_history_valid)
        {
            for (channel = 0; channel < stream->format.Format.nChannels; ++channel)
                stream->render_history[channel] = read_render_sample(stream, input + channel * source_sample_size);
            stream->render_history_valid = TRUE;
        }
        phase += destination_rate;
        while (phase >= source_rate)
        {
            BYTE *output_frame = destination + (SIZE_T)output++ * stream->device_frame_size;

            phase -= source_rate;
            for (channel = 0; channel < stream->device_format.Format.nChannels; ++channel)
            {
                WORD sources[2] = {0, 0};
                UINT count = render_channel_sources(stream, channel, &sources[0], &sources[1]);
                double sum = 0;
                UINT index;

                for (index = 0; index < count; ++index)
                {
                    double current = read_render_sample(stream, input + sources[index] * source_sample_size);
                    double previous = stream->render_history[sources[index]];

                    sum += previous + (current - previous) * (double)(destination_rate - phase) / destination_rate;
                }

                write_stream_sample(&stream->device_format, stream->engine_float, output_frame + channel * destination_sample_size,
                                    count ? sum / count : 0);
            }
        }
        for (channel = 0; channel < stream->format.Format.nChannels; ++channel)
            stream->render_history[channel] = read_render_sample(stream, input + channel * source_sample_size);
    }
    stream->resample_offset = phase;
    return output;
}

static BOOL fill_wavert_period_at(struct audio_stream *stream, UINT32 period, UINT32 offset)
{
    BYTE *destination;
    BYTE *source;
    UINT32 first_frames;
    UINT32 frames;

    if (!stream->rt_buffer || !stream->render_ring ||
        period >= REACTOS_RT_NOTIFICATION_COUNT || offset > stream->rt_period_frames)
    {
        return FALSE;
    }

    frames = min(stream->rt_period_frames - offset, stream->render_ring_frames);
    destination = stream->rt_buffer +
                  ((SIZE_T)period * stream->rt_period_frames + offset) *
                      stream->device_frame_size;
    source = destination;

    if (frames && stream->render_conversion)
    {
        if (!ensure_render_conversion_buffer(stream, frames))
            return FALSE;
        source = stream->render_conversion_buffer;
    }

    first_frames = min(frames,
                       stream->buffer_frames -
                           stream->render_ring_read_frame);
    if (first_frames)
    {
        CopyMemory(source,
                   stream->render_ring +
                       (SIZE_T)stream->render_ring_read_frame *
                           stream->frame_size,
                   (SIZE_T)first_frames * stream->frame_size);
    }
    if (frames > first_frames)
    {
        CopyMemory(source + (SIZE_T)first_frames * stream->frame_size,
                   stream->render_ring,
                   (SIZE_T)(frames - first_frames) * stream->frame_size);
    }

    if (frames)
        apply_render_volume(stream, source, frames);

    if (frames && stream->render_conversion)
        convert_render_frames(stream, source, frames, destination);
    if (frames < stream->rt_period_frames - offset)
    {
        ZeroMemory(destination +
                       (SIZE_T)frames * stream->device_frame_size,
                   (SIZE_T)(stream->rt_period_frames - offset - frames) *
                       stream->device_frame_size);
    }

    stream->render_ring_read_frame =
        (stream->render_ring_read_frame + frames) % stream->buffer_frames;
    stream->render_ring_frames -= frames;
    stream->rt_period_queued_frames[period] = offset + frames;
    MemoryBarrier();
    return TRUE;
}

static BOOL fill_wavert_period(struct audio_stream *stream, UINT32 period)
{
    return fill_wavert_period_at(stream, period, 0);
}

static BOOL query_wavert_position(struct audio_stream *stream, KSAUDIO_POSITION *position)
{
    KSPROPERTY property;
    DWORD returned;

    ZeroMemory(&property, sizeof(property));
    property.Set = audio_property_set;
    property.Id = KSPROPERTY_AUDIO_POSITION;
    property.Flags = KSPROPERTY_TYPE_GET;
    return ks_ioctl(stream->pin, IOCTL_KS_PROPERTY, &property, sizeof(property),
                     position, sizeof(*position), &returned) && returned >= sizeof(*position);
}

static BYTE *rt_period_data(const struct audio_stream *stream, UINT32 period)
{
    return stream->rt_buffer + (SIZE_T)period * stream->rt_period_frames * stream->device_frame_size;
}

/* Finds what the device has played or recorded since the last call, and the half that is free for the client */
static void update_client_position(struct audio_stream *stream)
{
    UINT32 period_bytes = stream->rt_period_frames * stream->device_frame_size;
    UINT32 buffer_bytes = period_bytes * REACTOS_RT_NOTIFICATION_COUNT;
    UINT32 rate = stream->device_format.Format.nSamplesPerSec;
    UINT64 buffer_time = (UINT64)stream->rt_buffer_frames * 10000000 / rate;
    UINT64 slack = buffer_time / 2;
    KSAUDIO_POSITION position;
    UINT64 now, elapsed, played;
    UINT32 cursor, moved, crossings;
    BOOL early;

    if (!stream->started || !query_wavert_position(stream, &position))
        return;
    now = query_performance_time_100ns();
    if (position.PlayOffset >= buffer_bytes || position.WriteOffset >= buffer_bytes)
        return;

    cursor = (UINT32)position.PlayOffset;
    if (stream->rt_client_reads)
        stream->rt_fifo_bytes = min((UINT32)((position.PlayOffset + buffer_bytes - position.WriteOffset) % buffer_bytes), period_bytes / 2);
    else
        stream->rt_fifo_bytes = (UINT32)((position.WriteOffset + buffer_bytes - position.PlayOffset) % buffer_bytes);
    if (!stream->rt_dma_qpc_100ns)
    {
        crossings = cursor / period_bytes != stream->rt_period_index;
    }
    else
    {
        elapsed = now - stream->rt_dma_qpc_100ns;
        moved = (cursor + buffer_bytes - stream->rt_dma_offset) % buffer_bytes;
        played = (UINT64)(moved / stream->device_frame_size) * 10000000 / rate;
        /* So far in so little time: the cursor went a little back */
        if (played > elapsed + buffer_time / 2)
        {
            moved = 0;
            played = 0;
            cursor = stream->rt_dma_offset;
        }
        crossings = (stream->rt_dma_offset % period_bytes + moved) / period_bytes;
        /* A device can need some time until it moves at all */
        if (!stream->rt_dma_moving)
            slack = max(slack, REACTOS_RT_START_TIME);
        if (elapsed > played + slack)
            crossings += REACTOS_RT_NOTIFICATION_COUNT * (UINT32)((elapsed - played - slack + buffer_time - 1) / buffer_time);
        if (moved)
            stream->rt_dma_moving = TRUE;
    }
    stream->rt_dma_offset = cursor;
    stream->rt_dma_qpc_100ns = now;
    stream->rt_period_index = cursor / period_bytes;
    stream->position += (UINT64)crossings * stream->rt_period_frames;
    /* Each end of a half has one signal, so this tells which half a signal is for */
    stream->rt_unanswered_ends += crossings;
    stream->position_floor = max(stream->position_floor,
                                 stream->position + cursor % period_bytes / stream->device_frame_size);
    stream->position_qpc_100ns = now;
    assert(stream->rt_period_index < REACTOS_RT_NOTIFICATION_COUNT);
    if (!crossings)
        return;
    stream->rt_end_signalled = FALSE;

    /* The client already has the half that a signal finished before the cursor left it */
    early = stream->rt_early_period;
    stream->rt_early_period = FALSE;
    if (early && crossings == 1)
        return;
    /* What a late client did not write is heard again, as on Windows 11 */
    stream->rt_write_period = (stream->rt_period_index + 1) % REACTOS_RT_NOTIFICATION_COUNT;
    stream->rt_refill_ready = TRUE;
    stream->padding = 0;
}

/* A driver can signal a finished half while its cursors are still shortly before the end */
static BOOL client_period_ends(const struct audio_stream *stream)
{
    UINT32 period_bytes = stream->rt_period_frames * stream->device_frame_size;

    return stream->started && !stream->rt_early_period &&
           period_bytes - stream->rt_dma_offset % period_bytes <= max(stream->rt_fifo_bytes, period_bytes / 2 - 1);
}

/* HD Audio controllers can signal some frames before the end */
static BOOL capture_period_ends(const struct audio_stream *stream)
{
    UINT32 left = stream->rt_period_frames - stream->rt_dma_offset / stream->device_frame_size % stream->rt_period_frames;

    return stream->started && left < stream->rt_period_frames / 2 &&
           (UINT64)left * 10000000 <= (UINT64)REACTOS_RT_EARLY_SIGNAL_TIME * stream->device_format.Format.nSamplesPerSec;
}

/* Matches the signals of the driver with the ends that the cursor has passed */
static void update_client_capture(struct audio_stream *stream)
{
    UINT32 period_bytes = stream->rt_period_frames * stream->device_frame_size;
    BOOL signalled;

    assert(stream->rt_client_reads);
    signalled = stream->rt_event && WaitForSingleObject(stream->rt_event, 0) == WAIT_OBJECT_0;
    update_client_position(stream);
    if (signalled && capture_period_ends(stream) && (stream->rt_unanswered_ends <= 0 || stream->rt_early_signal))
    {
        stream->rt_early_signal = TRUE;
        stream->rt_unanswered_ends = -1;
    }
    else if (signalled && stream->rt_unanswered_ends > 0)
    {
        --stream->rt_unanswered_ends;
        stream->rt_end_signalled = TRUE;
    }
    /* One signal can stand for several ends, unless the last one is still on its way */
    if (stream->rt_end_signalled && stream->rt_unanswered_ends > 0 &&
        stream->rt_dma_offset % period_bytes >= max(stream->rt_fifo_bytes, period_bytes / 4))
        stream->rt_unanswered_ends = 0;

    assert(stream->position % stream->rt_period_frames == 0);
    assert(stream->rt_client_read_position <= stream->position);
}

/* The signal can come before the cursor is at the end, and the cursor can be past it while the device still holds the last frames */
static BOOL find_client_packet(struct audio_stream *stream, BOOL wait)
{
    UINT32 period_bytes = stream->rt_period_frames * stream->device_frame_size;
    UINT32 rate = stream->device_format.Format.nSamplesPerSec;
    UINT64 started = 0, waited;
    BOOL unread, complete;

    for (;;)
    {
        update_client_capture(stream);
        unread = stream->rt_client_read_position < stream->position;
        if (!stream->started)
            return unread;

        waited = started ? query_performance_time_100ns() - started : 0;
        complete = stream->rt_dma_offset % period_bytes >= stream->rt_fifo_bytes || !stream->rt_unanswered_ends ||
                   waited * rate >= (UINT64)(stream->rt_fifo_bytes / stream->device_frame_size) * 10000000;
        if (unread && stream->rt_unanswered_ends >= 0 && complete)
            return TRUE;
        if (!unread && stream->rt_unanswered_ends >= 0 && (stream->rt_event || !capture_period_ends(stream)))
            return FALSE;
        if (!wait || waited * rate >= (UINT64)stream->rt_period_frames * 10000000)
            return FALSE;
        if (!started)
            started = query_performance_time_100ns();
        YieldProcessor();
    }
}

static BOOL read_client_packet(struct audio_stream *stream)
{
    UINT32 packet = stream->rt_period_frames;
    UINT32 rate = stream->device_format.Format.nSamplesPerSec;
    UINT64 end;

    assert(!stream->capture_frames);
    while (find_client_packet(stream, TRUE))
    {
        end = stream->position;
        assert(end >= packet);
        MemoryBarrier();
        memcpy(stream->buffer, rt_period_data(stream, (stream->rt_period_index + 1) % REACTOS_RT_NOTIFICATION_COUNT),
               (SIZE_T)packet * stream->frame_size);
        MemoryBarrier();
        update_client_capture(stream);
        /* The device has begun to overwrite the half that was copied */
        if (stream->position != end || stream->rt_unanswered_ends < 0)
            continue;

        if (stream->rt_client_read_position != end - packet)
            stream->capture_discontinuity = TRUE;
        stream->capture_packet_position = end - packet;
        stream->capture_packet_qpc_100ns = stream->position_qpc_100ns -
            (packet + (UINT64)(stream->rt_dma_offset / stream->device_frame_size % packet)) * 10000000 / rate;
        stream->capture_packet_flags = stream->capture_discontinuity ? AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY : 0;
        stream->capture_discontinuity = FALSE;
        stream->rt_client_read_position = end;
        stream->capture_frames = packet;
        return TRUE;
    }
    return FALSE;
}

/* Returns TRUE if the driver had signalled the client since the client last waited */
static BOOL take_client_signal(struct audio_stream *stream)
{
    return stream->event && WaitForSingleObject(stream->event, 0) == WAIT_OBJECT_0;
}

static BOOL refill_cyclic_period(struct audio_stream *stream, enum reactos_wavert_wake wake)
{
    KSAUDIO_POSITION position;
    struct reactos_wavert_position progress;
    UINT32 completed_frames, offset;
    BOOL event_set;

    stream->rt_next_writable = FALSE;
    if (!stream->rt_enabled || stream->rt_packet_mode || !stream->started ||
        !query_wavert_position(stream, &position))
        return FALSE;

    /* A signal that came since the wait returned */
    event_set = wake != REACTOS_WAVERT_WAKE_PRODUCER && WaitForSingleObject(stream->rt_event, 0) == WAIT_OBJECT_0;
    if (!reactos_wavert_cyclic_position(stream->rt_period_frames, stream->device_frame_size,
                                        stream->rt_period_index, wake, event_set, position.PlayOffset,
                                        position.WriteOffset, &stream->rt_signals, &progress))
        return FALSE;
    stream->rt_next_writable = progress.writable;
    stream->rt_wait_ms = reactos_wavert_boundary_ms(stream->rt_period_frames, stream->device_frame_size,
                                                    stream->device_format.Format.nSamplesPerSec, progress.playing,
                                                    position.PlayOffset);

    if (progress.advanced)
    {
        completed_frames = stream->rt_period_queued_frames[progress.released];
        stream->rt_period_queued_frames[progress.released] = 0;
        stream->position += stream->rt_period_frames;
        stream->completed_render_frames += completed_frames;
        stream->position_qpc_100ns = query_performance_time_100ns();
        stream->padding -= min(stream->padding, completed_frames);
        stream->rt_period_index = progress.playing;
        stream->rt_refill_ready = TRUE;
    }

    /* A completion can precede the producer's next packet. Fill the remaining
     * space when that packet arrives, but never overwrite the live DMA half
     * merely because an event arrived late. Whole missed rotations replay old
     * samples; they do not complete additional queued data. */
    offset = stream->rt_period_queued_frames[progress.released];
    if (stream->rt_refill_ready && progress.writable &&
        (progress.advanced || (offset < stream->rt_period_frames && stream->render_ring_frames)) &&
        !fill_wavert_period_at(stream, progress.released, offset))
        stream->render_error = ERROR_NOT_ENOUGH_MEMORY;

    return progress.advanced;
}

static BOOL prime_wavert_buffer(struct audio_stream *stream)
{
    UINT32 period;

    if (!stream->rt_enabled)
        return FALSE;

    for (period = 0; period < REACTOS_RT_NOTIFICATION_COUNT; ++period)
    {
        if (!fill_wavert_period(stream, period))
            return FALSE;
    }

    stream->rt_period_index = 0;
    ZeroMemory(&stream->rt_signals, sizeof(stream->rt_signals));
    stream->rt_refill_ready = FALSE;
    stream->rt_next_packet_number = 0;
    return TRUE;
}

static void prime_client_wavert_buffer(struct audio_stream *stream)
{
    UINT32 next = (stream->rt_period_index + 1) % REACTOS_RT_NOTIFICATION_COUNT;

    if (stream->rt_write_period == stream->rt_period_index && !stream->rt_early_period)
    {
        fill_rt_silence(stream, rt_period_data(stream, next), stream->rt_period_frames);
        MemoryBarrier();
        stream->rt_write_period = next;
        stream->rt_refill_ready = TRUE;
        stream->padding = 0;
    }
    stream->rt_dma_qpc_100ns = 0;
    stream->rt_dma_moving = FALSE;
    ResetEvent(stream->event);
    if (stream->rt_refill_ready)
    {
        stream->rt_unanswered_ends = stream->rt_early_period ? -1 : 1;
        SetEvent(stream->event);
    }
}

static BOOL set_wavert_write_packet(struct audio_stream *stream,
                                    ULONG packet_number)
{
    KSPROPERTY property;
    KSRTAUDIO_SETWRITEPACKET_INFO packet;
    DWORD returned;

    ZeroMemory(&property, sizeof(property));
    property.Set = rt_audio_property_set;
    property.Id = KSPROPERTY_RTAUDIO_SETWRITEPACKET;
    property.Flags = KSPROPERTY_TYPE_SET;

    ZeroMemory(&packet, sizeof(packet));
    packet.PacketNumber = packet_number;

    return ks_ioctl(stream->pin, IOCTL_KS_PROPERTY,
                     &property, sizeof(property),
                     &packet, sizeof(packet), &returned);
}

static BOOL submit_primed_wavert_buffer(struct audio_stream *stream)
{
    /*
     * WaveRT output miniports receive packet 1 first.  The miniport queues
     * silence for packet 0 and packet 1's valid data before starting DMA,
     * leaving period 0 as the first period returned by the notification
     * event.
     */
    stream->rt_next_packet_number = 1;
    if (!set_wavert_write_packet(stream, stream->rt_next_packet_number))
        return FALSE;

    ++stream->rt_next_packet_number;

    return TRUE;
}

static void complete_render_packet(struct audio_stream *stream,
                                   struct reactos_render_packet *packet)
{
    DWORD error = ERROR_SUCCESS;
    DWORD transferred;
    UINT32 completed_client_frames = 0;
    BOOL ret;

    ret = GetOverlappedResult(stream->pin, &packet->overlapped,
                              &transferred, FALSE);
    if (!ret)
        error = GetLastError();
    else if (packet->device_frames)
    {
        UINT32 completed_device_frames =
            min(packet->device_frames,
                packet->header.DataUsed / stream->device_frame_size);

        completed_client_frames = (UINT32)(
            (UINT64)completed_device_frames * packet->client_frames /
            packet->device_frames);
    }

    EnterCriticalSection(&stream->lock);
    if (ret)
    {
        stream->position += completed_client_frames;
        stream->completed_render_frames += completed_client_frames;
        stream->position_qpc_100ns = query_performance_time_100ns();
    }
    else if (error != ERROR_OPERATION_ABORTED)
    {
        ERR("Render completion failed, stream %p, packet %p, event %p, error %lu, transferred %lu, data used %lu, client frames %u, device frames %u.\n",
            stream, packet, packet->overlapped.hEvent, error, transferred,
            packet->header.DataUsed,
            packet->client_frames, packet->device_frames);
        stream->render_error = error;
    }

    if (stream->padding > packet->client_frames)
        stream->padding -= packet->client_frames;
    else
        stream->padding = 0;
    LeaveCriticalSection(&stream->lock);

    packet->pending = FALSE;
    packet->client_frames = 0;
    packet->device_frames = 0;
    ResetEvent(packet->overlapped.hEvent);
    if (stream->event)
        SetEvent(stream->event);
}

static BOOL submit_render_packet(struct audio_stream *stream,
                                 struct reactos_render_packet *packet)
{
    HANDLE completion_event = packet->overlapped.hEvent;
    BYTE *staging;
    UINT32 first_frames;
    UINT32 client_frames;
    UINT32 device_frames;
    UINT32 bytes;
    DWORD transferred;
    DWORD error;
    BOOL ret;

    EnterCriticalSection(&stream->lock);
    if (!stream->started || stream->render_error || !stream->render_ring_frames)
    {
        LeaveCriticalSection(&stream->lock);
        return FALSE;
    }

    client_frames = min(stream->period_frames, stream->render_ring_frames);
    device_frames = client_frames;
    if (packet->capacity_frames < device_frames)
    {
        BYTE *data = realloc(packet->data,
                             (SIZE_T)device_frames *
                                 stream->device_frame_size);

        if (!data)
        {
            stream->render_error = ERROR_NOT_ENOUGH_MEMORY;
            LeaveCriticalSection(&stream->lock);
            if (stream->event)
                SetEvent(stream->event);
            return FALSE;
        }
        packet->data = data;
        packet->capacity_frames = device_frames;
    }

    if (stream->render_conversion &&
        !ensure_render_conversion_buffer(stream, client_frames))
    {
        stream->render_error = ERROR_NOT_ENOUGH_MEMORY;
        LeaveCriticalSection(&stream->lock);
        if (stream->event)
            SetEvent(stream->event);
        return FALSE;
    }

    /* Client-rate frames land in the conversion buffer when a rate/format
       conversion follows, otherwise straight into the packet. */
    staging = stream->render_conversion ? stream->render_conversion_buffer : packet->data;

    first_frames = min(client_frames, stream->buffer_frames - stream->render_ring_read_frame);
    CopyMemory(staging,
               stream->render_ring + (SIZE_T)stream->render_ring_read_frame * stream->frame_size,
               (SIZE_T)first_frames * stream->frame_size);
    if (client_frames > first_frames)
    {
        CopyMemory(staging + (SIZE_T)first_frames * stream->frame_size,
                   stream->render_ring,
                   (SIZE_T)(client_frames - first_frames) * stream->frame_size);
    }

    apply_render_volume(stream, staging, client_frames);

    stream->render_ring_read_frame =
        (stream->render_ring_read_frame + client_frames) %
            stream->buffer_frames;
    stream->render_ring_frames -= client_frames;
    LeaveCriticalSection(&stream->lock);

    if (stream->render_conversion)
        convert_render_frames(stream, staging, client_frames, packet->data);

    bytes = device_frames * stream->device_frame_size;
    ZeroMemory(&packet->header, sizeof(packet->header));
    packet->header.Size = sizeof(packet->header);
    packet->header.FrameExtent = bytes;
    packet->header.DataUsed = bytes;
    packet->header.Data = packet->data;
    packet->header.PresentationTime.Numerator = 1;
    packet->header.PresentationTime.Denominator = 1;

    ZeroMemory(&packet->overlapped, sizeof(packet->overlapped));
    packet->overlapped.hEvent = completion_event;
    ResetEvent(completion_event);
    packet->client_frames = client_frames;
    packet->device_frames = device_frames;
    packet->pending = TRUE;

    ret = DeviceIoControl(stream->pin, IOCTL_KS_WRITE_STREAM, NULL, 0, &packet->header, sizeof(packet->header),
                          &transferred, &packet->overlapped);
    error = ret ? ERROR_SUCCESS : GetLastError();
    if (!ret)
    {
        if (error == ERROR_IO_PENDING)
            return TRUE;

        packet->pending = FALSE;
        packet->client_frames = 0;
        packet->device_frames = 0;
        EnterCriticalSection(&stream->lock);
        ERR("The pin refused a packet for render stream, error %lu.\n",
            error);
        stream->render_error = error;
        if (stream->padding > client_frames)
            stream->padding -= client_frames;
        else
            stream->padding = 0;
        LeaveCriticalSection(&stream->lock);
        if (stream->event)
            SetEvent(stream->event);
        return FALSE;
    }

    SetEvent(completion_event);
    return TRUE;
}

static void reactos_render_timer_loop(struct audio_stream *stream)
{
    struct reactos_render_packet *wait_packets[REACTOS_RENDER_PACKET_COUNT];
    HANDLE wait_handles[REACTOS_RENDER_PACKET_COUNT + 2];
    DWORD count, wait;
    UINT i;

    while (!stream->closing)
    {
        for (i = 0; i < REACTOS_RENDER_PACKET_COUNT; ++i)
        {
            if (!stream->render_packets[i].pending)
                submit_render_packet(stream, &stream->render_packets[i]);
        }

        EnterCriticalSection(&stream->lock);
        if (stream->render_error)
        {
            LeaveCriticalSection(&stream->lock);
            break;
        }
        LeaveCriticalSection(&stream->lock);

        count = 0;
        wait_handles[count++] = stream->stop_event;
        wait_handles[count++] = stream->render_wake_event;
        for (i = 0; i < REACTOS_RENDER_PACKET_COUNT; ++i)
        {
            if (!stream->render_packets[i].pending)
                continue;
            wait_handles[count] = stream->render_packets[i].overlapped.hEvent;
            wait_packets[count - 2] = &stream->render_packets[i];
            ++count;
        }

        wait = WaitForMultipleObjects(count, wait_handles, FALSE, INFINITE);
        if (wait == WAIT_OBJECT_0)
        {
            if (stream->closing)
                cancel_render_packets(stream);
            break;
        }
        if (wait == WAIT_OBJECT_0 + 1)
            continue;
        if (wait >= WAIT_OBJECT_0 + 2 && wait < WAIT_OBJECT_0 + count)
        {
            complete_render_packet(stream,
                                   wait_packets[wait - WAIT_OBJECT_0 - 2]);
            continue;
        }

        EnterCriticalSection(&stream->lock);
        ERR("Render wait failed, result %lu, error %lu.\n", wait,
            GetLastError());
        stream->render_error = GetLastError();
        LeaveCriticalSection(&stream->lock);
        break;
    }
}

static BOOL read_wavert_capture_frame(struct audio_stream *stream, UINT32 *frame)
{
    KSPROPERTY property;
    KSAUDIO_POSITION position;
    DWORD returned;

    ZeroMemory(&property, sizeof(property));
    property.Set = audio_property_set;
    property.Id = KSPROPERTY_AUDIO_POSITION;
    property.Flags = KSPROPERTY_TYPE_GET;
    if (!ks_ioctl(stream->pin, IOCTL_KS_PROPERTY, &property, sizeof(property),
                   &position, sizeof(position), &returned) || returned < sizeof(position))
        return FALSE;
    *frame = (UINT32)((position.WriteOffset / stream->device_frame_size) % stream->rt_buffer_frames);
    return TRUE;
}

static HRESULT start_physical_stream(struct audio_stream *stream)
{
    HRESULT hr;

    EnterCriticalSection(&stream->lock);
    if (stream->started)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_NOT_STOPPED;
    }
    stream->started = TRUE;
    if (stream->flow == eCapture && !stream->capture_streamed)
    {
        stream->capture_streamed = TRUE;
        stream->capture_discontinuity = TRUE;
    }
    LeaveCriticalSection(&stream->lock);

    ResetEvent(stream->stop_event);
    if (stream->rt_event)
        ResetEvent(stream->rt_event);

    if (stream->shared_capture)
    {
        hr = reactos_shared_capture_start(stream->shared_capture);
        if (SUCCEEDED(hr))
        {
            stream->timer_thread = CreateThread(NULL, 0, reactos_timer_thread, stream, 0, NULL);
            if (!stream->timer_thread)
            {
                reactos_shared_capture_stop(stream->shared_capture);
                hr = E_FAIL;
            }
        }
        if (FAILED(hr))
        {
            EnterCriticalSection(&stream->lock);
            stream->started = FALSE;
            LeaveCriticalSection(&stream->lock);
            return hr;
        }
        SetThreadPriority(stream->timer_thread, THREAD_PRIORITY_TIME_CRITICAL);
        return S_OK;
    }

    if (stream->rt_enabled)
    {
        EnterCriticalSection(&stream->lock);
        if (stream->rt_client_writes)
        {
            prime_client_wavert_buffer(stream);
        }
        else if (stream->rt_client_reads)
        {
            stream->rt_dma_qpc_100ns = 0;
            stream->rt_dma_moving = FALSE;
            stream->rt_unanswered_ends = 0;
            stream->rt_early_signal = FALSE;
            stream->rt_end_signalled = FALSE;
        }
        else if (stream->flow != eCapture && !prime_wavert_buffer(stream))
        {
            stream->started = FALSE;
            LeaveCriticalSection(&stream->lock);
            return E_OUTOFMEMORY;
        }
        stream->position_qpc_100ns = query_performance_time_100ns();
        LeaveCriticalSection(&stream->lock);

        hr = set_stream_state(stream, KSSTATE_RUN);
        if (FAILED(hr))
        {
            EnterCriticalSection(&stream->lock);
            stream->started = FALSE;
            LeaveCriticalSection(&stream->lock);
            return hr;
        }

        /* A stream that does not run reports position 0, but goes on from where it was paused */
        if (stream->flow == eCapture && !stream->rt_client_reads)
        {
            UINT32 device_frame;

            EnterCriticalSection(&stream->lock);
            stream->rt_capture_frame = read_wavert_capture_frame(stream, &device_frame) ? device_frame : 0;
            LeaveCriticalSection(&stream->lock);
        }

        if (stream->rt_packet_mode && !submit_primed_wavert_buffer(stream))
        {
            hr = last_error_hresult();
            set_stream_state(stream, KSSTATE_PAUSE);
            EnterCriticalSection(&stream->lock);
            stream->started = FALSE;
            LeaveCriticalSection(&stream->lock);
            return hr;
        }

        if (is_client_driven(stream))
        {
            EnterCriticalSection(&stream->lock);
            update_client_position(stream);
            LeaveCriticalSection(&stream->lock);
            return S_OK;
        }

        stream->position_qpc_100ns = query_performance_time_100ns();
        stream->timer_thread = CreateThread(NULL, 0, reactos_timer_thread,
                                            stream, 0, NULL);
        if (!stream->timer_thread)
        {
            set_stream_state(stream, KSSTATE_PAUSE);
            EnterCriticalSection(&stream->lock);
            stream->started = FALSE;
            LeaveCriticalSection(&stream->lock);
            return E_FAIL;
        }
        SetThreadPriority(stream->timer_thread, THREAD_PRIORITY_TIME_CRITICAL);
        if (stream->event && stream->flow != eCapture)
            SetEvent(stream->event);
        return S_OK;
    }

    hr = set_stream_state(stream, KSSTATE_RUN);
    if (SUCCEEDED(hr))
    {
        EnterCriticalSection(&stream->lock);
        stream->resample_offset = 0;
        LeaveCriticalSection(&stream->lock);
        stream->timer_thread = CreateThread(NULL, 0, reactos_timer_thread,
                                            stream, 0, NULL);
        if (!stream->timer_thread)
        {
            EnterCriticalSection(&stream->lock);
            stream->started = FALSE;
            LeaveCriticalSection(&stream->lock);
            set_stream_state(stream, KSSTATE_PAUSE);
            return E_FAIL;
        }
        SetThreadPriority(stream->timer_thread, THREAD_PRIORITY_TIME_CRITICAL);
        if (stream->event && stream->flow != eCapture)
            SetEvent(stream->event);
    }
    else
    {
        EnterCriticalSection(&stream->lock);
        stream->started = FALSE;
        LeaveCriticalSection(&stream->lock);
    }
    return hr;
}

static HRESULT stop_physical_stream(struct audio_stream *stream)
{
    HRESULT hr;

    EnterCriticalSection(&stream->lock);
    if (!stream->started)
    {
        LeaveCriticalSection(&stream->lock);
        return S_FALSE;
    }
    if (is_client_driven(stream))
        update_client_position(stream);
    /* The device can go on for a moment and overwrite this packet */
    if (stream->rt_client_reads && !stream->capture_frames)
        read_client_packet(stream);
    stream->started = FALSE;
    LeaveCriticalSection(&stream->lock);

    SetEvent(stream->stop_event);
    if (stream->timer_thread)
    {
        WaitForSingleObject(stream->timer_thread, INFINITE);
        CloseHandle(stream->timer_thread);
        stream->timer_thread = NULL;
    }
    if (stream->shared_capture)
    {
        hr = reactos_shared_capture_invalidated(stream->shared_capture) ? S_FALSE : S_OK;
        reactos_shared_capture_stop(stream->shared_capture);
    }
    else
    {
        hr = set_stream_state(stream, KSSTATE_PAUSE);
    }
    if (stream->event && !is_client_driven(stream))
        SetEvent(stream->event);
    return hr;
}

static void destroy_shared_capture_transport(void *transport)
{
    struct audio_stream *stream = transport;

    InterlockedExchange(&stream->closing, TRUE);
    stop_physical_stream(stream);
    set_stream_state(stream, KSSTATE_STOP);
    close_stream_pin(stream);
    stream->magic = 0;
    if (stream->stop_event)
        CloseHandle(stream->stop_event);
    reactos_endpoint_volume_release(&stream->endpoint_volume);
    free(stream->capture_conversion_buffer);
    DeleteCriticalSection(&stream->lock);
    free(stream->device_buffer);
    free(stream);
}

static void open_endpoint_gain(struct audio_stream *stream)
{
    GUID guid;
    WORD i;

    for (i = 0; i < ARRAYSIZE(stream->endpoint_gains); ++i)
        stream->endpoint_gains[i] = 1.0f;
    /* TODO: software volume for more than REACTOS_SOFTWARE_VOLUME_MAX_CHANNELS channels */
    if (stream->format.Format.nChannels > ARRAYSIZE(stream->endpoint_gains))
        return;
    if (!endpoint_device_guid(stream->flow, stream->index, &guid) ||
        FAILED(reactos_endpoint_volume_initialize(&guid, &stream->endpoint_volume)))
        return;
    stream->channel_volumes = stream->endpoint_gains;
}

static void update_endpoint_gain(struct audio_stream *stream)
{
    float levels[REACTOS_SOFTWARE_VOLUME_MAX_CHANNELS];
    struct reactos_endpoint_volume_state *state = &stream->endpoint_volume;
    BOOL mute = FALSE;
    LONG generation;
    WORD i;

    if (!state->software)
        return;
    generation = reactos_software_volume_generation(state->software);
    if (generation == stream->endpoint_volume_generation)
        return;
    if (FAILED(reactos_software_volume_get(state->software, levels, ARRAYSIZE(levels), &mute)))
        return;
    stream->endpoint_volume_generation = generation;
    stream->volume_passthrough = TRUE;
    for (i = 0; i < stream->format.Format.nChannels; ++i)
    {
        float gain = state->volume_supported ? 1.0f : (float)pow(10.0, levels[i] / 20.0);

        if (mute && !state->mute_supported)
            gain = 0.0f;
        stream->endpoint_gains[i] = gain;
        if (gain != 1.0f)
            stream->volume_passthrough = FALSE;
    }
}

static HRESULT create_shared_capture_transport(
    DWORD endpoint_index, const WAVEFORMATEXTENSIBLE *format, struct reactos_shared_capture_sink *sink,
    void **transport)
{
    struct audio_stream *stream;
    HRESULT hr;

    stream = calloc(1, sizeof(*stream));
    if (!stream)
        return E_OUTOFMEMORY;

    stream->magic = REACTOS_MMDEV_MAGIC;
    stream->flow = eCapture;
    stream->index = endpoint_index;
    stream->format = *format;
    stream->device_format = *format;
    stream->frame_size = format->Format.nBlockAlign;
    stream->device_frame_size = format->Format.nBlockAlign;
    stream->buffer_frames = REACTOS_DEFAULT_BUFFER_FRAMES;
    stream->period_frames = period_hns_to_frames(get_default_packet_period(eCapture, endpoint_index, &format->Format),
                                                 format->Format.nSamplesPerSec);
    stream->device_period_frames = stream->period_frames;
    stream->volume_passthrough = TRUE;
    stream->capture_sink = sink;
    InitializeCriticalSection(&stream->lock);
    open_endpoint_gain(stream);

    stream->stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!stream->stop_event ||
        !ensure_frame_buffer(&stream->device_buffer, &stream->device_buffer_alloc_frames, stream->device_period_frames, stream->device_frame_size))
    {
        hr = E_OUTOFMEMORY;
        goto failed;
    }
    if (FAILED(hr = open_stream_pin(stream)))
    {
        /* TODO: have the audio service record for a program the device refuses, as it plays for one */
        if (hr == E_ACCESSDENIED)
            hr = AUDCLNT_E_ENDPOINT_CREATE_FAILED;
        goto failed;
    }
    if (stream->rt_enabled &&
        (FAILED(hr = set_stream_state(stream, KSSTATE_ACQUIRE)) ||
         FAILED(hr = set_stream_state(stream, KSSTATE_PAUSE))))
        goto failed;

    *transport = stream;
    return S_OK;

failed:
    close_stream_pin(stream);
    if (stream->stop_event)
        CloseHandle(stream->stop_event);
    reactos_endpoint_volume_release(&stream->endpoint_volume);
    DeleteCriticalSection(&stream->lock);
    free(stream->device_buffer);
    free(stream);
    return hr;
}

static HRESULT start_shared_capture_transport(void *transport)
{
    return start_physical_stream(transport);
}

static const struct reactos_capture_transport_ops shared_capture_transport_ops =
{
    create_shared_capture_transport,
    destroy_shared_capture_transport,
    start_shared_capture_transport,
};

static HRESULT create_shared_render_transport(
    DWORD endpoint_index, const WAVEFORMATEXTENSIBLE *format, HANDLE completion_event,
    void **transport)
{
    struct audio_stream *stream;
    HRESULT hr;

    stream = calloc(1, sizeof(*stream));
    if (!stream)
        return E_OUTOFMEMORY;

    stream->magic = REACTOS_MMDEV_MAGIC;
    stream->flow = eRender;
    stream->index = endpoint_index;
    stream->pin = NULL;
    stream->format = *format;
    stream->device_format = *format;
    stream->frame_size = format->Format.nBlockAlign;
    stream->device_frame_size = format->Format.nBlockAlign;
    stream->buffer_frames = REACTOS_DEFAULT_BUFFER_FRAMES;
    stream->period_frames = period_hns_to_frames(get_default_packet_period(eRender, endpoint_index, &format->Format),
                                                 format->Format.nSamplesPerSec);
    stream->device_period_frames = stream->period_frames;
    stream->volume_passthrough = TRUE;
    stream->event = completion_event; /* Borrowed from the shared engine. */
    InitializeCriticalSection(&stream->lock);
    open_endpoint_gain(stream);

    stream->stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!stream->stop_event)
    {
        hr = E_OUTOFMEMORY;
        goto failed;
    }
    if (FAILED(hr = open_stream_pin(stream)))
        goto failed;
    if (stream->rt_enabled)
        stream->buffer_frames = stream->rt_buffer_frames;
    if (!initialize_render_queue(stream))
    {
        hr = E_OUTOFMEMORY;
        goto failed;
    }
    if (stream->rt_enabled &&
        (FAILED(hr = set_stream_state(stream, KSSTATE_ACQUIRE)) ||
         FAILED(hr = set_stream_state(stream, KSSTATE_PAUSE))))
        goto failed;

    *transport = stream;
    return S_OK;

failed:
    cleanup_render_queue(stream);
    close_stream_pin(stream);
    if (stream->stop_event)
        CloseHandle(stream->stop_event);
    reactos_endpoint_volume_release(&stream->endpoint_volume);
    DeleteCriticalSection(&stream->lock);
    free(stream);
    return hr;
}

static void destroy_shared_render_transport(void *transport)
{
    struct audio_stream *stream = transport;

    if (!stream)
        return;
    InterlockedExchange(&stream->closing, TRUE);
    stop_physical_stream(stream);
    set_stream_state(stream, KSSTATE_STOP);
    cleanup_render_queue(stream);
    close_stream_pin(stream);
    if (stream->stop_event)
        CloseHandle(stream->stop_event);
    reactos_endpoint_volume_release(&stream->endpoint_volume);
    DeleteCriticalSection(&stream->lock);
    free(stream->buffer);
    free(stream->device_buffer);
    free(stream);
}

static HRESULT start_shared_render_transport(void *transport)
{
    return start_physical_stream(transport);
}

static HRESULT stop_shared_render_transport(void *transport)
{
    return stop_physical_stream(transport);
}

static UINT32 shared_render_transport_writable_frames(void *transport)
{
    struct audio_stream *stream = transport;
    UINT32 writable, limit;

    EnterCriticalSection(&stream->lock);

    /* More would only be silence, which the engine adds as soon as a client has no data for the moment */
    limit = stream->rt_enabled ? stream->buffer_frames : min(stream->buffer_frames, REACTOS_PACKET_QUEUE_PERIODS * stream->period_frames);
    writable = stream->padding < limit ? limit - stream->padding : 0;
    if (stream->rt_enabled && !stream->rt_refill_ready)
        writable = stream->padding < stream->rt_period_frames ?
                       min(writable, stream->rt_period_frames - stream->padding) : 0;
    LeaveCriticalSection(&stream->lock);
    return writable;
}

static UINT32 shared_render_transport_period_frames(void *transport)
{
    struct audio_stream *stream = transport;

    return stream->rt_enabled ? stream->rt_period_frames :
                                stream->period_frames;
}

static UINT32 shared_render_transport_lead_periods(void *transport)
{
    struct audio_stream *stream = transport;

    return stream->rt_enabled ? 0 : REACTOS_PACKET_QUEUE_PERIODS - 1;
}

/* Until the device has left the first half once, both are silent and the data waits in the ring */
static UINT64 next_cyclic_period(const struct audio_stream *stream)
{
    return stream->position / stream->rt_period_frames + (stream->rt_refill_ready ? 1 : 2);
}

static BOOL shared_render_transport_open_period(void *transport, UINT64 *number)
{
    struct audio_stream *stream = transport;

    if (!stream->rt_enabled || stream->rt_packet_mode)
        return FALSE;

    EnterCriticalSection(&stream->lock);
    *number = next_cyclic_period(stream);
    LeaveCriticalSection(&stream->lock);
    return TRUE;
}

static BOOL shared_render_transport_write_period(void *transport, UINT64 number, const BYTE *data, UINT32 frames)
{
    struct audio_stream *stream = transport;
    UINT32 half, *queued;
    BOOL advanced, written = FALSE;
    BYTE *destination;

    EnterCriticalSection(&stream->lock);
    advanced = refill_cyclic_period(stream, REACTOS_WAVERT_WAKE_PRODUCER);
    half = (stream->rt_period_index + 1) % REACTOS_RT_NOTIFICATION_COUNT;
    queued = stream->rt_refill_ready ? &stream->rt_period_queued_frames[half] : &stream->render_ring_frames;
    if (stream->started && !stream->render_error && number == next_cyclic_period(stream) &&
        (stream->rt_next_writable || !stream->rt_refill_ready) && frames >= *queued && frames <= stream->rt_period_frames)
    {
        destination = stream->rt_refill_ready ? rt_period_data(stream, half) : stream->render_ring;
        CopyMemory(destination, data, (SIZE_T)frames * stream->device_frame_size);
        MemoryBarrier();
        if (!stream->rt_refill_ready)
        {
            stream->render_ring_read_frame = 0;
            stream->render_ring_write_frame = frames % stream->buffer_frames;
        }
        stream->padding += frames - *queued;
        *queued = frames;
        written = TRUE;
    }
    LeaveCriticalSection(&stream->lock);

    if (advanced && stream->event)
        SetEvent(stream->event);
    return written;
}

static BOOL shared_render_transport_completed_frames(
    void *transport, UINT64 *frames, UINT64 *qpc_time)
{
    struct audio_stream *stream = transport;

    if (!stream || !frames)
        return FALSE;

    EnterCriticalSection(&stream->lock);
    *frames = stream->completed_render_frames;
    if (qpc_time)
        *qpc_time = stream->position_qpc_100ns;
    LeaveCriticalSection(&stream->lock);
    return TRUE;
}

static BOOL shared_render_transport_queue_frames(void *transport,
                                                 const BYTE *data,
                                                 UINT32 frames)
{
    struct audio_stream *stream = transport;
    UINT32 first_frames;

    EnterCriticalSection(&stream->lock);
    if (!stream->started || stream->render_error ||
        frames > stream->buffer_frames - stream->padding)
    {
        LeaveCriticalSection(&stream->lock);
        return FALSE;
    }

    first_frames = min(frames, stream->buffer_frames -
                               stream->render_ring_write_frame);
    if (first_frames)
    {
        CopyMemory(stream->render_ring +
                       (SIZE_T)stream->render_ring_write_frame *
                           stream->frame_size,
                   data, (SIZE_T)first_frames * stream->frame_size);
    }
    if (frames > first_frames)
    {
        CopyMemory(stream->render_ring,
                   data + (SIZE_T)first_frames * stream->frame_size,
                   (SIZE_T)(frames - first_frames) * stream->frame_size);
    }
    stream->render_ring_write_frame =
        (stream->render_ring_write_frame + frames) % stream->buffer_frames;
    stream->render_ring_frames += frames;
    stream->padding += frames;
    refill_cyclic_period(stream, REACTOS_WAVERT_WAKE_PRODUCER);
    LeaveCriticalSection(&stream->lock);

    if (stream->render_wake_event)
        SetEvent(stream->render_wake_event);
    return TRUE;
}

static BOOL shared_render_transport_software_gains(void *transport, float *gains, WORD channels)
{
    struct audio_stream *stream = transport;
    BOOL hardware_volume;
    WORD channel;

    EnterCriticalSection(&stream->lock);
    update_endpoint_gain(stream);
    /* The engine applies these gains, so the refill must not */
    stream->volume_passthrough = TRUE;
    for (channel = 0; channel < channels; ++channel)
        gains[channel] = channel < ARRAYSIZE(stream->endpoint_gains) ? stream->endpoint_gains[channel] : 1.0f;
    hardware_volume = stream->endpoint_volume.volume_supported;
    LeaveCriticalSection(&stream->lock);
    return hardware_volume;
}

static HRESULT request_shared_render_host(DWORD endpoint_index, const WAVEFORMATEXTENSIBLE *format)
{
    AUDIO_ENGINE_HOST_REQUEST request;
    AUDIO_ENGINE_HOST_REPLY reply;
    DWORD read = 0, mode;
    HANDLE pipe;
    char id[17];
    char *end;
    HRESULT hr;

    if (!ks_endpoint_id(eRender, endpoint_index, id, sizeof(id)))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    ZeroMemory(&request, sizeof(request));
    request.Version = AUDIO_ENGINE_HOST_VERSION;
    request.EndpointIndex = endpoint_index;
    request.EndpointId = _strtoui64(id, &end, 16);
    request.Format = *format;

    /* Without FILE_APPEND_DATA, which would let the caller create instances of the pipe */
    for (;;)
    {
        pipe = CreateFileW(AUDIO_ENGINE_HOST_PIPE_NAME,
                           FILE_READ_DATA | FILE_WRITE_DATA | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | SYNCHRONIZE,
                           0, NULL, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
        if (pipe != INVALID_HANDLE_VALUE || GetLastError() != ERROR_PIPE_BUSY ||
            !WaitNamedPipeW(AUDIO_ENGINE_HOST_PIPE_NAME, AUDIO_ENGINE_HOST_WAIT_MS))
            break;
    }
    if (pipe == INVALID_HANDLE_VALUE)
    {
        WARN("The audio service does not play endpoint %lu, error %lu\n", endpoint_index, GetLastError());
        return HRESULT_FROM_WIN32(GetLastError());
    }
    mode = PIPE_READMODE_MESSAGE;
    if (!SetNamedPipeHandleState(pipe, &mode, NULL, NULL) ||
        !TransactNamedPipe(pipe, &request, sizeof(request), &reply, sizeof(reply), &read, NULL))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        CloseHandle(pipe);
        return hr;
    }
    CloseHandle(pipe);
    if (read != sizeof(reply))
        return E_UNEXPECTED;
    return reply.Status;
}

static const struct reactos_render_transport_ops shared_render_transport_ops =
{
    create_shared_render_transport,
    destroy_shared_render_transport,
    start_shared_render_transport,
    stop_shared_render_transport,
    shared_render_transport_writable_frames,
    shared_render_transport_period_frames,
    shared_render_transport_lead_periods,
    shared_render_transport_completed_frames,
    shared_render_transport_queue_frames,
    shared_render_transport_software_gains,
    request_shared_render_host,
    shared_render_transport_open_period,
    shared_render_transport_write_period,
};

static const struct reactos_render_transport_ops hosted_render_transport_ops =
{
    create_shared_render_transport,
    destroy_shared_render_transport,
    start_shared_render_transport,
    stop_shared_render_transport,
    shared_render_transport_writable_frames,
    shared_render_transport_period_frames,
    shared_render_transport_lead_periods,
    shared_render_transport_completed_frames,
    shared_render_transport_queue_frames,
    shared_render_transport_software_gains,
    NULL,
    shared_render_transport_open_period,
    shared_render_transport_write_period,
};

HRESULT WINAPI ReactOSAudioEngineHost(DWORD session_id, const AUDIO_ENGINE_HOST_REQUEST *request, HANDLE ready_event)
{
    char id[17];
    DWORD index;
    HRESULT hr;

    if (!request || request->Version != AUDIO_ENGINE_HOST_VERSION)
        return E_INVALIDARG;
    snprintf(id, sizeof(id), "%08x%08x", (UINT)(request->EndpointId >> 32), (UINT)request->EndpointId);
    if (!ks_find_endpoint(eRender, id, &index) || index != request->EndpointIndex)
    {
        ERR("Endpoint %s is not endpoint %lu here\n", id, request->EndpointIndex);
        return AUDCLNT_E_DEVICE_INVALIDATED;
    }

    reactos_audio_set_session(session_id);
    hr = reactos_shared_render_host(request->EndpointIndex, &request->Format, &hosted_render_transport_ops, ready_event);
    if (FAILED(hr))
        ERR("Cannot play endpoint %lu for session %lu: 0x%08lx\n", request->EndpointIndex, session_id, hr);
    return hr;
}

static UINT32 capture_packet_frames(const struct audio_stream *stream)
{
    return min(stream->period_frames, stream->buffer_frames);
}

static BOOL initialize_capture_queue(struct audio_stream *stream, BOOL exclusive_event)
{
    UINT32 conversion_frames, ring_alloc_frames = 0;

    if (stream->rt_client_reads)
        return ensure_frame_buffer(&stream->buffer, &stream->buffer_alloc_frames, capture_packet_frames(stream), stream->frame_size);
    stream->capture_ring_capacity = exclusive_event ? stream->buffer_frames * 2 : stream->buffer_frames;
    if (!ensure_frame_buffer(&stream->capture_ring, &ring_alloc_frames, stream->capture_ring_capacity, stream->frame_size) ||
        !ensure_frame_buffer(&stream->buffer, &stream->buffer_alloc_frames, capture_packet_frames(stream), stream->frame_size) ||
        !ensure_frame_buffer(&stream->device_buffer, &stream->device_buffer_alloc_frames, stream->device_period_frames, stream->device_frame_size))
    {
        return FALSE;
    }
    if (!stream->capture_conversion)
        return TRUE;
    conversion_frames = (UINT32)(((UINT64)stream->device_period_frames * stream->format.Format.nSamplesPerSec + stream->device_format.Format.nSamplesPerSec - 1) / stream->device_format.Format.nSamplesPerSec + 1);
    return ensure_frame_buffer(&stream->capture_conversion_buffer, &stream->capture_conversion_alloc_frames, conversion_frames, stream->frame_size);
}

/* Ends the stream whatever it has opened so far */
static void free_stream(struct audio_stream *stream)
{
    reactos_shared_render_release(stream->shared_render);
    if (stream->shared_capture)
        reactos_shared_capture_release(stream->shared_capture);
    cleanup_render_queue(stream);
    close_stream_pin(stream);
    if (stream->exclusive_capture)
        reactos_shared_capture_close_exclusive(stream->exclusive_capture);
    reactos_shared_render_close_exclusive(stream->exclusive_render);
    stream->magic = 0;
    if (stream->stop_event)
        CloseHandle(stream->stop_event);
    if (stream->owns_event)
        CloseHandle(stream->event);
    DeleteCriticalSection(&stream->lock);
    free(stream->capture_ring);
    free(stream->capture_conversion_buffer);
    free(stream->buffer);
    free(stream->device_buffer);
    free(stream->overflow);
    free(stream);
}

/* source is the flow of the endpoint: a loopback stream records what a render endpoint plays */
static HRESULT open_stream(struct audio_stream *stream, const struct stream_request *request, EDataFlow source, UINT32 *aligned_frames)
{
    const BOOL loopback = source != stream->flow;
    const BOOL shared_render = stream->flow == eRender && request->share == AUDCLNT_SHAREMODE_SHARED;
    const BOOL exclusive_event = request->share == AUDCLNT_SHAREMODE_EXCLUSIVE && stream->event_callback;
    const EDataFlow flow = stream->flow;
    BOOL capture_conversion = FALSE, render_conversion = FALSE, engine_float = FALSE, conversion;
    WAVEFORMATEXTENSIBLE mix;
    REFERENCE_TIME def_period;
    UINT64 duration_frames;
    UINT32 i;
    HRESULT hr;

    assert(!loopback || (source == eRender && request->share == AUDCLNT_SHAREMODE_SHARED));
    if (request->share == AUDCLNT_SHAREMODE_SHARED)
    {
        fill_shared_mix_format(source, stream->index, &mix);
        if (!shared_render_conversion_supported(request->format, &mix.Format, (request->flags & AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM) != 0))
            return AUDCLNT_E_UNSUPPORTED_FORMAT;
        engine_float = shared_render || loopback;
        if (engine_float)
            conversion = !is_float_format(request->format) || request->format->nChannels != mix.Format.nChannels ||
                         request->format->nSamplesPerSec != mix.Format.nSamplesPerSec;
        else
            conversion = !is_pcm_format(request->format) || !format_fields_match(request->format, &mix.Format);
        render_conversion = shared_render && conversion;
        capture_conversion = !shared_render && conversion;
    }

    copy_wave_format(&stream->format, request->format);
    stream->render_history = (double *)(stream + 1);
    stream->channel_volumes = (float *)(stream->render_history + request->format->nChannels);
    stream->volume_passthrough = TRUE;
    for (i = 0; i < request->format->nChannels; ++i)
        stream->channel_volumes[i] = 1.0f;
    stream->device_format = stream->format;
    stream->frame_size = request->format->nBlockAlign;
    stream->device_frame_size = stream->frame_size;
    stream->client_float = is_float_format(request->format);
    stream->engine_float = engine_float;
    if (engine_float || capture_conversion || render_conversion)
    {
        copy_wave_format(&stream->device_format, &mix.Format);
        stream->device_frame_size = engine_float ? stream->device_format.Format.nChannels * sizeof(float) :
                                                   stream->device_format.Format.nBlockAlign;
        stream->capture_conversion = capture_conversion;
        stream->render_conversion = render_conversion;
    }
    def_period = get_default_packet_period(source, stream->index, &stream->device_format.Format);
    stream->period_frames = period_hns_to_frames(def_period, request->format->nSamplesPerSec);
    stream->device_period_frames = period_hns_to_frames(def_period, stream->device_format.Format.nSamplesPerSec);
    if (exclusive_event)
        stream->device_period_frames = (UINT32)(((UINT64)stream->device_format.Format.nSamplesPerSec *
                                                 request->period + 5000000) / 10000000);
    if (!stream->device_period_frames)
        stream->device_period_frames = 1;
    if (request->duration < 0 ||
        (UINT64)request->duration >
            (UINT64)MAXDWORD * 10000000ULL /
                request->format->nSamplesPerSec)
        return AUDCLNT_E_BUFFER_SIZE_ERROR;
    duration_frames = (UINT64)request->duration *
                      request->format->nSamplesPerSec / 10000000ULL;
    stream->buffer_frames = duration_frames > REACTOS_DEFAULT_BUFFER_FRAMES ?
                                (UINT32)duration_frames :
                                REACTOS_DEFAULT_BUFFER_FRAMES;

    if (shared_render || (flow == eCapture && request->share == AUDCLNT_SHAREMODE_SHARED && !loopback))
    {
        UINT32 minimum_frames = (UINT32)((UINT64)request->format->nSamplesPerSec *
                                         (2 * def_period + REACTOS_SHARED_BUFFER_MARGIN) / 10000000ULL);

        stream->buffer_frames = duration_frames > minimum_frames ?
                                    (UINT32)duration_frames : minimum_frames;
    }

    if (shared_render)
    {
        UINT64 device_frames = ((UINT64)stream->buffer_frames * stream->device_format.Format.nSamplesPerSec + request->format->nSamplesPerSec - 1) / request->format->nSamplesPerSec;
        UINT32 capacity;

        if (device_frames > MAXDWORD)
            return AUDCLNT_E_BUFFER_SIZE_ERROR;
        hr = reactos_shared_render_create(stream->index, &stream->device_format, device_frames, &shared_render_transport_ops, &stream->shared_render, &capacity);
        if (SUCCEEDED(hr))
        {
            /* The engine counts device frames; the public buffer counts
             * client frames. Round capacity down and padding up so a buffer
             * accepted by GetBuffer always fits after rate conversion. */
            stream->engine_capacity_frames = capacity;
            if (capacity < device_frames)
            {
                stream->overflow_capacity_frames = (UINT32)device_frames + 1;
                stream->overflow = malloc((SIZE_T)stream->overflow_capacity_frames * stream->device_frame_size);
                if (!stream->overflow)
                    hr = E_OUTOFMEMORY;
            }
            capacity = (UINT32)device_frames;
            stream->buffer_frames = (UINT64)capacity * request->format->nSamplesPerSec / stream->device_format.Format.nSamplesPerSec;
            if (!stream->buffer_frames)
                hr = AUDCLNT_E_BUFFER_SIZE_ERROR;
        }
        if (FAILED(hr))
            return hr;
    }
    else if (flow == eCapture && request->share == AUDCLNT_SHAREMODE_SHARED)
    {
        WAVEFORMATEXTENSIBLE engine_format;

        reactos_render_engine_format(&mix, &engine_format);
        hr = reactos_shared_capture_create(stream->index, loopback, loopback ? &engine_format : &mix, loopback ? NULL : &shared_capture_transport_ops,
                                           &stream->shared_capture);
        if (FAILED(hr))
            return hr;
    }
    else
    {
        if (flow == eCapture)
        {
            fill_shared_mix_format(source, stream->index, &mix);
            hr = reactos_shared_capture_open_exclusive(stream->index, &mix, &shared_capture_transport_ops, &stream->exclusive_capture);
            if (FAILED(hr))
                return hr;
        }
        else
        {
            WAVEFORMATEXTENSIBLE engine_format;

            fill_shared_mix_format(source, stream->index, &mix);
            copy_wave_format(&engine_format, &mix.Format);
            hr = reactos_shared_render_open_exclusive(stream->index, &engine_format, &shared_render_transport_ops, &stream->exclusive_render);
            if (FAILED(hr))
                return hr;
        }
        stream->rt_client_writes = exclusive_event && flow == eRender;
        stream->rt_client_reads = exclusive_event && flow == eCapture;
        if (FAILED(hr = open_stream_pin(stream)))
            return hr == E_ACCESSDENIED ? AUDCLNT_E_ENDPOINT_CREATE_FAILED : hr;
    }

    if (exclusive_event)
    {
        if (!stream->rt_enabled || stream->rt_packet_mode)
            return AUDCLNT_E_DEVICE_IN_USE;
        if (stream->rt_period_frames != stream->device_period_frames)
        {
            *aligned_frames = stream->rt_period_frames;
            return AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED;
        }
        if (flow == eRender)
        {
            stream->rt_write_period = 0;
            stream->rt_refill_ready = TRUE;
        }
        else
        {
            stream->period_frames = stream->rt_period_frames;
        }
        stream->buffer_frames = stream->rt_period_frames;
    }

    if (stream->flow == eRender && !stream->shared_render && !stream->rt_client_writes &&
        !initialize_render_queue(stream))
        return E_OUTOFMEMORY;

    if (stream->flow == eCapture && !initialize_capture_queue(stream, exclusive_event))
        return E_OUTOFMEMORY;

    if (stream->rt_enabled && stream->render_conversion &&
        !ensure_render_conversion_buffer(stream, stream->rt_period_frames))
        return E_OUTOFMEMORY;

    if (stream->rt_enabled)
    {
        if (FAILED(hr = set_stream_state(stream, KSSTATE_ACQUIRE)) ||
            FAILED(hr = set_stream_state(stream, KSSTATE_PAUSE)))
            return hr;
    }
    return S_OK;
}

HRESULT stream_create(const struct stream_request *request, struct audio_stream **result, UINT32 *aligned_frames)
{
    struct audio_stream *stream;
    WAVEFORMATEXTENSIBLE mix;
    EDataFlow source;
    DWORD index;
    HRESULT hr;

    *result = NULL;
    *aligned_frames = 0;
    if (!endpoint_find_device(&request->endpoint, &source, &index) || source != request->flow)
        return AUDCLNT_E_DEVICE_INVALIDATED;
    if (request->share == AUDCLNT_SHAREMODE_EXCLUSIVE && FAILED(hr = validate_format(source, index, request->format)))
    {
        if (source == eCapture)
        {
            fill_mix_format(source, index, &mix);
            reactos_shared_capture_invalidate_clients(index, &mix, &shared_capture_transport_ops);
        }
        return hr;
    }

    if (!(stream = calloc(1, sizeof(*stream) + request->format->nChannels * (sizeof(*stream->channel_volumes) + sizeof(*stream->render_history)))))
        return E_OUTOFMEMORY;
    stream->magic = REACTOS_MMDEV_MAGIC;
    stream->flow = request->flags & AUDCLNT_STREAMFLAGS_LOOPBACK ? eCapture : source;
    stream->index = index;
    stream->event_callback = (request->flags & AUDCLNT_STREAMFLAGS_EVENTCALLBACK) != 0;
    stream->latency = request->share == AUDCLNT_SHAREMODE_EXCLUSIVE ? request->period : 0;
    InitializeCriticalSection(&stream->lock);
    stream->stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    hr = stream->stop_event ? open_stream(stream, request, source, aligned_frames) : E_OUTOFMEMORY;
    if (FAILED(hr))
    {
        free_stream(stream);
        return hr;
    }
    *result = stream;
    return S_OK;
}

void stream_destroy(struct audio_stream *stream)
{
    InterlockedExchange(&stream->closing, 1);
    stream->started = FALSE;
    SetEvent(stream->stop_event);
    if (stream->event)
        SetEvent(stream->event);
    if (stream->timer_thread)
    {
        WaitForSingleObject(stream->timer_thread, INFINITE);
        CloseHandle(stream->timer_thread);
        stream->timer_thread = NULL;
    }
    if (!stream->shared_capture && !stream->shared_render)
        set_stream_state(stream, KSSTATE_STOP);
    free_stream(stream);
}

static BOOL capture_stream_invalidated(const struct audio_stream *stream)
{
    return stream->shared_capture && reactos_shared_capture_invalidated(stream->shared_capture);
}

HRESULT stream_start(struct audio_stream *stream)
{
    HRESULT hr;

    if (capture_stream_invalidated(stream))
        return AUDCLNT_E_DEVICE_INVALIDATED;

    if ((stream->rt_client_writes || stream->event_callback) && !stream->event)
        return AUDCLNT_E_EVENTHANDLE_NOT_SET;

    if (!stream->shared_render)
        return start_physical_stream(stream);

    EnterCriticalSection(&stream->lock);
    if (stream->started)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_NOT_STOPPED;
    }
    stream->started = TRUE;
    LeaveCriticalSection(&stream->lock);

    ResetEvent(stream->stop_event);
    hr = reactos_shared_render_start(stream->shared_render);
    if (FAILED(hr))
    {
        EnterCriticalSection(&stream->lock);
        stream->started = FALSE;
        LeaveCriticalSection(&stream->lock);
        return hr;
    }

    if (!stream->timer_thread)
        stream->timer_thread = CreateThread(NULL, 0, reactos_timer_thread,
                                            stream, 0, NULL);
    if (!stream->timer_thread)
    {
        reactos_shared_render_stop(stream->shared_render);
        EnterCriticalSection(&stream->lock);
        stream->started = FALSE;
        LeaveCriticalSection(&stream->lock);
        return E_FAIL;
    }
    SetThreadPriority(stream->timer_thread, THREAD_PRIORITY_TIME_CRITICAL);
    if (stream->event)
        SetEvent(stream->event);
    return S_OK;
}

HRESULT stream_stop(struct audio_stream *stream)
{
    HRESULT hr;

    if (!stream->shared_render)
        return stop_physical_stream(stream);

    EnterCriticalSection(&stream->lock);
    if (!stream->started)
    {
        LeaveCriticalSection(&stream->lock);
        return S_FALSE;
    }
    stream->started = FALSE;
    LeaveCriticalSection(&stream->lock);
    if (!stream->event_callback)
    {
        if (stream->stop_event)
            SetEvent(stream->stop_event);
        if (stream->timer_thread)
        {
            WaitForSingleObject(stream->timer_thread, INFINITE);
            CloseHandle(stream->timer_thread);
            stream->timer_thread = NULL;
        }
    }
    hr = reactos_shared_render_stop(stream->shared_render);
    if (stream->event)
        SetEvent(stream->event);
    return hr;
}

HRESULT stream_reset(struct audio_stream *stream)
{
    HRESULT hr;

    if (capture_stream_invalidated(stream))
        return S_OK;

    EnterCriticalSection(&stream->lock);
    if (stream->started)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_NOT_STOPPED;
    }
    if (stream->render_locked || stream->capture_locked)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_BUFFER_OPERATION_PENDING;
    }

    if (stream->shared_render)
    {
        hr = reactos_shared_render_reset(stream->shared_render);
        if (SUCCEEDED(hr))
        {
            stream->overflow_read_frame = 0;
            stream->overflow_frames = 0;
            stream->render_locked = FALSE;
            stream->render_locked_frames = 0;
            stream->resample_offset = 0;
            stream->render_client_frames = 0;
            stream->render_device_frames = 0;
            stream->position_floor = 0;
            stream->render_history_valid = FALSE;
        }
        LeaveCriticalSection(&stream->lock);
        return hr;
    }
    LeaveCriticalSection(&stream->lock);

    reset_stream_pin(stream);
    if (is_client_driven(stream) &&
        (FAILED(hr = set_stream_state(stream, KSSTATE_ACQUIRE)) ||
         FAILED(hr = set_stream_state(stream, KSSTATE_PAUSE))))
    {
        return hr;
    }
    if (stream->render_ring)
        cancel_render_packets(stream);
    EnterCriticalSection(&stream->lock);
    stream->padding = 0;
    stream->capture_frames = 0;
    stream->capture_locked = FALSE;
    stream->capture_ring_read_frame = 0;
    stream->position = stream->flow == eCapture && !stream->rt_client_reads ? stream->position + stream->capture_ring_frames : 0;
    stream->capture_clock_base = stream->position;
    stream->capture_ring_frames = 0;
    stream->capture_discontinuity = FALSE;
    stream->render_client_frames = 0;
    stream->position_qpc_100ns = query_performance_time_100ns();
    stream->resample_offset = 0;
    stream->render_locked = FALSE;
    stream->render_locked_frames = 0;
    stream->rt_period_index = 0;
    ZeroMemory(&stream->rt_signals, sizeof(stream->rt_signals));
    stream->rt_write_period = 0;
    if (is_client_driven(stream))
    {
        stream->rt_client_read_position = 0;
        stream->rt_early_period = FALSE;
        stream->rt_unanswered_ends = 0;
        stream->rt_dma_offset = 0;
        stream->position_floor = 0;
        stream->rt_refill_ready = TRUE;
    }
    ZeroMemory(stream->rt_period_queued_frames, sizeof(stream->rt_period_queued_frames));
    if (stream->rt_buffer)
    {
        fill_rt_silence(stream, stream->rt_buffer, stream->rt_buffer_frames);
        MemoryBarrier();
    }
    if (stream->render_ring)
    {
        stream->render_ring_read_frame = 0;
        stream->render_ring_write_frame = 0;
        stream->render_ring_frames = 0;
        stream->render_error = ERROR_SUCCESS;
    }
    LeaveCriticalSection(&stream->lock);
    return S_OK;
}

HRESULT stream_get_render_buffer(struct audio_stream *stream, UINT32 frames, BYTE **data)
{
    BOOL signalled;
    UINT32 padding;
    HRESULT hr;

    if (stream->flow != eRender)
        return AUDCLNT_E_DEVICE_INVALIDATED;

    if (stream->shared_render)
    {
        hr = shared_render_client_padding(stream, &padding);
        if (FAILED(hr))
            return hr;
    }
    else
    {
        padding = stream->padding;
    }

    EnterCriticalSection(&stream->lock);
    if (stream->render_locked)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_OUT_OF_ORDER;
    }
    if (stream->render_error)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_DEVICE_INVALIDATED;
    }
    if (!frames)
    {
        *data = NULL;
        LeaveCriticalSection(&stream->lock);
        return S_OK;
    }
    if (stream->rt_client_writes)
    {
        if (frames != stream->buffer_frames)
        {
            LeaveCriticalSection(&stream->lock);
            return AUDCLNT_E_BUFFER_SIZE_ERROR;
        }
        signalled = take_client_signal(stream);
        update_client_position(stream);
        if (stream->rt_refill_ready)
        {
            /* The client waited for the signal of this half, so another one is for the half that is about to end */
            if (signalled && stream->rt_unanswered_ends <= 1 && client_period_ends(stream))
                SetEvent(stream->event);
            stream->rt_unanswered_ends = stream->rt_early_period ? -1 : 0;
        }
        else if (client_period_ends(stream))
        {
            stream->rt_write_period = stream->rt_period_index;
            stream->rt_early_period = TRUE;
            stream->rt_refill_ready = TRUE;
            stream->padding = 0;
            stream->rt_unanswered_ends = -1;
        }
        assert(!stream->started || stream->rt_unanswered_ends == (stream->rt_early_period ? -1 : 0));
        assert(!stream->started || (stream->rt_write_period == stream->rt_period_index) == (stream->rt_early_period != FALSE));
        stream->render_locked = TRUE;
        stream->render_locked_frames = frames;
        stream->rt_locked_period = stream->rt_write_period;
        *data = rt_period_data(stream, stream->rt_locked_period);
        LeaveCriticalSection(&stream->lock);
        return S_OK;
    }
    if (padding > stream->buffer_frames ||
        frames > stream->buffer_frames - padding)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_BUFFER_TOO_LARGE;
    }

    if (!ensure_frame_buffer(&stream->buffer, &stream->buffer_alloc_frames, frames, stream->frame_size))
    {
        LeaveCriticalSection(&stream->lock);
        return E_OUTOFMEMORY;
    }

    stream->render_locked = TRUE;
    stream->render_locked_frames = frames;
    *data = stream->buffer;
    LeaveCriticalSection(&stream->lock);
    return S_OK;
}

static float reactos_render_peak(const struct audio_stream *stream, UINT32 frames)
{
    const WAVEFORMATEX *fmt = &stream->format.Format;
    SIZE_T samples = (SIZE_T)frames * fmt->nChannels;
    SIZE_T i;
    float peak = 0.0f;

    if (!frames || !stream->buffer)
        return 0.0f;
    assert(frames <= stream->buffer_alloc_frames);
    assert(fmt->nChannels > 0);
    if (is_float_format(fmt) && fmt->wBitsPerSample == 32)
    {
        const float *p = (const float *)stream->buffer;
        for (i = 0; i < samples; i++)
        {
            float v = p[i] < 0.0f ? -p[i] : p[i];
            if (v > peak) peak = v;
        }
    }
    else if (fmt->wBitsPerSample == 16)
    {
        const SHORT *p = (const SHORT *)stream->buffer;
        LONG best = 0;
        for (i = 0; i < samples; i++)
        {
            LONG v = p[i] < 0 ? -(LONG)p[i] : p[i];
            if (v > best) best = v;
        }
        peak = (float)best / 32768.0f;
    }
    else if (fmt->wBitsPerSample == 32)
    {
        const LONG *p = (const LONG *)stream->buffer;
        ULONG best = 0;
        for (i = 0; i < samples; i++)
        {
            ULONG v = p[i] < 0 ? (ULONG)(-(LONGLONG)p[i]) : (ULONG)p[i];
            if (v > best) best = v;
        }
        peak = (float)((double)best / 2147483648.0);
    }
    else if (fmt->wBitsPerSample == 24)
    {
        const BYTE *p = stream->buffer;
        LONG best = 0;
        for (i = 0; i < samples; i++)
        {
            LONG v = read_pcm_sample(p + i * 3, 24, 24) >> 8;
            if (v < 0) v = -v;
            if (v > best) best = v;
        }
        peak = (float)best / 8388608.0f;
    }
    else if (fmt->wBitsPerSample == 8)
    {
        const BYTE *p = stream->buffer;
        LONG best = 0;
        for (i = 0; i < samples; i++)
        {
            LONG v = (LONG)p[i] - 128;
            if (v < 0) v = -v;
            if (v > best) best = v;
        }
        peak = (float)best / 128.0f;
    }
    if (peak > 1.0f)
        peak = 1.0f;
    return peak;
}

static HRESULT shared_render_pump(struct audio_stream *stream)
{
    while (stream->overflow_frames)
    {
        UINT32 padding, frames;
        HRESULT hr = reactos_shared_render_get_padding(stream->shared_render, &padding);

        if (FAILED(hr))
            return hr;
        if (padding >= stream->engine_capacity_frames)
            return S_OK;
        frames = min(stream->engine_capacity_frames - padding, stream->overflow_frames);
        frames = min(frames, stream->overflow_capacity_frames - stream->overflow_read_frame);
        hr = reactos_shared_render_write(stream->shared_render,
                                         stream->overflow + (SIZE_T)stream->overflow_read_frame * stream->device_frame_size,
                                         frames);
        if (FAILED(hr))
            return hr;
        stream->overflow_read_frame = (stream->overflow_read_frame + frames) % stream->overflow_capacity_frames;
        stream->overflow_frames -= frames;
    }
    return S_OK;
}

static HRESULT shared_render_queue(struct audio_stream *stream, const BYTE *data, UINT32 frames)
{
    UINT32 padding, direct = 0;
    HRESULT hr;

    if (!stream->overflow)
        return reactos_shared_render_write(stream->shared_render, data, frames);
    if (FAILED(hr = shared_render_pump(stream)))
        return hr;
    if (!stream->overflow_frames)
    {
        if (FAILED(hr = reactos_shared_render_get_padding(stream->shared_render, &padding)))
            return hr;
        if (padding < stream->engine_capacity_frames)
            direct = min(stream->engine_capacity_frames - padding, frames);
        if (direct && FAILED(hr = reactos_shared_render_write(stream->shared_render, data, direct)))
            return hr;
    }
    data += (SIZE_T)direct * stream->device_frame_size;
    frames -= direct;
    if (frames > stream->overflow_capacity_frames - stream->overflow_frames)
        return AUDCLNT_E_BUFFER_TOO_LARGE;
    while (frames)
    {
        UINT32 write_frame = (stream->overflow_read_frame + stream->overflow_frames) % stream->overflow_capacity_frames;
        UINT32 chunk = min(frames, stream->overflow_capacity_frames - write_frame);

        CopyMemory(stream->overflow + (SIZE_T)write_frame * stream->device_frame_size, data,
                   (SIZE_T)chunk * stream->device_frame_size);
        stream->overflow_frames += chunk;
        data += (SIZE_T)chunk * stream->device_frame_size;
        frames -= chunk;
    }
    return S_OK;
}

HRESULT stream_release_render_buffer(struct audio_stream *stream, UINT32 frames, DWORD flags, float *peak)
{
    HRESULT hr;

    *peak = 0.0f;

    if (stream->flow != eRender)
        return AUDCLNT_E_DEVICE_INVALIDATED;

    EnterCriticalSection(&stream->lock);
    if (!stream->render_locked)
    {
        if (!frames)
        {
            LeaveCriticalSection(&stream->lock);
            return S_OK;
        }
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_OUT_OF_ORDER;
    }
    if (frames > stream->render_locked_frames)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_INVALID_SIZE;
    }

    if (stream->rt_client_writes)
    {
        BYTE *data = rt_period_data(stream, stream->rt_locked_period);
        BOOL signalled;

        stream->render_locked = FALSE;
        stream->render_locked_frames = 0;
        if (stream->render_error)
        {
            LeaveCriticalSection(&stream->lock);
            return AUDCLNT_E_DEVICE_INVALIDATED;
        }
        if (flags & AUDCLNT_BUFFERFLAGS_SILENT)
            fill_rt_silence(stream, data, frames);
        fill_rt_silence(stream, data + (SIZE_T)frames * stream->device_frame_size,
                        stream->rt_period_frames - frames);
        MemoryBarrier();
        signalled = take_client_signal(stream);
        update_client_position(stream);
        if (stream->rt_locked_period != stream->rt_write_period)
        {
            stream->rt_unanswered_ends = 1;
        }
        else if (frames)
        {
            stream->rt_refill_ready = FALSE;
            stream->padding = stream->buffer_frames;
            /* Any other signal is left over from this half and would wake the client too soon */
            signalled = signalled && !stream->rt_unanswered_ends && client_period_ends(stream);
            if (!stream->rt_early_period)
                stream->rt_unanswered_ends = 0;
        }
        if (signalled)
            SetEvent(stream->event);
        LeaveCriticalSection(&stream->lock);
        return S_OK;
    }

    if (flags & AUDCLNT_BUFFERFLAGS_SILENT)
    {
        FillMemory(stream->buffer,
                   frames * stream->frame_size,
                   is_pcm_format(&stream->format.Format) &&
                       stream->format.Format.wBitsPerSample == 8 ? 0x80 : 0);
    }

    stream->render_locked = FALSE;
    stream->render_locked_frames = 0;
    if (stream->render_error)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_DEVICE_INVALIDATED;
    }
    if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT))
        *peak = reactos_render_peak(stream, frames);
    if (stream->shared_render)
    {
        const BYTE *render_data = stream->buffer;
        UINT32 device_frames = frames;
        BOOL resample = stream->format.Format.nSamplesPerSec != stream->device_format.Format.nSamplesPerSec;

        if (resample)
            device_frames = (stream->resample_offset + (UINT64)frames * stream->device_format.Format.nSamplesPerSec) / stream->format.Format.nSamplesPerSec;
        if (frames)
        {
            apply_render_volume(stream, stream->buffer,
                                frames);
            if (stream->render_conversion)
            {
                if (!ensure_frame_buffer(&stream->device_buffer, &stream->device_buffer_alloc_frames, device_frames, stream->device_frame_size))
                {
                    LeaveCriticalSection(&stream->lock);
                    return E_OUTOFMEMORY;
                }
                if (resample)
                    device_frames = resample_render_frames(stream, stream->buffer, frames, stream->device_buffer);
                else
                    convert_render_frames(stream, stream->buffer, frames, stream->device_buffer);
                render_data = stream->device_buffer;
            }
        }
        hr = shared_render_queue(stream, render_data, device_frames);
        if (FAILED(hr))
            stream->render_error = ERROR_GEN_FAILURE;
        else
        {
            stream->render_client_frames += frames;
            stream->render_device_frames += device_frames;
        }
        LeaveCriticalSection(&stream->lock);
        return hr;
    }
    if (frames)
    {
        UINT32 first_frames;

        first_frames = min(frames,
                           stream->buffer_frames -
                               stream->render_ring_write_frame);
        CopyMemory(stream->render_ring +
                       (SIZE_T)stream->render_ring_write_frame *
                           stream->frame_size,
                   stream->buffer,
                   (SIZE_T)first_frames * stream->frame_size);
        if (frames > first_frames)
        {
            CopyMemory(stream->render_ring,
                       stream->buffer +
                           (SIZE_T)first_frames * stream->frame_size,
                       (SIZE_T)(frames - first_frames) *
                           stream->frame_size);
        }

        stream->render_ring_write_frame =
            (stream->render_ring_write_frame + frames) %
                stream->buffer_frames;
        stream->render_ring_frames += frames;
        stream->padding += frames;
        stream->render_client_frames += frames;
    }
    LeaveCriticalSection(&stream->lock);
    if (frames && stream->render_wake_event)
        SetEvent(stream->render_wake_event);
    return S_OK;
}

HRESULT stream_get_capture_buffer(struct audio_stream *stream, BYTE **data, UINT32 *frames, DWORD *flags, UINT64 *position, UINT64 *time)
{
    if (stream->flow != eCapture || capture_stream_invalidated(stream))
        return AUDCLNT_E_DEVICE_INVALIDATED;

    *data = NULL;
    *frames = 0;

    EnterCriticalSection(&stream->lock);
    if (stream->capture_locked)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_OUT_OF_ORDER;
    }

    if (stream->rt_client_reads)
    {
        if (!stream->capture_frames && !read_client_packet(stream))
        {
            LeaveCriticalSection(&stream->lock);
            return AUDCLNT_S_BUFFER_EMPTY;
        }
    }
    else if (!stream->capture_frames)
    {
        UINT32 packet = capture_packet_frames(stream);
        UINT32 first;

        if (stream->capture_ring_frames < packet)
        {
            LeaveCriticalSection(&stream->lock);
            return AUDCLNT_S_BUFFER_EMPTY;
        }

        first = min(packet, stream->capture_ring_capacity - stream->capture_ring_read_frame);
        memcpy(stream->buffer, stream->capture_ring + (SIZE_T)stream->capture_ring_read_frame * stream->frame_size,
               (SIZE_T)first * stream->frame_size);
        memcpy(stream->buffer + (SIZE_T)first * stream->frame_size, stream->capture_ring,
               (SIZE_T)(packet - first) * stream->frame_size);
        stream->capture_packet_position = stream->position;
        stream->capture_packet_qpc_100ns = stream->capture_ring_qpc_100ns -
            (UINT64)stream->capture_ring_frames * 10000000ULL / stream->format.Format.nSamplesPerSec;
        stream->capture_packet_flags = stream->capture_discontinuity ? AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY : 0;
        stream->capture_discontinuity = FALSE;
        stream->capture_ring_read_frame = (stream->capture_ring_read_frame + packet) % stream->capture_ring_capacity;
        stream->capture_ring_frames -= packet;
        stream->position += packet;
        stream->capture_frames = packet;
    }

    stream->capture_locked = TRUE;
    *data = stream->buffer;
    *frames = stream->capture_frames;
    *flags = stream->capture_packet_flags;
    if (position)
        *position = stream->capture_packet_position;
    if (time)
        *time = stream->capture_packet_qpc_100ns;
    LeaveCriticalSection(&stream->lock);
    return S_OK;
}

HRESULT stream_release_capture_buffer(struct audio_stream *stream, UINT32 frames)
{
    if (stream->flow != eCapture || capture_stream_invalidated(stream))
        return AUDCLNT_E_DEVICE_INVALIDATED;

    EnterCriticalSection(&stream->lock);
    if (!stream->capture_locked)
    {
        LeaveCriticalSection(&stream->lock);
        return frames ? AUDCLNT_E_OUT_OF_ORDER : S_OK;
    }

    if (frames && frames != stream->capture_frames)
    {
        LeaveCriticalSection(&stream->lock);
        return AUDCLNT_E_INVALID_SIZE;
    }

    stream->capture_locked = FALSE;
    if (frames)
    {
        stream->capture_frames = 0;
        stream->padding = stream->capture_ring_frames;
    }
    LeaveCriticalSection(&stream->lock);
    return S_OK;
}

static INT32 read_pcm_sample(const BYTE *data, WORD bits, WORD valid_bits)
{
    UINT32 raw;
    WORD unused_bits;

    if (!valid_bits || valid_bits > bits)
        valid_bits = bits;
    unused_bits = bits - valid_bits;

    switch (bits)
    {
        case 8:
            raw = data[0] & (0xffu << unused_bits);
            return ((INT32)raw - 128) * 0x1000000;
        case 16:
            raw = data[0] | ((UINT32)data[1] << 8);
            raw &= 0xffffu << unused_bits;
            return (INT32)(raw << 16);
        case 24:
            raw = data[0] | ((UINT32)data[1] << 8) |
                  ((UINT32)data[2] << 16);
            raw &= 0xffffffu << unused_bits;
            return (INT32)(raw << 8);
        case 32:
            memcpy(&raw, data, sizeof(raw));
            raw &= 0xffffffffu << unused_bits;
            return (INT32)raw;
        default:
            return 0;
    }
}

static void write_pcm_sample(BYTE *data, WORD bits, WORD valid_bits,
                             INT32 value)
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

static double read_device_sample(const struct audio_stream *stream, const BYTE *data)
{
    float sample;

    if (!stream->engine_float)
        return read_pcm_sample(data, stream->device_format.Format.wBitsPerSample,
                               stream->device_format.Samples.wValidBitsPerSample) / 2147483648.0;

    memcpy(&sample, data, sizeof(sample));
    return sample;
}

static UINT32 convert_capture_frames(struct audio_stream *stream, const BYTE *source, UINT32 source_frames, BYTE *destination, UINT32 destination_capacity)
{
    const WAVEFORMATEX *source_format = &stream->device_format.Format;
    const WAVEFORMATEX *destination_format = &stream->format.Format;
    UINT source_sample_size = render_output_sample_size(stream);
    UINT destination_sample_size = destination_format->wBitsPerSample / 8;
    UINT64 offset = stream->resample_offset;
    UINT32 source_index, destination_frames = 0;
    WORD channel;

    while (offset / destination_format->nSamplesPerSec < source_frames && destination_frames < destination_capacity)
    {
        const BYTE *source_frame;
        BYTE *destination_frame;

        source_index = (UINT32)(offset / destination_format->nSamplesPerSec);
        source_frame = source + source_index * stream->device_frame_size;
        destination_frame = destination + destination_frames * destination_format->nBlockAlign;

        for (channel = 0; channel < destination_format->nChannels; ++channel)
        {
            double sample;

            if (destination_format->nChannels == 1 && source_format->nChannels > 1)
            {
                double total = 0;
                WORD source_channel;

                for (source_channel = 0; source_channel < source_format->nChannels; ++source_channel)
                    total += read_device_sample(stream, source_frame + source_channel * source_sample_size);
                sample = total / source_format->nChannels;
            }
            else
            {
                WORD source_channel = source_format->nChannels == 1 ? 0 : min(channel, source_format->nChannels - 1);
                sample = read_device_sample(stream, source_frame + source_channel * source_sample_size);
            }

            write_stream_sample(&stream->format, stream->client_float,
                                destination_frame + channel * destination_sample_size, sample);
        }

        ++destination_frames;
        offset += source_format->nSamplesPerSec;
    }

    stream->resample_offset = offset - (UINT64)source_frames * destination_format->nSamplesPerSec;
    return destination_frames;
}

static void capture_ring_append(struct audio_stream *stream, const BYTE *frames, UINT32 count)
{
    UINT32 capacity = stream->capture_ring_capacity - stream->capture_frames;
    UINT32 write_frame, first;

    if (count > capacity)
    {
        frames += (SIZE_T)(count - capacity) * stream->frame_size;
        stream->position += count - capacity;
        stream->capture_discontinuity = TRUE;
        count = capacity;
    }
    if (stream->capture_ring_frames + count > capacity)
    {
        UINT32 dropped = stream->capture_ring_frames + count - capacity;

        stream->capture_ring_read_frame = (stream->capture_ring_read_frame + dropped) % stream->capture_ring_capacity;
        stream->capture_ring_frames -= dropped;
        stream->position += dropped;
        stream->capture_discontinuity = TRUE;
    }

    write_frame = (stream->capture_ring_read_frame + stream->capture_ring_frames) % stream->capture_ring_capacity;
    first = min(count, stream->capture_ring_capacity - write_frame);
    memcpy(stream->capture_ring + (SIZE_T)write_frame * stream->frame_size, frames, (SIZE_T)first * stream->frame_size);
    memcpy(stream->capture_ring, frames + (SIZE_T)first * stream->frame_size, (SIZE_T)(count - first) * stream->frame_size);
    stream->capture_ring_frames += count;
    stream->capture_ring_qpc_100ns = query_performance_time_100ns();
    stream->padding = stream->capture_ring_frames + stream->capture_frames;
}

static void signal_capture_packet(struct audio_stream *stream)
{
    if (stream->event && stream->capture_ring_frames >= capture_packet_frames(stream))
        SetEvent(stream->event);
}

static void capture_store_device_frames(struct audio_stream *stream, const BYTE *frames, UINT32 count)
{
    if (stream->capture_sink)
    {
        update_endpoint_gain(stream);
        if (!stream->volume_passthrough &&
            ensure_frame_buffer(&stream->capture_conversion_buffer, &stream->capture_conversion_alloc_frames, count,
                                stream->frame_size))
        {
            memcpy(stream->capture_conversion_buffer, frames, (SIZE_T)count * stream->frame_size);
            apply_render_volume(stream, stream->capture_conversion_buffer, count);
            frames = stream->capture_conversion_buffer;
        }
        reactos_shared_capture_write(stream->capture_sink, frames, count);
        return;
    }
    if (stream->capture_conversion)
    {
        count = convert_capture_frames(stream, frames, count, stream->capture_conversion_buffer,
                                       stream->capture_conversion_alloc_frames);
        frames = stream->capture_conversion_buffer;
    }
    capture_ring_append(stream, frames, count);
}

static void reactos_shared_capture_timer_loop(struct audio_stream *stream)
{
    HANDLE wait_handles[2] = {stream->stop_event, reactos_shared_capture_get_event(stream->shared_capture)};
    struct reactos_shared_capture_read_result result;
    BOOL device_action, appended;
    UINT32 frames;
    DWORD wait;

    while ((wait = WaitForMultipleObjects(2, wait_handles, FALSE, 5)) == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1)
    {
        device_action = FALSE;
        appended = FALSE;
        EnterCriticalSection(&stream->lock);
        if (stream->closing || !stream->started)
        {
            LeaveCriticalSection(&stream->lock);
            break;
        }
        do
        {
            frames = reactos_shared_capture_read(stream->shared_capture, stream->device_buffer, stream->device_period_frames, &result);
            if (result.lost_frames)
                stream->position += result.lost_frames * stream->format.Format.nSamplesPerSec / stream->device_format.Format.nSamplesPerSec;
            if (result.lost_frames || result.discontinuity)
                stream->capture_discontinuity = TRUE;
            if (result.device_action)
                device_action = TRUE;
            if (frames)
            {
                capture_store_device_frames(stream, stream->device_buffer, frames);
                appended = TRUE;
            }
        } while (frames == stream->device_period_frames);
        if (appended)
            signal_capture_packet(stream);
        if (result.invalidated)
        {
            stream->started = FALSE;
            LeaveCriticalSection(&stream->lock);
            reactos_shared_capture_stop(stream->shared_capture);
            if (stream->event)
                SetEvent(stream->event);
            break;
        }
        LeaveCriticalSection(&stream->lock);
        if (device_action)
            reactos_shared_capture_service_device(stream->shared_capture);
    }
}

static void reactos_capture_timer_loop(struct audio_stream *stream)
{
    UINT32 used;
    DWORD error;

    while (stream->magic == REACTOS_MMDEV_MAGIC)
    {
        used = 0;
        if (!stream_io_wait(stream, TRUE, stream->device_buffer, stream->device_period_frames * stream->device_frame_size, &used))
        {
            error = GetLastError();
            if (error == ERROR_OPERATION_ABORTED)
                break;

            WARN("The pin refused a buffer for capture stream, error %lu.\n", error);
            Sleep(10);
            continue;
        }

        EnterCriticalSection(&stream->lock);
        if (stream->closing || !stream->started)
        {
            LeaveCriticalSection(&stream->lock);
            break;
        }
        capture_store_device_frames(stream, stream->device_buffer, used / stream->device_frame_size);
        signal_capture_packet(stream);
        LeaveCriticalSection(&stream->lock);
    }
}

static void reactos_capture_rt_timer_loop(struct audio_stream *stream)
{
    HANDLE waits[2] = { stream->stop_event, stream->rt_event };
    UINT32 device_frame, available, frames, first;
    BOOL appended;

    while (stream->magic == REACTOS_MMDEV_MAGIC)
    {
        if (WaitForMultipleObjects(2, waits, FALSE, 20) == WAIT_OBJECT_0)
            break;

        EnterCriticalSection(&stream->lock);
        if (stream->closing || !stream->started)
        {
            LeaveCriticalSection(&stream->lock);
            break;
        }
        if (!read_wavert_capture_frame(stream, &device_frame))
        {
            LeaveCriticalSection(&stream->lock);
            continue;
        }
        MemoryBarrier();

        available = (device_frame + stream->rt_buffer_frames - stream->rt_capture_frame) % stream->rt_buffer_frames;
        appended = available != 0;
        while (available)
        {
            frames = min(available, stream->device_period_frames);
            first = min(frames, stream->rt_buffer_frames - stream->rt_capture_frame);
            memcpy(stream->device_buffer, stream->rt_buffer + (SIZE_T)stream->rt_capture_frame * stream->device_frame_size,
                   (SIZE_T)first * stream->device_frame_size);
            memcpy(stream->device_buffer + (SIZE_T)first * stream->device_frame_size, stream->rt_buffer,
                   (SIZE_T)(frames - first) * stream->device_frame_size);
            stream->rt_capture_frame = (stream->rt_capture_frame + frames) % stream->rt_buffer_frames;
            capture_store_device_frames(stream, stream->device_buffer, frames);
            available -= frames;
        }
        if (appended)
            signal_capture_packet(stream);
        LeaveCriticalSection(&stream->lock);
    }
}

static void reactos_render_rt_timer_loop(struct audio_stream *stream)
{
    HANDLE wait_handles[2];
    DWORD wait, wait_ms = INFINITE;
    DWORD producer_wait_ms = max(1ULL,
        ((UINT64)stream->rt_period_frames * 1000 +
         stream->device_format.Format.nSamplesPerSec - 1) /
            stream->device_format.Format.nSamplesPerSec);
    DWORD packet_error;
    ULONG packet_number;
    BOOL period_ready;

    wait_handles[0] = stream->stop_event;
    wait_handles[1] = stream->rt_event;
    if (!stream->rt_packet_mode)
        wait_ms = max(1ULL, ((UINT64)stream->rt_period_frames * 1000 +
                            stream->device_format.Format.nSamplesPerSec - 1) /
                           stream->device_format.Format.nSamplesPerSec);
    while (!stream->closing)
    {
        wait = WaitForMultipleObjects(2, wait_handles, FALSE, wait_ms);
        if (wait != WAIT_OBJECT_0 + 1 && wait != WAIT_TIMEOUT)
            break;

        EnterCriticalSection(&stream->lock);
        if (!stream->started)
        {
            LeaveCriticalSection(&stream->lock);
            break;
        }

        if (!stream->rt_packet_mode)
        {
            /* Events can be delayed, lost or coalesced. A bounded wait also
             * recovers a missed wake, but only hardware progress retires data. */
            BOOL advanced = refill_cyclic_period(stream, wait == WAIT_TIMEOUT ? REACTOS_WAVERT_WAKE_TIMEOUT :
                                                                        REACTOS_WAVERT_WAKE_SIGNAL);

            if (stream->rt_wait_ms)
                wait_ms = stream->rt_wait_ms;
            LeaveCriticalSection(&stream->lock);
            if (advanced && stream->event)
                SetEvent(stream->event);
            continue;
        }

        {
            UINT32 completed_frames =
                stream->rt_period_queued_frames[stream->rt_period_index];

            stream->position += stream->rt_period_frames;
            stream->completed_render_frames += completed_frames;
            stream->position_qpc_100ns = query_performance_time_100ns();
            if (stream->padding > completed_frames)
                stream->padding -= completed_frames;
            else
                stream->padding = 0;

            wait = reactos_wavert_wait_for_render_data(
                &stream->lock, stream->stop_event, stream->render_wake_event,
                stream->event, &stream->render_ring_frames,
                stream->rt_period_frames, producer_wait_ms,
                query_performance_time_100ns);
            if (wait == WAIT_OBJECT_0)
            {
                LeaveCriticalSection(&stream->lock);
                break;
            }
            if (wait == WAIT_FAILED)
            {
                packet_error = GetLastError();
                stream->render_error = packet_error;
                LeaveCriticalSection(&stream->lock);
                ERR("Waiting for WaveRT render data failed, error %lu.\n", packet_error);
                if (stream->event)
                    SetEvent(stream->event);
                break;
            }

            if (!stream->started)
            {
                LeaveCriticalSection(&stream->lock);
                break;
            }

            period_ready = fill_wavert_period(stream,
                                              stream->rt_period_index);
            if (!period_ready)
            {
                stream->render_error = ERROR_NOT_ENOUGH_MEMORY;
                ZeroMemory(stream->rt_buffer +
                               (SIZE_T)stream->rt_period_index *
                                   stream->rt_period_frames *
                                   stream->device_frame_size,
                           (SIZE_T)stream->rt_period_frames *
                               stream->device_frame_size);
                MemoryBarrier();
            }

            packet_number = stream->rt_next_packet_number++;
            stream->rt_period_index =
                (stream->rt_period_index + 1) %
                    REACTOS_RT_NOTIFICATION_COUNT;
            stream->rt_refill_ready = TRUE;
        }
        LeaveCriticalSection(&stream->lock);

        if (stream->rt_packet_mode && period_ready &&
            !set_wavert_write_packet(stream, packet_number))
        {
            packet_error = GetLastError();
            EnterCriticalSection(&stream->lock);
            stream->render_error = packet_error ? packet_error :
                                                  ERROR_GEN_FAILURE;
            LeaveCriticalSection(&stream->lock);
            if (stream->event)
                SetEvent(stream->event);
            break;
        }
    }
}

static void reactos_shared_render_timer_loop(struct audio_stream *stream)
{
    HANDLE wait_handles[2] = {stream->stop_event, reactos_shared_render_get_event(stream->shared_render)};
    DWORD wait_ms, wait;

    wait_ms = (DWORD)max(1ULL,
        (UINT64)stream->period_frames * 1000ULL /
            stream->format.Format.nSamplesPerSec);
    while (!stream->closing)
    {
        UINT32 padding;

        wait = WaitForMultipleObjects(2, wait_handles, FALSE, wait_ms);
        if (wait != WAIT_TIMEOUT && wait != WAIT_OBJECT_0 + 1)
            break;
        EnterCriticalSection(&stream->lock);
        if (FAILED(shared_render_pump(stream)) || FAILED(shared_render_client_padding(stream, &padding)))
        {
            LeaveCriticalSection(&stream->lock);
            break;
        }
        if (!stream->started && !stream->event_callback)
        {
            LeaveCriticalSection(&stream->lock);
            break;
        }
        if (stream->event && (!stream->started || (wait == WAIT_OBJECT_0 + 1 && padding < stream->buffer_frames)))
            SetEvent(stream->event);
        LeaveCriticalSection(&stream->lock);
    }
}

static DWORD WINAPI reactos_timer_thread(void *param)
{
    struct audio_stream *stream = param;

    SetThreadDescription(GetCurrentThread(), L"audio_client_timer");

    if (stream->shared_render)
    {
        reactos_shared_render_timer_loop(stream);
        return 0;
    }

    if (stream->shared_capture)
    {
        reactos_shared_capture_timer_loop(stream);
        return 0;
    }

    if (stream->flow == eCapture)
    {
        if (stream->rt_enabled)
            reactos_capture_rt_timer_loop(stream);
        else
            reactos_capture_timer_loop(stream);
        return 0;
    }

    if (stream->rt_enabled)
    {
        reactos_render_rt_timer_loop(stream);
        return 0;
    }

    reactos_render_timer_loop(stream);
    return 0;
}

HRESULT stream_supports_format(const GUID *endpoint, EDataFlow flow, AUDCLNT_SHAREMODE share, const WAVEFORMATEX *format)
{
    WAVEFORMATEXTENSIBLE mix;
    DWORD index;

    if (!endpoint_find_device(endpoint, &flow, &index))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    if (share == AUDCLNT_SHAREMODE_EXCLUSIVE)
        return validate_format(flow, index, format);
    fill_shared_mix_format(flow, index, &mix);
    return shared_render_conversion_supported(format, &mix.Format, FALSE) ? S_OK : AUDCLNT_E_UNSUPPORTED_FORMAT;
}

static void float_mix_format_from_device(WAVEFORMATEXTENSIBLE *fmt)
{
    fmt->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    fmt->Format.wBitsPerSample = 8 * sizeof(float);
    fmt->Format.nBlockAlign = fmt->Format.nChannels * sizeof(float);
    fmt->Format.nAvgBytesPerSec = fmt->Format.nSamplesPerSec * fmt->Format.nBlockAlign;
    fmt->Format.cbSize = sizeof(*fmt) - sizeof(fmt->Format);
    fmt->Samples.wValidBitsPerSample = fmt->Format.wBitsPerSample;
    if (!fmt->dwChannelMask)
        fmt->dwChannelMask = channel_mask_from_count(fmt->Format.nChannels);
    fmt->SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
}

HRESULT stream_get_mix_format(const GUID *endpoint, EDataFlow flow, WAVEFORMATEXTENSIBLE *format)
{
    DWORD index;

    if (!endpoint_find_device(endpoint, &flow, &index))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    fill_shared_mix_format(flow, index, format);
    float_mix_format_from_device(format);
    return S_OK;
}

HRESULT stream_get_periods(const GUID *endpoint, EDataFlow flow, REFERENCE_TIME *normal, REFERENCE_TIME *minimum)
{
    WAVEFORMATEXTENSIBLE mix;
    DWORD index;

    if (!endpoint_find_device(endpoint, &flow, &index))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    fill_mix_format(flow, index, &mix);
    get_packet_periods(flow, index, &mix.Format, normal, minimum);
    return S_OK;
}

HRESULT stream_get_buffer_size(struct audio_stream *stream, UINT32 *frames)
{
    if (capture_stream_invalidated(stream))
        return AUDCLNT_E_DEVICE_INVALIDATED;

    *frames = stream->buffer_frames;
    return S_OK;
}

HRESULT stream_get_latency(struct audio_stream *stream, REFERENCE_TIME *latency)
{
    if (capture_stream_invalidated(stream))
        return AUDCLNT_E_DEVICE_INVALIDATED;

    *latency = stream->latency;
    return S_OK;
}

HRESULT stream_get_padding(struct audio_stream *stream, UINT32 *frames)
{
    if (capture_stream_invalidated(stream))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    if (stream->shared_render)
        return shared_render_client_padding(stream, frames);
    EnterCriticalSection(&stream->lock);
    if (stream->rt_client_writes)
        update_client_position(stream);
    if (stream->rt_client_reads)
        stream->padding = stream->capture_frames || find_client_packet(stream, FALSE) ? stream->rt_period_frames : 0;
    *frames = stream->padding;
    LeaveCriticalSection(&stream->lock);
    return S_OK;
}

HRESULT stream_get_next_packet(struct audio_stream *stream, UINT32 *frames)
{
    if (capture_stream_invalidated(stream))
        return AUDCLNT_E_DEVICE_INVALIDATED;

    EnterCriticalSection(&stream->lock);
    *frames = stream->capture_frames;
    if (!*frames && (stream->rt_client_reads ? find_client_packet(stream, TRUE) :
                                               stream->capture_ring_frames >= capture_packet_frames(stream)))
        *frames = capture_packet_frames(stream);
    LeaveCriticalSection(&stream->lock);
    return S_OK;
}

HRESULT stream_get_frequency(struct audio_stream *stream, UINT64 *frequency)
{
    *frequency = stream->format.Format.nSamplesPerSec;
    if (stream->shared_render || stream->shared_capture)
        *frequency *= stream->format.Format.nBlockAlign;
    return S_OK;
}

HRESULT stream_get_position(struct audio_stream *stream, UINT64 *position, UINT64 *time)
{
    HRESULT hr;

    if (capture_stream_invalidated(stream))
        return AUDCLNT_E_DEVICE_INVALIDATED;

    if (stream->shared_render)
    {
        hr = reactos_shared_render_get_position(stream->shared_render, position, time);
        if (SUCCEEDED(hr))
        {
            UINT64 device_position = *position;
            UINT32 device_rate = stream->device_format.Format.nSamplesPerSec;
            UINT32 client_rate = stream->format.Format.nSamplesPerSec;

            EnterCriticalSection(&stream->lock);
            if (device_position >= stream->render_device_frames)
                *position = stream->render_client_frames;
            else
                *position = (device_position / device_rate) * client_rate + (device_position % device_rate) * client_rate / device_rate;
            if (!stream->started)
            {
                UINT32 padding;

                if (SUCCEEDED(shared_render_client_padding(stream, &padding)))
                    *position = stream->render_client_frames - padding;
            }
            if (*position < stream->position_floor)
                *position = stream->position_floor;
            stream->position_floor = *position;
            *position *= stream->format.Format.nBlockAlign;
            LeaveCriticalSection(&stream->lock);
        }
        return hr;
    }

    if (stream->flow == eCapture && !stream->rt_client_reads)
    {
        EnterCriticalSection(&stream->lock);
        *position = stream->position + stream->capture_ring_frames - stream->capture_clock_base;
        if (stream->shared_capture)
            *position *= stream->format.Format.nBlockAlign;
        if (time)
            *time = query_performance_time_100ns();
        LeaveCriticalSection(&stream->lock);
    }
    else if (stream->rt_enabled)
    {
        EnterCriticalSection(&stream->lock);
        if (is_client_driven(stream))
            update_client_position(stream);
        *position = is_client_driven(stream) ? stream->position_floor : stream->position;
        if (stream->flow == eRender && !stream->rt_client_writes && *position > stream->render_client_frames)
            *position = stream->render_client_frames;
        if (time)
        {
            *time = stream->position_qpc_100ns ?
                stream->position_qpc_100ns :
                query_performance_time_100ns();
        }
        LeaveCriticalSection(&stream->lock);
    }
    else
    {
        *position = query_stream_position(stream);
        if (time)
            *time = query_performance_time_100ns();
    }
    return S_OK;
}

HRESULT stream_set_event(struct audio_stream *stream, HANDLE event)
{
    HANDLE own;
    HRESULT hr;

    if (!stream->event_callback)
        return AUDCLNT_E_EVENTHANDLE_NOT_EXPECTED;
    if (stream->owns_event)
        return E_UNEXPECTED;
    if (!DuplicateHandle(GetCurrentProcess(), event, GetCurrentProcess(), &own, 0, FALSE, DUPLICATE_SAME_ACCESS))
        return last_error_hresult();
    if (is_client_driven(stream) &&
        !set_notification_event(stream, own, KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT))
    {
        hr = last_error_hresult();
        CloseHandle(own);
        return hr;
    }
    stream->event = own;
    stream->owns_event = TRUE;
    /* This one keeps the signals that the client's wait takes, and the stream works without it if the driver has room for one only */
    if (stream->rt_client_reads && (stream->rt_event = CreateEventW(NULL, FALSE, FALSE, NULL)) &&
        !set_notification_event(stream, stream->rt_event, KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT))
    {
        CloseHandle(stream->rt_event);
        stream->rt_event = NULL;
    }
    return S_OK;
}

void stream_set_volumes(struct audio_stream *stream, float master, const float *channels, const float *session)
{
    BOOL passthrough = TRUE;
    WORD channel;

    if (!(master >= 0.0f))
        master = 0.0f;
    else if (master > 1.0f)
        master = 1.0f;

    EnterCriticalSection(&stream->lock);
    for (channel = 0; channel < stream->format.Format.nChannels; ++channel)
    {
        float stream_volume = channels ? channels[channel] : 1.0f;
        float session_volume = session ? session[channel] : 1.0f;
        float volume;

        if (!(stream_volume >= 0.0f))
            stream_volume = 0.0f;
        else if (stream_volume > 1.0f)
            stream_volume = 1.0f;
        if (!(session_volume >= 0.0f))
            session_volume = 0.0f;
        else if (session_volume > 1.0f)
            session_volume = 1.0f;

        volume = master * stream_volume * session_volume;
        stream->channel_volumes[channel] = volume;
        if (volume != 1.0f)
            passthrough = FALSE;
    }
    stream->volume_passthrough = passthrough ||
                                 reactos_is_passthrough_format(&stream->format.Format, NULL);
    LeaveCriticalSection(&stream->lock);
}
