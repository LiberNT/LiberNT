/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A cyclic device plays what a shared client writes in the next period, whatever it was silent for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/ksbackend.c"
#undef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(Channel)
#define query_performance_time_100ns engine_performance_time_100ns
#define write_pcm_sample engine_write_pcm_sample
#include "dll/win32/audioses/reactos_render_engine.c"
#include <hostcheck.h>

#define PERIOD 480
#define FRAME_SIZE sizeof(SHORT)
#define HALF (PERIOD * FRAME_SIZE)
#define PERIODS 64
#define CAPACITY 1056

static struct audio_stream Stream;
static struct shared_render_region Region;
static struct pending_render_chunk Chunks[RENDER_PENDING_CHUNK_CAPACITY];
static struct local_render_endpoint Endpoint;
static struct shared_render_slot *const Slot = &Region.clients[0];
static struct reactos_shared_render_client Client = { &Endpoint, 0, 1, 0, NULL };
static SHORT Dma[2 * PERIOD], Playing[PERIOD], Played[PERIODS * PERIOD], Loopback[(PERIODS + 4) * PERIOD];
static SHORT TransportRing[2 * PERIOD];
static UINT32 Half, Periods, LoopbackFrames, Written, Signals, WriteAhead;
static BOOL Completion, Wake, Running, Stopping;
static void (*Script)(void);

BOOL WINAPI QueryPerformanceCounter(PLARGE_INTEGER Counter)
{
    Counter->QuadPart = 1000000 + Periods * 100000;
    return TRUE;
}

BOOL WINAPI QueryPerformanceFrequency(PLARGE_INTEGER Frequency)
{
    Frequency->QuadPart = 10000000;
    return TRUE;
}

BOOL ks_ioctl(HANDLE Object, DWORD Code, void *Input, DWORD InputSize, void *Output, DWORD OutputSize, DWORD *Returned)
{
    KSAUDIO_POSITION *Position = Output;

    if (Code != IOCTL_KS_PROPERTY || ((KSPROPERTY *)Input)->Id != KSPROPERTY_AUDIO_POSITION || OutputSize != sizeof(*Position))
        abort();
    Position->PlayOffset = Half * HALF + (WriteAhead ? HALF - FRAME_SIZE : HALF / 4);
    Position->WriteOffset = (Position->PlayOffset + WriteAhead) % (2 * HALF);
    *Returned = sizeof(*Position);
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout) { return Handle == Stream.rt_event ? WAIT_TIMEOUT : WAIT_OBJECT_0; }
void WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { }
void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { }
BOOL WINAPI ReleaseMutex(HANDLE Handle) { return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
DWORD WINAPI GetCurrentProcessId(void) { return 42; }
HANDLE WINAPI GetCurrentThread(void) { return NULL; }
HRESULT WINAPI SetThreadDescription(HANDLE Thread, PCWSTR Description) { return S_OK; }

BOOL WINAPI SetEvent(HANDLE Handle)
{
    if (Handle == &Client)
        ++Signals;
    else if (Handle == Endpoint.wake_event)
        Wake = TRUE;
    else if (Handle == Endpoint.completion_event)
        Completion = TRUE;
    return TRUE;
}

/* The device leaves one half, which nothing may have changed while it played, and plays the other as it is now */
static void DevicePeriod(void)
{
    HOST_CHECK(!memcmp(Playing, Dma + Half * PERIOD, HALF));
    CopyMemory(Played + Periods * PERIOD, Playing, HALF);
    ++Periods;
    Half ^= 1;
    CopyMemory(Playing, Dma + Half * PERIOD, HALF);
    if (refill_cyclic_period(&Stream, REACTOS_WAVERT_WAKE_SIGNAL))
        SetEvent(Stream.event);
}

DWORD WINAPI WaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout)
{
    HOST_CHECK(Count == 3);
    for (;;)
    {
        if (!Running)
            return WAIT_OBJECT_0 + 1;
        if (Wake)
        {
            Wake = FALSE;
            return WAIT_OBJECT_0 + 1;
        }
        if (Completion)
        {
            Completion = FALSE;
            return WAIT_OBJECT_0 + 2;
        }
        if (Stopping)
            return WAIT_OBJECT_0;
        Script();
    }
}

