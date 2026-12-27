/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An exclusive event stream works from the driver's signal and the calls of its client alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/ksbackend.c"
#include <hostcheck.h>
#include <pthread.h>
#include <semaphore.h>

#define RATE 48000
#define PERIOD 480
#define FRAME_SIZE 4
#define HALF (PERIOD * FRAME_SIZE)
#define PERIOD_TIME 100000

static struct audio_stream stream;
static BYTE dma[2 * HALF];
static UINT64 now, played;
static UINT32 fifo, registered, unregistered, threads, queries;
static int back;
static BOOL signalled, busy_driver, park_queries, signal_after_wait;
static HANDLE driver_event;
static HANDLE const client_event = (HANDLE)0x10, own_event = (HANDLE)0x20;

static pthread_mutex_t lock;
static __thread BOOL is_second;
static sem_t second_stopped;
static pthread_t second;
static UINT64 second_position, second_time;

void WINAPI EnterCriticalSection(CRITICAL_SECTION *section)
{
    if (!pthread_mutex_trylock(&lock))
        return;
    if (is_second)
        sem_post(&second_stopped);
    pthread_mutex_lock(&lock);
}

void WINAPI LeaveCriticalSection(CRITICAL_SECTION *section)
{
    pthread_mutex_unlock(&lock);
}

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

BOOL WINAPI SetEvent(HANDLE event)
{
    if (event == own_event)
        signalled = TRUE;
    return TRUE;
}

BOOL WINAPI ResetEvent(HANDLE event)
{
    if (event == own_event)
        signalled = FALSE;
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE event, DWORD timeout)
{
    BOOL was_set = signalled;

    if (event != own_event || timeout)
        return WAIT_TIMEOUT;
    /* The driver can signal at once after the wait has taken the last signal */
    signalled = signal_after_wait;
    signal_after_wait = FALSE;
    return was_set ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES attributes, SIZE_T size, LPTHREAD_START_ROUTINE start, LPVOID context,
                           DWORD flags, LPDWORD id)
{
    ++threads;
    return (HANDLE)0x30;
}

BOOL WINAPI DuplicateHandle(HANDLE from, HANDLE source, HANDLE to, LPHANDLE target, DWORD access, BOOL inherit, DWORD options)
{
    HOST_CHECK(source == client_event);
    *target = own_event;
    return TRUE;
}

DWORD WINAPI GetLastError(void)
{
    return ERROR_BUSY;
}

HANDLE WINAPI GetCurrentProcess(void)
{
    return (HANDLE)-1;
}

BOOL WINAPI CloseHandle(HANDLE handle)
{
    return TRUE;
}

BOOL WINAPI SetThreadPriority(HANDLE thread, int priority)
{
    return TRUE;
}

BOOL ks_set_pin_state(HANDLE pin, KSSTATE state)
{
    return TRUE;
}

static void *ask_second(void *context)
{
    is_second = TRUE;
    HOST_CHECK(stream_get_position(&stream, &second_position, &second_time) == S_OK);
    sem_post(&second_stopped);
    return context;
}

BOOL ks_ioctl(HANDLE object, DWORD code, void *input, DWORD input_size, void *output, DWORD output_size, DWORD *returned)
{
    KSPROPERTY *property = input;
    KSAUDIO_POSITION *position = output;

    if (code != IOCTL_KS_PROPERTY)
        return TRUE;
    if (property->Id == KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT)
    {
        ++registered;
        if (driver_event || busy_driver)
        {
            return FALSE;
        }
        driver_event = ((KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY *)input)->NotificationEvent;
        return TRUE;
    }
    if (property->Id == KSPROPERTY_RTAUDIO_UNREGISTER_NOTIFICATION_EVENT)
    {
        HOST_CHECK(((KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY *)input)->NotificationEvent == driver_event);
        driver_event = NULL;
        ++unregistered;
        return TRUE;
    }
    if (property->Id != KSPROPERTY_AUDIO_POSITION || output_size != sizeof(*position))
        abort();
    ++queries;
    position->PlayOffset = (played + 2 * PERIOD - back) % (2 * PERIOD) * FRAME_SIZE;
    position->WriteOffset = (position->PlayOffset + fifo) % (2 * HALF);
    if (returned)
        *returned = sizeof(*position);
    if (park_queries && !is_second)
    {
        /* The device goes on and another thread asks, before this one has worked with what it read */
        park_queries = FALSE;
        played += 100;
        now += 100 * PERIOD_TIME / PERIOD;
        if (pthread_create(&second, NULL, ask_second, NULL))
            abort();
        while (sem_wait(&second_stopped)) {}
    }
    return TRUE;
}

