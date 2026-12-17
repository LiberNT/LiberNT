/*
 * ReactOS WDMAUD backend for Wine mmdevapi.
 *
 * Wine 10 delegates mmdevapi to wine*.drv Unix audio backends. ReactOS does
 * not have that backend ABI, so this file maps the mmdevapi backend contract
 * onto the existing WDMAUD/sysaudio stack.
 */

#include <stdarg.h>
#include <errno.h>
#include <math.h>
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
#include "audiopolicy.h"
#include "cfgmgr32.h"
#include "setupapi.h"
#include "ks.h"
#include "ksmedia.h"
#include "interface.h"
#include "wavefmt.h"

#include "wine/debug.h"

#include "mmdevapi_private.h"
#include "reactos_capture_engine.h"
#include "reactos_render_engine.h"
#include "reactos_oem_format.h"
#include "reactos_wavert.h"

WINE_DEFAULT_DEBUG_CHANNEL(mmdevapi);

#define REACTOS_DEVICE_PREFIX "wdmaud:"
#define REACTOS_DEVICE_RENDER "render"
#define REACTOS_DEVICE_CAPTURE "capture"
#define REACTOS_DEVICE_LOOPBACK "loopback"
#define REACTOS_MMDEV_MAGIC 0x524d4d44
#define REACTOS_DEFAULT_PERIOD 100000
#define REACTOS_MIN_PERIOD 30000
#define REACTOS_DEFAULT_BUFFER_FRAMES 4096
#define REACTOS_SHARED_BUFFER_MARGIN 20000
#define REACTOS_MAX_PACKET_ALIGNMENT 0x1ff
#define REACTOS_RENDER_PACKET_COUNT 16

#if defined(WOW64_I386_RUNTIME)
/* PortCls is native ARM64, so pointer-sized WaveRT properties use its ABI. */
typedef struct
{
    KSPROPERTY Property;
    ULONGLONG BaseAddress;
    ULONG RequestedBufferSize;
    ULONG NotificationCount;
} REACTOS_KSRTAUDIO_BUFFER_PROPERTY;

typedef struct
{
    ULONGLONG BufferAddress;
    ULONG ActualBufferSize;
    BOOL CallMemoryBarrier;
} REACTOS_KSRTAUDIO_BUFFER;

typedef struct
{
    KSPROPERTY Property;
    ULONGLONG NotificationEvent;
} REACTOS_KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY;

C_ASSERT(FIELD_OFFSET(REACTOS_KSRTAUDIO_BUFFER_PROPERTY, BaseAddress) == 24);
C_ASSERT(sizeof(REACTOS_KSRTAUDIO_BUFFER_PROPERTY) == 40);
C_ASSERT(sizeof(REACTOS_KSRTAUDIO_BUFFER) == 16);
C_ASSERT(sizeof(REACTOS_KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY) == 32);
#else
typedef KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION REACTOS_KSRTAUDIO_BUFFER_PROPERTY;
typedef KSRTAUDIO_BUFFER REACTOS_KSRTAUDIO_BUFFER;
typedef KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY REACTOS_KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY;
#endif

struct reactos_render_packet
{
    WDMAUD_DEVICE_INFO info;
    OVERLAPPED overlapped;
    BYTE *data;
    UINT32 capacity_frames;
    UINT32 client_frames;
    UINT32 device_frames;
    BOOL pending;
};

struct reactos_stream
{
    DWORD magic;
    volatile LONG closing;
    EDataFlow flow;
    SOUND_DEVICE_TYPE type;
    DWORD index;
    HANDLE pin;
    HANDLE user_pin;
    HANDLE io_handle;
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
    BOOL rt_client_writes;
    UINT32 rt_write_period;
    UINT32 rt_locked_period;
    UINT32 rt_dma_offset;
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

static HANDLE wdmaud_handle = INVALID_HANDLE_VALUE;
static WCHAR wdmaud_path[MAX_PATH];

static DWORD WINAPI reactos_timer_thread(void *param);

static const GUID wdmaud_category = {STATIC_KSCATEGORY_WDMAUD};
static const GUID rt_audio_property_set = {STATIC_KSPROPSETID_RtAudio};
static const GUID audio_property_set = {STATIC_KSPROPSETID_Audio};
static const GUID topology_property_set = {STATIC_KSPROPSETID_Topology};
static const GUID volume_node_type = {STATIC_KSNODETYPE_VOLUME};
static const GUID mute_node_type = {STATIC_KSNODETYPE_MUTE};

static struct reactos_stream *stream_from_handle(stream_handle handle)
{
    struct reactos_stream *stream = (struct reactos_stream *)(ULONG_PTR)handle;

    if (!stream || stream->magic != REACTOS_MMDEV_MAGIC)
        return NULL;

    return stream;
}

static BOOL wdmaud_ioctl(DWORD ioctl, WDMAUD_DEVICE_INFO *info)
{
    DWORD returned;

    if (wdmaud_handle == INVALID_HANDLE_VALUE)
        return FALSE;

    return DeviceIoControl(wdmaud_handle, ioctl, info, sizeof(*info), info,
                           sizeof(*info), &returned, NULL);
}

static BOOL open_wdmaud(void)
{
    HDEVINFO devinfo;
    SP_DEVICE_INTERFACE_DATA iface;
    SP_DEVINFO_DATA device;
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail;
    WCHAR *path;
    DWORD detail_size;
    BOOL ret = FALSE;

    if (wdmaud_handle != INVALID_HANDLE_VALUE)
        return TRUE;

    devinfo = SetupDiGetClassDevsW(&wdmaud_category, NULL, NULL,
                                   DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (devinfo == INVALID_HANDLE_VALUE)
    {
        WARN("SetupDiGetClassDevsW(KSCATEGORY_WDMAUD) failed, error %lu.\n", GetLastError());
        return FALSE;
    }

    iface.cbSize = sizeof(iface);
    device.cbSize = sizeof(device);
    if (!SetupDiEnumDeviceInterfaces(devinfo, NULL, &wdmaud_category, 0, &iface))
    {
        WARN("SetupDiEnumDeviceInterfaces(KSCATEGORY_WDMAUD) failed, error %lu.\n", GetLastError());
        goto done;
    }

    detail_size = sizeof(*detail) + MAX_PATH * sizeof(WCHAR);
    detail = malloc(detail_size);
    if (!detail)
        goto done;

    detail->cbSize = sizeof(*detail);
    if (!SetupDiGetDeviceInterfaceDetailW(devinfo, &iface, detail, detail_size,
                                          NULL, &device))
    {
        WARN("SetupDiGetDeviceInterfaceDetailW(KSCATEGORY_WDMAUD) failed, error %lu.\n", GetLastError());
        free(detail);
        goto done;
    }

    path = detail->DevicePath;
    if (path[0] == L'\\' && path[1] == L'?')
        path[1] = L'\\';

    wdmaud_handle = CreateFileW(path, GENERIC_READ | GENERIC_WRITE,
                                0, NULL, OPEN_EXISTING, 0, NULL);
    if (wdmaud_handle == INVALID_HANDLE_VALUE)
    {
        WARN("Failed to open WDMAUD interface %s, error %lu.\n",
             wine_dbgstr_w(path), GetLastError());
    }
    else
    {
        lstrcpynW(wdmaud_path, path, sizeof(wdmaud_path) / sizeof(wdmaud_path[0]));
        ret = TRUE;
    }

    free(detail);

done:
    SetupDiDestroyDeviceInfoList(devinfo);
    return ret;
}

static void close_wdmaud(void)
{
    if (wdmaud_handle != INVALID_HANDLE_VALUE)
    {
        CloseHandle(wdmaud_handle);
        wdmaud_handle = INVALID_HANDLE_VALUE;
    }
}

static SOUND_DEVICE_TYPE device_type_from_flow(EDataFlow flow)
{
    return flow == eCapture ? WAVE_IN_DEVICE_TYPE : WAVE_OUT_DEVICE_TYPE;
}

static BOOL is_loopback_device_name(const char *device)
{
    size_t prefix = strlen(REACTOS_DEVICE_PREFIX);

    return device && !strncmp(device, REACTOS_DEVICE_PREFIX, prefix) &&
           !strncmp(device + prefix, REACTOS_DEVICE_LOOPBACK ":", strlen(REACTOS_DEVICE_LOOPBACK) + 1);
}

static BOOL parse_device_name(const char *device, EDataFlow *flow, DWORD *index)
{
    const char *kind, *index_string;
    char *end;
    unsigned long value;

    if (!device || strncmp(device, REACTOS_DEVICE_PREFIX, strlen(REACTOS_DEVICE_PREFIX)))
        return FALSE;

    kind = device + strlen(REACTOS_DEVICE_PREFIX);
    if (!strncmp(kind, REACTOS_DEVICE_RENDER ":", strlen(REACTOS_DEVICE_RENDER) + 1))
    {
        *flow = eRender;
        index_string = kind + strlen(REACTOS_DEVICE_RENDER) + 1;
    }
    else if (!strncmp(kind, REACTOS_DEVICE_CAPTURE ":", strlen(REACTOS_DEVICE_CAPTURE) + 1))
    {
        *flow = eCapture;
        index_string = kind + strlen(REACTOS_DEVICE_CAPTURE) + 1;
    }
    else if (is_loopback_device_name(device))
    {
        *flow = eRender;
        index_string = kind + strlen(REACTOS_DEVICE_LOOPBACK) + 1;
    }
    else
    {
        return FALSE;
    }

    errno = 0;
    value = strtoul(index_string, &end, 10);
    if (*index_string == '\0' || *end != '\0' || errno == ERANGE ||
        value > MAXDWORD)
        return FALSE;

    *index = value;
    return TRUE;
}

static HRESULT wdmaud_error_hresult(void)
{
    DWORD error = GetLastError();

    return HRESULT_FROM_WIN32(error ? error : ERROR_GEN_FAILURE);
}

static HRESULT wave_connector(EDataFlow flow, DWORD index, WCHAR **path, ULONG *pin)
{
    WDMAUD_DEVICE_INFO info;
    WCHAR *buffer;
    ULONG size;

    assert(path && pin);
    *path = NULL;
    *pin = ~0u;

    if (!open_wdmaud())
        return AUDCLNT_E_DEVICE_INVALIDATED;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = device_type_from_flow(flow);
    info.DeviceIndex = index;
    if (!wdmaud_ioctl(IOCTL_GETWAVECONNECTOR, &info))
        return GetLastError() == ERROR_NOT_FOUND ? E_NOTFOUND : wdmaud_error_hresult();

    size = info.u.Connector.DeviceInterfaceStringSize;
    if (size < sizeof(WCHAR) || size % sizeof(WCHAR))
        return E_UNEXPECTED;
    if (!(buffer = malloc(size)))
        return E_OUTOFMEMORY;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = device_type_from_flow(flow);
    info.DeviceIndex = index;
    info.u.Connector.DeviceInterfaceString = buffer;
    info.u.Connector.DeviceInterfaceStringSize = size;
    if (!wdmaud_ioctl(IOCTL_GETWAVECONNECTOR, &info))
    {
        free(buffer);
        return wdmaud_error_hresult();
    }

    buffer[size / sizeof(WCHAR) - 1] = 0;
    assert(info.u.Connector.PinId != ~0u);
    *path = buffer;
    *pin = info.u.Connector.PinId;
    return S_OK;
}

HRESULT reactos_wave_connector(const GUID *guid, WCHAR **path, ULONG *pin)
{
    EDataFlow flow;
    DWORD index;
    char *device;

    if (!guid || !path || !pin)
        return E_POINTER;
    *path = NULL;
    *pin = ~0u;

    if (!get_device_name_from_guid(guid, &device, &flow))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    if (!parse_device_name(device, &flow, &index) || is_loopback_device_name(device))
    {
        free(device);
        return E_NOTFOUND;
    }
    free(device);
    return wave_connector(flow, index, path, pin);
}

static BOOL topology_property(HANDLE filter, void *request, ULONG request_size, void *data, ULONG data_size,
                              ULONG *returned);

struct connector_traits
{
    EndpointFormFactor form_factor;
    BOOL jack_detect;
};

static const struct
{
    GUID category;
    EndpointFormFactor form_factor;
} category_form_factors[] =
{
    {{STATIC_KSNODETYPE_SPEAKER}, Speakers},
    {{STATIC_KSNODETYPE_DESKTOP_SPEAKER}, Speakers},
    {{STATIC_KSNODETYPE_ROOM_SPEAKER}, Speakers},
    {{STATIC_KSNODETYPE_COMMUNICATION_SPEAKER}, Speakers},
    {{STATIC_KSNODETYPE_LINE_CONNECTOR}, LineLevel},
    {{STATIC_KSNODETYPE_HEADPHONES}, Headphones},
    {{STATIC_KSNODETYPE_HEAD_MOUNTED_DISPLAY_AUDIO}, Headphones},
    {{STATIC_KSNODETYPE_MICROPHONE}, Microphone},
    {{STATIC_KSNODETYPE_DESKTOP_MICROPHONE}, Microphone},
    {{STATIC_KSNODETYPE_PERSONAL_MICROPHONE}, Microphone},
    {{STATIC_KSNODETYPE_OMNI_DIRECTIONAL_MICROPHONE}, Microphone},
    {{STATIC_KSNODETYPE_MICROPHONE_ARRAY}, Microphone},
    {{STATIC_KSNODETYPE_PROCESSING_MICROPHONE_ARRAY}, Microphone},
    {{STATIC_KSNODETYPE_HEADSET}, Headset},
    {{STATIC_KSNODETYPE_HANDSET}, Handset},
    {{STATIC_KSNODETYPE_SPEAKERPHONE_NO_ECHO_REDUCTION}, Handset},
    {{STATIC_KSNODETYPE_ECHO_SUPPRESSING_SPEAKERPHONE}, Handset},
    {{STATIC_KSNODETYPE_ECHO_CANCELING_SPEAKERPHONE}, Handset},
    {{STATIC_KSNODETYPE_SPDIF_INTERFACE}, SPDIF},
    {{0xd1b9cc2a, 0xf519, 0x417f, {0x91, 0xc9, 0x55, 0xfa, 0x65, 0x48, 0x10, 0x01}}, DigitalAudioDisplayDevice},
    {{0xe47e4031, 0x3ea6, 0x418d, {0x8f, 0x9b, 0xb7, 0x38, 0x43, 0xcc, 0xba, 0x97}}, DigitalAudioDisplayDevice},
};

static EndpointFormFactor form_factor_from_category(EDataFlow flow, const GUID *category)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(category_form_factors); i++)
    {
        if (IsEqualGUID(category, &category_form_factors[i].category))
            return category_form_factors[i].form_factor;
    }
    return flow == eCapture ? Microphone : Speakers;
}

