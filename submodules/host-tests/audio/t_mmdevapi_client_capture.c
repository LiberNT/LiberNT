/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An exclusive event capture stream works from the driver's signal and the calls of its client alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#undef YieldProcessor
static void wait_a_frame(void);
#define YieldProcessor wait_a_frame
#include "dll/win32/audioses/ksbackend.c"
#include <hostcheck.h>

const GUID GUID_NULL;
const GUID KSDATAFORMAT_SUBTYPE_PCM = { STATIC_KSDATAFORMAT_SUBTYPE_PCM };
const GUID KSDATAFORMAT_SUBTYPE_IEEE_FLOAT = { STATIC_KSDATAFORMAT_SUBTYPE_IEEE_FLOAT };

#define RATE 48000
#define PERIOD 480
#define FRAME_SIZE 4
#define TICKS(frames) ((UINT64)(frames) * 10000000 / RATE)
#define MAX_EVENTS 8

static struct audio_stream *stream;
static UINT32 dma[2 * PERIOD];
static BOOL event_set[MAX_EVENTS];
static HANDLE driver_events[2];
static HANDLE const client_event = (HANDLE)0x1000;
static unsigned int events, driver_slots, threads, open_pins, exclusive, opened_exclusive;
/* The cursor is at recorded; the frames before stored are in memory. The signal for a half comes when the half is stored, or early
 * frames before the cursor is at its end, or late frames after that. A cursor that lags has a negative number of unstored frames. */
static UINT64 recorded, stored, now, origin;
static UINT32 fifo, early, late, signalled_halves, run_after_query, run_before_pause, yields;
static int back, unstored;
static BOOL running, stalled;
static KSSTATE pin_state;

static void signal_driver_events(void)
{
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(driver_events); ++i)
    {
        if (driver_events[i])
            event_set[(ULONG_PTR)driver_events[i]] = TRUE;
    }
    ++signalled_halves;
}

static void run_device(UINT32 frames)
{
    while (frames--)
    {
        ++recorded;
        now = origin + TICKS(recorded);
        while ((INT64)stored + unstored < (INT64)recorded)
        {
            dma[stored % (2 * PERIOD)] = (UINT32)stored;
            ++stored;
        }
        if (early ? recorded + early == (UINT64)(signalled_halves + 1) * PERIOD :
                         stored == (UINT64)(signalled_halves + 1) * PERIOD + late)
            signal_driver_events();
    }
}

static void pass_time(UINT32 frames)
{
    origin += TICKS(frames);
    now += TICKS(frames);
}

void WINAPI InitializeCriticalSection(CRITICAL_SECTION *section) {}
void WINAPI DeleteCriticalSection(CRITICAL_SECTION *section) {}
void WINAPI EnterCriticalSection(CRITICAL_SECTION *section) {}
void WINAPI LeaveCriticalSection(CRITICAL_SECTION *section) {}
HANDLE WINAPI GetCurrentProcess(void) { return (HANDLE)-1; }
BOOL WINAPI CloseHandle(HANDLE handle) { return TRUE; }
BOOL WINAPI CancelIo(HANDLE file) { return TRUE; }
BOOL WINAPI CancelIoEx(HANDLE file, LPOVERLAPPED overlapped) { return TRUE; }
BOOL WINAPI SetThreadPriority(HANDLE thread, int priority) { return TRUE; }
DWORD WINAPI GetLastError(void) { return ERROR_NOT_FOUND; }
void WINAPI SetLastError(DWORD error) {}

BOOL WINAPI QueryPerformanceCounter(PLARGE_INTEGER counter)
{
    counter->QuadPart = now;
    return TRUE;
}

BOOL WINAPI QueryPerformanceFrequency(PLARGE_INTEGER frequency)
{
    frequency->QuadPart = 10000000;
    return TRUE;
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES attributes, BOOL manual, BOOL state, LPCWSTR name)
{
    if (++events == MAX_EVENTS)
        abort();
    event_set[events] = state;
    return (HANDLE)(ULONG_PTR)events;
}

BOOL WINAPI DuplicateHandle(HANDLE from, HANDLE source, HANDLE to, LPHANDLE target, DWORD access, BOOL inherit, DWORD options)
{
    HOST_CHECK(source == client_event);
    *target = CreateEventW(NULL, FALSE, FALSE, NULL);
    return TRUE;
}