static void run_device(UINT32 frames)
{
    played += frames;
    now += (UINT64)frames * PERIOD_TIME / PERIOD;
}

/* The driver's signal, which the driver of the unfixed code never sends to the client */
static void signal_event(void)
{
    if (driver_event == own_event)
        signalled = TRUE;
}

static BOOL take_event(void)
{
    BOOL was_set = signalled;

    signalled = FALSE;
    return was_set;
}

/* Returns the half that GetBuffer gave, or -1 */
static int get_half(void)
{
    BYTE *data = NULL;
    HRESULT hr = stream_get_render_buffer(&stream, PERIOD, &data);

    if (hr != S_OK)
        return -1;
    HOST_CHECK(data == dma || data == dma + HALF);
    return data != dma;
}

static int write_half(BYTE level)
{
    int half = get_half();
    float peak;

    if (half < 0)
        return -1;
    memset(dma + half * HALF, level, HALF);
    HOST_CHECK(stream_release_render_buffer(&stream, PERIOD, 0, &peak) == S_OK);
    return half;
}

static UINT64 ask_position(void)
{
    UINT64 position = ~0ull, time;

    HOST_CHECK(stream_get_position(&stream, &position, &time) == S_OK);
    return position;
}

/* A stream as open_stream leaves it, with the first period written */
static void open_client(void)
{
    ZeroMemory(&stream, sizeof(stream));
    ZeroMemory(dma, sizeof(dma));
    stream.pin = (HANDLE)1;
    stream.flow = eRender;
    stream.event_callback = stream.rt_enabled = stream.rt_client_writes = stream.rt_refill_ready = TRUE;
    stream.rt_period_frames = stream.buffer_frames = stream.device_period_frames = PERIOD;
    stream.rt_buffer_frames = 2 * PERIOD;
    stream.device_frame_size = stream.frame_size = FRAME_SIZE;
    stream.device_format.Format.nSamplesPerSec = stream.format.Format.nSamplesPerSec = RATE;
    stream.device_format.Format.wFormatTag = stream.format.Format.wFormatTag = WAVE_FORMAT_PCM;
    stream.device_format.Format.wBitsPerSample = stream.format.Format.wBitsPerSample = 16;
    stream.rt_buffer = dma;
    now = 10000000;
    played = 0;
    fifo = threads = registered = unregistered = queries = 0;
    back = 0;
    driver_event = NULL;
    signalled = busy_driver = park_queries = signal_after_wait = FALSE;
    HOST_CHECK(stream_set_event(&stream, client_event) == S_OK);
}

/* Both halves written, the first one plays */
static void start_client(void)
{
    open_client();
    HOST_CHECK(write_half(1) == 0);
    HOST_CHECK(stream_start(&stream) == S_OK);
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(2) == 1);
}

