/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared render clients can refill before the pending audio finishes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/reactos_render_engine.c"
#include <hostcheck.h>

#define PERIOD 4

static struct shared_render_region Region;
static struct pending_render_chunk Chunks[RENDER_PENDING_CHUNK_CAPACITY];
static struct local_render_endpoint Endpoint;
static SHORT Output[2][PERIOD];
static UINT32 Queued, Completed, Lead;

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout) { return WAIT_OBJECT_0; }
BOOL WINAPI ReleaseMutex(HANDLE Handle) { return TRUE; }
BOOL WINAPI SetEvent(HANDLE Handle) { return TRUE; }
DWORD WINAPI GetCurrentProcessId(void) { return 42; }

void reactos_shared_capture_write(struct reactos_shared_capture_sink *Sink, const BYTE *Data, UINT32 Frames)
{
    HOST_CHECK(FALSE);
}

static UINT32 Writable(void *Transport) { return (2 - (Queued - Completed)) * PERIOD; }
static UINT32 Period(void *Transport) { return PERIOD; }
static UINT32 LeadPeriods(void *Transport) { return Lead; }

static BOOL GetCompleted(void *Transport, UINT64 *Frames, UINT64 *Qpc)
{
    *Frames = Completed * PERIOD;
    *Qpc = 123;
    return TRUE;
}

static BOOL Queue(void *Transport, const BYTE *Data, UINT32 Frames)
{
    if (Frames != PERIOD || Frames > Writable(Transport))
        return FALSE;
    CopyMemory(Output[Queued % 2], Data, sizeof(Output[0]));
    ++Queued;
    return TRUE;
}

static BOOL Gains(void *Transport, float *Volumes, WORD Channels)
{
    Volumes[0] = 1.0f;
    return TRUE;
}

int main(void)
{
    struct shared_render_slot *Slot = &Region.clients[0];
    struct reactos_shared_render_client Client = { &Endpoint, 0, 1, 0, NULL };
    struct reactos_shared_render_client Other = { &Endpoint, 1, 2, 0, NULL };
    const float First[PERIOD] = { .25f, .25f, .25f, .25f };
    const float Second[PERIOD] = { .5f, .5f, .5f, .5f };
    UINT32 i;

    Endpoint.region = &Region;
    Endpoint.pending_chunks = Chunks;
    Endpoint.transport = &Endpoint;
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
    Region.owner_process_id = GetCurrentProcessId();
    Region.owner_ready = TRUE;
    Slot->occupied = Slot->started = TRUE;
    Slot->duck_level = 1.0f;
    Slot->token = Endpoint.event_tokens[0] = Client.token;
    Endpoint.client_events[0] = &Client;
    Slot->capacity_frames = PERIOD;

    HOST_CHECK(reactos_shared_render_write(&Client, (const BYTE *)First, PERIOD) == S_OK);
    HOST_CHECK(mix_one_chunk(&Endpoint));
    HOST_CHECK(!mix_one_chunk(&Endpoint));
    HOST_CHECK(Queued == 1 && Slot->pending_frames == PERIOD && !Slot->queued_frames);
    HOST_CHECK(reactos_shared_render_write(&Client, (const BYTE *)Second, PERIOD) == S_OK);
    HOST_CHECK(mix_one_chunk(&Endpoint));
    for (i = 0; i < PERIOD; ++i)
        HOST_CHECK(Output[0][i] == 8192 && Output[1][i] == 16384);

    Completed = Queued;
    retire_completed_chunks(&Endpoint);
    HOST_CHECK(!Slot->pending_frames && Slot->position == 2 * PERIOD);
    HOST_CHECK(mix_one_chunk(&Endpoint));
    HOST_CHECK(Output[0][0] == 0 && !Slot->pending_frames);
    Lead = 1;
    HOST_CHECK(mix_one_chunk(&Endpoint));
    HOST_CHECK(Output[1][0] == 0 && Slot->position == 2 * PERIOD);

    Lead = 0;
    ++Completed;
    retire_completed_chunks(&Endpoint);
    Region.clients[1].occupied = TRUE;
    Region.clients[1].duck_level = 1.0f;
    Region.clients[1].token = Endpoint.event_tokens[1] = Other.token;
    Region.clients[1].capacity_frames = PERIOD;
    Endpoint.client_events[1] = &Other;
    HOST_CHECK(reactos_shared_render_write(&Other, (const BYTE *)First, PERIOD) == S_OK);
    HOST_CHECK(!mix_one_chunk(&Endpoint));
    Region.clients[1].started = TRUE;
    HOST_CHECK(mix_one_chunk(&Endpoint));
    HOST_CHECK(Output[0][0] == 8192 && Region.clients[1].pending_frames == PERIOD);
    HOST_CHECK(!Slot->pending_frames && Slot->position == 2 * PERIOD);
    Completed = Queued;
    retire_completed_chunks(&Endpoint);
    HOST_CHECK(Region.clients[1].position == PERIOD && !Endpoint.pending_chunk_count);
    Slot->started = Region.clients[1].started = FALSE;
    HOST_CHECK(!mix_one_chunk(&Endpoint));

    free(Endpoint.mix_buffer);
    free(Endpoint.float_buffer);
    free(Endpoint.gain_buffer);
    free(Endpoint.loopback_buffer);
    return HOST_CHECK_DONE();
}
