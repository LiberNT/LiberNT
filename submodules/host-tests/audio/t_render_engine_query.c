/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared-mode padding and position queries answer without the endpoint lock the mixer waits on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The host C library has its own timeval */
#define timeval mmdevapi_timeval
#include "dll/win32/audioses/reactos_render_engine.c"
#undef timeval

static unsigned Checks, Failures;
static volatile int MidUpdate, ReaderWaiting;
static int ReaderLocks;

void RenderTestLock(void);
void RenderTestUnlock(void);
int RenderTestIsWriter(void);
void RenderTestRaise(volatile int *Flag);
void RenderTestAwait(volatile int *Flag);
void RenderTestStartWriter(void *(*Routine)(void *));
void RenderTestJoinWriter(void);

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("check failed: %s\n", What); } } while (0)

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds)
{
    if (!RenderTestIsWriter())
    {
        ReaderLocks++;
        RenderTestRaise(&ReaderWaiting);
    }
    RenderTestLock();
    return WAIT_OBJECT_0;
}

BOOL WINAPI ReleaseMutex(HANDLE Mutex)
{
    RenderTestUnlock();
    return TRUE;
}

BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER *Frequency)
{
    Frequency->QuadPart = 10000000;
    return TRUE;
}

BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *Counter)
{
    if (RenderTestIsWriter())
    {
        RenderTestRaise(&MidUpdate);
        RenderTestAwait(&ReaderWaiting);
        Counter->QuadPart = 999;
    }
    else
    {
        Counter->QuadPart = 4242;
    }
    return TRUE;
}

BOOL WINAPI SetEvent(HANDLE Event) { return TRUE; }

static struct shared_render_region Region;
static struct local_render_endpoint Endpoint = { .region = &Region };
static struct reactos_shared_render_client Client = { &Endpoint, 3, 77, 5, NULL };

static void *RunReset(void *Parameter)
{
    reactos_shared_render_reset(&Client);
    return NULL;
}

int main(void)
{
    struct shared_render_slot *Slot = &Region.clients[3];
    UINT32 Padding = 0;
    UINT64 Position = 0, Qpc = 0;
    HRESULT hr;

    Region.exclusive_generation = 5;
    Region.token_seed = 77;
    Slot->occupied = TRUE;
    Slot->token = 77;
    Slot->started = TRUE;
    Slot->capacity_frames = 4096;
    Slot->queued_frames = 321;
    Slot->position = 12345;
    Slot->qpc_time = 555;

    ReaderLocks = 0;
    hr = reactos_shared_render_get_padding(&Client, &Padding);
    CHECK(hr == S_OK && Padding == 321, "GetCurrentPadding returns the frames the client has queued");
    CHECK(ReaderLocks == 0, "GetCurrentPadding does not take the lock the mixer waits on");
    ReaderLocks = 0;
    hr = reactos_shared_render_get_position(&Client, &Position, &Qpc);
    CHECK(hr == S_OK && Position == 12345 && Qpc == 555, "GetPosition returns the position and its time");
    CHECK(ReaderLocks == 0, "GetPosition does not take the lock the mixer waits on");

    Region.exclusive_generation = 6;
    hr = reactos_shared_render_get_padding(&Client, &Padding);
    CHECK(hr == AUDCLNT_E_DEVICE_INVALIDATED, "a client preempted by an exclusive stream is invalidated");
    hr = reactos_shared_render_get_position(&Client, &Position, &Qpc);
    CHECK(hr == AUDCLNT_E_DEVICE_INVALIDATED, "GetPosition of a preempted client is invalidated");
    Region.exclusive_generation = 5;

    Slot->started = FALSE;
    Position = Qpc = 0;
    RenderTestStartWriter(RunReset);
    RenderTestAwait(&MidUpdate);
    hr = reactos_shared_render_get_position(&Client, &Position, &Qpc);
    RenderTestRaise(&ReaderWaiting);
    RenderTestJoinWriter();
    CHECK(hr == S_OK, "GetPosition during a reset succeeds");
    CHECK((Position == 12345 && Qpc == 555) || (Position == 0 && Qpc == 999),
          "GetPosition during a reset returns a position and the time of that same position");
    CHECK(Slot->position == 0 && Slot->qpc_time == 999, "the reset itself completes");

    Slot->started = FALSE;
    Slot->clock_sequence = 41;
    reactos_shared_render_reset(&Client);
    ReaderLocks = 0;
    hr = reactos_shared_render_get_position(&Client, &Position, &Qpc);
    CHECK(hr == S_OK && Position == 0 && Qpc == 4242 && ReaderLocks == 0,
          "after an update abandoned by a dead writer, the next update lets GetPosition read without the lock");

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
