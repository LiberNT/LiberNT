/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A stream that is stopped or started again while a frame is encoded keeps the position it was given
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include "drivers/bluetooth/btha2dp/a2dp.c"
#include <hostrt.h>

#define FRAME_SAMPLES 128
#define FRAME_BYTES (FRAME_SAMPLES * BTHA2DP_BLOCK_ALIGN)
#define SECOND 10000000ULL

static A2DP_CONTEXT Context;
static SHORT Ring[2][FRAME_BYTES * 8 / sizeof(SHORT)];
static ULONG Frames;
static VOID (*OtherThread)(VOID);

/* The encoder runs without the context lock, which is where another thread can change the stream */
ULONG SbcEncodeFrame(PSBC_ENCODER Encoder, const SHORT *Pcm, PUCHAR Output)
{
    VOID (*Run)(VOID) = OtherThread;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Context.Lock == 0);
    Frames++;
    OtherThread = NULL;
    if (Run)
        Run();
    return 8;
}

static ULONGLONG Position(VOID)
{
    ULONGLONG Play, Write;

    A2dpGetPosition(&Context, &Play, &Write);
    return Play;
}

static VOID Stop(VOID)
{
    A2dpSetRunning(&Context, FALSE, TRUE);
}

static VOID Pause(VOID)
{
    A2dpSetRunning(&Context, FALSE, FALSE);
}

static VOID Restart(VOID)
{
    Stop();
    A2dpSetRunning(&Context, TRUE, FALSE);
}

static VOID ChangeBuffer(VOID)
{
    A2dpDetachBuffer(&Context);
    HOST_CHECK(A2dpAttachBuffer(&Context, (PUCHAR)Ring[1], sizeof(Ring[1]), 2) == STATUS_SUCCESS);
}

/* Plays for the given time in steps the ring can hold, the way the worker does */
static VOID Play(ULONG64 Milliseconds)
{
    static ULONG64 Now;

    for (; Milliseconds; Milliseconds--)
    {
        Now += SECOND / 1000;
        HostSetInterruptTime(Now);
        A2dpPump(&Context);
    }
}

static VOID Start(VOID)
{
    Stop();
    OtherThread = NULL;
    HOST_CHECK(A2dpAttachBuffer(&Context, (PUCHAR)Ring[0], sizeof(Ring[0]), 2) == STATUS_SUCCESS);
    A2dpSetRunning(&Context, TRUE, FALSE);
    Frames = 0;
}

int main(void)
{
    KEVENT Notification;

    KeInitializeSpinLock(&Context.Lock);
    InitializeListHead(&Context.Events);
    KeInitializeEvent(&Context.Wake, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Notification, SynchronizationEvent, FALSE);
    KeQueryPerformanceCounter(&Context.QpcFrequency);
    Context.State = A2DP_STATE_STREAMING;
    Context.TransportMtu = 672;
    Context.FrameSamples = FRAME_SAMPLES;

    HOST_CHECK(A2dpPump(&Context) == 100);
    Start();
    HOST_CHECK(A2dpSetNotificationEvent(&Context, &Notification, TRUE) == STATUS_SUCCESS);
    Play(8);
    HOST_CHECK_MSG(Frames == 3 && Position() == 3 * FRAME_BYTES, "%u frames, position %llu", Frames, Position());
    HOST_CHECK(KeReadStateEvent(&Notification) == 0);
    Play(3);
    HOST_CHECK(Frames == 4 && Position() == 4 * FRAME_BYTES && KeReadStateEvent(&Notification) == 1);
    A2dpSetNotificationEvent(&Context, &Notification, FALSE);

    Pause();
    Play(50);
    HOST_CHECK(Frames == 4 && Position() == 4 * FRAME_BYTES);
    A2dpSetRunning(&Context, TRUE, FALSE);
    Play(3);
    HOST_CHECK(Frames == 5 && Position() == 5 * FRAME_BYTES);

    Start();
    Play(10);
    OtherThread = Pause;
    Play(20);
    HOST_CHECK(!Context.Running && Position() == Frames % 8 * FRAME_BYTES);

    Start();
    Play(10);
    OtherThread = Stop;
    Play(3);
    HOST_CHECK(!OtherThread && !Context.Running);
    HOST_CHECK_MSG(Position() == 0, "position %llu after the stop", Position());
    Frames = 0;
    A2dpSetRunning(&Context, TRUE, FALSE);
    Play(3);
    HOST_CHECK_MSG(Frames == 1 && Position() == FRAME_BYTES, "%u frames, position %llu after the next start", Frames, Position());

    Start();
    Play(10000);
    OtherThread = Restart;
    Frames = 0;
    Play(3);
    HOST_CHECK(!OtherThread && Context.Running);
    HOST_CHECK_MSG(Frames <= 2, "%u frames sent in the 3 ms of the restart", Frames);
    HOST_CHECK_MSG(Context.PositionBytes <= FRAME_BYTES, "position %llu after the restart", Context.PositionBytes);

    Start();
    Play(100);
    OtherThread = ChangeBuffer;
    Play(3);
    HOST_CHECK(!OtherThread && Context.Buffer == (PUCHAR)Ring[1] && !Context.Running);
    HOST_CHECK_MSG(Position() == 0, "position %llu in the new buffer", Position());
    return HOST_CHECK_DONE();
}