BOOL WINAPI SetEvent(HANDLE event)
{
    event_set[(ULONG_PTR)event] = TRUE;
    return TRUE;
}

BOOL WINAPI ResetEvent(HANDLE event)
{
    event_set[(ULONG_PTR)event] = FALSE;
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE event, DWORD timeout)
{
    /* The timer thread, which never runs here */
    if (event == (HANDLE)0x2000)
        return WAIT_OBJECT_0;
    if (!event_set[(ULONG_PTR)event])
        return WAIT_TIMEOUT;
    event_set[(ULONG_PTR)event] = FALSE;
    return WAIT_OBJECT_0;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES attributes, SIZE_T size, LPTHREAD_START_ROUTINE start, LPVOID context,
                           DWORD flags, LPDWORD id)
{
    ++threads;
    return (HANDLE)0x2000;
}

/* Another thread would keep the processor for its whole time slice */
BOOL WINAPI SwitchToThread(void)
{
    HOST_CHECK(!"the client keeps the processor");
    wait_a_frame();
    return TRUE;
}

static void wait_a_frame(void)
{
    if (++yields > 100000)
        abort();
    if (running && !stalled)
        run_device(1);
    else
        pass_time(1);
}

BOOL endpoint_find_device(const GUID *guid, EDataFlow *flow, DWORD *index)
{
    *flow = eCapture;
    *index = 0;
    return TRUE;
}

BOOL ks_supports_format(EDataFlow flow, DWORD index, const WAVEFORMATEX *format) { return TRUE; }
DWORD ks_endpoint_state(EDataFlow flow, DWORD index) { return DEVICE_STATE_ACTIVE; }
WCHAR *ks_wave_filter(EDataFlow flow, DWORD index, ULONG *pin) { return NULL; }

HRESULT ks_open_pin(EDataFlow flow, DWORD index, const WAVEFORMATEXTENSIBLE *format, HANDLE *pin)
{
    ++open_pins;
    *pin = (HANDLE)0x3000;
    return S_OK;
}

HRESULT reactos_shared_capture_live_format(DWORD index, WAVEFORMATEXTENSIBLE *format)
{
    ZeroMemory(format, sizeof(*format));
    format->Format.wFormatTag = WAVE_FORMAT_PCM;
    format->Format.nChannels = 2;
    format->Format.nSamplesPerSec = RATE;
    format->Format.wBitsPerSample = 16;
    format->Format.nBlockAlign = FRAME_SIZE;
    format->Format.nAvgBytesPerSec = RATE * FRAME_SIZE;
    return S_OK;
}

HRESULT reactos_shared_capture_open_exclusive(DWORD index, const WAVEFORMATEXTENSIBLE *format,
                                              const struct reactos_capture_transport_ops *ops,
                                              struct reactos_shared_capture_sink **opened)
{
    HOST_CHECK(!exclusive && !open_pins);
    exclusive = TRUE;
    ++opened_exclusive;
    *opened = (struct reactos_shared_capture_sink *)0x4000;
    return S_OK;
}

void reactos_shared_capture_close_exclusive(struct reactos_shared_capture_sink *endpoint)
{
    HOST_CHECK(exclusive && endpoint == (struct reactos_shared_capture_sink *)0x4000);
    exclusive = FALSE;
}

void reactos_shared_render_release(struct reactos_shared_render_client *client) {}
void reactos_shared_render_close_exclusive(struct reactos_shared_render_exclusive *render) {}

BOOL ks_set_pin_state(HANDLE pin, KSSTATE state)
{
    if (state == KSSTATE_ACQUIRE && pin_state == KSSTATE_STOP)
    {
        recorded = stored = signalled_halves = 0;
        origin = now;
    }
    if (running && state != KSSTATE_RUN)
    {
        run_device(run_before_pause);
        run_before_pause = 0;
    }
    running = state == KSSTATE_RUN;
    pin_state = state;
    return TRUE;
}