static void query_connector_traits(EDataFlow flow, DWORD index, struct connector_traits *traits)
{
    static const GUID pin_property_set = {STATIC_KSPROPSETID_Pin};
    static const GUID jack_property_set = {STATIC_KSPROPSETID_Jack};
    BYTE jack[sizeof(KSMULTIPLE_ITEM) + 4 * sizeof(KSJACK_DESCRIPTION2)];
    KSMULTIPLE_ITEM *items = (KSMULTIPLE_ITEM *)jack;
    KSJACK_DESCRIPTION2 *descriptions = (KSJACK_DESCRIPTION2 *)(items + 1);
    GUID category;
    KSP_PIN request;
    HANDLE filter;
    WCHAR *path;
    ULONG pin, returned, i;

    traits->form_factor = flow == eCapture ? Microphone : Speakers;
    traits->jack_detect = FALSE;
    if (FAILED(wave_connector(flow, index, &path, &pin)))
        return;
    filter = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(path);
    if (filter == INVALID_HANDLE_VALUE)
        return;

    ZeroMemory(&request, sizeof(request));
    request.Property.Set = pin_property_set;
    request.Property.Id = KSPROPERTY_PIN_CATEGORY;
    request.Property.Flags = KSPROPERTY_TYPE_GET;
    request.PinId = pin;
    if (topology_property(filter, &request, sizeof(request), &category, sizeof(category), &returned) &&
        returned == sizeof(category))
        traits->form_factor = form_factor_from_category(flow, &category);

    request.Property.Set = jack_property_set;
    request.Property.Id = KSPROPERTY_JACK_DESCRIPTION2;
    if (topology_property(filter, &request, sizeof(request), jack, sizeof(jack), &returned) &&
        returned >= sizeof(*items) && items->Size <= returned &&
        items->Count <= (items->Size - sizeof(*items)) / sizeof(*descriptions))
    {
        for (i = 0; i < items->Count; i++)
        {
            if (descriptions[i].JackCapabilities & JACKDESC2_PRESENCE_DETECT_CAPABILITY)
                traits->jack_detect = TRUE;
        }
    }
    CloseHandle(filter);
}

static UINT query_device_count(EDataFlow flow);

struct jack_watch
{
    HANDLE filter;
    KSEVENTDATA data;
    HCMNOTIFICATION notify;
};

static void release_jack_watch_filter(struct jack_watch *watch)
{
    HANDLE filter = InterlockedExchangePointer(&watch->filter, NULL);
    DWORD bytes;

    if (!filter)
        return;
    DeviceIoControl(filter, IOCTL_KS_DISABLE_EVENT, &watch->data, sizeof(watch->data), NULL, 0, &bytes, NULL);
    CloseHandle(filter);
}

static DWORD CALLBACK jack_filter_changed(HCMNOTIFICATION notify, void *context, CM_NOTIFY_ACTION action,
                                          CM_NOTIFY_EVENT_DATA *data, DWORD size)
{
    struct jack_watch *watch = context;

    if (action == CM_NOTIFY_ACTION_DEVICEQUERYREMOVE)
        release_jack_watch_filter(watch);
    else if (action == CM_NOTIFY_ACTION_DEVICEQUERYREMOVEFAILED || action == CM_NOTIFY_ACTION_DEVICEREMOVECOMPLETE)
        SetEvent(watch->data.EventHandle.Event);
    return ERROR_SUCCESS;
}

static BOOL watch_jack_filter_removal(struct jack_watch *watch)
{
    CM_NOTIFY_FILTER filter;

    ZeroMemory(&filter, sizeof(filter));
    filter.cbSize = sizeof(filter);
    filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE;
    filter.u.DeviceHandle.hTarget = watch->filter;
    return CM_Register_Notification(&filter, watch, jack_filter_changed, &watch->notify) == CR_SUCCESS;
}

static UINT add_jack_watches(EDataFlow flow, struct jack_watch *watches, UINT count, UINT max)
{
    static const GUID pincaps_event_set = {STATIC_KSEVENTSETID_PinCapsChange};
    UINT devices = query_device_count(flow), i;
    struct jack_watch *watch;
    KSE_PIN request;
    WCHAR *path;
    ULONG pin;
    DWORD bytes;

    for (i = 0; i < devices && count < max; i++)
    {
        if (FAILED(wave_connector(flow, i, &path, &pin)))
            continue;
        watch = &watches[count];
        watch->filter = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, NULL);
        free(path);
        if (watch->filter == INVALID_HANDLE_VALUE)
            continue;

        ZeroMemory(&request, sizeof(request));
        request.Event.Set = pincaps_event_set;
        request.Event.Id = KSEVENT_PINCAPS_JACKINFOCHANGE;
        request.Event.Flags = KSEVENT_TYPE_ENABLE;
        request.PinId = pin;
        ZeroMemory(&watch->data, sizeof(watch->data));
        watch->data.NotificationType = KSEVENTF_EVENT_HANDLE;
        watch->data.EventHandle.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
        watch->notify = NULL;
        if (!watch->data.EventHandle.Event ||
            !DeviceIoControl(watch->filter, IOCTL_KS_ENABLE_EVENT, &request, sizeof(request), &watch->data,
                             sizeof(watch->data), &bytes, NULL))
        {
            if (watch->data.EventHandle.Event)
                CloseHandle(watch->data.EventHandle.Event);
            CloseHandle(watch->filter);
            continue;
        }
        if (!watch_jack_filter_removal(watch))
        {
            release_jack_watch_filter(watch);
            CloseHandle(watch->data.EventHandle.Event);
            continue;
        }
        count++;
    }
    return count;
}

static const GUID audio_interface_category = {STATIC_KSCATEGORY_AUDIO};
static HANDLE audio_interface_event;
static HCMNOTIFICATION audio_interface_notify;

static DWORD CALLBACK audio_interface_changed(HCMNOTIFICATION notify, void *context, CM_NOTIFY_ACTION action,
                                              CM_NOTIFY_EVENT_DATA *data, DWORD size)
{
    if (action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL || action == CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL)
        SetEvent(context);
    return ERROR_SUCCESS;
}

static BOOL watch_audio_interfaces(void)
{
    CM_NOTIFY_FILTER filter;
    HANDLE event;

    if (audio_interface_event)
        return TRUE;
    if (!(event = CreateEventW(NULL, FALSE, FALSE, NULL)))
        return FALSE;
    ZeroMemory(&filter, sizeof(filter));
    filter.cbSize = sizeof(filter);
    filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    filter.u.DeviceInterface.ClassGuid = audio_interface_category;
    if (CM_Register_Notification(&filter, event, audio_interface_changed, &audio_interface_notify) != CR_SUCCESS)
    {
        CloseHandle(event);
        return FALSE;
    }
    audio_interface_event = event;
    return TRUE;
}

