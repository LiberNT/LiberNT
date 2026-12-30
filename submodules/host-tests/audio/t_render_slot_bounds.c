/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The mixer and the clients refuse queue positions of the shared section that are outside the ring
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/reactos_render_engine.c"
#include <hostcheck.h>

#define CHANNELS 2
#define PERIOD 480
#define CAPACITY 960

static struct shared_render_region *Region;
static struct pending_render_chunk Chunks[RENDER_PENDING_CHUNK_CAPACITY];
static struct local_render_endpoint Endpoint;
static struct reactos_shared_render_client Client;
static INT32 Queued[PERIOD * CHANNELS];
static UINT32 QueuedFrames;
static UINT64 Period;

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds) { return WAIT_OBJECT_0; }
BOOL WINAPI ReleaseMutex(HANDLE Mutex) { return TRUE; }
BOOL WINAPI SetEvent(HANDLE Event) { return TRUE; }
HANDLE WINAPI OpenEventW(DWORD Access, BOOL Inherit, LPCWSTR Name) { return NULL; }
DWORD WINAPI GetCurrentProcessId(void) { return 42; }
const WCHAR *reactos_audio_namespace(void) { return L""; }
void reactos_shared_capture_write(struct reactos_shared_capture_sink *Sink, const BYTE *Data, UINT32 Frames) {}

static UINT32 WritableFrames(void *Transport) { return PERIOD; }
static UINT32 PeriodFrames(void *Transport) { return PERIOD; }
static UINT32 LeadPeriods(void *Transport) { return 0; }
static BOOL SoftwareGains(void *Transport, float *Gains, WORD Channels)
{
    while (Channels--)
        Gains[Channels] = 1.0f;
    return FALSE;
}
static BOOL QueueFrames(void *Transport, const BYTE *Data, UINT32 Frames)
{
    memcpy(Queued, Data, Frames * CHANNELS * sizeof(INT32));
    QueuedFrames += Frames;
    return TRUE;
}

static BOOL OpenPeriod(void *Transport, UINT64 *Number)
{
    *Number = Period;
    return TRUE;
}
static BOOL WritePeriod(void *Transport, UINT64 Number, const BYTE *Data, UINT32 Frames)
{
    return Number == Period && QueueFrames(Transport, Data, Frames);
}

static void Fill(UINT32 Index, float Value)
{
    struct shared_render_slot *Slot = &Region->clients[Index];
    float *Data = (float *)Slot->data;
    UINT32 Sample;

    memset(Slot, 0, sizeof(*Slot));
    Slot->occupied = Slot->started = TRUE;
    Slot->token = 100 + Index;
    Slot->capacity_frames = CAPACITY;
    Slot->queued_frames = PERIOD;
    for (Sample = 0; Sample < CAPACITY * CHANNELS; Sample++)
        Data[Sample] = Value;
}

static BOOL Mix(void)
{
    QueuedFrames = 0;
    Period++;
    Endpoint.limiter_gain = 1.0f;
    Endpoint.pending_chunk_count = 0;
    memset(Queued, 0x55, sizeof(Queued));
    return mix_one_chunk(&Endpoint) && QueuedFrames == PERIOD;
}

static void CheckQueues(void)
{
    static const struct { UINT32 Capacity, Read, Write, Count; } Bad[] =
    {
        { 0, 0, 0, PERIOD }, { RENDER_RING_FRAMES + 1, 0, 0, PERIOD }, { ~0u, ~0u - PERIOD, 0, PERIOD },
        { 0x40000000, 0x3fffff00, 0x3fffff00, PERIOD }, { CAPACITY, CAPACITY, 0, PERIOD }, { CAPACITY, 0, CAPACITY, 0 },
        { CAPACITY, 0, 0x20000000, 0 }, { CAPACITY, 0, 0, CAPACITY + 1 }, { CAPACITY, 0, 0, ~0u },
    };
    BYTE *Data = calloc(CAPACITY, CHANNELS * sizeof(float));
    INT32 Alone;
    UINT32 Index;

    memset(Region->clients, 0, sizeof(Region->clients));
    Fill(0, 0.25f);
    HOST_CHECK(Mix());
    Alone = Queued[0];
    HOST_CHECK(Alone > 0 && Queued[PERIOD * CHANNELS - 1] == Alone);
    HOST_CHECK(Region->clients[0].read_frame == PERIOD && !Region->clients[0].queued_frames);

    for (Index = 0; Index < sizeof(Bad) / sizeof(Bad[0]); Index++)
    {
        struct shared_render_slot *Slot = &Region->clients[Client.slot_index];

        Fill(0, 0.25f);
        Fill(Client.slot_index, 0.25f);
        Slot->capacity_frames = Bad[Index].Capacity;
        Slot->read_frame = Bad[Index].Read;
        Slot->write_frame = Bad[Index].Write;
        Slot->queued_frames = Bad[Index].Count;
        HOST_CHECK(Mix());
        HOST_CHECK(Queued[0] == Alone && Queued[PERIOD * CHANNELS - 1] == Alone);
        HOST_CHECK(Region->clients[0].read_frame == PERIOD && !Region->clients[0].queued_frames);
        HOST_CHECK(reactos_shared_render_write(&Client, Data, 1) == AUDCLNT_E_BUFFER_TOO_LARGE);
    }

    Fill(Client.slot_index, 0.0f);
    Region->clients[Client.slot_index].write_frame = CAPACITY - 1;
    Region->clients[Client.slot_index].read_frame = PERIOD - 1;
    HOST_CHECK(reactos_shared_render_write(&Client, Data, CAPACITY - PERIOD) == S_OK);
    HOST_CHECK(Region->clients[Client.slot_index].write_frame == CAPACITY - PERIOD - 1);
    HOST_CHECK(Region->clients[Client.slot_index].queued_frames == CAPACITY);
    HOST_CHECK(reactos_shared_render_write(&Client, Data, 1) == AUDCLNT_E_BUFFER_TOO_LARGE);
    free(Data);
}

int main(void)
{
    Region = calloc(1, sizeof(*Region));
    Region->owner_process_id = 42;
    Region->owner_ready = TRUE;
    Endpoint.region = Region;
    Endpoint.pending_chunks = Chunks;
    Endpoint.limiter_gain = 1.0f;
    Endpoint.format.Format.nChannels = CHANNELS;
    Endpoint.format.Format.nSamplesPerSec = 48000;
    Endpoint.format.Format.wBitsPerSample = 32;
    Endpoint.format.Samples.wValidBitsPerSample = 32;
    Endpoint.format.Format.nBlockAlign = CHANNELS * sizeof(INT32);
    Endpoint.transport_ops.writable_frames = WritableFrames;
    Endpoint.transport_ops.period_frames = PeriodFrames;
    Endpoint.transport_ops.lead_periods = LeadPeriods;
    Endpoint.transport_ops.software_gains = SoftwareGains;
    Endpoint.transport_ops.queue_frames = QueueFrames;
    Client.endpoint = &Endpoint;
    Client.slot_index = RENDER_CLIENT_CAPACITY - 1;
    Client.token = 100 + Client.slot_index;

    CheckQueues();
    Endpoint.transport_ops.open_period = OpenPeriod;
    Endpoint.transport_ops.write_period = WritePeriod;
    CheckQueues();
    free(Region);
    return HOST_CHECK_DONE();
}