BOOL ks_ioctl(HANDLE object, DWORD code, void *input, DWORD input_size, void *output, DWORD output_size, DWORD *returned)
{
    KSPROPERTY *property = input;
    KSAUDIO_POSITION *position = output;
    KSRTAUDIO_BUFFER *buffer = output;
    HANDLE event;
    unsigned int i;

    if (code != IOCTL_KS_PROPERTY)
    {
        if (*(KSRESET *)input == KSRESET_BEGIN)
            pin_state = KSSTATE_STOP;
        return TRUE;
    }
    if (returned)
        *returned = output_size;
    switch (IsEqualGUID(&property->Set, &rt_audio_property_set) ? property->Id : ~0u)
    {
        case KSPROPERTY_RTAUDIO_BUFFER_WITH_NOTIFICATION:
            HOST_CHECK(((KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION *)input)->NotificationCount == 2);
            ZeroMemory(buffer, sizeof(*buffer));
            buffer->BufferAddress = dma;
            buffer->ActualBufferSize = sizeof(dma);
            return TRUE;
        case KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT:
            for (i = 0; i < driver_slots; ++i)
            {
                if (driver_events[i])
                    continue;
                driver_events[i] = ((KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY *)input)->NotificationEvent;
                return TRUE;
            }
            return FALSE;
        case KSPROPERTY_RTAUDIO_UNREGISTER_NOTIFICATION_EVENT:
            event = ((KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY *)input)->NotificationEvent;
            for (i = 0; i < ARRAYSIZE(driver_events); ++i)
            {
                if (driver_events[i] != event)
                    continue;
                driver_events[i] = NULL;
                return TRUE;
            }
            HOST_CHECK(!"the event was registered");
            return FALSE;
        case ~0u:
            break;
        default:
            return FALSE;
    }
    if (property->Id != KSPROPERTY_AUDIO_POSITION || output_size != sizeof(*position))
        abort();
    position->PlayOffset = position->WriteOffset = 0;
    if (running)
    {
        UINT64 cursor = recorded > (UINT64)back ? recorded - back : 0;

        position->PlayOffset = cursor % (2 * PERIOD) * FRAME_SIZE;
        position->WriteOffset = (cursor > fifo ? cursor - fifo : 0) % (2 * PERIOD) * FRAME_SIZE;
        /* The device goes on before the caller has worked with the answer */
        run_device(run_after_query);
        run_after_query = 0;
    }
    return TRUE;
}

static BOOL take_event(void)
{
    return WaitForSingleObject(stream->event, 0) == WAIT_OBJECT_0;
}

static void open_client(void)
{
    static WAVEFORMATEXTENSIBLE format;
    struct stream_request request = { { 0 }, eCapture, AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 100000, 100000,
                                      &format.Format };
    UINT32 aligned;

    reactos_shared_capture_live_format(0, &format);
    memset(dma, 0xee, sizeof(dma));
    ZeroMemory(driver_events, sizeof(driver_events));
    ZeroMemory(event_set, sizeof(event_set));
    events = threads = open_pins = exclusive = yields = run_after_query = 0;
    recorded = stored = signalled_halves = 0;
    running = FALSE;
    back = 0;
    pin_state = KSSTATE_STOP;
    now = origin = 10000000;
    if (stream_create(&request, &stream, &aligned) != S_OK || stream_set_event(stream, client_event) != S_OK)
        abort();
}

static void start_client(void)
{
    open_client();
    HOST_CHECK(stream_start(stream) == S_OK);
}

static void close_client(void)
{
    stream_destroy(stream);
    HOST_CHECK(!driver_events[0] && !driver_events[1] && !exclusive);
}

static UINT64 packet_position, packet_time;
static DWORD packet_flags;
static UINT32 *packet_data;

static HRESULT get_packet(void)
{
    UINT32 frames, i, wrong = 0;
    BYTE *data;
    HRESULT hr;

    packet_data = NULL;
    hr = stream_get_capture_buffer(stream, &data, &frames, &packet_flags, &packet_position, &packet_time);
    if (hr != S_OK)
        return hr;
    packet_data = (UINT32 *)data;
    HOST_CHECK(frames == PERIOD);
    /* Each frame holds its number */
    for (i = 0; i < PERIOD; ++i)
        wrong += packet_data[i] != (UINT32)packet_position + i;
    HOST_CHECK_MSG(!wrong, "%u frames of the packet at %u are from another half, the first is %u", wrong, (UINT32)packet_position,
                   packet_data[0]);
    return hr;
}

