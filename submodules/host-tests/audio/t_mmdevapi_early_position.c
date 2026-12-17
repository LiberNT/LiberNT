/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A WaveRT half is refilled at its notification although the reported position is still inside it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "dll/win32/mmdevapi/libernt_wdmaud.c"
#include <hostcheck.h>

/* 192000 Hz, two channels, 32 bits, 10 ms halves, as NVIDIA's HDMI audio driver ran them on a GeForce RTX 3090 */
#define RATE 192000
#define PERIOD 1920
#define FRAME_SIZE 8
#define HALF (PERIOD * FRAME_SIZE)
#define UNTOUCHED 0xAA

static struct reactos_stream stream;
static BYTE dma[2 * HALF], ring[FRAME_SIZE];
static KSAUDIO_POSITION cursor;
static UINT64 now;
static BOOL event_set;

NTSTATUS NTAPI NtQueryPerformanceCounter(PLARGE_INTEGER counter, PLARGE_INTEGER frequency)
{
    counter->QuadPart = now;
    frequency->QuadPart = 10000000;
    return STATUS_SUCCESS;
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES attributes, BOOL manual, BOOL state, LPCWSTR name)
{
    return (HANDLE)1;
}

BOOL WINAPI CloseHandle(HANDLE handle)
{
    return TRUE;
}

