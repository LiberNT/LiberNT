/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scenario driver of the ETW periodic-capture lifetime exact-source regression test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>

void
CaptureAssertFailed(const char *Expression, const char *File, int Line)
{
    printf("FAIL %s:%d ASSERT(%s)\n", File, Line, Expression);
    exit(1);
}

PETWP_PERIODIC_CAPTURE ShimCapture;
volatile LONG ShimFreed;
volatile LONG AccessAfterFree;
volatile LONG ArmHook;
volatile LONG HookEntered;
volatile LONG ReleaseWorker;

VOID EtwpPeriodicCaptureWorker(PVOID Context);
VOID EtwpStopPeriodicCapture(PETWP_PERIODIC_CAPTURE Capture);

static volatile LONG WorkerDone;
static volatile LONG StopDone;

static void *
WorkerThread(void *Argument)
{
    EtwpPeriodicCaptureWorker(Argument);
    __atomic_store_n(&WorkerDone, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static void *
StopThread(void *Argument)
{
    EtwpStopPeriodicCapture(Argument);
    __atomic_store_n(&StopDone, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static int Failures = 0;
#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); Failures++; } \
} while (0)

int
main(void)
{
    static ETWP_PERIODIC_CAPTURE Capture;
    pthread_t Worker, Stop;

    ShimCapture = &Capture;
    Capture.ProviderCount = 0;
    ExInitializeRundownProtection(&Capture.Rundown);
    if (!ExAcquireRundownProtection(&Capture.Rundown))
        return 2;
    Capture.WorkQueued = 1; /* one generation in flight, as after the DPC queued it */

    __atomic_store_n(&ArmHook, 1, __ATOMIC_SEQ_CST);
    if (pthread_create(&Worker, NULL, WorkerThread, &Capture) != 0)
        return 2;

    /* deterministic handshake: the worker is now paused inside its first epilogue primitive */
    while (__atomic_load_n(&HookEntered, __ATOMIC_SEQ_CST) == 0)
        sched_yield();

    if (pthread_create(&Stop, NULL, StopThread, &Capture) != 0)
        return 2;

    /* bounded observation window: in the broken ordering the free is straight-line
       code needing no synchronization, so it always completes here; in the correct
       ordering the free is logically impossible until the worker is released. The
       outcome does not depend on timing luck: nothing the scheduler does can let the
       fixed protocol free early, and the broken one has no wait at all. */
    {
        struct timespec Start, Now;
        clock_gettime(CLOCK_MONOTONIC, &Start);
        for (;;)
        {
            if (__atomic_load_n(&ShimFreed, __ATOMIC_SEQ_CST) != 0)
                break;
            clock_gettime(CLOCK_MONOTONIC, &Now);
            if ((Now.tv_sec - Start.tv_sec) * 1000000000L + (Now.tv_nsec - Start.tv_nsec) > 2000000000L)
                break;
            sched_yield();
        }
    }
    LONG FreedWhileWorkerPaused = __atomic_load_n(&ShimFreed, __ATOMIC_SEQ_CST);

    __atomic_store_n(&ReleaseWorker, 1, __ATOMIC_SEQ_CST);
    pthread_join(Worker, NULL);
    pthread_join(Stop, NULL);

    printf("freed_while_worker_paused=%ld access_after_free=%ld stop_done=%ld worker_done=%ld\n",
           (long)FreedWhileWorkerPaused, (long)__atomic_load_n(&AccessAfterFree, __ATOMIC_SEQ_CST),
           (long)__atomic_load_n(&StopDone, __ATOMIC_SEQ_CST), (long)__atomic_load_n(&WorkerDone, __ATOMIC_SEQ_CST));

    CHECK(FreedWhileWorkerPaused == 0);
    CHECK(__atomic_load_n(&AccessAfterFree, __ATOMIC_SEQ_CST) == 0);
    CHECK(__atomic_load_n(&StopDone, __ATOMIC_SEQ_CST) == 1);

    if (Failures == 0)
        printf("PASS: capture object quiesced before free\n");
    return Failures != 0;
}