static void test_event(void)
{
    start_client();
    HOST_CHECK(threads == 0);
    HOST_CHECK(registered == 1 && driver_event == own_event);
    HOST_CHECK(!signalled);
    HOST_CHECK(stream_stop(&stream) == S_OK);
    cleanup_wavert(&stream);
    HOST_CHECK(unregistered == 1 && driver_event == NULL);

    open_client();
    stream.event = NULL;
    stream.owns_event = FALSE;
    driver_event = NULL;
    busy_driver = TRUE;
    HOST_CHECK(FAILED(stream_set_event(&stream, client_event)));
    HOST_CHECK(!stream.event && !stream.owns_event);
}

static void test_clock(void)
{
    UINT64 position, time;

    start_client();
    run_device(120);
    HOST_CHECK(stream_get_position(&stream, &position, &time) == S_OK);
    HOST_CHECK(position == 120 && time == now);
    run_device(480);
    HOST_CHECK(ask_position() == 600);
    /* The cursor goes a little back, also over the end of a half */
    back = 30;
    HOST_CHECK(ask_position() == 600);
    back = 0;
    run_device(362);
    HOST_CHECK(ask_position() == 962);
    back = 10;
    HOST_CHECK(ask_position() == 962);
    back = 0;
    run_device(8);
    HOST_CHECK(ask_position() == 970);
    /* A step of the cursor that is a little larger than the time it took */
    now += 98000;
    played += 485;
    HOST_CHECK(ask_position() == 1455);
}

/* Nobody asked for whole turns of the buffer; only the time shows them */
static void test_missed_turns(void)
{
    UINT32 turns;

    start_client();
    run_device(100);
    HOST_CHECK(ask_position() == 100);
    for (turns = 1; turns < 8; ++turns)
    {
        run_device(turns * 2 * PERIOD + 50);
        HOST_CHECK(ask_position() == played);
    }
}

/* A device that needs 15 ms until it moves has not played a turn in them */
static void test_slow_start(void)
{
    start_client();
    now += 150000;
    run_device(200);
    HOST_CHECK(ask_position() == 200);
    run_device(3 * 2 * PERIOD);
    HOST_CHECK(ask_position() == played);
}

static void test_padding(void)
{
    UINT32 padding;

    start_client();
    HOST_CHECK(stream_get_padding(&stream, &padding) == S_OK && padding == PERIOD);
    run_device(PERIOD + 5);
    HOST_CHECK(stream_get_padding(&stream, &padding) == S_OK && padding == 0);
}

/* The signal comes while the cursor is still in the half it is for */
static void test_early_signal(void)
{
    UINT32 i;

    start_client();
    run_device(PERIOD - 40);
    for (i = 0; i < 8; ++i)
    {
        signal_event();
        HOST_CHECK(take_event());
        HOST_CHECK(write_half(3) == (int)(i % 2));
        HOST_CHECK(!signalled);
        HOST_CHECK(ask_position() == played);
        run_device(100);
        /* The cursor leaves that half now, which does not free it again */
        HOST_CHECK(ask_position() == played);
        HOST_CHECK(!signalled);
        run_device(PERIOD - 100);
    }

    /* A controller that has read the half and still plays it for some time */
    start_client();
    fifo = HALF * 7 / 10;
    run_device(PERIOD * 56 / 100);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(3) == 0);
}

/* The client takes the half that is about to end and gives it back unwritten, or keeps it over a pause */
static void test_early_unwritten(BOOL pause)
{
    float peak;

    start_client();
    run_device(PERIOD - 40);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(get_half() == 0);
    if (pause)
    {
        HOST_CHECK(stream_stop(&stream) == S_OK);
        HOST_CHECK(stream_start(&stream) == S_OK);
        take_event();
    }
    HOST_CHECK(stream_release_render_buffer(&stream, pause ? PERIOD : 0, 0, &peak) == S_OK);
    HOST_CHECK(write_half(3) == 0);
    run_device(PERIOD);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(4) == 1);
}

/* A second write between two events replaces the first, as on Windows 11 */
static void test_second_write(void)
{
    start_client();
    run_device(PERIOD + 10);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(3) == 0);
    HOST_CHECK(write_half(4) == 0);
    HOST_CHECK(dma[0] == 4 && dma[HALF] == 2);
}

