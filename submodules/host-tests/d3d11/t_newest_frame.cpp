/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A Direct3D 11 frame without a sync interval never waits for the display behind an older one
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <limits.h>
#include <math.h>
#include <strings.h>
#include "../../../dll/directx/wine/d3d11/native.cpp"

#include <stdio.h>
#include <stdlib.h>

struct EVENT { BOOL Set; };

#define FRAMES 4

static int Checks, Failures;
static NativeSwapChain *Chain;
static EVENT Latency, Idle, Wake, Stop, Drained, Thread, Release[FRAMES], Done[FRAMES];
static UINT Released, Published[FRAMES], PublishedCount, Finishing, Locked, Expected;
static NTSTATUS SendStatus;
static bool Displaying, TimedOut;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

extern "C" int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                           const char *Function, const int Line, const char *Format, ...) { return 0; }

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { CHECK(!Locked); ++Locked; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { CHECK(Locked == 1); --Locked; }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { }
BOOL WINAPI SetEvent(HANDLE Event) { static_cast<EVENT *>(Event)->Set = TRUE; return TRUE; }
BOOL WINAPI ResetEvent(HANDLE Event) { static_cast<EVENT *>(Event)->Set = FALSE; return TRUE; }
BOOL WINAPI ReleaseSemaphore(HANDLE Semaphore, LONG Count, LPLONG Previous) { CHECK(Semaphore == &Latency); Released += Count; return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Object) { return TRUE; }

DWORD WINAPI WaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout)
{
    CHECK(Count == 2 && !All && !Locked);
    if (!static_cast<EVENT *>(Handles[1])->Set)
        return WAIT_OBJECT_0;
    static_cast<EVENT *>(Handles[1])->Set = FALSE;
    return WAIT_OBJECT_0 + 1;
}

/* The publishing thread waits until the display thread has shown the waiting frame */
DWORD WINAPI WaitForSingleObject(HANDLE Object, DWORD Timeout)
{
    CHECK(!Locked);
    if (Object != &Idle)
        return TimedOut ? WAIT_TIMEOUT : WAIT_OBJECT_0;
    CHECK(!Displaying);
    if (!Idle.Set)
        Chain->DisplayLoop();
    CHECK(Idle.Set);
    return WAIT_OBJECT_0;
}

static void
Complete(UINT Frame)
{
    UINT Before = Released, Queued = Chain->queued_publishes;

    Chain->CompletePublish(&Chain->publish_records[Frame]);
    CHECK(Released == Before + 1);
    CHECK(Chain->queued_publishes == Queued - 1);
    CHECK(!Chain->publish_records[Frame].busy);
}

/* The display takes a frame at its next refresh; the frames up to Finishing are complete before that */
extern "C" DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Argument, DWORD Routine)
{
    DWM_PRIMARY_PUBLICATION *Publication = reinterpret_cast<DWM_PRIMARY_PUBLICATION *>(Argument);
    UINT Frame = Publication->Frame.Slot;

    CHECK(!Displaying && !Locked);
    CHECK(Publication->Exchange.Action == DWM_DX_SURFACE_PRIMARY);
    CHECK(!Release[Frame].Set);
    /* After a frame the display never took, the next one has to be drawn in full */
    CHECK(Publication->Exchange.Dirty.Count == (Frame == Expected ? 1u : 0u));
    Expected = Frame + 1;
    Published[PublishedCount++] = Frame;
    Displaying = true;
    for (UINT Next = Frame + 1; Next < Finishing; Next++)
    {
        Complete(Next);
        CHECK(!Release[Next].Set);
        if (Next > Frame + 1)
            CHECK(Release[Next - 1].Set);
    }
    Finishing = 0;
    CHECK(!Release[Frame].Set);
    Displaying = false;
    return SendStatus;
}

static void
Prepare(UINT Last, UINT LastInterval)
{
    memset(Release, 0, sizeof(Release));
    memset(Published, 0, sizeof(Published));
    Released = PublishedCount = Expected = 0;
    Finishing = Last;
    SendStatus = STATUS_SUCCESS;
    TimedOut = false;
    Idle.Set = TRUE;
    Wake.Set = Drained.Set = FALSE;
    Chain = static_cast<NativeSwapChain *>(calloc(1, sizeof(*Chain)));
    Chain->latency_semaphore = &Latency;
    Chain->publishes_drained = &Drained;
    Chain->display = &Thread;
    Chain->display_idle = &Idle;
    Chain->display_wake = &Wake;
    Chain->display_stop = &Stop;
    Chain->queued_publishes = FRAMES;
    for (UINT i = 0; i < FRAMES; i++)
    {
        NativePublishRecord &Record = Chain->publish_records[i];

        Record.busy = true;
        Record.swapchain = Chain;
        Record.completion = &Done[i];
        Record.release = &Release[i];
        Record.count = i + 1;
        Record.exchange.Action = DWM_DX_SURFACE_PUBLISH;
        Record.exchange.Dirty.Count = 1;
        Record.primary.Set.Count = FRAMES;
        Record.primary.Slot = i;
        Record.primary.Interval = i == FRAMES - 1 ? LastInterval : 0;
    }
}

static void
TestDisplayBusy(UINT Last)
{
    Prepare(Last, 0);
    Complete(0);
    CHECK(!PublishedCount && !Idle.Set && !Release[0].Set);
    Chain->DisplayLoop();
    CHECK(Idle.Set && !Chain->newest_waiting);
    CHECK(PublishedCount == (Last > 1 ? 2 : 1));
    CHECK(Published[0] == 0);
    if (Last > 1)
        CHECK(Published[1] == Last - 1);
    CHECK(Released == Last);
    free(Chain);
}

static void
TestSyncAfterNewest(void)
{
    Prepare(0, 1);
    Complete(0);
    Complete(1);
    CHECK(!PublishedCount && Release[0].Set && !Release[1].Set);
    Chain->publish_records[FRAMES - 1].exchange.Dirty.Count = 0;
    Complete(FRAMES - 1);
    CHECK(PublishedCount == 2 && Published[0] == 1 && Published[1] == FRAMES - 1);
    CHECK(Released == 3);
    free(Chain);
}

static void
TestRefused(void)
{
    Prepare(0, 0);
    SendStatus = STATUS_ACCESS_DENIED;
    Chain->surface_reserved = 1;
    Complete(0);
    Chain->DisplayLoop();
    CHECK(PublishedCount == 1 && Release[0].Set && Chain->send_lost);
    CHECK(!Chain->surface_reserved);
    free(Chain);
}

/* The lost mark of a frame that never completed outlives the frame the display still takes */
static void
TestTimedOutBehindDisplay(void)
{
    Prepare(0, 0);
    Complete(0);
    TimedOut = true;
    Complete(1);
    CHECK(PublishedCount == 1 && Published[0] == 0);
    CHECK(Release[1].Set && Idle.Set);
    CHECK(Chain->send_lost);
    free(Chain);
}

int
main(void)
{
    for (UINT Last = 1; Last <= FRAMES; Last++)
        TestDisplayBusy(Last);
    TestSyncAfterNewest();
    TestRefused();
    TestTimedOutBehindDisplay();

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
