/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that the performance counter agrees across processors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define ROUNDS 8

START_TEST(KePerformanceCounter)
{
    LARGE_INTEGER Frequency, First, Previous, Now;
    KAFFINITY Active = KeQueryActiveProcessors();
    ULONG Round, Processor, Moves = 0;

    First = KeQueryPerformanceCounter(&Frequency);
    ok(Frequency.QuadPart > 0, "Frequency is %I64d\n", Frequency.QuadPart);
    if (Frequency.QuadPart <= 0)
        return;

    Previous = First;
    for (Round = 0; Round < ROUNDS; Round++)
    {
        for (Processor = 0; Processor < sizeof(KAFFINITY) * 8; Processor++)
        {
            if (!(Active & AFFINITY_MASK(Processor)))
                continue;

            KeSetSystemAffinityThread(AFFINITY_MASK(Processor));
            Now = KeQueryPerformanceCounter(NULL);
            ok(Now.QuadPart >= Previous.QuadPart,
               "Round %lu: the counter went back %I64d ticks on processor %lu\n",
               Round, Previous.QuadPart - Now.QuadPart, Processor);
            Previous = Now;
            Moves++;
        }
    }
    KeRevertToUserAffinityThread();

    ok(Moves == ROUNDS * KeQueryActiveProcessorCount(NULL), "Moved %lu times\n", Moves);
}