/* The client holds a half for two periods: it is the free one again, and both signals were for the past */
static void test_long_hold(void)
{
    float peak;

    start_client();
    run_device(PERIOD + 10);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(get_half() == 0);
    run_device(2 * PERIOD);
    signal_event();
    HOST_CHECK(stream_release_render_buffer(&stream, PERIOD, 0, &peak) == S_OK);
    HOST_CHECK(!signalled);
    run_device(PERIOD);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(3) == 1);
}

/* What the client did not write in time is the old sound, as on Windows 11 */
static void test_missed_period(void)
{
    start_client();
    run_device(PERIOD + 10);
    HOST_CHECK(ask_position() == played);
    signal_event();
    HOST_CHECK(take_event());
    run_device(PERIOD);
    signal_event();
    HOST_CHECK(ask_position() == played);
    HOST_CHECK(dma[0] == 1 && dma[HALF - 1] == 1);
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(3) == 1);
    HOST_CHECK(dma[0] == 1);
    HOST_CHECK(!signalled);
}

/* The client wakes for one half and asks for it only when the driver has signalled the next one, before its end */
static void test_two_signals(void)
{
    start_client();
    run_device(PERIOD - 20);
    signal_event();
    HOST_CHECK(take_event());
    run_device(PERIOD);
    signal_event();
    HOST_CHECK(write_half(3) == 0);
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(4) == 1);
    HOST_CHECK(!signalled);
    run_device(PERIOD);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(5) == 0);
}

/* The driver signals while a client call looks at the event for an older signal */
static void test_signal_while_looking(void)
{
    float peak;

    start_client();
    run_device(PERIOD + 10);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(get_half() == 0);
    run_device(PERIOD);
    signal_event();
    signal_after_wait = TRUE;
    HOST_CHECK(stream_release_render_buffer(&stream, PERIOD, 0, &peak) == S_OK);
    HOST_CHECK(!signal_after_wait && signalled);

    start_client();
    run_device(PERIOD + 10);
    HOST_CHECK(ask_position() == played);
    run_device(PERIOD);
    signal_event();
    signal_after_wait = TRUE;
    HOST_CHECK(get_half() == 1);
    HOST_CHECK(!signal_after_wait && signalled);
}

/* Another thread sees the end of the half before the client releases what it held for two periods */
static void test_hold_and_ask(void)
{
    float peak;

    start_client();
    run_device(PERIOD + 10);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(get_half() == 0);
    run_device(2 * PERIOD);
    signal_event();
    HOST_CHECK(ask_position() == played);
    run_device(PERIOD * 3 / 4);
    HOST_CHECK(stream_release_render_buffer(&stream, PERIOD, 0, &peak) == S_OK);
    HOST_CHECK(!signalled);
}

/* The client is a period late: the signal it did not wait for yet is for the half it writes now */
static void test_leftover_signal(void)
{
    start_client();
    run_device(PERIOD + 10);
    signal_event();
    HOST_CHECK(take_event());
    run_device(PERIOD);
    signal_event();
    HOST_CHECK(write_half(3) == 1);
    HOST_CHECK(!signalled);
}

/* The next half ends while the client writes: its signal must stay, whether the cursor has left the half or not */
static void test_signal_while_writing(UINT32 frames)
{
    float peak;

    start_client();
    run_device(PERIOD + 10);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(get_half() == 0);
    run_device(frames);
    signal_event();
    HOST_CHECK(stream_release_render_buffer(&stream, PERIOD, 0, &peak) == S_OK);
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(3) == 1);
}