/* Returns the position of the packet, or -1 */
static int read_packet(void)
{
    if (get_packet() != S_OK)
        return -1;
    HOST_CHECK(stream_release_capture_buffer(stream, PERIOD) == S_OK);
    return (int)packet_position;
}

static UINT32 next_packet(void)
{
    UINT32 frames = ~0u;

    HOST_CHECK(stream_get_next_packet(stream, &frames) == S_OK);
    return frames;
}

static UINT32 ask_padding(void)
{
    UINT32 frames = ~0u;

    HOST_CHECK(stream_get_padding(stream, &frames) == S_OK);
    return frames;
}

static UINT64 ask_position(void)
{
    UINT64 position = ~0ull, time = 0;

    HOST_CHECK(stream_get_position(stream, &position, &time) == S_OK);
    return position;
}

static void set_device(UINT32 new_fifo, int new_unstored, UINT32 new_early, UINT32 new_late, UINT32 slots)
{
    fifo = new_fifo;
    unstored = new_unstored;
    early = new_early;
    late = new_late;
    driver_slots = slots;
}

static void test_events(void)
{
    unsigned int i;

    set_device(0, 0, 0, 0, 2);
    start_client();
    HOST_CHECK(threads == 0);
    HOST_CHECK(driver_events[0] == stream->event || driver_events[1] == stream->event);
    HOST_CHECK(!next_packet() && !ask_padding() && read_packet() == -1);
    for (i = 0; i < 50; ++i)
    {
        HOST_CHECK(!take_event());
        run_device(PERIOD);
        HOST_CHECK(take_event());
        HOST_CHECK(next_packet() == PERIOD && ask_padding() == PERIOD);
        HOST_CHECK(read_packet() == (int)(i * PERIOD));
        HOST_CHECK(packet_flags == (i ? 0 : AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY));
        HOST_CHECK(packet_time >= 10000000 + TICKS(i * PERIOD) - 2 && packet_time <= 10000000 + TICKS(i * PERIOD) + 2);
        HOST_CHECK(!next_packet() && !ask_padding() && read_packet() == -1);
        HOST_CHECK(ask_position() == recorded);
    }
    close_client();
}

/* A driver that takes one event gives it to the client */
static void test_one_event(void)
{
    set_device(100, 100, 0, 0, 1);
    start_client();
    HOST_CHECK(driver_events[0] == stream->event);
    run_device(PERIOD + 100);
    HOST_CHECK(take_event());
    HOST_CHECK(read_packet() == 0);
    run_device(PERIOD);
    HOST_CHECK(take_event());
    HOST_CHECK(read_packet() == PERIOD);
    close_client();

    set_device(0, 0, 40, 0, 1);
    start_client();
    run_device(PERIOD - 40);
    HOST_CHECK(take_event());
    HOST_CHECK(read_packet() == 0);
    HOST_CHECK(recorded >= PERIOD);
    close_client();
}

static void test_clock(void)
{
    set_device(100, 100, 0, 0, 2);
    start_client();
    run_device(130);
    HOST_CHECK(ask_position() == 130);
    back = 20;
    HOST_CHECK(ask_position() == 130);
    back = 0;
    run_device(PERIOD * 7);
    HOST_CHECK(ask_position() == 130 + PERIOD * 7);
    HOST_CHECK(stream_stop(stream) == S_OK);
    HOST_CHECK(ask_position() == 130 + PERIOD * 7);
    close_client();
}

/* The signal comes before the half is complete: the client gets it when it is */
static void test_early_signal(void)
{
    unsigned int i;

    set_device(100, 0, 40, 0, 2);
    start_client();
    run_device(PERIOD - 40);
    for (i = 0; i < 8; ++i)
    {
        HOST_CHECK(take_event());
        HOST_CHECK(i % 2 || next_packet() == PERIOD);
        HOST_CHECK(read_packet() == (int)(i * PERIOD));
        HOST_CHECK(!(packet_flags && i));
        HOST_CHECK(recorded >= (UINT64)(i + 1) * PERIOD);
        run_device((UINT32)((i + 2) * PERIOD - 40 - recorded));
    }
    close_client();
}

