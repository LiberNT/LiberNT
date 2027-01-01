/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A generic-call barrier synchronized twice in a row releases every processor once per call
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <hostyield.h>
#include "ntos/ke/dpcobj.c"
#include <hostrt.h>
#include <pthread.h>
#include <sched.h>
#include <unistd.h>

/* A processor that waits lets the host run the ones it waits for */
void _mm_pause(void) { sched_yield(); }

#define ROUNDS 2000
#define CALLS (ROUNDS * 2)

static DEFERRED_REVERSE_BARRIER Barrier;
static volatile LONG Winners[CALLS], Arrived[CALLS];
static ULONG Processors;

/* Each round is what a generic call that elects one processor does: synchronize, let the winner work, synchronize again */
static void *Processor(void *Unused)
{
    int Call;
    (void)Unused;
    for (Call = 0; Call < CALLS; Call++)
    {
        __atomic_add_fetch(&Arrived[Call], 1, __ATOMIC_SEQ_CST);
        if (KeSignalCallDpcSynchronize(&Barrier))
            __atomic_add_fetch(&Winners[Call], 1, __ATOMIC_SEQ_CST);
        /* Nobody is let through a call before everybody has reached it */
        if (__atomic_load_n(&Arrived[Call], __ATOMIC_SEQ_CST) != (LONG)Processors)
            HostFail("call %d let a processor through before all %u arrived", Call, Processors);
    }
    return NULL;
}

static void Run(ULONG Count)
{
    pthread_t Threads[8];
    ULONG i;
    int Call;
    Processors = Count;
    memset((void *)Winners, 0, sizeof(Winners));
    memset((void *)Arrived, 0, sizeof(Arrived));
    Barrier.Barrier = Count;
    Barrier.TotalProcessors = Count;
    for (i = 0; i < Count; i++)
        HOST_CHECK(pthread_create(&Threads[i], NULL, Processor, NULL) == 0);
    for (i = 0; i < Count; i++)
        HOST_CHECK(pthread_join(Threads[i], NULL) == 0);
    for (Call = 0; Call < CALLS; Call++)
        if (Winners[Call] != 1)
            HOST_CHECK_MSG(Winners[Call] == 1, "%u processors, call %d had %d winners", Count, Call, Winners[Call]);
    HostChecks++;
}

int main(void)
{
    long Cpus = sysconf(_SC_NPROCESSORS_ONLN);
    ULONG Most = (ULONG)(Cpus < 2 ? 2 : Cpus > 8 ? 8 : Cpus);
    Run(2);
    Run(3);
    if (Most > 3)
        Run(Most);
    return HOST_CHECK_DONE();
}