BOOL WINAPI DeviceIoControl(HANDLE device, DWORD code, LPVOID input, DWORD input_size, LPVOID output, DWORD output_size,
                            LPDWORD returned, LPOVERLAPPED overlapped)
{
    KSPROPERTY *property = input;

    if (code != IOCTL_KS_PROPERTY || property->Id != KSPROPERTY_AUDIO_POSITION || output_size != sizeof(cursor))
        abort();
    memcpy(output, &cursor, sizeof(cursor));
    *returned = sizeof(cursor);
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE event, DWORD timeout)
{
    BOOL was_set = event_set;

    if (event != stream.rt_event || timeout)
        abort();
    event_set = FALSE;
    return was_set ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

static void reset_stream(BOOL client)
{
    ZeroMemory(&stream, sizeof(stream));
    stream.rt_event = (HANDLE)2;
    stream.rt_enabled = stream.started = TRUE;
    stream.rt_client_writes = client;
    stream.rt_period_frames = PERIOD;
    stream.rt_buffer_frames = stream.padding = 2 * PERIOD;
    stream.device_frame_size = stream.frame_size = FRAME_SIZE;
    stream.rt_period_queued_frames[0] = stream.rt_period_queued_frames[1] = PERIOD;
    stream.device_format.Format.nSamplesPerSec = RATE;
    stream.device_format.Format.wFormatTag = WAVE_FORMAT_PCM;
    stream.device_format.Format.wBitsPerSample = 32;
    stream.rt_buffer = dma;
    stream.render_ring = ring;
    stream.buffer_frames = 1;
    event_set = FALSE;
}

/* Returns the half that was written, or -1 */
static int wake(UINT64 time_us, UINT32 play, UINT32 write, enum reactos_wavert_wake source)
{
    int half, refilled = -1;

    now = 10000000 + time_us * 10;
    cursor.PlayOffset = play;
    cursor.WriteOffset = write;
    dma[0] = dma[HALF] = UNTOUCHED;
    refill_cyclic_period(&stream, source);
    for (half = 0; half < 2; ++half)
    {
        if (dma[half * HALF] == UNTOUCHED)
            continue;
        HOST_CHECK(refilled == -1);
        refilled = half;
        stream.rt_period_queued_frames[half] = PERIOD;
    }
    return refilled;
}

/* Every order of a card with an exact position: the thread that waits for the signal can be held up at any
 * point for any time, and a producer's wake can come at any point.  No order may write the half that plays or
 * retire more than was played. */
#define STEPS 5
enum { WAITING, GOT_SIGNAL, GOT_TIMEOUT };
struct order
{
    UINT32 index, dma_offset, age;
    struct reactos_wavert_signals signals;
    unsigned char step, event, waiter, timeout, held, ahead, calls;
};
static struct order orders[400000];
static unsigned int table[1 << 20], order_count;
/* How far the write cursor is ahead of the one that plays */
static UINT32 fifo;

static void add_order(const struct order *order)
{
    const unsigned char *bytes = (const unsigned char *)order;
    unsigned int hash = 2166136261u, i;

    for (i = 0; i < sizeof(*order); ++i)
        hash = (hash ^ bytes[i]) * 16777619u;
    for (hash %= ARRAY_SIZE(table); table[hash]; hash = (hash + 1) % ARRAY_SIZE(table))
    {
        if (!memcmp(&orders[table[hash] - 1], order, sizeof(*order)))
            return;
    }
    if (order_count == ARRAY_SIZE(orders))
        abort();
    memcpy(&orders[order_count], order, sizeof(*order));
    table[hash] = ++order_count;
}

static void call(struct order *order, enum reactos_wavert_wake source)
{
    UINT32 play = order->step * (HALF / STEPS) + HALF / STEPS / 2 / FRAME_SIZE * FRAME_SIZE, retired;
    UINT32 write = (play + fifo) % (2 * HALF);
    UINT64 time = 100000000;
    int refilled;

    stream.rt_signals = order->signals;
    stream.rt_period_index = order->index;
    stream.rt_dma_offset = order->dma_offset;
    stream.rt_dma_qpc_100ns = order->age == 255 ? 0 : 10000000 + time * 10 - order->age * (100000 / STEPS);
    stream.rt_period_queued_frames[0] = stream.rt_period_queued_frames[1] = PERIOD;
    stream.padding = 2 * PERIOD;
    stream.position = 0;
    event_set = order->event;
    refilled = wake(time, play, write, source);
    retired = (UINT32)(stream.position / PERIOD);
    /* A signal finishes a half the hardware has fetched, anything else only one it has played */
    if ((source != REACTOS_WAVERT_WAKE_SIGNAL && !order->event) || play / HALF == write / HALF)
    {
        HOST_CHECK(refilled != (int)(play / HALF));
        HOST_CHECK(retired <= order->ahead);
    }
    order->ahead -= min(retired, order->ahead);
    order->signals = stream.rt_signals;
    order->index = stream.rt_period_index;
    order->dma_offset = stream.rt_client_writes ? stream.rt_dma_offset : 0;
    order->age = stream.rt_client_writes ? 0 : 255;
    order->event = event_set;
    if (source != REACTOS_WAVERT_WAKE_PRODUCER)
    {
        order->waiter = WAITING;
        order->held = 0;
        order->timeout = stream.rt_wait_ms / 2 + 1;
    }
}

static void test_orders(BOOL client, unsigned char max_held)
{
    unsigned int i, failures = HostCheckFailures;
    struct order order, next;

    reset_stream(client);
    ZeroMemory(table, sizeof(table));
    order_count = 0;
    ZeroMemory(&order, sizeof(order));
    order.age = 255;
    order.timeout = STEPS + 2;
    add_order(&order);
    for (i = 0; i < order_count && HostCheckFailures == failures; ++i)
    {
        memcpy(&order, &orders[i], sizeof(order));
        /* The wait returns the signal if there is one */
        if (order.waiter == WAITING && (order.event || !order.timeout))
        {
            order.waiter = order.event ? GOT_SIGNAL : GOT_TIMEOUT;
            order.event = FALSE;
            add_order(&order);
            continue;
        }
        if (order.waiter != WAITING)
        {
            memcpy(&next, &order, sizeof(next));
            call(&next, order.waiter == GOT_SIGNAL ? REACTOS_WAVERT_WAKE_SIGNAL : REACTOS_WAVERT_WAKE_TIMEOUT);
            add_order(&next);
        }
        if (!order.calls)
        {
            memcpy(&next, &order, sizeof(next));
            call(&next, REACTOS_WAVERT_WAKE_PRODUCER);
            next.calls = 1;
            add_order(&next);
        }
        /* Time goes on, unless the thread has been held up for too long */
        if (order.waiter != WAITING && ++order.held > max_held)
            continue;
        order.calls = 0;
        order.step = (order.step + 1) % (2 * STEPS);
        if (order.timeout)
            --order.timeout;
        if (order.age != 255)
            ++order.age;
        if (!(order.step % STEPS))
        {
            order.event = TRUE;
            order.ahead = min(order.ahead + 1, 8);
        }
        add_order(&order);
    }
    HOST_CHECK(order_count > (fifo ? 50 : 1000));
    printf("%u states\n", order_count);
}

static void test_late(BOOL client)
{
    reset_stream(client);
    /* One signal, handled 16 ms after the start: the cursor already shows the half it was for */
    HOST_CHECK(wake(16000, 24576, 24576, REACTOS_WAVERT_WAKE_SIGNAL) == 0);
    HOST_CHECK(stream.position == PERIOD && stream.completed_render_frames == PERIOD);
    HOST_CHECK(wake(20010, 16, 16, REACTOS_WAVERT_WAKE_SIGNAL) == 1);
    /* A producer's wake counted the half before the signal for it was handled */
    HOST_CHECK(wake(30500, 16128, 16128, REACTOS_WAVERT_WAKE_PRODUCER) == 0);
    HOST_CHECK(wake(36000, 24576, 24576, REACTOS_WAVERT_WAKE_SIGNAL) == -1);
    HOST_CHECK(stream.position == 3 * PERIOD && stream.completed_render_frames == 3 * PERIOD);
    HOST_CHECK(wake(40100, 160, 160, REACTOS_WAVERT_WAKE_TIMEOUT) == 1);
    HOST_CHECK(wake(50010, 15376, 15376, REACTOS_WAVERT_WAKE_SIGNAL) == 0);
    HOST_CHECK(stream.position == 5 * PERIOD);
    /* Two late signals in a row, with a producer's wake in between */
    HOST_CHECK(wake(66000, 9216, 9216, REACTOS_WAVERT_WAKE_SIGNAL) == 1);
    HOST_CHECK(wake(70100, 15520, 15520, REACTOS_WAVERT_WAKE_PRODUCER) == 0);
    HOST_CHECK(wake(76000, 24576, 24576, REACTOS_WAVERT_WAKE_SIGNAL) == -1);
    HOST_CHECK(stream.position == 7 * PERIOD && stream.completed_render_frames == 7 * PERIOD);
}

static void test_early(BOOL client, BOOL lost)
{
    static const UINT32 plays[2][4] = { { 14176, 14176, 14208, 14184 }, { 29568, 29536, 29504, 29568 } };
    static const UINT32 writes[2][4] = { { 14176, 14208, 14208, 14196 }, { 29568, 29568, 29504, 29568 } };
    static const UINT32 again[2] = { 14560, 29952 };
    UINT64 time = 9230;
    UINT32 i, half, after;
    int expected, next;

    reset_stream(client);
    for (i = 0; i < 16; ++i, time += 10000)
    {
        half = i % 2;
        expected = half;
        next = -1;
        /* A signal that never comes: a timeout counts the half from the cursor */
        if (lost && i == 5)
        {
            HOST_CHECK(wake(time + 3000, 4096, 4096, REACTOS_WAVERT_WAKE_TIMEOUT) == 1);
            continue;
        }
        if (lost && i == 10)
            continue;
        /* The next signal may be the missing one, so only the cursor can finish this half */
        if (lost && i == 6)
        {
            expected = -1;
            next = 0;
        }
        if (lost && i == 11)
        {
            expected = 0;
            next = 1;
        }
        after = (half * HALF + 15712) % (2 * HALF);
        HOST_CHECK(wake(time, plays[half][i % 4], writes[half][i % 4], REACTOS_WAVERT_WAKE_SIGNAL) == expected);
        HOST_CHECK(wake(time + 250, again[half], again[half], REACTOS_WAVERT_WAKE_PRODUCER) == -1);
        HOST_CHECK(wake(time + 1000, after, after, REACTOS_WAVERT_WAKE_TIMEOUT) == next);
    }
    HOST_CHECK(stream.position == 16 * PERIOD);
}

/* A controller that reads far ahead signals a half when it has read it, long before its end is heard. What the engine has
 * ready only after the signal still belongs into that half. The cursors are those of an Intel HDMI output, per 1920 bytes. */
static void test_far_ahead(void)
{
    UINT32 i, half, play;
    UINT64 time = 8480;

    reset_stream(FALSE);
    for (i = 0; i < 16; ++i, time += 10000)
    {
        half = i % 2;
        play = half * HALF + 1072 * (HALF / 1920);
        HOST_CHECK(wake(time, play, (play + 1344 * (HALF / 1920)) % (2 * HALF), REACTOS_WAVERT_WAKE_SIGNAL) == (int)half);
        HOST_CHECK(stream.completed_render_frames == (UINT64)(i + 1) * PERIOD);
        /* There was nothing to play yet */
        stream.rt_period_queued_frames[half] = 0;
        stream.render_ring_frames = 1;
        HOST_CHECK(wake(time + 200, play, (play + 1344 * (HALF / 1920)) % (2 * HALF), REACTOS_WAVERT_WAKE_PRODUCER) == (int)half);
        HOST_CHECK(stream.render_ring_frames == 0);
        stream.render_ring_frames = 0;
        stream.rt_period_queued_frames[half] = PERIOD;
    }
    HOST_CHECK(stream.position == 16 * PERIOD);
}

/* A card whose position is exact: the half ends when the cursor leaves it, notified or not */
static void test_exact(BOOL client)
{
    reset_stream(client);
    HOST_CHECK(wake(100, 160, 160, REACTOS_WAVERT_WAKE_TIMEOUT) == -1);
    HOST_CHECK(wake(10010, 15376, 15376, REACTOS_WAVERT_WAKE_SIGNAL) == 0);
    HOST_CHECK(wake(20010, 16, 16, REACTOS_WAVERT_WAKE_TIMEOUT) == 1);
    HOST_CHECK(wake(20020, 32, 32, REACTOS_WAVERT_WAKE_SIGNAL) == -1);
    HOST_CHECK(wake(30010, 15376, 15376, REACTOS_WAVERT_WAKE_SIGNAL) == 0);
}

int main(void)
{
    BOOL client;

    for (client = FALSE; client <= TRUE; ++client)
    {
        test_early(client, FALSE);
        test_early(client, TRUE);
        test_exact(client);
        test_late(client);
        test_orders(client, 3 * STEPS);
    }
    test_far_ahead();
    /* Behind a FIFO a signal can be for a half that is still heard, so a late one is told apart less long */
    fifo = HALF / STEPS;
    test_orders(FALSE, STEPS - 2);
    /* The wait ends just after the playing half does, also while the cursor is still before it */
    HOST_CHECK(reactos_wavert_boundary_ms(PERIOD, FRAME_SIZE, RATE, 0, 160) == 11);
    HOST_CHECK(reactos_wavert_boundary_ms(PERIOD, FRAME_SIZE, RATE, 1, 14176) == 12);
    HOST_CHECK(reactos_wavert_boundary_ms(PERIOD, FRAME_SIZE, RATE, 1, 29536) == 2);
    HOST_CHECK(reactos_wavert_boundary_ms(PERIOD, FRAME_SIZE, RATE, 0, 15360) == 1);
    return HOST_CHECK_DONE();
}