void reactos_shared_capture_write(struct reactos_shared_capture_sink *Sink, const BYTE *Data, UINT32 Frames)
{
    const float *Samples = (const float *)Data;
    UINT32 i;

    if (LoopbackFrames + Frames > ARRAYSIZE(Loopback))
        abort();
    for (i = 0; i < Frames; ++i)
        Loopback[LoopbackFrames++] = (SHORT)(Samples[i] * 32768.0f);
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

static BOOL Gains(void *Transport, float *Volumes, WORD Channels)
{
    Volumes[0] = 1.0f;
    return TRUE;
}

/* Every frame has a value of its own, so that one that is lost, late or repeated shows */
static void Write(UINT32 Frames)
{
    static float Data[CAPACITY];
    UINT32 i;

    for (i = 0; i < Frames; ++i)
        Data[i] = (float)++Written / 32768.0f;
    HOST_CHECK(reactos_shared_render_write(&Client, (const BYTE *)Data, Frames) == S_OK);
}

static void Run(void (*Steps)(void))
{
    ZeroMemory(&Region, sizeof(Region));
    ZeroMemory(Chunks, sizeof(Chunks));
    ZeroMemory(Dma, sizeof(Dma));
    ZeroMemory(Playing, sizeof(Playing));
    ZeroMemory(&Stream, sizeof(Stream));
    ZeroMemory(Played, sizeof(Played));
    ZeroMemory(Loopback, sizeof(Loopback));
    Half = Periods = LoopbackFrames = Written = Signals = WriteAhead = 0;
    Completion = Wake = Running = Stopping = FALSE;
    Script = Steps;

    Stream.flow = eRender;
    Stream.rt_event = (HANDLE)2;
    Stream.event = Endpoint.completion_event;
    Stream.rt_enabled = Stream.started = Stream.volume_passthrough = TRUE;
    Stream.rt_period_frames = Stream.period_frames = Stream.device_period_frames = PERIOD;
    Stream.rt_buffer_frames = Stream.buffer_frames = 2 * PERIOD;
    Stream.device_frame_size = Stream.frame_size = FRAME_SIZE;
    Stream.format = Stream.device_format = Endpoint.format;
    Stream.rt_buffer = (BYTE *)Dma;
    Stream.render_ring = (BYTE *)TransportRing;

    Endpoint.transport = &Stream;
    Endpoint.transport_started = FALSE;
    Endpoint.pending_chunk_head = Endpoint.pending_chunk_count = 0;
    Endpoint.completed_frames = 0;
    Endpoint.limiter_gain = 1.0f;
    Region.owner_process_id = GetCurrentProcessId();
    Region.owner_ready = TRUE;
    Slot->occupied = Slot->started = TRUE;
    Slot->token = Endpoint.event_tokens[0] = Client.token;
    Slot->capacity_frames = CAPACITY;
    Endpoint.client_events[0] = &Client;
    HOST_CHECK(render_worker(&Endpoint) == 0);
}

/* The period and the frame in it at which the first sample was played */
static UINT32 FirstSound(void)
{
    UINT32 i;

    for (i = 0; i < Periods * PERIOD && !Played[i]; ++i) ;
    return i;
}

static UINT32 IdlePeriods, Pieces, FetchAhead, PassedAfter;

static void OneWrite(void)
{
    if (Periods == IdlePeriods && !Written)
    {
        UINT32 i;

        WriteAhead = FetchAhead;
        for (i = 0; i < Pieces; ++i)
        {
            Write(PERIOD / Pieces);
            if (i + 1 < Pieces)
                mix_one_chunk(&Endpoint);
        }
        return;
    }
    WriteAhead = 0;
    if (!PassedAfter && Written && Slot->position == PERIOD)
        PassedAfter = Periods - IdlePeriods;
    DevicePeriod();
    Stopping = Periods == IdlePeriods + 6;
}

static UINT32 WaveSize, WaveCount, WaveReady, WaveQueued, WaveDone, WaveSilent;

/* waveOut: at an event winmm finds the buffers that were played and moves what it has into the stream; the program
 * writes a buffer again when it comes back, which winmm looks at at the next event */
static void WaveOut(void)
{
    if (Signals)
    {
        UINT32 Done = (UINT32)(Slot->position / WaveSize), Frames;

        Signals = 0;
        Frames = min(WaveReady - WaveQueued, CAPACITY - Slot->queued_frames);
        WaveQueued += Frames;
        if (Frames)
            Write(Frames);
        WaveReady += (Done - WaveDone) * WaveSize;
        WaveDone = Done;
        return;
    }
    DevicePeriod();
    Stopping = Periods == PERIODS;
}

static void CheckLoopback(void)
{
    UINT32 First, i;

    for (First = 0; First < LoopbackFrames && !Loopback[First]; ++First) ;
    HOST_CHECK(First < LoopbackFrames);
    HOST_CHECK(LoopbackFrames >= (Periods - 2) * PERIOD && LoopbackFrames <= (Periods + 2) * PERIOD);
    for (i = 0; First + i < LoopbackFrames && FirstSound() + i < Periods * PERIOD; ++i)
    {
        if (Loopback[First + i] != Played[FirstSound() + i])
            break;
    }
    HOST_CHECK(First + i == LoopbackFrames || FirstSound() + i == Periods * PERIOD);
}

int main(void)
{
    UINT32 i, Sound;

    Endpoint.region = &Region;
    Endpoint.pending_chunks = Chunks;
    Endpoint.stop_event = &Endpoint.stop_event;
    Endpoint.wake_event = &Endpoint.wake_event;
    Endpoint.completion_event = &Endpoint.completion_event;
    Endpoint.loopback_sink = (struct reactos_shared_capture_sink *)&Endpoint;
    Endpoint.transport_ops = shared_render_transport_ops;
    Endpoint.transport_ops.start = Start;
    Endpoint.transport_ops.stop = Stop;
    Endpoint.transport_ops.destroy = Destroy;
    Endpoint.transport_ops.software_gains = Gains;
    Endpoint.format.Format.wFormatTag = WAVE_FORMAT_PCM;
    Endpoint.format.Format.nChannels = 1;
    Endpoint.format.Format.nSamplesPerSec = 48000;
    Endpoint.format.Format.wBitsPerSample = Endpoint.format.Samples.wValidBitsPerSample = 16;
    Endpoint.format.Format.nBlockAlign = FRAME_SIZE;

    /* One period written into an idle stream, after an even and an odd number of silent periods */
    for (IdlePeriods = 4; IdlePeriods < 10; ++IdlePeriods)
    {
        for (Pieces = 1; Pieces <= 4; Pieces *= 2)
        {
            PassedAfter = 0;
            Run(OneWrite);
            Sound = FirstSound();
            printf("idle %u, %u pieces: sound after %u frames, position passed after %u periods\n", IdlePeriods, Pieces,
                   Sound - IdlePeriods * PERIOD, PassedAfter);
            HOST_CHECK(Sound == (IdlePeriods + 1) * PERIOD);
            HOST_CHECK(PassedAfter == 2);
            for (i = 0; i < PERIOD && Sound + i < Periods * PERIOD; ++i)
            {
                if (Played[Sound + i] != (SHORT)(i + 1))
                    break;
            }
            HOST_CHECK(i == PERIOD);
            HOST_CHECK(Slot->position == PERIOD && !Slot->pending_frames && !Slot->queued_frames);
            CheckLoopback();
        }
    }

    /* The device has fetched the start of the next half already: the write waits for the one after it */
    Pieces = 1;
    FetchAhead = 64;
    for (IdlePeriods = 4; IdlePeriods < 6; ++IdlePeriods)
    {
        PassedAfter = 0;
        Run(OneWrite);
        HOST_CHECK(FirstSound() == (IdlePeriods + 2) * PERIOD);
        HOST_CHECK(PassedAfter == 3);
        HOST_CHECK(Slot->position == PERIOD && !Slot->pending_frames && !Slot->queued_frames);
    }

    /* Four buffers of 512 frames hold four periods of sound, which is enough to play without a gap */
    WaveSize = 512;
    WaveCount = 4;
    WaveReady = WaveCount * WaveSize;
    WaveQueued = WaveDone = 0;
    Run(WaveOut);
    Sound = FirstSound();
    WaveSilent = 0;
    for (i = Sound; i < Periods * PERIOD; ++i)
        WaveSilent += !Played[i];
    printf("waveOut %u x %u: %u silent frames in %u\n", WaveCount, WaveSize, WaveSilent, Periods * PERIOD - Sound);
    HOST_CHECK(!WaveSilent);
    HOST_CHECK(WaveDone >= (Periods * PERIOD - Sound) / WaveSize - 2);
    CheckLoopback();

    free(Endpoint.mix_buffer);
    free(Endpoint.float_buffer);
    free(Endpoint.gain_buffer);
    free(Endpoint.loopback_buffer);
    return HOST_CHECK_DONE();
}
