/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A started shared render client is signaled in every device period, with or without data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/reactos_render_engine.c"
#include <hostcheck.h>

#define PERIOD 4
#define PERIODS 12
#define WAIT_COMPLETION (WAIT_OBJECT_0 + 2)

static struct shared_render_region Region;
static struct pending_render_chunk Chunks[RENDER_PENDING_CHUNK_CAPACITY];
static struct local_render_endpoint Endpoint;
static struct shared_render_slot *const Slot = &Region.clients[0];
static struct reactos_shared_render_client Client = { &Endpoint, 0, 1, 0, NULL };
static UINT32 Half[2], Playing, Completed, Periods, LastPeriod, DataPeriods, Signals, Signaled[PERIODS + 1];
static BOOL Running;

/* The device plays one of two halves and completes it in every period, whether or not anything was queued in it */
static void DevicePeriod(void)
{
    Completed += Half[Playing];
    Half[Playing] = 0;
    Playing ^= 1;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout) { return WAIT_OBJECT_0; }
BOOL WINAPI ReleaseMutex(HANDLE Handle) { return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
DWORD WINAPI GetCurrentProcessId(void) { return 42; }
HANDLE WINAPI GetCurrentThread(void) { return NULL; }
HRESULT WINAPI SetThreadDescription(HANDLE Thread, PCWSTR Description) { return S_OK; }

BOOL WINAPI SetEvent(HANDLE Handle)
{
    if (Handle == &Client)
        ++Signals;
    return TRUE;
}

DWORD WINAPI WaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout)
{
    const float Data[PERIOD] = { .25f, .25f, .25f, .25f };

    HOST_CHECK(Count == 3 && Handles[2] == Endpoint.completion_event);
    if (!Running)
        return WAIT_OBJECT_0 + 1;
    Signaled[Periods] = Signals;
    Signals = 0;
    if (Periods == LastPeriod)
        return WAIT_OBJECT_0;
    ++Periods;
    if (Periods <= DataPeriods)
        HOST_CHECK(reactos_shared_render_write(&Client, (const BYTE *)Data, PERIOD) == S_OK);
    DevicePeriod();
    return WAIT_COMPLETION;
}

void reactos_shared_capture_write(struct reactos_shared_capture_sink *Sink, const BYTE *Data, UINT32 Frames)
{
    HOST_CHECK(FALSE);
}

static HRESULT Start(void *Transport)
{
    Running = TRUE;
    return S_OK;
}

static HRESULT Stop(void *Transport)
{
    Running = FALSE;
    return S_OK;
}

static void Destroy(void *Transport) { }
static UINT32 Writable(void *Transport) { return Half[Playing ^ 1] ? 0 : PERIOD; }
static UINT32 Period(void *Transport) { return PERIOD; }
static UINT32 LeadPeriods(void *Transport) { return 0; }

static BOOL GetCompleted(void *Transport, UINT64 *Frames, UINT64 *Qpc)
{
    *Frames = Completed;
    *Qpc = 123;
    return TRUE;
}

static BOOL Queue(void *Transport, const BYTE *Data, UINT32 Frames)
{
    if (Frames != PERIOD || Frames > Writable(Transport))
        return FALSE;
    Half[Playing ^ 1] = Frames;
    return TRUE;
}

static BOOL Gains(void *Transport, float *Volumes, WORD Channels)
{
    Volumes[0] = 1.0f;
    return TRUE;
}

static void Run(UINT32 Data, BOOL Started)
{
    ZeroMemory(&Region, sizeof(Region));
    ZeroMemory(Chunks, sizeof(Chunks));
    ZeroMemory(Half, sizeof(Half));
    ZeroMemory(Signaled, sizeof(Signaled));
    Playing = Completed = Periods = Signals = 0;
    LastPeriod = PERIODS;
    DataPeriods = Data;
    Running = FALSE;
    Endpoint.transport = &Endpoint;
    Endpoint.transport_started = FALSE;
    Endpoint.pending_chunk_head = Endpoint.pending_chunk_count = 0;
    Endpoint.completed_frames = 0;
    Region.owner_process_id = GetCurrentProcessId();
    Region.owner_ready = TRUE;
    Slot->occupied = Slot->started = TRUE;
    Slot->token = Endpoint.event_tokens[0] = Client.token;
    Slot->capacity_frames = 2 * PERIOD;
    Endpoint.client_events[0] = &Client;
    if (!Started)
    {
        Region.clients[1] = *Slot;
        Region.clients[1].token = Endpoint.event_tokens[1] = 2;
        Endpoint.client_events[1] = &Region;
        Slot->started = FALSE;
    }
    HOST_CHECK(render_worker(&Endpoint) == 0);
}

int main(void)
{
    UINT32 i;

    Endpoint.region = &Region;
    Endpoint.pending_chunks = Chunks;
    Endpoint.stop_event = &Endpoint.stop_event;
    Endpoint.wake_event = &Endpoint.wake_event;
    Endpoint.completion_event = &Endpoint.completion_event;
    Endpoint.transport_ops.start = Start;
    Endpoint.transport_ops.stop = Stop;
    Endpoint.transport_ops.destroy = Destroy;
    Endpoint.transport_ops.writable_frames = Writable;
    Endpoint.transport_ops.period_frames = Period;
    Endpoint.transport_ops.lead_periods = LeadPeriods;
    Endpoint.transport_ops.completed_frames = GetCompleted;
    Endpoint.transport_ops.queue_frames = Queue;
    Endpoint.transport_ops.software_gains = Gains;
    Endpoint.format.Format.nChannels = 1;
    Endpoint.format.Format.nSamplesPerSec = 48000;
    Endpoint.format.Format.wBitsPerSample = Endpoint.format.Samples.wValidBitsPerSample = 16;
    Endpoint.format.Format.nBlockAlign = sizeof(SHORT);
    Endpoint.limiter_gain = 1.0f;

    Run(0, TRUE);
    for (i = 1; i <= PERIODS; ++i)
        HOST_CHECK(Signaled[i] == 1);

    Run(PERIODS, TRUE);
    for (i = 1; i <= PERIODS; ++i)
        HOST_CHECK(Signaled[i] == 1);
    HOST_CHECK(Slot->position >= (PERIODS - 2) * PERIOD);

    Run(4, TRUE);
    for (i = 1; i <= PERIODS; ++i)
        HOST_CHECK(Signaled[i] == 1);
    HOST_CHECK(Slot->position == 4 * PERIOD);

    Run(0, FALSE);
    for (i = 0; i <= PERIODS; ++i)
        HOST_CHECK(!Signaled[i]);

    free(Endpoint.mix_buffer);
    free(Endpoint.float_buffer);
    free(Endpoint.gain_buffer);
    free(Endpoint.loopback_buffer);
    return HOST_CHECK_DONE();
}