static void test_pause(void)
{
    start_client();
    run_device(PERIOD + 100);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(3) == 0);
    run_device(200);
    HOST_CHECK(stream_stop(&stream) == S_OK);
    HOST_CHECK(ask_position() == PERIOD + 300);
    now += 20 * PERIOD_TIME;
    queries = 0;
    HOST_CHECK(ask_position() == PERIOD + 300 && queries == 0);
    HOST_CHECK(stream_start(&stream) == S_OK);
    HOST_CHECK(!signalled);
    run_device(100);
    HOST_CHECK(ask_position() == PERIOD + 400);
    HOST_CHECK(dma[0] == 3);

    /* The half was written before the cursor left it, and then the stream paused */
    start_client();
    run_device(PERIOD - 20);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(3) == 0);
    HOST_CHECK(stream_stop(&stream) == S_OK);
    HOST_CHECK(stream_start(&stream) == S_OK);
    HOST_CHECK(!signalled);
    HOST_CHECK(dma[0] == 3 && dma[HALF] == 2);
    run_device(PERIOD + 30);
    signal_event();
    HOST_CHECK(take_event());
    HOST_CHECK(write_half(4) == 1);

    HOST_CHECK(stream_stop(&stream) == S_OK);
    HOST_CHECK(stream_reset(&stream) == S_OK);
    HOST_CHECK(ask_position() == 0);
}

static void test_two_threads(void)
{
    UINT64 position, time;

    start_client();
    run_device(200);
    park_queries = TRUE;
    HOST_CHECK(stream_get_position(&stream, &position, &time) == S_OK);
    HOST_CHECK(!park_queries);
    if (park_queries)
        return;
    pthread_join(second, NULL);
    HOST_CHECK(position == 200 && second_position == 300);
    HOST_CHECK(second_time >= time);
    HOST_CHECK(ask_position() == 300);
}

/* A client up to three periods late; with an early or late signal it can take one for another half, as events do not count */
#define STEPS 5
#define STEP (PERIOD / STEPS)
enum { WAITING, WOKEN, HOLDING };
struct order
{
    struct audio_stream stream;
    UINT32 played;
    unsigned char client, half, held, age, late, set, due, owed, asked, fresh;
};
static struct order orders[60000], order;
static unsigned int table[1 << 18], order_count;

static void add_order(void)
{
    const unsigned char *bytes = (const unsigned char *)&order;
    unsigned int hash = 2166136261u, i;

    for (i = 0; i < sizeof(order); ++i)
        hash = (hash ^ bytes[i]) * 16777619u;
    for (hash %= ARRAYSIZE(table); table[hash]; hash = (hash + 1) % ARRAYSIZE(table))
    {
        if (!memcmp(&orders[table[hash] - 1], &order, sizeof(order)))
            return;
    }
    if (order_count == ARRAYSIZE(orders))
        abort();
    memcpy(&orders[order_count], &order, sizeof(order));
    table[hash] = ++order_count;
}

static void load_order(unsigned int index)
{
    memcpy(&order, &orders[index], sizeof(order));
    memcpy(&stream, &order.stream, sizeof(stream));
    played = order.played;
    now = 10000000;
    signalled = order.set;
}

static void store_order(void)
{
    /* Whole turns and the time that has gone by make no difference */
    if (stream.position >= 2 * PERIOD)
    {
        played -= 2 * PERIOD;
        stream.position -= 2 * PERIOD;
        stream.position_floor -= 2 * PERIOD;
    }
    stream.rt_dma_qpc_100ns -= now - 10000000;
    stream.position_qpc_100ns = 0;
    memcpy(&order.stream, &stream, sizeof(stream));
    order.played = (UINT32)played;
    order.set = signalled;
    add_order();
}

static void signal_half(UINT32 half)
{
    if (!signalled)
        order.age = 0;
    signal_event();
    order.due = FALSE;
    order.owed = half + 1;
}