/* The driver has signalled the next end already, so the device may be overwriting the half before it */
static void test_two_signals(void)
{
    set_device(0, -40, 40, 0, 2);
    start_client();
    run_device(PERIOD - 40);
    HOST_CHECK(take_event());
    HOST_CHECK(read_packet() == 0 && recorded == PERIOD);
    run_device(PERIOD * 2 - 40);
    HOST_CHECK(take_event());
    HOST_CHECK(!ask_padding());
    HOST_CHECK(read_packet() == PERIOD * 2);
    HOST_CHECK(recorded == PERIOD * 3);
    HOST_CHECK(packet_flags == AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY);
    close_client();
}

/* The signal is for the end before the last one, and the device still holds frames of the last half */
static void test_old_signal(void)
{
    set_device(100, 100, 0, 0, 2);
    start_client();
    run_device(PERIOD + 100);
    HOST_CHECK(read_packet() == 0);
    run_device(PERIOD * 2 - 70);
    HOST_CHECK(take_event());
    HOST_CHECK(read_packet() == PERIOD * 2);
    HOST_CHECK(stored >= PERIOD * 3);
    close_client();
}

/* The cursor has passed the end, but the last frames are not in memory and the driver has not signalled */
static void test_unstored_frames(void)
{
    set_device(100, 100, 0, 0, 2);
    start_client();
    run_device(PERIOD + 30);
    HOST_CHECK(!take_event());
    HOST_CHECK(!ask_padding());
    HOST_CHECK(read_packet() == 0);
    HOST_CHECK(stored >= PERIOD);
    close_client();

    /* The signal proves it at once, whatever the FIFO of the device */
    set_device(128, 0, 0, 0, 2);
    start_client();
    run_device(PERIOD);
    HOST_CHECK(take_event());
    HOST_CHECK(ask_padding() == PERIOD);
    HOST_CHECK(read_packet() == 0 && recorded == PERIOD);
    close_client();
}

/* One signal can stand for two ends: the reads after that wait for nothing */
static void test_merged_signals(void)
{
    unsigned int i;

    set_device(128, 0, 0, 0, 2);
    start_client();
    run_device(PERIOD);
    HOST_CHECK(read_packet() == 0);
    run_device(PERIOD * 2);
    HOST_CHECK(read_packet() == PERIOD * 2);
    for (i = 4; i < 10; ++i)
    {
        run_device((UINT32)(i * PERIOD - recorded));
        yields = 0;
        HOST_CHECK(read_packet() == (int)((i - 1) * PERIOD));
        HOST_CHECK(!yields && !packet_flags);
    }
    close_client();
}

/* A signal that comes in the second part of the next half is late, not early: a client that is slow then loses nothing */
static void test_late_signal(void)
{
    set_device(0, 0, 0, 300, 2);
    start_client();
    run_device(PERIOD + 250);
    HOST_CHECK(read_packet() == 0);
    run_device(60);
    HOST_CHECK(next_packet() == 0 && !yields);
    run_device(PERIOD + 120);
    yields = 0;
    HOST_CHECK(read_packet() == PERIOD);
    HOST_CHECK(!yields && !packet_flags);
    close_client();
}

/* A held up interrupt can come after the client took one signal for two ends. The driver still does not signal early, and a slow client
 * loses nothing. */
static void test_held_up_signal(void)
{
    set_device(100, 0, 0, 0, 2);
    start_client();
    run_device(PERIOD);
    HOST_CHECK(read_packet() == 0);
    run_device(PERIOD * 2 + 150);
    HOST_CHECK(read_packet() == PERIOD * 2);
    run_device(200);
    signal_driver_events();
    --signalled_halves;
    HOST_CHECK(!next_packet() && !yields);
    run_device(PERIOD - 350);
    HOST_CHECK(read_packet() == PERIOD * 3);
    run_device(PERIOD + 400);
    HOST_CHECK(read_packet() == PERIOD * 4);
    HOST_CHECK(!yields && !packet_flags);
    close_client();
}

/* A late client gets the last finished half and hears of the gap */
static void test_missed(UINT32 periods, UINT32 frames)
{
    set_device(0, 0, 0, 0, 2);
    start_client();
    run_device(PERIOD);
    HOST_CHECK(take_event());
    HOST_CHECK(read_packet() == 0);
    run_device(PERIOD * periods + frames);
    HOST_CHECK(take_event());
    HOST_CHECK(next_packet() == PERIOD);
    HOST_CHECK(read_packet() == (int)(PERIOD * periods));
    HOST_CHECK(packet_flags == (periods > 1 ? AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY : 0));
    HOST_CHECK(read_packet() == -1);
    HOST_CHECK(ask_position() == recorded);
    run_device(PERIOD - frames);
    HOST_CHECK(take_event());
    HOST_CHECK(read_packet() == (int)(PERIOD * (periods + 1)));
    HOST_CHECK(!packet_flags);
    close_client();
}