/* Blocks until an audio device arrives or leaves, or a jack of any endpoint reports a change of its information */
HRESULT reactos_wait_endpoint_change(void)
{
    struct jack_watch watches[MAXIMUM_WAIT_OBJECTS - 1];
    HANDLE events[MAXIMUM_WAIT_OBJECTS];
    UINT count, waits, i;
    DWORD wait;

    if (!open_wdmaud())
        return AUDCLNT_E_DEVICE_INVALIDATED;

    count = add_jack_watches(eRender, watches, 0, ARRAY_SIZE(watches));
    count = add_jack_watches(eCapture, watches, count, ARRAY_SIZE(watches));

    for (i = 0; i < count; i++)
        events[i] = watches[i].data.EventHandle.Event;
    waits = count;
    if (watch_audio_interfaces())
        events[waits++] = audio_interface_event;
    if (!waits)
        return E_NOTIMPL;
    wait = WaitForMultipleObjects(waits, events, FALSE, INFINITE);

    for (i = 0; i < count; i++)
    {
        CM_Unregister_Notification(watches[i].notify);
        release_jack_watch_filter(&watches[i]);
        CloseHandle(watches[i].data.EventHandle.Event);
    }
    return wait < WAIT_OBJECT_0 + waits ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

static unsigned int render_form_factor_rank(EndpointFormFactor form_factor)
{
    switch (form_factor)
    {
        case Headphones:
        case Headset:
            return 5;
        case Speakers:
            return 4;
        case LineLevel:
            return 3;
        case DigitalAudioDisplayDevice:
            return 2;
        case SPDIF:
            return 1;
        default:
            return 0;
    }
}

static unsigned int endpoint_rank(EDataFlow flow, const struct connector_traits *traits)
{
    unsigned int rank = traits->jack_detect ? 0x100 : 0;

    /* TODO: rank capture endpoints by the capture form factor order */
    /* TODO: rank equal endpoints by bus type, general location and geometric location */
    if (flow == eRender)
        rank |= render_form_factor_rank(traits->form_factor);
    return rank;
}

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

static BOOL fill_mix_format(const char *device, EDataFlow flow, WAVEFORMATEXTENSIBLE *fmt);

static HRESULT query_volume_range(HANDLE filter, struct reactos_endpoint_volume_state *state)
{
    BYTE buffer[sizeof(KSPROPERTY_DESCRIPTION) + sizeof(KSPROPERTY_MEMBERSHEADER) + 8 * sizeof(KSPROPERTY_STEPPING_LONG)];
    KSPROPERTY_DESCRIPTION *desc = (KSPROPERTY_DESCRIPTION *)buffer;
    KSPROPERTY_MEMBERSHEADER *members = (KSPROPERTY_MEMBERSHEADER *)(desc + 1);
    KSPROPERTY_STEPPING_LONG *range = (KSPROPERTY_STEPPING_LONG *)(members + 1);
    ULONG returned = 0;

    if (!node_property(filter, state->volume_node, KSPROPERTY_AUDIO_VOLUMELEVEL, KSPROPERTY_TYPE_BASICSUPPORT, 0,
                       buffer, sizeof(buffer), &returned))
        return wdmaud_error_hresult();
    if (returned < sizeof(*desc) + sizeof(*members) + sizeof(*range) || !desc->MembersListCount ||
        members->MembersSize != sizeof(*range) || !members->MembersCount ||
        !(members->MembersFlags & KSPROPERTY_MEMBER_STEPPEDRANGES) ||
        range->Bounds.SignedMinimum >= range->Bounds.SignedMaximum || range->SteppingDelta <= 0)
        return E_UNEXPECTED;

    state->channel_count = (members->Flags & KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL) ? members->MembersCount : 1;
    state->min_db = range->Bounds.SignedMinimum / 65536.0f;
    state->max_db = range->Bounds.SignedMaximum / 65536.0f;
    state->increment_db = range->SteppingDelta / 65536.0f;
    return S_OK;
}

HRESULT reactos_endpoint_volume_initialize(
    const GUID *guid, struct reactos_endpoint_volume_state *state)
{
    KSMULTIPLE_ITEM *nodes = NULL, *connections = NULL;
    WAVEFORMATEXTENSIBLE mix;
    EDataFlow flow;
    HANDLE filter;
    char *device;
    ULONG pin;
    BOOL mute;
    HRESULT hr;

    if (!guid || !state)
        return E_POINTER;

    ZeroMemory(state, sizeof(*state));
    if (!get_device_name_from_guid(guid, &device, &flow))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    fill_mix_format(device, flow, &mix);
    free(device);
    if (FAILED(hr = reactos_wave_connector(guid, &state->path, &pin)))
        return hr == E_NOTFOUND ? E_NOINTERFACE : hr;
    if (state->path[0] == '\\' && state->path[1] == '?' && state->path[2] == '?' && state->path[3] == '\\')
        state->path[1] = '\\';
    /* No handle stays open on the filter: one would keep its device from being removed */
    filter = open_volume_filter(state);
    if (filter == INVALID_HANDLE_VALUE)
    {
        hr = wdmaud_error_hresult();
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
                            node_property(filter, state->mute_node, KSPROPERTY_AUDIO_MUTE, KSPROPERTY_TYPE_GET, 0,
                                          &mute, sizeof(mute), NULL);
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
        return wdmaud_error_hresult();
    for (i = 0; i < count; ++i)
    {
        if (!node_property(filter, state->volume_node, KSPROPERTY_AUDIO_VOLUMELEVEL, KSPROPERTY_TYPE_GET, i,
                           &level, sizeof(level), NULL))
        {
            hr = wdmaud_error_hresult();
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
        return wdmaud_error_hresult();
    for (i = 0; i < count; ++i)
    {
        level = (LONG)(levels[i] * 65536.0f);
        if (!node_property(filter, state->volume_node, KSPROPERTY_AUDIO_VOLUMELEVEL, KSPROPERTY_TYPE_SET, i,
                           &level, sizeof(level), NULL))
        {
            hr = wdmaud_error_hresult();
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
        return wdmaud_error_hresult();
    if (node_property(filter, state->mute_node, KSPROPERTY_AUDIO_MUTE, KSPROPERTY_TYPE_GET, 0,
                      &value, sizeof(value), NULL))
        *mute = value ? TRUE : FALSE;
    else
        hr = wdmaud_error_hresult();
    CloseHandle(filter);
    return hr;
}

HRESULT reactos_endpoint_mute_set(
    const struct reactos_endpoint_volume_state *state, BOOL mute)
{
    BOOL value = mute ? TRUE : FALSE;
    HRESULT hr = S_OK;
    HANDLE filter;
    UINT channel;

    if (!state)
        return E_POINTER;
    if (!state->mute_supported)
        return reactos_software_volume_set(state->software, NULL, 0, &value);
    if ((filter = open_volume_filter(state)) == INVALID_HANDLE_VALUE)
        return wdmaud_error_hresult();
    if (!node_property(filter, state->mute_node, KSPROPERTY_AUDIO_MUTE, KSPROPERTY_TYPE_SET, -1,
                       &value, sizeof(value), NULL))
    {
        /* USB audio takes one channel at a time, and only the first one when the device has a single mute control */
        if (!node_property(filter, state->mute_node, KSPROPERTY_AUDIO_MUTE, KSPROPERTY_TYPE_SET, 0,
                           &value, sizeof(value), NULL))
            hr = wdmaud_error_hresult();
        for (channel = 1; SUCCEEDED(hr) && channel < state->channel_count; ++channel)
            node_property(filter, state->mute_node, KSPROPERTY_AUDIO_MUTE, KSPROPERTY_TYPE_SET, channel,
                          &value, sizeof(value), NULL);
    }
    CloseHandle(filter);
    return hr;
}

static void format_device_name(EDataFlow flow, DWORD index, char *buffer, size_t size)
{
    const char *kind = flow == eCapture ? REACTOS_DEVICE_CAPTURE : REACTOS_DEVICE_RENDER;

    snprintf(buffer, size, REACTOS_DEVICE_PREFIX "%s:%lu", kind, index);
}

static UINT query_device_count(EDataFlow flow)
{
    WDMAUD_DEVICE_INFO info;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = device_type_from_flow(flow);

    if (!wdmaud_ioctl(IOCTL_GETNUMDEVS_TYPE, &info))
    {
        WARN("IOCTL_GETNUMDEVS_TYPE failed for flow %u, error %lu.\n", flow, GetLastError());
        return 0;
    }

    return info.DeviceCount;
}

static BOOL query_device_caps(EDataFlow flow, DWORD index, WDMAUD_DEVICE_INFO *info)
{
    ZeroMemory(info, sizeof(*info));
    info->DeviceType = device_type_from_flow(flow);
    info->DeviceIndex = index;

    if (!wdmaud_ioctl(IOCTL_GETCAPABILITIES, info))
    {
        WARN("IOCTL_GETCAPABILITIES failed for flow %u index %lu, error %lu.\n",
             flow, index, GetLastError());
        return FALSE;
    }

    return TRUE;
}

static BOOL query_preferred_wave_format(EDataFlow flow, DWORD index,
                                        WAVEFORMATEXTENSIBLE *format)
{
    WDMAUD_DEVICE_INFO info;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = device_type_from_flow(flow);
    info.DeviceIndex = index;

    if (!wdmaud_ioctl(IOCTL_GETPREFERRED_WAVE_FORMAT, &info))
        return FALSE;

    *format = info.u.WaveFormatExtensible;
    return TRUE;
}

static DWORD query_endpoint_state(EDataFlow flow, DWORD index)
{
    WDMAUD_DEVICE_INFO info;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = device_type_from_flow(flow);
    info.DeviceIndex = index;

    if (!wdmaud_ioctl(IOCTL_GETENDPOINT_STATE, &info))
        return WDMAUD_ENDPOINT_STATE_NOTPRESENT;

    if (info.u.EndpointState != WDMAUD_ENDPOINT_STATE_ACTIVE &&
        info.u.EndpointState != WDMAUD_ENDPOINT_STATE_DISABLED &&
        info.u.EndpointState != WDMAUD_ENDPOINT_STATE_NOTPRESENT &&
        info.u.EndpointState != WDMAUD_ENDPOINT_STATE_UNPLUGGED)
    {
        return WDMAUD_ENDPOINT_STATE_NOTPRESENT;
    }

    return info.u.EndpointState;
}

static void get_device_display_name(EDataFlow flow, DWORD index, WCHAR *name, UINT name_len)
{
    WDMAUD_DEVICE_INFO caps;
    const WCHAR *caps_name = NULL;

    if (query_device_caps(flow, index, &caps))
    {
        if (flow == eCapture)
            caps_name = caps.u.WaveInCaps.szPname;
        else
            caps_name = caps.u.WaveOutCaps.szPname;
    }

    if (caps_name && caps_name[0])
        lstrcpynW(name, caps_name, name_len);
    else if (flow == eCapture)
        swprintf(name, name_len, L"ReactOS WDMAUD Capture %lu", index);
    else
        swprintf(name, name_len, L"ReactOS WDMAUD Render %lu", index);
}

static unsigned int align_uint(unsigned int value, unsigned int align)
{
    return (value + align - 1) & ~(align - 1);
}

static void fill_endpoint_ids(struct get_endpoint_ids_params *params)
{
    static const unsigned int name_chars = MAXPNAMELEN + 40;
    UINT count = query_device_count(params->flow);
    unsigned int needed, i, best_rank = 0;
    BYTE *base;

    needed = count * sizeof(*params->endpoints);
    for (i = 0; i < count; ++i)
    {
        needed = align_uint(needed, sizeof(WCHAR));
        needed += name_chars * sizeof(WCHAR);
        needed += 32;
    }

    if (params->size < needed)
    {
        params->size = needed;
        params->num = count;
        params->default_idx = ~0u;
        params->result = HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        return;
    }

    params->num = count;
    params->default_idx = ~0u;
    params->result = S_OK;

    if (!count)
        return;

    base = (BYTE *)params->endpoints;
    needed = count * sizeof(*params->endpoints);

    for (i = 0; i < count; ++i)
    {
        WCHAR *wide_name;
        char *device_name;

        needed = align_uint(needed, sizeof(WCHAR));
        params->endpoints[i].name = needed;
        wide_name = (WCHAR *)(base + needed);
        get_device_display_name(params->flow, i, wide_name, name_chars);
        needed += name_chars * sizeof(WCHAR);

        params->endpoints[i].device = needed;
        device_name = (char *)(base + needed);
        format_device_name(params->flow, i, device_name, 32);
        needed += 32;

        params->endpoints[i].state = query_endpoint_state(params->flow, i);
        if (params->endpoints[i].state == WDMAUD_ENDPOINT_STATE_ACTIVE)
        {
            struct connector_traits traits;
            unsigned int rank;

            query_connector_traits(params->flow, i, &traits);
            rank = endpoint_rank(params->flow, &traits);
            if (params->default_idx == ~0u || rank > best_rank)
            {
                params->default_idx = i;
                best_rank = rank;
            }
        }
    }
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

static void copy_wdmaud_format(WAVEFORMATEXTENSIBLE *dst, const WAVEFORMATEX *src);
static HRESULT validate_pcm_format(const WAVEFORMATEX *fmt);
static BOOL pin_accepts_format(EDataFlow flow, DWORD index, const WAVEFORMATEX *fmt);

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
    /* wdmaud gives the kernel's form of the path, SetupAPI takes the Win32 form alone */
    if (!wcsncmp(path, L"\\??\\", 4))
        path[1] = '\\';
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
        size = ARRAY_SIZE(name);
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
        found = SUCCEEDED(validate_pcm_format(&oem.Format)) && pin_accepts_format(flow, index, &oem.Format);
        if (!found)
            WARN("The device does not take the driver's default of %lu Hz, %u bits.\n", oem.Format.nSamplesPerSec, oem.Format.wBitsPerSample);
    }
    if (endpoints)
        RegCloseKey(endpoints);
    if (parameters != INVALID_HANDLE_VALUE)
        RegCloseKey(parameters);
    free(path);
    if (found)
        copy_wdmaud_format(format, &oem.Format);
    return found;
}

static void fill_driver_format(EDataFlow flow, DWORD index, WAVEFORMATEXTENSIBLE *fmt)
{
    WDMAUD_DEVICE_INFO caps;
    DWORD formats = 0, preferred;
    DWORD samples_per_sec = 48000;
    WORD bits_per_sample = 16, channels = 2;

    if (query_device_caps(flow, index, &caps))
    {
        if (flow == eCapture && caps.u.WaveInCaps.wChannels)
        {
            channels = caps.u.WaveInCaps.wChannels;
            formats = caps.u.WaveInCaps.dwFormats;
        }
        else if (flow == eRender && caps.u.WaveOutCaps.wChannels)
        {
            channels = caps.u.WaveOutCaps.wChannels;
            formats = caps.u.WaveOutCaps.dwFormats;
        }
    }

    if (query_oem_format(flow, index, fmt))
        return;

    /* Win11 opens capture endpoints at 44.1 kHz and render endpoints at 48 kHz when the pin admits both */
    if (flow == eCapture && (formats & WAVE_FORMAT_4S16))
        preferred = WAVE_FORMAT_4S16;
    else
        preferred = RosSoundChooseBestLegacyFormat(formats);
    if (preferred)
        RosSoundLegacyFlagToWaveFormatFields(preferred, &samples_per_sec, &bits_per_sample, &channels);
    else if (query_preferred_wave_format(flow, index, fmt))
        return;

    ZeroMemory(fmt, sizeof(*fmt));
    fmt->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    fmt->Format.nChannels = (WORD)channels;
    fmt->Format.nSamplesPerSec = samples_per_sec;
    fmt->Format.wBitsPerSample = bits_per_sample;
    fmt->Format.nBlockAlign = (fmt->Format.nChannels * fmt->Format.wBitsPerSample) / 8;
    fmt->Format.nAvgBytesPerSec = fmt->Format.nSamplesPerSec * fmt->Format.nBlockAlign;
    fmt->Format.cbSize = sizeof(*fmt) - sizeof(fmt->Format);
    fmt->Samples.wValidBitsPerSample = fmt->Format.wBitsPerSample;
    fmt->dwChannelMask = channel_mask_from_count(channels);
    fmt->SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
}

static BOOL fill_mix_format(const char *device, EDataFlow flow, WAVEFORMATEXTENSIBLE *fmt)
{
    WAVEFORMATEXTENSIBLE user;
    EDataFlow parsed_flow = flow;
    DWORD index = 0;
    char name[64];

    if (device)
        parse_device_name(device, &parsed_flow, &index);
    format_device_name(parsed_flow, index, name, sizeof(name));
    if (reactos_user_device_format(parsed_flow, name, &user) && SUCCEEDED(validate_pcm_format(&user.Format)) &&
        pin_accepts_format(parsed_flow, index, &user.Format))
        copy_wdmaud_format(fmt, &user.Format);
    else
        fill_driver_format(parsed_flow, index, fmt);
    return TRUE;
}

BOOL reactos_device_format(const char *device, EDataFlow flow, WAVEFORMATEXTENSIBLE *fmt)
{
    DWORD index;

    return device && parse_device_name(device, &flow, &index) && !is_loopback_device_name(device) &&
           fill_mix_format(device, flow, fmt);
}

/* FIXME: a new format waits until the running engine of the endpoint ends, instead of invalidating its streams */
static BOOL fill_shared_mix_format(const char *device, EDataFlow flow, WAVEFORMATEXTENSIBLE *fmt)
{
    WAVEFORMATEXTENSIBLE live = { { 0 } };
    EDataFlow parsed_flow = flow;
    DWORD index = 0;
    HRESULT hr = S_FALSE;

    if (device)
        parse_device_name(device, &parsed_flow, &index);
    if (parsed_flow == eRender)
        hr = reactos_shared_render_live_format(index, &live);
    else if (parsed_flow == eCapture)
        hr = reactos_shared_capture_live_format(index, &live);
    if (hr == S_OK && SUCCEEDED(validate_pcm_format(&live.Format)))
    {
        *fmt = live;
        return TRUE;
    }
    return fill_mix_format(device, flow, fmt);
}

static WCHAR *wave_filter_path(EDataFlow flow, DWORD index)
{
    WDMAUD_DEVICE_INFO info;
    WCHAR *buffer;
    ULONG size;

    if (!open_wdmaud())
        return NULL;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = device_type_from_flow(flow);
    info.DeviceIndex = index;
    if (!wdmaud_ioctl(IOCTL_QUERYDEVICEINTERFACESTRING, &info))
        return NULL;
    size = info.u.Interface.DeviceInterfaceStringSize;
    if (size < 5 * sizeof(WCHAR) || size % sizeof(WCHAR) || !(buffer = malloc(size)))
        return NULL;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = device_type_from_flow(flow);
    info.DeviceIndex = index;
    info.u.Interface.DeviceInterfaceString = buffer;
    info.u.Interface.DeviceInterfaceStringSize = size;
    if (!wdmaud_ioctl(IOCTL_QUERYDEVICEINTERFACESTRING, &info))
    {
        free(buffer);
        return NULL;
    }
    buffer[size / sizeof(WCHAR) - 1] = 0;
    /* wdmaud names the interface by its kernel link, \??\..., which SetupAPI only accepts as \\?\... */
    if (buffer[0] == '\\' && buffer[1] == '?' && buffer[2] == '?' && buffer[3] == '\\')
        buffer[1] = '\\';
    return buffer;
}

static HRESULT reactos_get_prop_value(struct get_prop_value_params *params)
{
    static const PROPERTYKEY deviceinterface_key = {
        {0x233164c8, 0x1b2c, 0x4c7d, {0xbc, 0x68, 0xb6, 0x71, 0x68, 0x7a, 0x25, 0x67}}, 1
    };
    static const WCHAR prefix[] = L"{2}.";
    EDataFlow flow;
    DWORD index;
    WCHAR *path;
    unsigned int size;

    assert(params && params->prop && params->value && params->buffer_size);
    if (IsEqualGUID(&params->prop->fmtid, &PKEY_AudioEndpoint_FormFactor.fmtid) &&
        params->prop->pid == PKEY_AudioEndpoint_FormFactor.pid)
    {
        struct connector_traits traits;

        if (!parse_device_name(params->device, &flow, &index) || is_loopback_device_name(params->device) ||
            flow != params->flow)
            return E_NOTIMPL;
        query_connector_traits(flow, index, &traits);
        params->value->vt = VT_UI4;
        params->value->ulVal = traits.form_factor;
        return S_OK;
    }
    if (!IsEqualGUID(&params->prop->fmtid, &deviceinterface_key.fmtid) || params->prop->pid != deviceinterface_key.pid ||
        !parse_device_name(params->device, &flow, &index) || is_loopback_device_name(params->device) ||
        flow != params->flow)
        return E_NOTIMPL;
    if (!(path = wave_filter_path(flow, index)))
        return E_NOTIMPL;

    size = (unsigned int)((ARRAY_SIZE(prefix) - 1 + wcslen(path) + 1) * sizeof(WCHAR));
    if (!params->buffer || *params->buffer_size < size)
    {
        *params->buffer_size = size;
        free(path);
        return E_NOT_SUFFICIENT_BUFFER;
    }
    swprintf(params->buffer, size / sizeof(WCHAR), L"%ls%ls", prefix, path);
    free(path);
    params->value->vt = VT_LPWSTR;
    params->value->pwszVal = params->buffer;
    return S_OK;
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

    assert(constraints);
    if (!(path = wave_filter_path(flow, index)))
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

static HRESULT shared_render_client_padding(struct reactos_stream *stream, UINT32 *padding)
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

static void copy_wdmaud_format(WAVEFORMATEXTENSIBLE *dst, const WAVEFORMATEX *src);

static BOOL pin_accepts_format(EDataFlow flow, DWORD index, const WAVEFORMATEX *fmt)
{
    WDMAUD_DEVICE_INFO info;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = device_type_from_flow(flow);
    info.DeviceIndex = index;
    copy_wdmaud_format(&info.u.WaveFormatExtensible, fmt);
    return wdmaud_ioctl(IOCTL_QUERY_WAVE_FORMAT, &info);
}

static HRESULT validate_format(const char *device, EDataFlow flow, const WAVEFORMATEX *fmt)
{
    WDMAUD_DEVICE_INFO caps;
    WAVEFORMATEXTENSIBLE mix;
    DWORD index = 0, formats, flag;
    EDataFlow parsed_flow = flow;
    HRESULT hr;
    WORD cap_channels;

    if (!reactos_is_passthrough_format(fmt, NULL) && FAILED(hr = validate_pcm_format(fmt)))
        return hr;

    flag = RosSoundWaveFormatFieldsToLegacyFlag(fmt->nSamplesPerSec,
                                                fmt->wBitsPerSample,
                                                fmt->nChannels);

    if (device)
        parse_device_name(device, &parsed_flow, &index);

    if (!query_device_caps(parsed_flow, index, &caps))
        return AUDCLNT_E_DEVICE_INVALIDATED;

    if (pin_accepts_format(parsed_flow, index, fmt))
        return S_OK;
    if (!is_pcm_format(fmt))
        return AUDCLNT_E_UNSUPPORTED_FORMAT;

    formats = parsed_flow == eCapture ? caps.u.WaveInCaps.dwFormats :
                                        caps.u.WaveOutCaps.dwFormats;
    cap_channels = parsed_flow == eCapture ? caps.u.WaveInCaps.wChannels :
                                             caps.u.WaveOutCaps.wChannels;
    if (!cap_channels)
        return AUDCLNT_E_UNSUPPORTED_FORMAT;

    if (cap_channels <= 2 && flag && (formats & flag))
        return S_OK;

    if (!fill_mix_format(device, parsed_flow, &mix) ||
        !format_fields_match(fmt, &mix.Format))
    {
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }

    return S_OK;
}

static void copy_wdmaud_format(WAVEFORMATEXTENSIBLE *dst,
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

static void close_stream_pin(struct reactos_stream *stream);

static BOOL pin_ioctl(HANDLE pin, DWORD ioctl, void *input, DWORD input_size,
                      void *output, DWORD output_size, DWORD *bytes_returned)
{
    OVERLAPPED overlapped;
    DWORD error = ERROR_SUCCESS, transferred = 0;
    BOOL ret;

    ZeroMemory(&overlapped, sizeof(overlapped));
    overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!overlapped.hEvent)
        return FALSE;

    ret = DeviceIoControl(pin, ioctl, input, input_size, output, output_size,
                          &transferred, &overlapped);
    if (!ret)
    {
        error = GetLastError();
        if (error == ERROR_IO_PENDING)
        {
            if (WaitForSingleObject(overlapped.hEvent, INFINITE) == WAIT_OBJECT_0)
                ret = GetOverlappedResult(pin, &overlapped, &transferred, FALSE);
            if (!ret)
                error = GetLastError();
        }
    }

    CloseHandle(overlapped.hEvent);
    if (bytes_returned)
        *bytes_returned = transferred;
    if (!ret)
        SetLastError(error);
    return ret;
}

static BOOL duplicate_stream_pin(struct reactos_stream *stream)
{
    WDMAUD_DEVICE_INFO info;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = stream->type;
    info.DeviceIndex = stream->index;
    info.hDevice = stream->pin;
    if (!wdmaud_ioctl(IOCTL_DUPLICATE_WDMAUD_PIN, &info))
        return FALSE;

    stream->user_pin = info.u.hUserDevice;
    return stream->user_pin && stream->user_pin != INVALID_HANDLE_VALUE;
}

static void fill_rt_silence(const struct reactos_stream *stream, BYTE *data, UINT32 frames)
{
    FillMemory(data, (SIZE_T)frames * stream->device_frame_size,
               is_pcm_format(&stream->device_format.Format) &&
                   stream->device_format.Format.wBitsPerSample == 8 ? 0x80 : 0);
}

static BOOL initialize_wavert(struct reactos_stream *stream)
{
    REACTOS_KSRTAUDIO_BUFFER_PROPERTY property;
    REACTOS_KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY event_property;
    KSPROPERTY packet_property;
    REACTOS_KSRTAUDIO_BUFFER buffer;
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

    if (!pin_ioctl(stream->user_pin, IOCTL_KS_PROPERTY,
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
#if defined(WOW64_I386_RUNTIME)
    if (buffer.BufferAddress > MAXDWORD)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
#endif

    stream->rt_buffer = (BYTE *)(ULONG_PTR)buffer.BufferAddress;
    stream->rt_buffer_frames = buffer.ActualBufferSize / stream->device_frame_size;
    stream->rt_period_frames = stream->rt_buffer_frames / REACTOS_RT_NOTIFICATION_COUNT;
    ZeroMemory(stream->rt_period_queued_frames, sizeof(stream->rt_period_queued_frames));
    fill_rt_silence(stream, stream->rt_buffer, stream->rt_buffer_frames);
    MemoryBarrier();

    stream->rt_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!stream->rt_event)
        return FALSE;

    ZeroMemory(&event_property, sizeof(event_property));
    event_property.Property.Set = rt_audio_property_set;
    event_property.Property.Id = KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT;
    event_property.Property.Flags = KSPROPERTY_TYPE_GET;
#if defined(WOW64_I386_RUNTIME)
    event_property.NotificationEvent = (ULONG_PTR)stream->rt_event;
#else
    event_property.NotificationEvent = stream->rt_event;
#endif
    if (!pin_ioctl(stream->user_pin, IOCTL_KS_PROPERTY,
                   &event_property, sizeof(event_property), NULL, 0, &returned))
        return FALSE;

    stream->rt_enabled = TRUE;

    /* Notification-capable WaveRT miniports need not implement the newer
     * IMiniportWaveRTOutputStream packet protocol. Their cyclic DMA buffer
     * runs directly when the pin enters KSSTATE_RUN. */
    ZeroMemory(&packet_property, sizeof(packet_property));
    packet_property.Set = rt_audio_property_set;
    packet_property.Id = KSPROPERTY_RTAUDIO_PACKETCOUNT;
    packet_property.Flags = KSPROPERTY_TYPE_GET;
    if (pin_ioctl(stream->user_pin, IOCTL_KS_PROPERTY, &packet_property, sizeof(packet_property), &packet_count, sizeof(packet_count), &returned))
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
        if (error != ERROR_NOT_SUPPORTED && error != ERROR_INVALID_FUNCTION && error != ERROR_CALL_NOT_IMPLEMENTED)
            return FALSE;
    }
    return TRUE;
}

static void cleanup_wavert(struct reactos_stream *stream)
{
    REACTOS_KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY property;
    DWORD returned;

    if (stream->rt_enabled && stream->user_pin != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(&property, sizeof(property));
        property.Property.Set = rt_audio_property_set;
        property.Property.Id = KSPROPERTY_RTAUDIO_UNREGISTER_NOTIFICATION_EVENT;
        property.Property.Flags = KSPROPERTY_TYPE_GET;
#if defined(WOW64_I386_RUNTIME)
        property.NotificationEvent = (ULONG_PTR)stream->rt_event;
#else
        property.NotificationEvent = stream->rt_event;
#endif
        pin_ioctl(stream->user_pin, IOCTL_KS_PROPERTY,
                  &property, sizeof(property), NULL, 0, &returned);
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
    stream->rt_next_packet_number = 0;
    ZeroMemory(stream->rt_period_queued_frames, sizeof(stream->rt_period_queued_frames));
    if (stream->rt_event)
    {
        CloseHandle(stream->rt_event);
        stream->rt_event = NULL;
    }
    if (stream->user_pin != INVALID_HANDLE_VALUE)
    {
        CloseHandle(stream->user_pin);
        stream->user_pin = INVALID_HANDLE_VALUE;
    }
}

static HRESULT open_stream_pin(struct reactos_stream *stream)
{
    WDMAUD_DEVICE_INFO info;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = stream->type;
    info.DeviceIndex = stream->index;
    info.u.WaveFormatExtensible = stream->device_format;

    if (!wdmaud_ioctl(IOCTL_OPEN_WDMAUD, &info))
    {
        WARN("IOCTL_OPEN_WDMAUD failed for flow %u index %lu, error %lu.\n",
             stream->flow, stream->index, GetLastError());
        return AUDCLNT_E_ENDPOINT_CREATE_FAILED;
    }

    stream->pin = info.hDevice;
    if (duplicate_stream_pin(stream))
    {
        if (initialize_wavert(stream))
            return S_OK;

        if (!stream->rt_buffer)
        {
            CloseHandle(stream->user_pin);
            stream->user_pin = INVALID_HANDLE_VALUE;
        }
        else
        {
            WARN("Failed to initialize WaveRT stream for flow %u index %lu, error %lu.\n",
                 stream->flow, stream->index, GetLastError());
            close_stream_pin(stream);
            return AUDCLNT_E_ENDPOINT_CREATE_FAILED;
        }
    }

    stream->io_handle = CreateFileW(wdmaud_path, GENERIC_READ | GENERIC_WRITE,
                                    0, NULL, OPEN_EXISTING,
                                    FILE_FLAG_OVERLAPPED, NULL);
    if (stream->io_handle == INVALID_HANDLE_VALUE)
    {
        WARN("Failed to open WDMAUD stream I/O handle %s, error %lu.\n",
             wine_dbgstr_w(wdmaud_path), GetLastError());
        close_stream_pin(stream);
        return AUDCLNT_E_ENDPOINT_CREATE_FAILED;
    }

    return S_OK;
}

static void close_stream_pin(struct reactos_stream *stream)
{
    WDMAUD_DEVICE_INFO info;

    cleanup_wavert(stream);

    if (stream->io_handle != INVALID_HANDLE_VALUE)
    {
        CloseHandle(stream->io_handle);
        stream->io_handle = INVALID_HANDLE_VALUE;
    }

    if (!stream->pin)
        return;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = stream->type;
    info.DeviceIndex = stream->index;
    info.hDevice = stream->pin;
    wdmaud_ioctl(IOCTL_CLOSE_WDMAUD, &info);
    stream->pin = NULL;
}

static HRESULT set_stream_state(struct reactos_stream *stream, KSSTATE state)
{
    WDMAUD_DEVICE_INFO info;

    if (!stream->pin)
        return S_OK;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = stream->type;
    info.DeviceIndex = stream->index;
    info.hDevice = stream->pin;
    info.u.State = state;

    if (!wdmaud_ioctl(IOCTL_SETDEVICE_STATE, &info))
    {
        WARN("IOCTL_SETDEVICE_STATE(%u) failed for flow %u index %lu, error %lu.\n",
             state, stream->flow, stream->index, GetLastError());
        return AUDCLNT_E_DEVICE_INVALIDATED;
    }

    return S_OK;
}

static void reset_stream_pin(struct reactos_stream *stream)
{
    WDMAUD_DEVICE_INFO info;

    if (!stream->pin)
        return;

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = stream->type;
    info.DeviceIndex = stream->index;
    info.hDevice = stream->pin;
    info.u.ResetStream = KSRESET_BEGIN;
    wdmaud_ioctl(IOCTL_RESET_STREAM, &info);
    info.u.ResetStream = KSRESET_END;
    wdmaud_ioctl(IOCTL_RESET_STREAM, &info);
}

static UINT64 query_stream_position(struct reactos_stream *stream)
{
    WDMAUD_DEVICE_INFO info;

    if (stream->rt_enabled || stream->capture_conversion ||
        stream->render_conversion || !stream->pin)
    {
        return stream->position;
    }

    ZeroMemory(&info, sizeof(info));
    info.DeviceType = stream->type;
    info.DeviceIndex = stream->index;
    info.hDevice = stream->pin;

    if (!wdmaud_ioctl(IOCTL_GETPOS, &info))
        return stream->position;

    /* wdmaud reports the pin's KSAUDIO_POSITION.PlayOffset, a byte count; IAudioClock counts frames here
     * (GetFrequency returns the sample rate for these streams). */
    /* FIXME: MMixerGetWavePosition truncates the byte offset to 32 bits, so this clock wraps after 4 GiB. */
    return stream->device_frame_size ? info.u.Position / stream->device_frame_size : info.u.Position;
}

static UINT64 query_performance_time_100ns(void)
{
    LARGE_INTEGER counter;
    LARGE_INTEGER frequency;
    ULONGLONG quotient;
    ULONGLONG remainder;

    if (!NT_SUCCESS(NtQueryPerformanceCounter(&counter, &frequency)) ||
        frequency.QuadPart <= 0)
        return GetTickCount64() * 10000ULL;

    quotient = (ULONGLONG)counter.QuadPart / (ULONGLONG)frequency.QuadPart;
    remainder = (ULONGLONG)counter.QuadPart % (ULONGLONG)frequency.QuadPart;
    return quotient * 10000000ULL +
           remainder * 10000000ULL / (ULONGLONG)frequency.QuadPart;
}

static BOOL stream_io_wait(struct reactos_stream *stream, BOOL read, BYTE *buffer, UINT32 bytes, UINT32 *used)
{
    WDMAUD_DEVICE_INFO info;
    OVERLAPPED overlapped;
    HANDLE wait_handles[2];
    DWORD transferred;
    DWORD wait;
    BOOL ret;

    if (used)
        *used = 0;

    ZeroMemory(&info, sizeof(info));
    info.Header.Size = sizeof(info);
    info.Header.FrameExtent = bytes;
    info.Header.Data = buffer;
    info.Header.PresentationTime.Numerator = 1;
    info.Header.PresentationTime.Denominator = 1;
    info.DeviceType = stream->type;
    info.DeviceIndex = stream->index;
    info.hDevice = stream->pin;

    if (!read)
        info.Header.DataUsed = bytes;

    ZeroMemory(&overlapped, sizeof(overlapped));
    overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!overlapped.hEvent)
        return FALSE;

    ret = read ? ReadFile(stream->io_handle, &info, sizeof(info), &transferred, &overlapped) :
                 WriteFile(stream->io_handle, &info, sizeof(info), &transferred, &overlapped);

    if (!ret && GetLastError() == ERROR_IO_PENDING)
    {
        wait_handles[0] = overlapped.hEvent;
        wait_handles[1] = stream->stop_event;
        wait = WaitForMultipleObjects(stream->stop_event ? 2 : 1, wait_handles, FALSE, INFINITE);
        if (wait == WAIT_OBJECT_0 + 1)
        {
            CancelIoEx(stream->io_handle, &overlapped);
            GetOverlappedResult(stream->io_handle, &overlapped, &transferred, TRUE);
            CloseHandle(overlapped.hEvent);
            SetLastError(ERROR_OPERATION_ABORTED);
            return FALSE;
        }

        ret = GetOverlappedResult(stream->io_handle, &overlapped, &transferred, FALSE);
    }

    if (used)
        *used = info.Header.DataUsed;

    CloseHandle(overlapped.hEvent);
    return ret;
}

static void cancel_render_packets(struct reactos_stream *stream)
{
    UINT i;

    if (stream->io_handle == INVALID_HANDLE_VALUE)
        return;

    CancelIoEx(stream->io_handle, NULL);
    for (i = 0; i < REACTOS_RENDER_PACKET_COUNT; ++i)
    {
        struct reactos_render_packet *packet = &stream->render_packets[i];
        DWORD transferred;

        if (!packet->pending)
            continue;

        GetOverlappedResult(stream->io_handle, &packet->overlapped,
                            &transferred, TRUE);
        packet->pending = FALSE;
        packet->client_frames = 0;
        packet->device_frames = 0;
        ResetEvent(packet->overlapped.hEvent);
    }
}

static void cleanup_render_queue(struct reactos_stream *stream)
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

static BOOL initialize_render_queue(struct reactos_stream *stream)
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

static BOOL ensure_render_conversion_buffer(struct reactos_stream *stream, UINT32 frames)
{
    return ensure_frame_buffer(&stream->render_conversion_buffer, &stream->render_conversion_buffer_alloc_frames, frames, stream->frame_size);
}

static double read_render_sample(const struct reactos_stream *stream,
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

static UINT render_output_sample_size(const struct reactos_stream *stream)
{
    return stream->engine_float ? sizeof(float) : stream->device_format.Format.wBitsPerSample / 8;
}

static void apply_render_volume(struct reactos_stream *stream, BYTE *data,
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

static UINT render_channel_sources(const struct reactos_stream *stream,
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

static void convert_render_frames(const struct reactos_stream *stream,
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
static UINT32 resample_render_frames(struct reactos_stream *stream, const BYTE *source, UINT32 frames, BYTE *destination)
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

static BOOL fill_wavert_period_at(struct reactos_stream *stream, UINT32 period, UINT32 offset)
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

static BOOL fill_wavert_period(struct reactos_stream *stream, UINT32 period)
{
    return fill_wavert_period_at(stream, period, 0);
}

static BOOL query_wavert_position(struct reactos_stream *stream, KSAUDIO_POSITION *position)
{
    KSPROPERTY property;
    DWORD returned;

    ZeroMemory(&property, sizeof(property));
    property.Set = audio_property_set;
    property.Id = KSPROPERTY_AUDIO_POSITION;
    property.Flags = KSPROPERTY_TYPE_GET;
    return pin_ioctl(stream->user_pin, IOCTL_KS_PROPERTY, &property, sizeof(property),
                     position, sizeof(*position), &returned) && returned >= sizeof(*position);
}

static BYTE *rt_period_data(const struct reactos_stream *stream, UINT32 period)
{
    return stream->rt_buffer + (SIZE_T)period * stream->rt_period_frames * stream->device_frame_size;
}

static void release_client_period(struct reactos_stream *stream, UINT32 period)
{
    BOOL locked = stream->render_locked && stream->rt_locked_period == period;

    if (!locked)
    {
        fill_rt_silence(stream, rt_period_data(stream, period), stream->rt_period_frames);
        stream->rt_period_queued_frames[period] = 0;
        MemoryBarrier();
    }
    stream->rt_write_period = period;
    stream->rt_refill_ready = TRUE;
    stream->padding = 0;
    if (!locked && stream->event)
        SetEvent(stream->event);
}

static BOOL advance_client_periods(struct reactos_stream *stream, const KSAUDIO_POSITION *position,
                                   enum reactos_wavert_wake wake, BOOL event_set)
{
    UINT32 period_bytes = stream->rt_period_frames * stream->device_frame_size;
    UINT32 buffer_bytes = period_bytes * REACTOS_RT_NOTIFICATION_COUNT;
    UINT32 rate = stream->device_format.Format.nSamplesPerSec;
    UINT64 buffer_time = (UINT64)stream->rt_buffer_frames * 10000000 / rate;
    UINT64 now = query_performance_time_100ns();
    UINT64 moved_time, elapsed;
    UINT32 cursor, fifo, lead, moved = 0, crossings, released, next;

    if (position->PlayOffset >= buffer_bytes || position->WriteOffset >= buffer_bytes)
        return FALSE;

    cursor = (UINT32)position->PlayOffset;
    fifo = (UINT32)((position->WriteOffset + buffer_bytes - position->PlayOffset) % buffer_bytes);
    /* A driver can signal a finished half while its cursors are still shortly before the end */
    lead = max(fifo, period_bytes / 2 - 1);
    if (!stream->rt_dma_qpc_100ns)
    {
        crossings = cursor / period_bytes != stream->rt_period_index;
    }
    else
    {
        moved = (cursor + buffer_bytes - stream->rt_dma_offset) % buffer_bytes;
        if (moved && (moved >= buffer_bytes - fifo ||
                      (moved >= buffer_bytes - lead && now - stream->rt_dma_qpc_100ns < buffer_time / 2)))
        {
            moved = 0;
            cursor = stream->rt_dma_offset;
        }
        crossings = (stream->rt_dma_offset % period_bytes + moved) / period_bytes;
    }
    next = (cursor / period_bytes + 1) % REACTOS_RT_NOTIFICATION_COUNT * period_bytes;
    if (reactos_wavert_signal_finishes_half(&stream->rt_signals, wake, event_set, crossings,
                                            (next + buffer_bytes - (UINT32)position->PlayOffset) % buffer_bytes <= lead))
    {
        moved += (next + buffer_bytes - cursor) % buffer_bytes;
        cursor = next;
        crossings = 1;
    }
    if (stream->rt_dma_qpc_100ns)
    {
        moved_time = (UINT64)(moved / stream->device_frame_size) * 10000000 / rate;
        elapsed = now - stream->rt_dma_qpc_100ns;
        if (elapsed > moved_time + buffer_time / 2)
            crossings += REACTOS_RT_NOTIFICATION_COUNT *
                         (UINT32)((elapsed - moved_time - buffer_time / 2 + buffer_time - 1) / buffer_time);
    }
    stream->rt_dma_offset = cursor;
    stream->rt_dma_qpc_100ns = now;
    stream->rt_wait_ms = reactos_wavert_boundary_ms(stream->rt_period_frames, stream->device_frame_size, rate,
                                                    cursor / period_bytes, position->PlayOffset);
    if (!crossings)
        return FALSE;

    stream->rt_period_index = cursor / period_bytes;
    released = (stream->rt_period_index + 1) % REACTOS_RT_NOTIFICATION_COUNT;
    stream->position += (UINT64)crossings * stream->rt_period_frames;
    stream->completed_render_frames += stream->rt_period_queued_frames[released];
    stream->position_qpc_100ns = now;
    release_client_period(stream, released);
    return TRUE;
}

static BOOL refill_cyclic_period(struct reactos_stream *stream, enum reactos_wavert_wake wake)
{
    KSAUDIO_POSITION position;
    struct reactos_wavert_position progress;
    UINT32 completed_frames, offset;
    BOOL event_set;

    if (!stream->rt_enabled || stream->rt_packet_mode || !stream->started ||
        !query_wavert_position(stream, &position))
        return FALSE;

    /* A signal that came since the wait returned */
    event_set = wake != REACTOS_WAVERT_WAKE_PRODUCER && WaitForSingleObject(stream->rt_event, 0) == WAIT_OBJECT_0;
    if (stream->rt_client_writes)
        return advance_client_periods(stream, &position, wake, event_set);

    if (!reactos_wavert_cyclic_position(stream->rt_period_frames, stream->device_frame_size,
                                        stream->rt_period_index, wake, event_set, position.PlayOffset,
                                        position.WriteOffset, &stream->rt_signals, &progress))
        return FALSE;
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

static BOOL prime_wavert_buffer(struct reactos_stream *stream)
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

static void prime_client_wavert_buffer(struct reactos_stream *stream)
{
    UINT32 next = (stream->rt_period_index + 1) % REACTOS_RT_NOTIFICATION_COUNT;

    if (stream->rt_write_period == stream->rt_period_index)
    {
        fill_rt_silence(stream, rt_period_data(stream, next), stream->rt_period_frames);
        stream->rt_period_queued_frames[next] = 0;
        MemoryBarrier();
        stream->rt_write_period = next;
        stream->rt_refill_ready = TRUE;
        stream->padding = 0;
    }
    stream->rt_dma_qpc_100ns = 0;
    if (stream->rt_refill_ready && stream->event)
        SetEvent(stream->event);
}

static BOOL set_wavert_write_packet(struct reactos_stream *stream,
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

    return pin_ioctl(stream->user_pin, IOCTL_KS_PROPERTY,
                     &property, sizeof(property),
                     &packet, sizeof(packet), &returned);
}

static BOOL submit_primed_wavert_buffer(struct reactos_stream *stream)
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

static void complete_render_packet(struct reactos_stream *stream,
                                   struct reactos_render_packet *packet)
{
    DWORD error = ERROR_SUCCESS;
    DWORD transferred;
    UINT32 completed_client_frames = 0;
    BOOL ret;

    ret = GetOverlappedResult(stream->io_handle, &packet->overlapped,
                              &transferred, FALSE);
    if (!ret)
        error = GetLastError();
    else if (packet->device_frames)
    {
        UINT32 completed_device_frames =
            min(packet->device_frames,
                packet->info.Header.DataUsed / stream->device_frame_size);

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
            packet->info.Header.DataUsed,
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

static BOOL submit_render_packet(struct reactos_stream *stream,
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
    ZeroMemory(&packet->info, sizeof(packet->info));
    packet->info.Header.Size = sizeof(packet->info);
    packet->info.Header.FrameExtent = bytes;
    packet->info.Header.DataUsed = bytes;
    packet->info.Header.Data = packet->data;
    packet->info.Header.PresentationTime.Numerator = 1;
    packet->info.Header.PresentationTime.Denominator = 1;
    packet->info.DeviceType = stream->type;
    packet->info.DeviceIndex = stream->index;
    packet->info.hDevice = stream->pin;

    ZeroMemory(&packet->overlapped, sizeof(packet->overlapped));
    packet->overlapped.hEvent = completion_event;
    ResetEvent(completion_event);
    packet->client_frames = client_frames;
    packet->device_frames = device_frames;
    packet->pending = TRUE;

    ret = WriteFile(stream->io_handle, &packet->info, sizeof(packet->info),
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
        ERR("WriteFile(WDMAUD) failed for render stream, error %lu.\n",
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

static void reactos_render_timer_loop(struct reactos_stream *stream)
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

static BOOL read_wavert_capture_frame(struct reactos_stream *stream, UINT32 *frame)
{
    KSPROPERTY property;
    KSAUDIO_POSITION position;
    DWORD returned;

    ZeroMemory(&property, sizeof(property));
    property.Set = audio_property_set;
    property.Id = KSPROPERTY_AUDIO_POSITION;
    property.Flags = KSPROPERTY_TYPE_GET;
    if (!pin_ioctl(stream->user_pin, IOCTL_KS_PROPERTY, &property, sizeof(property),
                   &position, sizeof(position), &returned) || returned < sizeof(position))
        return FALSE;
    *frame = (UINT32)((position.WriteOffset / stream->device_frame_size) % stream->rt_buffer_frames);
    return TRUE;
}

static HRESULT start_physical_stream(struct reactos_stream *stream)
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
            prime_client_wavert_buffer(stream);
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
        if (stream->flow == eCapture)
        {
            UINT32 device_frame;

            EnterCriticalSection(&stream->lock);
            stream->rt_capture_frame = read_wavert_capture_frame(stream, &device_frame) ? device_frame : 0;
            LeaveCriticalSection(&stream->lock);
        }

        if (stream->rt_packet_mode && !submit_primed_wavert_buffer(stream))
        {
            hr = wdmaud_error_hresult();
            set_stream_state(stream, KSSTATE_PAUSE);
            EnterCriticalSection(&stream->lock);
            stream->started = FALSE;
            LeaveCriticalSection(&stream->lock);
            return hr;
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
        if (stream->event && stream->flow != eCapture && !stream->rt_client_writes)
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

static HRESULT stop_physical_stream(struct reactos_stream *stream)
{
    HRESULT hr;

    EnterCriticalSection(&stream->lock);
    if (!stream->started)
    {
        LeaveCriticalSection(&stream->lock);
        return S_FALSE;
    }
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
    if (stream->event && !stream->rt_client_writes)
        SetEvent(stream->event);
    return hr;
}

static void destroy_shared_capture_transport(void *transport)
{
    struct reactos_stream *stream = transport;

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

static void open_endpoint_gain(struct reactos_stream *stream)
{
    char name[64];
    GUID guid;
    WORD i;

    for (i = 0; i < ARRAY_SIZE(stream->endpoint_gains); ++i)
        stream->endpoint_gains[i] = 1.0f;
    /* TODO: software volume for more than REACTOS_SOFTWARE_VOLUME_MAX_CHANNELS channels */
    if (stream->format.Format.nChannels > ARRAY_SIZE(stream->endpoint_gains))
        return;
    format_device_name(stream->flow, stream->index, name, sizeof(name));
    get_device_guid(stream->flow, name, &guid);
    if (FAILED(reactos_endpoint_volume_initialize(&guid, &stream->endpoint_volume)))
        return;
    stream->channel_volumes = stream->endpoint_gains;
}

static void update_endpoint_gain(struct reactos_stream *stream)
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
    if (FAILED(reactos_software_volume_get(state->software, levels, ARRAY_SIZE(levels), &mute)))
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
    struct reactos_stream *stream;
    HRESULT hr;

    stream = calloc(1, sizeof(*stream));
    if (!stream)
        return E_OUTOFMEMORY;

    stream->magic = REACTOS_MMDEV_MAGIC;
    stream->flow = eCapture;
    stream->type = WAVE_IN_DEVICE_TYPE;
    stream->index = endpoint_index;
    stream->user_pin = INVALID_HANDLE_VALUE;
    stream->io_handle = INVALID_HANDLE_VALUE;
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
        goto failed;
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
    struct reactos_stream *stream;
    HRESULT hr;

    stream = calloc(1, sizeof(*stream));
    if (!stream)
        return E_OUTOFMEMORY;

    stream->magic = REACTOS_MMDEV_MAGIC;
    stream->flow = eRender;
    stream->type = WAVE_OUT_DEVICE_TYPE;
    stream->index = endpoint_index;
    stream->pin = NULL;
    stream->user_pin = INVALID_HANDLE_VALUE;
    stream->io_handle = INVALID_HANDLE_VALUE;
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
    struct reactos_stream *stream = transport;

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
    struct reactos_stream *stream = transport;
    UINT32 writable;

    EnterCriticalSection(&stream->lock);
    writable = stream->padding < stream->buffer_frames ?
                   stream->buffer_frames - stream->padding : 0;
    if (stream->rt_enabled && !stream->rt_refill_ready)
        writable = stream->padding < stream->rt_period_frames ?
                       min(writable, stream->rt_period_frames - stream->padding) : 0;
    LeaveCriticalSection(&stream->lock);
    return writable;
}

static UINT32 shared_render_transport_period_frames(void *transport)
{
    struct reactos_stream *stream = transport;

    return stream->rt_enabled ? stream->rt_period_frames :
                                stream->period_frames;
}

static BOOL shared_render_transport_completed_frames(
    void *transport, UINT64 *frames, UINT64 *qpc_time)
{
    struct reactos_stream *stream = transport;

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
    struct reactos_stream *stream = transport;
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
    struct reactos_stream *stream = transport;
    BOOL hardware_volume;
    WORD channel;

    EnterCriticalSection(&stream->lock);
    update_endpoint_gain(stream);
    /* The engine applies these gains, so the refill must not */
    stream->volume_passthrough = TRUE;
    for (channel = 0; channel < channels; ++channel)
        gains[channel] = channel < ARRAY_SIZE(stream->endpoint_gains) ? stream->endpoint_gains[channel] : 1.0f;
    hardware_volume = stream->endpoint_volume.volume_supported;
    LeaveCriticalSection(&stream->lock);
    return hardware_volume;
}

static const struct reactos_render_transport_ops shared_render_transport_ops =
{
    create_shared_render_transport,
    destroy_shared_render_transport,
    start_shared_render_transport,
    stop_shared_render_transport,
    shared_render_transport_writable_frames,
    shared_render_transport_period_frames,
    shared_render_transport_completed_frames,
    shared_render_transport_queue_frames,
    shared_render_transport_software_gains,
};

BOOL reactos_audio_driver_init(DriverFuncs *driver)
{
    if (!open_wdmaud())
        return FALSE;

    ZeroMemory(driver, sizeof(*driver));
    driver->module = GetModuleHandleW(L"mmdevapi.dll");
    driver->module_unixlib = 1;
    lstrcpyW(driver->module_name, L"wdmaud.drv");
    driver->priority = Priority_Preferred;

    return TRUE;
}

void reactos_audio_driver_deinit(void)
{
    close_wdmaud();
}

static UINT32 capture_packet_frames(const struct reactos_stream *stream)
{
    return min(stream->period_frames, stream->buffer_frames);
}

static BOOL initialize_capture_queue(struct reactos_stream *stream, BOOL exclusive_event)
{
    UINT32 conversion_frames, ring_alloc_frames = 0;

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

static NTSTATUS reactos_create_stream(struct create_stream_params *params)
{
    struct reactos_stream *stream;
    WAVEFORMATEXTENSIBLE mix;
    UINT64 duration_frames;
    REFERENCE_TIME def_period;
    BOOL capture_conversion = FALSE;
    BOOL render_conversion = FALSE;
    BOOL engine_float = FALSE;
    BOOL shared_render;
    BOOL exclusive_event;
    BOOL loopback;
    EDataFlow flow;
    DWORD index;
    UINT32 i;
    HRESULT hr;

    loopback = is_loopback_device_name(params->device);
    if (!parse_device_name(params->device, &flow, &index) || (loopback ? eCapture : flow) != params->flow)
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }
    if (loopback)
        flow = eCapture;

    exclusive_event = params->share == AUDCLNT_SHAREMODE_EXCLUSIVE &&
                      (params->flags & AUDCLNT_STREAMFLAGS_EVENTCALLBACK);
    shared_render = flow == eRender &&
                    params->share == AUDCLNT_SHAREMODE_SHARED;
    if (params->share == AUDCLNT_SHAREMODE_SHARED)
    {
        BOOL conversion;

        if (!fill_shared_mix_format(params->device, params->flow, &mix) ||
            !shared_render_conversion_supported(params->fmt, &mix.Format,
                                                (params->flags & AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM) != 0))
        {
            params->result = AUDCLNT_E_UNSUPPORTED_FORMAT;
            return STATUS_SUCCESS;
        }
        engine_float = shared_render || loopback;
        if (engine_float)
            conversion = !is_float_format(params->fmt) || params->fmt->nChannels != mix.Format.nChannels ||
                         params->fmt->nSamplesPerSec != mix.Format.nSamplesPerSec;
        else
            conversion = !is_pcm_format(params->fmt) ||
                         !format_fields_match(params->fmt, &mix.Format);
        render_conversion = shared_render && conversion;
        capture_conversion = !shared_render && conversion;
    }
    else if (FAILED(hr = validate_format(params->device, params->flow, params->fmt)))
    {
        if (flow == eCapture && fill_mix_format(params->device, params->flow, &mix))
            reactos_shared_capture_invalidate_clients(index, &mix, &shared_capture_transport_ops);
        params->result = hr;
        return STATUS_SUCCESS;
    }

    stream = calloc(1, sizeof(*stream) +
                       params->fmt->nChannels * (sizeof(*stream->channel_volumes) + sizeof(*stream->render_history)));
    if (!stream)
    {
        params->result = E_OUTOFMEMORY;
        return STATUS_SUCCESS;
    }

    stream->magic = REACTOS_MMDEV_MAGIC;
    stream->flow = flow;
    stream->type = device_type_from_flow(flow);
    stream->index = index;
    stream->event_callback = (params->flags & AUDCLNT_STREAMFLAGS_EVENTCALLBACK) != 0;
    stream->latency = params->share == AUDCLNT_SHAREMODE_EXCLUSIVE ? params->period : 0;
    stream->pin = NULL;
    stream->user_pin = INVALID_HANDLE_VALUE;
    stream->io_handle = INVALID_HANDLE_VALUE;
    InitializeCriticalSection(&stream->lock);
    stream->stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!stream->stop_event)
    {
        params->result = E_OUTOFMEMORY;
        goto failed;
    }
    copy_wdmaud_format(&stream->format, params->fmt);
    stream->render_history = (double *)(stream + 1);
    stream->channel_volumes = (float *)(stream->render_history + params->fmt->nChannels);
    stream->volume_passthrough = TRUE;
    for (i = 0; i < params->fmt->nChannels; ++i)
        stream->channel_volumes[i] = 1.0f;
    stream->device_format = stream->format;
    stream->frame_size = params->fmt->nBlockAlign;
    stream->device_frame_size = stream->frame_size;
    stream->client_float = is_float_format(params->fmt);
    stream->engine_float = engine_float;
    if (engine_float || capture_conversion || render_conversion)
    {
        copy_wdmaud_format(&stream->device_format, &mix.Format);
        stream->device_frame_size = engine_float ? stream->device_format.Format.nChannels * sizeof(float) :
                                                   stream->device_format.Format.nBlockAlign;
        stream->capture_conversion = capture_conversion;
        stream->render_conversion = render_conversion;
    }
    def_period = get_default_packet_period(loopback ? eRender : flow, index, &stream->device_format.Format);
    stream->period_frames = period_hns_to_frames(def_period, params->fmt->nSamplesPerSec);
    stream->device_period_frames = period_hns_to_frames(def_period, stream->device_format.Format.nSamplesPerSec);
    if (exclusive_event)
        stream->device_period_frames = (UINT32)(((UINT64)stream->device_format.Format.nSamplesPerSec *
                                                 params->period + 5000000) / 10000000);
    if (!stream->device_period_frames)
        stream->device_period_frames = 1;
    if (params->duration < 0 ||
        (UINT64)params->duration >
            (UINT64)MAXDWORD * 10000000ULL /
                params->fmt->nSamplesPerSec)
    {
        params->result = AUDCLNT_E_BUFFER_SIZE_ERROR;
        goto failed;
    }
    duration_frames = (UINT64)params->duration *
                      params->fmt->nSamplesPerSec / 10000000ULL;
    stream->buffer_frames = duration_frames > REACTOS_DEFAULT_BUFFER_FRAMES ?
                                (UINT32)duration_frames :
                                REACTOS_DEFAULT_BUFFER_FRAMES;

    if (shared_render || (flow == eCapture && params->share == AUDCLNT_SHAREMODE_SHARED && !loopback))
    {
        UINT32 minimum_frames = (UINT32)((UINT64)params->fmt->nSamplesPerSec *
                                         (2 * def_period + REACTOS_SHARED_BUFFER_MARGIN) / 10000000ULL);

        stream->buffer_frames = duration_frames > minimum_frames ?
                                    (UINT32)duration_frames : minimum_frames;
    }

    if (shared_render)
    {
        UINT64 device_frames = ((UINT64)stream->buffer_frames * stream->device_format.Format.nSamplesPerSec + params->fmt->nSamplesPerSec - 1) / params->fmt->nSamplesPerSec;
        UINT32 capacity;

        if (device_frames > MAXDWORD)
        {
            params->result = AUDCLNT_E_BUFFER_SIZE_ERROR;
            goto failed;
        }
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
            stream->buffer_frames = (UINT64)capacity * params->fmt->nSamplesPerSec / stream->device_format.Format.nSamplesPerSec;
            if (!stream->buffer_frames)
                hr = AUDCLNT_E_BUFFER_SIZE_ERROR;
        }
        if (FAILED(hr))
        {
            params->result = hr;
            goto failed;
        }
    }
    else if (flow == eCapture && params->share == AUDCLNT_SHAREMODE_SHARED)
    {
        WAVEFORMATEXTENSIBLE engine_format;

        reactos_render_engine_format(&mix, &engine_format);
        hr = reactos_shared_capture_create(stream->index, loopback, loopback ? &engine_format : &mix, loopback ? NULL : &shared_capture_transport_ops,
                                           &stream->shared_capture);
        if (FAILED(hr))
        {
            params->result = hr;
            goto failed;
        }
    }
    else
    {
        if (flow == eCapture)
        {
            if (!fill_shared_mix_format(params->device, params->flow, &mix))
            {
                params->result = AUDCLNT_E_UNSUPPORTED_FORMAT;
                goto failed;
            }
            hr = reactos_shared_capture_open_exclusive(stream->index, &mix, &shared_capture_transport_ops, &stream->exclusive_capture);
            if (FAILED(hr))
            {
                params->result = hr;
                goto failed;
            }
        }
        else
        {
            WAVEFORMATEXTENSIBLE engine_format;

            if (!fill_shared_mix_format(params->device, params->flow, &mix))
            {
                params->result = AUDCLNT_E_UNSUPPORTED_FORMAT;
                goto failed;
            }
            copy_wdmaud_format(&engine_format, &mix.Format);
            hr = reactos_shared_render_open_exclusive(stream->index, &engine_format, &shared_render_transport_ops, &stream->exclusive_render);
            if (FAILED(hr))
            {
                params->result = hr;
                goto failed;
            }
        }
        if (FAILED(hr = open_stream_pin(stream)))
        {
            params->result = hr;
            goto failed;
        }
    }

    if (exclusive_event)
    {
        if (!stream->rt_enabled || stream->rt_packet_mode)
        {
            params->result = AUDCLNT_E_DEVICE_IN_USE;
            goto failed;
        }
        if (stream->rt_period_frames != stream->device_period_frames)
        {
            params->aligned_frames = stream->rt_period_frames;
            params->result = AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED;
            goto failed;
        }
        if (flow == eRender)
        {
            stream->rt_client_writes = TRUE;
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
    {
        params->result = E_OUTOFMEMORY;
        goto failed;
    }

    if (stream->flow == eCapture && !initialize_capture_queue(stream, exclusive_event))
    {
        params->result = E_OUTOFMEMORY;
        goto failed;
    }

    if (stream->rt_enabled && stream->render_conversion &&
        !ensure_render_conversion_buffer(stream, stream->rt_period_frames))
    {
        params->result = E_OUTOFMEMORY;
        goto failed;
    }

    if (stream->rt_enabled)
    {
        if (FAILED(hr = set_stream_state(stream, KSSTATE_ACQUIRE)) ||
            FAILED(hr = set_stream_state(stream, KSSTATE_PAUSE)))
        {
            params->result = hr;
            goto failed;
        }
    }

    *params->channel_count = params->fmt->nChannels;
    *params->stream = (stream_handle)(ULONG_PTR)stream;
    params->result = S_OK;
    return STATUS_SUCCESS;

failed:
    reactos_shared_render_release(stream->shared_render);
    if (stream->shared_capture)
        reactos_shared_capture_release(stream->shared_capture);
    cleanup_render_queue(stream);
    close_stream_pin(stream);
    if (stream->exclusive_capture)
        reactos_shared_capture_close_exclusive(stream->exclusive_capture);
    reactos_shared_render_close_exclusive(stream->exclusive_render);
    DeleteCriticalSection(&stream->lock);
    if (stream->stop_event)
        CloseHandle(stream->stop_event);
    free(stream->capture_ring);
    free(stream->capture_conversion_buffer);
    free(stream->buffer);
    free(stream->device_buffer);
    free(stream->overflow);
    free(stream);
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_release_stream(struct release_stream_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (!stream)
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    InterlockedExchange(&stream->closing, 1);
    stream->started = FALSE;
    if (stream->stop_event)
        SetEvent(stream->stop_event);
    if (stream->event)
        SetEvent(stream->event);
    if (stream->timer_thread)
    {
        WaitForSingleObject(stream->timer_thread, INFINITE);
        CloseHandle(stream->timer_thread);
        stream->timer_thread = NULL;
    }

    if (stream->shared_capture)
        reactos_shared_capture_release(stream->shared_capture);
    else if (stream->shared_render)
        reactos_shared_render_release(stream->shared_render);
    else
        set_stream_state(stream, KSSTATE_STOP);
    stream->shared_render = NULL;
    stream->shared_capture = NULL;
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
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static BOOL capture_stream_invalidated(const struct reactos_stream *stream)
{
    return stream->shared_capture && reactos_shared_capture_invalidated(stream->shared_capture);
}

static NTSTATUS reactos_start(struct start_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);
    HRESULT hr;

    if (!stream)
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    if (capture_stream_invalidated(stream))
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    if ((stream->rt_client_writes || stream->event_callback) && !stream->event)
    {
        params->result = AUDCLNT_E_EVENTHANDLE_NOT_SET;
        return STATUS_SUCCESS;
    }

    if (!stream->shared_render)
    {
        params->result = start_physical_stream(stream);
        return STATUS_SUCCESS;
    }

    EnterCriticalSection(&stream->lock);
    if (stream->started)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_NOT_STOPPED;
        return STATUS_SUCCESS;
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
        params->result = hr;
        return STATUS_SUCCESS;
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
        params->result = E_FAIL;
        return STATUS_SUCCESS;
    }
    SetThreadPriority(stream->timer_thread, THREAD_PRIORITY_TIME_CRITICAL);
    if (stream->event)
        SetEvent(stream->event);
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_stop(struct stop_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (!stream)
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    if (!stream->shared_render)
    {
        params->result = stop_physical_stream(stream);
        return STATUS_SUCCESS;
    }

    EnterCriticalSection(&stream->lock);
    if (!stream->started)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = S_FALSE;
        return STATUS_SUCCESS;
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
    params->result = reactos_shared_render_stop(stream->shared_render);
    if (stream->event)
        SetEvent(stream->event);
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_reset(struct reset_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);
    HRESULT hr;

    if (!stream)
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    if (capture_stream_invalidated(stream))
    {
        params->result = S_OK;
        return STATUS_SUCCESS;
    }

    EnterCriticalSection(&stream->lock);
    if (stream->started)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_NOT_STOPPED;
        return STATUS_SUCCESS;
    }
    if (stream->render_locked || stream->capture_locked)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_BUFFER_OPERATION_PENDING;
        return STATUS_SUCCESS;
    }
    LeaveCriticalSection(&stream->lock);

    if (stream->shared_render)
    {
        params->result = reactos_shared_render_reset(stream->shared_render);
        if (SUCCEEDED(params->result))
        {
            EnterCriticalSection(&stream->lock);
            stream->overflow_read_frame = 0;
            stream->overflow_frames = 0;
            stream->render_locked = FALSE;
            stream->render_locked_frames = 0;
            stream->resample_offset = 0;
            stream->render_client_frames = 0;
            stream->render_device_frames = 0;
            stream->position_floor = 0;
            stream->render_history_valid = FALSE;
            LeaveCriticalSection(&stream->lock);
        }
        return STATUS_SUCCESS;
    }

    reset_stream_pin(stream);
    if (stream->rt_client_writes &&
        (FAILED(hr = set_stream_state(stream, KSSTATE_ACQUIRE)) ||
         FAILED(hr = set_stream_state(stream, KSSTATE_PAUSE))))
    {
        params->result = hr;
        return STATUS_SUCCESS;
    }
    if (stream->render_ring)
        cancel_render_packets(stream);
    EnterCriticalSection(&stream->lock);
    stream->padding = 0;
    stream->capture_frames = 0;
    stream->capture_locked = FALSE;
    stream->capture_ring_read_frame = 0;
    stream->position = stream->flow == eCapture ? stream->position + stream->capture_ring_frames : 0;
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
    if (stream->rt_client_writes)
        stream->rt_refill_ready = TRUE;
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
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_get_render_buffer(struct get_render_buffer_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);
    UINT32 padding;
    HRESULT hr;

    if (!stream || stream->flow != eRender)
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    if (stream->shared_render)
    {
        hr = shared_render_client_padding(stream, &padding);
        if (FAILED(hr))
        {
            params->result = hr;
            return STATUS_SUCCESS;
        }
    }
    else
    {
        padding = stream->padding;
    }

    EnterCriticalSection(&stream->lock);
    if (stream->render_locked)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_OUT_OF_ORDER;
        return STATUS_SUCCESS;
    }
    if (stream->render_error)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }
    if (!params->frames)
    {
        *params->data = NULL;
        LeaveCriticalSection(&stream->lock);
        params->result = S_OK;
        return STATUS_SUCCESS;
    }
    if (stream->rt_client_writes)
    {
        if (params->frames != stream->buffer_frames)
        {
            LeaveCriticalSection(&stream->lock);
            params->result = AUDCLNT_E_BUFFER_SIZE_ERROR;
            return STATUS_SUCCESS;
        }
        if (!stream->rt_refill_ready)
        {
            LeaveCriticalSection(&stream->lock);
            params->result = AUDCLNT_E_BUFFER_TOO_LARGE;
            return STATUS_SUCCESS;
        }
        stream->render_locked = TRUE;
        stream->render_locked_frames = params->frames;
        stream->rt_locked_period = stream->rt_write_period;
        *params->data = rt_period_data(stream, stream->rt_locked_period);
        LeaveCriticalSection(&stream->lock);
        params->result = S_OK;
        return STATUS_SUCCESS;
    }
    if (padding > stream->buffer_frames ||
        params->frames > stream->buffer_frames - padding)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_BUFFER_TOO_LARGE;
        return STATUS_SUCCESS;
    }

    if (!ensure_frame_buffer(&stream->buffer, &stream->buffer_alloc_frames, params->frames, stream->frame_size))
    {
        LeaveCriticalSection(&stream->lock);
        params->result = E_OUTOFMEMORY;
        return STATUS_SUCCESS;
    }

    stream->render_locked = TRUE;
    stream->render_locked_frames = params->frames;
    *params->data = stream->buffer;
    LeaveCriticalSection(&stream->lock);
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static float reactos_render_peak(const struct reactos_stream *stream, UINT32 frames)
{
    const WAVEFORMATEX *fmt = &stream->format.Format;
    UINT32 channels = fmt->nChannels ? fmt->nChannels : 1;
    UINT32 samples = frames * channels;
    UINT32 i;
    float peak = 0.0f;

    if (!frames || !stream->buffer)
        return 0.0f;
    if (samples > 8192)
        samples = 8192;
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
            LONG v = (LONG)((p[i * 3 + 2] << 24) | (p[i * 3 + 1] << 16) | (p[i * 3] << 8)) >> 8;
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

static HRESULT shared_render_pump(struct reactos_stream *stream)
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

static HRESULT shared_render_queue(struct reactos_stream *stream, const BYTE *data, UINT32 frames)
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

static NTSTATUS reactos_release_render_buffer(struct release_render_buffer_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);
    HRESULT hr;

    params->peak = 0.0f;

    if (!stream || stream->flow != eRender)
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    EnterCriticalSection(&stream->lock);
    if (!stream->render_locked)
    {
        if (!params->written_frames)
        {
            LeaveCriticalSection(&stream->lock);
            params->result = S_OK;
            return STATUS_SUCCESS;
        }
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_OUT_OF_ORDER;
        return STATUS_SUCCESS;
    }
    if (params->written_frames > stream->render_locked_frames)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_INVALID_SIZE;
        return STATUS_SUCCESS;
    }

    if (stream->rt_client_writes)
    {
        BYTE *data = rt_period_data(stream, stream->rt_locked_period);

        stream->render_locked = FALSE;
        stream->render_locked_frames = 0;
        if (stream->render_error)
        {
            LeaveCriticalSection(&stream->lock);
            params->result = AUDCLNT_E_DEVICE_INVALIDATED;
            return STATUS_SUCCESS;
        }
        if (params->flags & AUDCLNT_BUFFERFLAGS_SILENT)
            fill_rt_silence(stream, data, params->written_frames);
        fill_rt_silence(stream, data + (SIZE_T)params->written_frames * stream->device_frame_size,
                        stream->rt_period_frames - params->written_frames);
        if (params->written_frames)
        {
            stream->rt_period_queued_frames[stream->rt_locked_period] = params->written_frames;
            if (stream->rt_locked_period == stream->rt_write_period)
            {
                stream->rt_refill_ready = FALSE;
                stream->padding = stream->buffer_frames;
                if (stream->event)
                    ResetEvent(stream->event);
            }
            MemoryBarrier();
        }
        LeaveCriticalSection(&stream->lock);
        params->result = S_OK;
        return STATUS_SUCCESS;
    }

    if (params->flags & AUDCLNT_BUFFERFLAGS_SILENT)
    {
        FillMemory(stream->buffer,
                   params->written_frames * stream->frame_size,
                   is_pcm_format(&stream->format.Format) &&
                       stream->format.Format.wBitsPerSample == 8 ? 0x80 : 0);
    }

    stream->render_locked = FALSE;
    stream->render_locked_frames = 0;
    if (stream->render_error)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }
    if (!(params->flags & AUDCLNT_BUFFERFLAGS_SILENT))
        params->peak = reactos_render_peak(stream, params->written_frames);
    if (stream->shared_render)
    {
        const BYTE *render_data = stream->buffer;
        UINT32 device_frames = params->written_frames;
        BOOL resample = stream->format.Format.nSamplesPerSec != stream->device_format.Format.nSamplesPerSec;

        if (resample)
            device_frames = (stream->resample_offset + (UINT64)params->written_frames * stream->device_format.Format.nSamplesPerSec) / stream->format.Format.nSamplesPerSec;
        if (params->written_frames)
        {
            apply_render_volume(stream, stream->buffer,
                                params->written_frames);
            if (stream->render_conversion)
            {
                if (!ensure_frame_buffer(&stream->device_buffer, &stream->device_buffer_alloc_frames, device_frames, stream->device_frame_size))
                {
                    LeaveCriticalSection(&stream->lock);
                    params->result = E_OUTOFMEMORY;
                    return STATUS_SUCCESS;
                }
                if (resample)
                    device_frames = resample_render_frames(stream, stream->buffer, params->written_frames, stream->device_buffer);
                else
                    convert_render_frames(stream, stream->buffer, params->written_frames, stream->device_buffer);
                render_data = stream->device_buffer;
            }
        }
        hr = shared_render_queue(stream, render_data, device_frames);
        if (FAILED(hr))
            stream->render_error = ERROR_GEN_FAILURE;
        else
        {
            stream->render_client_frames += params->written_frames;
            stream->render_device_frames += device_frames;
        }
        LeaveCriticalSection(&stream->lock);
        params->result = hr;
        return STATUS_SUCCESS;
    }
    if (params->written_frames)
    {
        UINT32 first_frames;

        first_frames = min(params->written_frames,
                           stream->buffer_frames -
                               stream->render_ring_write_frame);
        CopyMemory(stream->render_ring +
                       (SIZE_T)stream->render_ring_write_frame *
                           stream->frame_size,
                   stream->buffer,
                   (SIZE_T)first_frames * stream->frame_size);
        if (params->written_frames > first_frames)
        {
            CopyMemory(stream->render_ring,
                       stream->buffer +
                           (SIZE_T)first_frames * stream->frame_size,
                       (SIZE_T)(params->written_frames - first_frames) *
                           stream->frame_size);
        }

        stream->render_ring_write_frame =
            (stream->render_ring_write_frame + params->written_frames) %
                stream->buffer_frames;
        stream->render_ring_frames += params->written_frames;
        stream->padding += params->written_frames;
        stream->render_client_frames += params->written_frames;
    }
    LeaveCriticalSection(&stream->lock);
    if (params->written_frames && stream->render_wake_event)
        SetEvent(stream->render_wake_event);
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_get_capture_buffer(struct get_capture_buffer_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (!stream || stream->flow != eCapture || capture_stream_invalidated(stream))
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    *params->data = NULL;
    *params->frames = 0;

    EnterCriticalSection(&stream->lock);
    if (stream->capture_locked)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_OUT_OF_ORDER;
        return STATUS_SUCCESS;
    }

    if (!stream->capture_frames)
    {
        UINT32 packet = capture_packet_frames(stream);
        UINT32 first;

        if (stream->capture_ring_frames < packet)
        {
            LeaveCriticalSection(&stream->lock);
            params->result = AUDCLNT_S_BUFFER_EMPTY;
            return STATUS_SUCCESS;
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
    *params->data = stream->buffer;
    *params->frames = stream->capture_frames;
    *params->flags = stream->capture_packet_flags;
    if (params->devpos)
        *params->devpos = stream->capture_packet_position;
    if (params->qpcpos)
        *params->qpcpos = stream->capture_packet_qpc_100ns;
    LeaveCriticalSection(&stream->lock);
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_release_capture_buffer(struct release_capture_buffer_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (!stream || stream->flow != eCapture || capture_stream_invalidated(stream))
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    EnterCriticalSection(&stream->lock);
    if (!stream->capture_locked)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = params->done ? AUDCLNT_E_OUT_OF_ORDER : S_OK;
        return STATUS_SUCCESS;
    }

    if (params->done && params->done != stream->capture_frames)
    {
        LeaveCriticalSection(&stream->lock);
        params->result = AUDCLNT_E_INVALID_SIZE;
        return STATUS_SUCCESS;
    }

    stream->capture_locked = FALSE;
    if (params->done)
    {
        stream->capture_frames = 0;
        stream->padding = stream->capture_ring_frames;
    }
    LeaveCriticalSection(&stream->lock);
    params->result = S_OK;
    return STATUS_SUCCESS;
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

static double read_device_sample(const struct reactos_stream *stream, const BYTE *data)
{
    float sample;

    if (!stream->engine_float)
        return read_pcm_sample(data, stream->device_format.Format.wBitsPerSample,
                               stream->device_format.Samples.wValidBitsPerSample) / 2147483648.0;

    memcpy(&sample, data, sizeof(sample));
    return sample;
}

static UINT32 convert_capture_frames(struct reactos_stream *stream, const BYTE *source, UINT32 source_frames, BYTE *destination, UINT32 destination_capacity)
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

static void capture_ring_append(struct reactos_stream *stream, const BYTE *frames, UINT32 count)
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

static void signal_capture_packet(struct reactos_stream *stream)
{
    if (stream->event && stream->capture_ring_frames >= capture_packet_frames(stream))
        SetEvent(stream->event);
}

static void capture_store_device_frames(struct reactos_stream *stream, const BYTE *frames, UINT32 count)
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

static void reactos_shared_capture_timer_loop(struct reactos_stream *stream)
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

static void reactos_capture_timer_loop(struct reactos_stream *stream)
{
    UINT32 used;
    DWORD error;

    while (stream_from_handle((stream_handle)(ULONG_PTR)stream))
    {
        used = 0;
        if (!stream_io_wait(stream, TRUE, stream->device_buffer, stream->device_period_frames * stream->device_frame_size, &used))
        {
            error = GetLastError();
            if (error == ERROR_OPERATION_ABORTED)
                break;

            WARN("ReadFile(WDMAUD) failed for capture stream, error %lu.\n", error);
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

static void reactos_capture_rt_timer_loop(struct reactos_stream *stream)
{
    HANDLE waits[2] = { stream->stop_event, stream->rt_event };
    UINT32 device_frame, available, frames, first;
    BOOL appended;

    while (stream_from_handle((stream_handle)(ULONG_PTR)stream))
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

static void reactos_render_rt_timer_loop(struct reactos_stream *stream)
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
            if (advanced && stream->event && !stream->rt_client_writes)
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

static void reactos_shared_render_timer_loop(struct reactos_stream *stream)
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
    struct reactos_stream *stream = param;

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

static NTSTATUS reactos_is_format_supported(struct is_format_supported_params *params)
{
    HRESULT hr;

    if (params->share == AUDCLNT_SHAREMODE_SHARED)
    {
        WAVEFORMATEXTENSIBLE mix;

        params->result =
            fill_shared_mix_format(params->device, params->flow, &mix) &&
            shared_render_conversion_supported(params->fmt_in, &mix.Format, FALSE) ?
                S_OK : AUDCLNT_E_UNSUPPORTED_FORMAT;
        return STATUS_SUCCESS;
    }

    hr = validate_format(params->device, params->flow, params->fmt_in);

    params->result = SUCCEEDED(hr) ? S_OK : hr;
    return STATUS_SUCCESS;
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

static NTSTATUS reactos_get_loopback_capture_device(struct get_loopback_capture_device_params *params)
{
    EDataFlow flow;
    DWORD index;
    char name[64];
    int length;

    if (!parse_device_name(params->device, &flow, &index) || flow != eRender)
    {
        params->result = AUDCLNT_E_WRONG_ENDPOINT_TYPE;
        return STATUS_SUCCESS;
    }
    length = snprintf(name, sizeof(name), "%s%s:%lu", REACTOS_DEVICE_PREFIX, REACTOS_DEVICE_LOOPBACK, index) + 1;
    if (!params->ret_device || params->ret_device_len < (UINT)length)
    {
        params->ret_device_len = length;
        params->result = STATUS_BUFFER_TOO_SMALL;
        return STATUS_SUCCESS;
    }
    memcpy(params->ret_device, name, length);
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_get_mix_format(struct get_mix_format_params *params)
{
    fill_shared_mix_format(params->device, params->flow, params->fmt);
    float_mix_format_from_device(params->fmt);
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_get_device_period(struct get_device_period_params *params)
{
    REFERENCE_TIME def_period = REACTOS_DEFAULT_PERIOD, min_period = REACTOS_MIN_PERIOD;
    WAVEFORMATEXTENSIBLE mix;
    EDataFlow flow;
    DWORD index;

    if (parse_device_name(params->device, &flow, &index) && fill_mix_format(params->device, params->flow, &mix))
        get_packet_periods(flow, index, &mix.Format, &def_period, &min_period);
    if (params->def_period)
        *params->def_period = def_period;
    if (params->min_period)
        *params->min_period = min_period;
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_get_buffer_size(struct get_buffer_size_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (!stream || capture_stream_invalidated(stream))
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    *params->frames = stream->buffer_frames;
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_get_latency(struct get_latency_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (stream && capture_stream_invalidated(stream))
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    *params->latency = stream ? stream->latency : REACTOS_DEFAULT_PERIOD;
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_get_current_padding(struct get_current_padding_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (!stream || capture_stream_invalidated(stream))
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    if (stream->shared_render)
    {
        params->result = shared_render_client_padding(stream, params->padding);
    }
    else
    {
        EnterCriticalSection(&stream->lock);
        *params->padding = stream->padding;
        LeaveCriticalSection(&stream->lock);
        params->result = S_OK;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_get_next_packet_size(struct get_next_packet_size_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (!stream || capture_stream_invalidated(stream))
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    EnterCriticalSection(&stream->lock);
    *params->frames = stream->capture_frames;
    if (!*params->frames && stream->capture_ring_frames >= capture_packet_frames(stream))
        *params->frames = capture_packet_frames(stream);
    LeaveCriticalSection(&stream->lock);
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_get_frequency(struct get_frequency_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (!stream)
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    *params->freq = stream->format.Format.nSamplesPerSec;
    if (stream->shared_render || stream->shared_capture)
        *params->freq *= stream->format.Format.nBlockAlign;
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_get_position(struct get_position_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (!stream || capture_stream_invalidated(stream))
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    if (stream->shared_render)
    {
        params->result = reactos_shared_render_get_position(stream->shared_render, params->pos, params->qpctime);
        if (SUCCEEDED(params->result))
        {
            UINT64 position = *params->pos;
            UINT32 device_rate = stream->device_format.Format.nSamplesPerSec;
            UINT32 client_rate = stream->format.Format.nSamplesPerSec;

            EnterCriticalSection(&stream->lock);
            if (position >= stream->render_device_frames)
                *params->pos = stream->render_client_frames;
            else
                *params->pos = (position / device_rate) * client_rate + (position % device_rate) * client_rate / device_rate;
            if (!stream->started)
            {
                UINT32 padding;

                if (SUCCEEDED(shared_render_client_padding(stream, &padding)))
                    *params->pos = stream->render_client_frames - padding;
            }
            if (*params->pos < stream->position_floor)
                *params->pos = stream->position_floor;
            stream->position_floor = *params->pos;
            *params->pos *= stream->format.Format.nBlockAlign;
            LeaveCriticalSection(&stream->lock);
        }
        return STATUS_SUCCESS;
    }

    if (stream->flow == eCapture)
    {
        EnterCriticalSection(&stream->lock);
        *params->pos = stream->position + stream->capture_ring_frames - stream->capture_clock_base;
        if (stream->shared_capture)
            *params->pos *= stream->format.Format.nBlockAlign;
        if (params->qpctime)
            *params->qpctime = query_performance_time_100ns();
        LeaveCriticalSection(&stream->lock);
    }
    else if (stream->rt_enabled)
    {
        EnterCriticalSection(&stream->lock);
        *params->pos = stream->position;
        if (stream->flow == eRender && !stream->rt_client_writes && *params->pos > stream->render_client_frames)
            *params->pos = stream->render_client_frames;
        if (params->qpctime)
        {
            *params->qpctime = stream->position_qpc_100ns ?
                stream->position_qpc_100ns :
                query_performance_time_100ns();
        }
        LeaveCriticalSection(&stream->lock);
    }
    else
    {
        *params->pos = query_stream_position(stream);
        if (params->qpctime)
            *params->qpctime = query_performance_time_100ns();
    }
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_set_event_handle(struct set_event_handle_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);
    HANDLE event;

    if (!stream)
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    if (!stream->event_callback)
    {
        params->result = AUDCLNT_E_EVENTHANDLE_NOT_EXPECTED;
        return STATUS_SUCCESS;
    }

    if (stream->owns_event)
    {
        params->result = E_UNEXPECTED;
        return STATUS_SUCCESS;
    }

    if (DuplicateHandle(GetCurrentProcess(), params->event, GetCurrentProcess(), &event, 0, FALSE, DUPLICATE_SAME_ACCESS))
    {
        if (stream->owns_event)
            CloseHandle(stream->event);
        stream->event = event;
        stream->owns_event = TRUE;
    }
    else
    {
        stream->event = params->event;
    }
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_set_sample_rate(struct set_sample_rate_params *params)
{
    params->result = S_OK;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_is_started(struct is_started_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);

    if (!stream)
    {
        params->result = AUDCLNT_E_DEVICE_INVALIDATED;
        return STATUS_SUCCESS;
    }

    params->result = stream->started ? S_OK : S_FALSE;
    return STATUS_SUCCESS;
}

static NTSTATUS reactos_set_volumes(struct set_volumes_params *params)
{
    struct reactos_stream *stream = stream_from_handle(params->stream);
    float master_volume;
    BOOL passthrough = TRUE;
    WORD channel;

    if (!stream)
        return STATUS_SUCCESS;

    master_volume = params->master_volume;
    if (!(master_volume >= 0.0f))
        master_volume = 0.0f;
    else if (master_volume > 1.0f)
        master_volume = 1.0f;

    EnterCriticalSection(&stream->lock);
    for (channel = 0; channel < stream->format.Format.nChannels; ++channel)
    {
        float stream_volume = params->volumes ? params->volumes[channel] : 1.0f;
        float session_volume = params->session_volumes ? params->session_volumes[channel] : 1.0f;
        float volume;

        if (!(stream_volume >= 0.0f))
            stream_volume = 0.0f;
        else if (stream_volume > 1.0f)
            stream_volume = 1.0f;
        if (!(session_volume >= 0.0f))
            session_volume = 0.0f;
        else if (session_volume > 1.0f)
            session_volume = 1.0f;

        volume = master_volume * stream_volume * session_volume;
        stream->channel_volumes[channel] = volume;
        if (volume != 1.0f)
            passthrough = FALSE;
    }
    stream->volume_passthrough = passthrough ||
                                 reactos_is_passthrough_format(&stream->format.Format, NULL);
    LeaveCriticalSection(&stream->lock);
    return STATUS_SUCCESS;
}

NTSTATUS reactos_mmdevapi_call(unsigned int code, void *args)
{
    switch (code)
    {
        case process_attach:
        case process_detach:
            return STATUS_SUCCESS;

        case main_loop_start:
        case main_loop_stop:
            return STATUS_SUCCESS;

        case get_endpoint_ids:
            fill_endpoint_ids(args);
            return STATUS_SUCCESS;

        case create_stream:
            return reactos_create_stream(args);

        case release_stream:
            return reactos_release_stream(args);

        case start:
            return reactos_start(args);

        case stop:
            return reactos_stop(args);

        case reset:
            return reactos_reset(args);

        case midi_get_driver:
            ((WCHAR *)args)[0] = 0;
            return STATUS_SUCCESS;

        case get_render_buffer:
            return reactos_get_render_buffer(args);

        case release_render_buffer:
            return reactos_release_render_buffer(args);

        case get_capture_buffer:
            return reactos_get_capture_buffer(args);

        case release_capture_buffer:
            return reactos_release_capture_buffer(args);

        case is_format_supported:
            return reactos_is_format_supported(args);

        case get_loopback_capture_device:
            return reactos_get_loopback_capture_device(args);

        case get_mix_format:
            return reactos_get_mix_format(args);

        case get_device_period:
            return reactos_get_device_period(args);

        case get_buffer_size:
            return reactos_get_buffer_size(args);

        case get_latency:
            return reactos_get_latency(args);

        case get_current_padding:
            return reactos_get_current_padding(args);

        case get_next_packet_size:
            return reactos_get_next_packet_size(args);

        case get_frequency:
            return reactos_get_frequency(args);

        case get_position:
            return reactos_get_position(args);

        case set_volumes:
            return reactos_set_volumes(args);

        case set_event_handle:
            return reactos_set_event_handle(args);

        case set_sample_rate:
            return reactos_set_sample_rate(args);

        case test_connect:
        {
            struct test_connect_params *params = args;
            params->priority = Priority_Preferred;
            return STATUS_SUCCESS;
        }

        case is_started:
            return reactos_is_started(args);

        case get_prop_value:
        {
            struct get_prop_value_params *params = args;
            params->result = reactos_get_prop_value(params);
            return STATUS_SUCCESS;
        }

        case midi_init:
        {
            struct midi_init_params *params = args;
            *params->err = MMSYSERR_NODRIVER;
            return STATUS_SUCCESS;
        }

        case midi_release:
            return STATUS_SUCCESS;

        case midi_out_message:
        {
            struct midi_out_message_params *params = args;
            *params->err = MMSYSERR_NODRIVER;
            params->notify->send_notify = FALSE;
            return STATUS_SUCCESS;
        }

        case midi_in_message:
        {
            struct midi_in_message_params *params = args;
            *params->err = MMSYSERR_NODRIVER;
            params->notify->send_notify = FALSE;
            return STATUS_SUCCESS;
        }

        case midi_notify_wait:
        {
            struct midi_notify_wait_params *params = args;
            *params->quit = TRUE;
            params->notify->send_notify = FALSE;
            return STATUS_SUCCESS;
        }

        case aux_message:
        {
            struct aux_message_params *params = args;
            *params->err = MMSYSERR_NODRIVER;
            return STATUS_SUCCESS;
        }

        default:
            FIXME("Unhandled ReactOS mmdevapi backend call %u.\n", code);
            return STATUS_NOT_IMPLEMENTED;
    }
}