/* Returns the number of written halves that were replaced before they were played */
static unsigned int test_orders(int signal)
{
    unsigned int i, failures = HostCheckFailures, replaced = 0;
    BOOL exact;
    UINT32 half;
    float peak;
    int given;

    start_client();
    ZeroMemory(table, sizeof(table));
    ZeroMemory(&order, sizeof(order));
    order_count = 0;
    order.fresh = 3;
    run_device(STEP / 2);
    HOST_CHECK(ask_position() == played);
    store_order();
    for (i = 0; i < order_count && HostCheckFailures == failures; ++i)
    {
        half = orders[i].played / PERIOD % 2;
        exact = signal == 0 || !orders[i].late;
        /* Another thread asks for the position */
        if (!orders[i].asked)
        {
            load_order(i);
            order.asked = TRUE;
            HOST_CHECK(ask_position() == played);
            store_order();
        }
        /* The driver gets to its late signal */
        if (orders[i].due)
        {
            load_order(i);
            signal_half(half ^ 1);
            store_order();
        }
        /* The client goes on */
        load_order(i);
        if (order.client == WAITING && signalled)
        {
            signalled = FALSE;
            order.client = WOKEN;
            order.held = order.age;
            store_order();
        }
        else if (order.client == WAITING)
        {
            /* A half that is free and was signalled never waits for the client */
            HOST_CHECK(!exact || !order.owed);
        }
        else if (order.client == WOKEN)
        {
            given = get_half();
            HOST_CHECK(given >= 0);
            /* Only a signal before the end gives the half that still plays, and only shortly before it */
            if (exact && given == (int)half)
                HOST_CHECK(signal < 0 && played % PERIOD > PERIOD / 2);
            else if (exact && order.fresh & (1 << given))
                ++replaced;
            order.half = (unsigned char)given;
            order.client = HOLDING;
            store_order();
        }
        else
        {
            HOST_CHECK(stream_release_render_buffer(&stream, PERIOD, 0, &peak) == S_OK);
            order.fresh |= 1 << order.half;
            if (order.owed == order.half + 1)
                order.owed = 0;
            order.client = WAITING;
            order.held = 0;
            store_order();
        }
        /* Time goes on */
        load_order(i);
        if (order.client != WAITING && ++order.held > 3 * STEPS)
            continue;
        if (signalled && ++order.age > 3 * STEPS)
            continue;
        if ((order.client != WAITING && order.held >= STEPS - 1) || (signalled && order.age >= STEPS - 1))
            order.late = TRUE;
        if (order.due)
            signal_half(half ^ 1);
        run_device(STEP);
        order.asked = FALSE;
        if (played / PERIOD % 2 != half)
        {
            order.fresh &= ~(1 << half);
            if (order.owed == (half ^ 1) + 1)
                order.owed = 0;
            if (signal == 0)
                signal_half(half);
            else if (signal > 0)
                order.due = TRUE;
        }
        else if (signal < 0 && played % PERIOD / STEP == STEPS - 1)
        {
            signal_half(half);
        }
        store_order();
    }
    printf("signal %d: %u states, %u writes replaced\n", signal, order_count, replaced);
    return replaced;
}

int main(void)
{
    pthread_mutexattr_t attributes;

    pthread_mutexattr_init(&attributes);
    pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&lock, &attributes);
    sem_init(&second_stopped, 0, 0);

    test_event();
    test_clock();
    test_missed_turns();
    test_slow_start();
    test_padding();
    test_early_signal();
    test_early_unwritten(FALSE);
    test_early_unwritten(TRUE);
    test_second_write();
    test_long_hold();
    test_missed_period();
    test_two_signals();
    test_signal_while_looking();
    test_hold_and_ask();
    test_leftover_signal();
    test_signal_while_writing(PERIOD);
    test_signal_while_writing(PERIOD - 40);
    test_pause();
    test_two_threads();
    HOST_CHECK(test_orders(0) == 0);
    HOST_CHECK(test_orders(1) == 0);
    HOST_CHECK(test_orders(-1) == 0);
    return HOST_CHECK_DONE();
}