/* The device begins to overwrite the half between the look at its position and the copy */
static void test_overwritten(UINT32 frames)
{
    set_device(0, 0, 0, 0, 2);
    start_client();
    run_device(PERIOD * 2 - 10);
    HOST_CHECK(take_event());
    run_after_query = frames;
    HOST_CHECK(read_packet() == (int)((recorded / PERIOD - 1) * PERIOD));
    HOST_CHECK(packet_flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY);
    close_client();
}

static void test_held(void)
{
    UINT32 *data;

    set_device(0, 0, 0, 0, 2);
    start_client();
    run_device(PERIOD);
    HOST_CHECK(take_event());
    HOST_CHECK(get_packet() == S_OK);
    if (!(data = packet_data))
        return;
    run_device(PERIOD * 3 + 100);
    HOST_CHECK(data[0] == 0 && data[PERIOD - 1] == PERIOD - 1);
    HOST_CHECK(get_packet() == AUDCLNT_E_OUT_OF_ORDER);
    HOST_CHECK(stream_release_capture_buffer(stream, PERIOD / 2) == AUDCLNT_E_INVALID_SIZE);
    HOST_CHECK(stream_release_capture_buffer(stream, PERIOD) == S_OK);
    HOST_CHECK(read_packet() == PERIOD * 3);
    HOST_CHECK(packet_flags == AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY);

    /* ReleaseBuffer(0) keeps the packet */
    run_device(PERIOD);
    HOST_CHECK(get_packet() == S_OK && packet_position == PERIOD * 4);
    HOST_CHECK(stream_release_capture_buffer(stream, 0) == S_OK);
    HOST_CHECK(next_packet() == PERIOD);
    run_device(PERIOD);
    HOST_CHECK(read_packet() == PERIOD * 4);
    HOST_CHECK(read_packet() == PERIOD * 5 && !packet_flags);
    close_client();
}

static void test_stop(void)
{
    set_device(100, 100, 0, 0, 2);
    start_client();
    run_device(PERIOD + 200);
    HOST_CHECK(read_packet() == 0);
    run_device(PERIOD);
    /* The device goes on until it stands still, over the half that the client has not read */
    run_before_pause = PERIOD;
    HOST_CHECK(stream_stop(stream) == S_OK);
    HOST_CHECK(threads == 0);
    HOST_CHECK(next_packet() == PERIOD && ask_padding() == PERIOD);
    HOST_CHECK(read_packet() == PERIOD);
    HOST_CHECK(!packet_flags);
    HOST_CHECK(!next_packet() && read_packet() == -1);
    pass_time(PERIOD * 10);
    HOST_CHECK(stream_start(stream) == S_OK);
    HOST_CHECK(ask_position() == recorded);
    HOST_CHECK(read_packet() == PERIOD * 2);
    HOST_CHECK(!packet_flags);

    HOST_CHECK(get_packet() == AUDCLNT_S_BUFFER_EMPTY);
    take_event();
    run_device(PERIOD);
    HOST_CHECK(take_event());
    HOST_CHECK(get_packet() == S_OK);
    HOST_CHECK(stream_stop(stream) == S_OK);
    HOST_CHECK(stream_reset(stream) == AUDCLNT_E_BUFFER_OPERATION_PENDING);
    HOST_CHECK(stream_release_capture_buffer(stream, PERIOD) == S_OK);
    HOST_CHECK(stream_reset(stream) == S_OK);
    HOST_CHECK(!next_packet() && !ask_padding() && ask_position() == 0);
    take_event();
    HOST_CHECK(stream_start(stream) == S_OK);
    run_device(PERIOD + 100);
    HOST_CHECK(take_event());
    HOST_CHECK(read_packet() == 0);

    /* Reset drops what the client did not read */
    run_device(PERIOD);
    HOST_CHECK(stream_stop(stream) == S_OK);
    HOST_CHECK(next_packet() == PERIOD);
    HOST_CHECK(stream_reset(stream) == S_OK);
    HOST_CHECK(!next_packet() && !ask_padding() && read_packet() == -1 && ask_position() == 0);
    close_client();
}

/* A cursor that stands still holds the client no longer than the device needs for the frames in its FIFO */
static void test_standstill(void)
{
    set_device(128, 0, 0, 0, 2);
    start_client();
    run_device(PERIOD);
    HOST_CHECK(read_packet() == 0);
    run_device(PERIOD * 2);
    stalled = TRUE;
    HOST_CHECK(!yields);
    HOST_CHECK(read_packet() == PERIOD * 2);
    HOST_CHECK(yields <= 129);
    stalled = FALSE;
    close_client();
}

static UINT32 random_state;
static UINT32 pick(UINT32 limit)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state % limit;
}

/* Fixed sequences of late and punctual clients on devices with other delays. get_packet checks every frame; a gap is always flagged, and
 * a client that is never away for a period loses nothing. A driver that signals early is only known once the client calls before the end. */
static void test_sequences(BOOL punctual)
{
    unsigned int failures = HostCheckFailures, i, j, packets = 0, gaps = 0;
    UINT32 delay, held;
    int next, position;

    for (i = 1; i <= 4000 && HostCheckFailures == failures; ++i)
    {
        random_state = i * 2654435761u;
        delay = pick(3) ? pick(130) : 0;
        if (pick(3))
        {
            /* The signal comes within a quarter of a period after the end */
            held = pick(min(delay + 1, PERIOD / 4));
            set_device(delay, held, 0, pick(3) ? 0 : pick(PERIOD / 4 - held), 2);
        }
        else
        {
            early = 1 + pick(RATE / 1000);
            set_device(delay, -(int)pick(early + 1), early, 0, 2);
        }
        start_client();
        next = -1;
        for (j = 0; j < 60; ++j)
        {
            /* Waits for the event, or the next one is overdue */
            for (delay = 0; !take_event(); ++delay)
            {
                HOST_CHECK(delay <= PERIOD * 2 + 200);
                if (delay > PERIOD * 2 + 200)
                    break;
                run_device(1);
            }
            if (delay > PERIOD * 2 + 200)
                break;
            run_device(!j && early ? 0 : punctual || !j ? pick(100) : pick(4) ? pick(PERIOD) : pick(PERIOD * 5));
            if (!pick(3))
                ask_position();
            if (!pick(3))
                next_packet();
            if (!pick(3))
                ask_padding();
            if (!pick(3))
                run_after_query = punctual ? pick(40) : pick(PERIOD);
            position = read_packet();
            run_after_query = 0;
            if (position < 0)
                continue;
            HOST_CHECK(next < 0 || position >= next);
            HOST_CHECK(next < 0 || (position != next) == !!(packet_flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY));
            HOST_CHECK(!punctual || (next < 0 ? position == 0 : position == next));
            HOST_CHECK(ask_position() >= (UINT64)position + PERIOD);
            gaps += next >= 0 && position != next;
            ++packets;
            next = position + PERIOD;
        }
        /* An event more than a packet can be one that was signalled while the client read */
        HOST_CHECK(!punctual || j < 60 || next >= PERIOD * 30);
        close_client();
        if (HostCheckFailures != failures)
            printf("sequence %u: fifo %u, unstored %d, early %u, late %u\n", i, fifo, unstored, early, late);
    }
    printf("%s client: %u packets, %u gaps\n", punctual ? "punctual" : "late", packets, gaps);
    HOST_CHECK(punctual ? !gaps : gaps > 0);
}

int main(void)
{
    test_events();
    test_one_event();
    test_clock();
    test_early_signal();
    test_two_signals();
    test_old_signal();
    test_merged_signals();
    test_late_signal();
    test_held_up_signal();
    test_unstored_frames();
    test_missed(1, 0);
    test_missed(1, 300);
    test_missed(2, 10);
    test_missed(3, 200);
    test_missed(6, 479);
    test_overwritten(12);
    test_overwritten(PERIOD);
    test_held();
    test_stop();
    test_standstill();
    test_sequences(TRUE);
    test_sequences(FALSE);
    HOST_CHECK(opened_exclusive > 0);
    return HOST_CHECK_DONE();
}
