/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/pool/host/t_track_bench.c
 * PURPOSE:     Pool allocation tracking host-native benchmarks
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "harness.h"

#define TRACK_THREADS   8
#define TRACK_ROUNDS    50000
#define TRACK_TAGS      300

static POOL_TAG_TRACKER Tracker;

static
void *
TrackWorker(void *Argument)
{
    ULONG Index = (ULONG)(ULONG_PTR)Argument;
    ULONG Round;

    PoolHostProcessor = Index;

    for (Round = 0; Round < TRACK_ROUNDS; Round++)
    {
        ULONG Tag = 0x54000000 + (Round % TRACK_TAGS);

        PoolTagCharge(&Tracker, Tag, Round & 1, 64);
        PoolHostProcessor = (Index + Round) % TRACK_THREADS;
        PoolTagRelease(&Tracker, Tag, Round & 1, 64);
        PoolHostProcessor = Index;
        PoolTagCharge(&Tracker, 'peeK', 0, 10);
    }

    return NULL;
}

typedef struct _TRACK_GROWTH
{
    volatile LONG Ready;
    volatile LONG Go;
    volatile LONG Stop;
    volatile LONG Operations;
} TRACK_GROWTH;

static TRACK_GROWTH Growth;

static
void *
TrackGrowthWorker(void *Argument)
{
    POOL_TAG_USAGE Usage;
    ULONG Index = (ULONG)(ULONG_PTR)Argument;

    PoolHostProcessor = Index;
    __atomic_add_fetch(&Growth.Ready, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&Growth.Go, __ATOMIC_ACQUIRE))
        sched_yield();

    while (!__atomic_load_n(&Growth.Stop, __ATOMIC_ACQUIRE))
    {
        PoolTagCharge(&Tracker, 'worG', 0, 64);
        PoolTagRelease(&Tracker, 'worG', 0, 64);
        PoolTagQuery(&Tracker, 'worG', &Usage);
        PoolTagCharge(&Tracker, POOL_TAG_OVERFLOW, 1, 32);
        PoolTagQuery(&Tracker, POOL_TAG_OVERFLOW, &Usage);
        PoolTagRelease(&Tracker, POOL_TAG_OVERFLOW, 1, 32);
        __atomic_add_fetch(&Growth.Operations, 1, __ATOMIC_RELAXED);
    }
    return NULL;
}

static
void
TestTrackGrowth(POOL_TAG_TABLE *Tables)
{
    pthread_t Threads[TRACK_THREADS];
    POOL_TAG_USAGE Usage;
    double Deadline = NowSeconds() + 30;
    LONG Target = 1000;
    ULONG i;

    memset(&Growth, 0, sizeof(Growth));
    PoolTagTrackerInitialize(&Tracker);
    CHECK(PoolTagTrackerAddTable(&Tracker, &Tables[0]));
    for (i = 0; i < TRACK_THREADS; i++)
        CHECK(pthread_create(&Threads[i], NULL, TrackGrowthWorker, (void *)(ULONG_PTR)i) == 0);
    while (__atomic_load_n(&Growth.Ready, __ATOMIC_ACQUIRE) != TRACK_THREADS)
    {
        CHECK(NowSeconds() < Deadline);
        sched_yield();
    }
    __atomic_store_n(&Growth.Go, 1, __ATOMIC_RELEASE);
    for (i = 1; i < 4; i++)
    {
        while (__atomic_load_n(&Growth.Operations, __ATOMIC_RELAXED) < Target)
        {
            CHECK(NowSeconds() < Deadline);
            sched_yield();
        }
        CHECK(PoolTagTrackerAddTable(&Tracker, &Tables[i]));
        Target = __atomic_load_n(&Growth.Operations, __ATOMIC_RELAXED) + 1000;
    }
    while (__atomic_load_n(&Growth.Operations, __ATOMIC_RELAXED) < Target)
    {
        CHECK(NowSeconds() < Deadline);
        sched_yield();
    }
    __atomic_store_n(&Growth.Stop, 1, __ATOMIC_RELEASE);
    for (i = 0; i < TRACK_THREADS; i++)
        CHECK(pthread_join(Threads[i], NULL) == 0);

    CHECK(PoolTagTrackerCount(&Tracker) == 4);
    CHECK(PoolTagQuery(&Tracker, 'worG', &Usage));
    CHECK(Usage.Allocations[0] == (ULONG64)Growth.Operations);
    CHECK(Usage.Frees[0] == Usage.Allocations[0]);
    CHECK(Usage.Bytes[0] == 0);
    CHECK(PoolTagQuery(&Tracker, POOL_TAG_OVERFLOW, &Usage));
    CHECK(Usage.Allocations[1] == (ULONG64)Growth.Operations);
    CHECK(Usage.Frees[1] == Usage.Allocations[1]);
    CHECK(Usage.Bytes[1] == 0);
}

static
ULONG
TrackSingleTagSlot(POOL_TAG_TABLE *Table, ULONG Tag)
{
    ULONG Found = POOL_TAG_TABLE_ENTRIES;
    ULONG i;

    PoolTagTrackerInitialize(&Tracker);
    CHECK(PoolTagTrackerAddTable(&Tracker, Table));
    PoolTagCharge(&Tracker, Tag, 0, 16);

    for (i = 0; i < POOL_TAG_TABLE_ENTRIES - 1; i++)
    {
        if ((ULONG)Table->Entry[i].Tag == Tag)
        {
            CHECK(Found == POOL_TAG_TABLE_ENTRIES);
            Found = i;
        }
    }

    CHECK(Found < POOL_TAG_TABLE_ENTRIES - 1);
    CHECK((ULONG)Table->Entry[POOL_TAG_TABLE_ENTRIES - 1].Tag == POOL_TAG_OVERFLOW);
    CHECK(Table->Entry[POOL_TAG_TABLE_ENTRIES - 1].Allocations[0] == 0);
    return Found;
}

static
void
TestTrackHashDistribution(POOL_TAG_TABLE *Table)
{
    static const ULONG EdgeTags[] = { 1u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };
    UCHAR Seen[POOL_TAG_TABLE_ENTRIES];
    POOL_TAG_USAGE Usage;
    ULONG OddHomes = 0;
    ULONG EvenHomes = 0;
    ULONG DistinctTop = 0;
    ULONG i;

    PoolHostProcessor = 0;

    for (i = 0; i < 128; i++)
    {
        ULONG Slot = TrackSingleTagSlot(Table, 0x54000001u + i);

        if (Slot >= POOL_TAG_TABLE_ENTRIES - 1)
            continue;

        if (Slot & 1)
            OddHomes++;
        else
            EvenHomes++;
    }
    CHECK(OddHomes >= 32);
    CHECK(EvenHomes >= 32);

    memset(Seen, 0, sizeof(Seen));
    for (i = 0; i < 64; i++)
    {
        ULONG Slot = TrackSingleTagSlot(Table, ((i + 1u) << 24) | 0x006F6F50u);

        if (Slot >= POOL_TAG_TABLE_ENTRIES - 1)
            continue;

        if (!Seen[Slot])
        {
            Seen[Slot] = 1;
            DistinctTop++;
        }
    }
    CHECK(DistinctTop >= 48);

    PoolTagTrackerInitialize(&Tracker);
    CHECK(PoolTagTrackerAddTable(&Tracker, Table));
    for (i = 0; i < RTL_NUMBER_OF(EdgeTags); i++)
        PoolTagCharge(&Tracker, EdgeTags[i], 0, 32);
    for (i = 0; i < RTL_NUMBER_OF(EdgeTags); i++)
    {
        CHECK(PoolTagQuery(&Tracker, EdgeTags[i], &Usage));
        CHECK(Usage.Allocations[0] == 1 && Usage.Bytes[0] == 32);
    }
    CHECK(!PoolTagQuery(&Tracker, POOL_TAG_OVERFLOW, &Usage));
    PoolTagCharge(&Tracker, 0, 0, 16);
    PoolTagCharge(&Tracker, POOL_TAG_OVERFLOW, 0, 24);
    CHECK(PoolTagQuery(&Tracker, POOL_TAG_OVERFLOW, &Usage));
    CHECK(Usage.Allocations[0] == 2 && Usage.Bytes[0] == 40);

    PoolTagTrackerInitialize(&Tracker);
    CHECK(PoolTagTrackerAddTable(&Tracker, Table));
    for (i = 0; i < POOL_TAG_TABLE_ENTRIES - 1; i++)
        PoolTagCharge(&Tracker, 0x20000001u + i, 0, 8);
    CHECK(!PoolTagQuery(&Tracker, POOL_TAG_OVERFLOW, &Usage));
    PoolTagCharge(&Tracker, 0x30000001u, 0, 8);
    CHECK(PoolTagQuery(&Tracker, POOL_TAG_OVERFLOW, &Usage));
    CHECK(Usage.Allocations[0] == 1 && Usage.Bytes[0] == 8);
    for (i = 0; i < POOL_TAG_TABLE_ENTRIES - 1; i++)
    {
        CHECK(PoolTagQuery(&Tracker, 0x20000001u + i, &Usage));
        CHECK(Usage.Allocations[0] == 1 && Usage.Bytes[0] == 8);
    }
}

void
TestTrack(void)
{
    static POOL_TAG_USAGE Usage[POOL_TAG_TABLE_ENTRIES];
    POOL_TAG_TABLE *Tables = aligned_alloc(64, sizeof(POOL_TAG_TABLE) * 4);
    POOL_TAG_USAGE One;
    void *Args[TRACK_THREADS];
    ULONG Count;
    ULONG i;

    PoolTagTrackerInitialize(&Tracker);
    PoolTagCharge(&Tracker, 'enoN', 0, 1);
    for (i = 0; i < 4; i++)
        CHECK(PoolTagTrackerAddTable(&Tracker, &Tables[i]));

    for (i = 0; i < TRACK_THREADS; i++)
        Args[i] = (void *)(ULONG_PTR)i;
    RunThreads(TRACK_THREADS, TrackWorker, Args);

    CHECK(PoolTagQuery(&Tracker, 'peeK', &One));
    CHECK(One.Allocations[0] == (ULONG64)TRACK_THREADS * TRACK_ROUNDS);
    CHECK(One.Bytes[0] == (LONG64)TRACK_THREADS * TRACK_ROUNDS * 10);
    CHECK(!PoolTagQuery(&Tracker, 'enoN', &One));

    Count = PoolTagSnapshot(&Tracker, Usage, POOL_TAG_TABLE_ENTRIES);
    CHECK(Count == TRACK_TAGS + 1);
    for (i = 0; i < Count; i++)
    {
        if (Usage[i].Tag == 'peeK' || Usage[i].Tag == POOL_TAG_OVERFLOW)
            continue;

        CHECK(Usage[i].Allocations[0] + Usage[i].Allocations[1] == Usage[i].Frees[0] + Usage[i].Frees[1]);
        CHECK(Usage[i].Bytes[0] == 0 && Usage[i].Bytes[1] == 0);
    }

    TestTrackGrowth(Tables);
    TestTrackHashDistribution(&Tables[0]);

    PoolTagTrackerInitialize(&Tracker);
    CHECK(PoolTagTrackerAddTable(&Tracker, &Tables[0]));
    for (i = 1; i <= POOL_TAG_TABLE_ENTRIES + 100; i++)
        PoolTagCharge(&Tracker, 0x10000000 + i, 0, 1);
    CHECK(PoolTagQuery(&Tracker, POOL_TAG_OVERFLOW, &One));
    CHECK(One.Allocations[0] == 101);

    PoolTagTrackerInitialize(&Tracker);
    CHECK(PoolTagTrackerAddTable(&Tracker, &Tables[0]));
    CHECK(PoolTagTrackerAddTable(&Tracker, &Tables[1]));
    PoolHostProcessor = 0;
    PoolTagCharge(&Tracker, POOL_TAG_OVERFLOW, 1, 32);
    PoolHostProcessor = 1;
    PoolTagRelease(&Tracker, POOL_TAG_OVERFLOW, 1, 32);
    PoolHostProcessor = 0;
    CHECK(PoolTagQuery(&Tracker, POOL_TAG_OVERFLOW, &One));
    CHECK(One.Allocations[1] == 1);
    CHECK(One.Frees[1] == 1);
    CHECK(One.Bytes[1] == 0);

    PoolTagTrackerInitialize(&Tracker);
    CHECK(PoolTagTrackerAddTable(&Tracker, &Tables[0]));
    CHECK(PoolTagTrackerAddTable(&Tracker, &Tables[1]));
    PoolHostProcessor = 1;
    PoolTagRelease(&Tracker, POOL_TAG_OVERFLOW, 0, 16);
    PoolHostProcessor = 0;
    PoolTagCharge(&Tracker, POOL_TAG_OVERFLOW, 0, 16);
    Count = PoolTagSnapshot(&Tracker, Usage, POOL_TAG_TABLE_ENTRIES);
    CHECK(Count == 1);
    CHECK(Usage[0].Tag == POOL_TAG_OVERFLOW);
    CHECK(Usage[0].Allocations[0] == 1);
    CHECK(Usage[0].Frees[0] == 1);
    CHECK(Usage[0].Bytes[0] == 0);

    free(Tables);
}

#define BENCH_BATCH    64
#define BENCH_SECONDS  0.5

typedef struct _BENCH_CONTEXT
{
    PPOOL_HEAP Heap;
    SIZE_T Size;
    ULONG Index;
    ULONG64 Operations;
    volatile LONG *Go;
    volatile LONG *Stop;
} BENCH_CONTEXT;

static
void *
BenchWorker(void *Argument)
{
    BENCH_CONTEXT *Context = Argument;
    PVOID Batch[BENCH_BATCH];
    ULONG64 Seed = Context->Index + 1;
    ULONG64 Operations = 0;
    ULONG i;

    PoolHostProcessor = Context->Index;

    while (!*Context->Go)
        sched_yield();

    while (!*Context->Stop)
    {
        for (i = 0; i < BENCH_BATCH; i++)
        {
            SIZE_T Size = Context->Size ? Context->Size : 16 + (SIZE_T)(Rng(&Seed) % 2000);

            Batch[i] = PoolHeapAllocate(Context->Heap, Size, 'hcnB', 0);
        }

        for (i = 0; i < BENCH_BATCH; i++)
        {
            if (Batch[i] != NULL)
                PoolHeapFree(Context->Heap, Batch[i], NULL);
        }

        Operations += BENCH_BATCH;
    }

    Context->Operations = Operations;
    return NULL;
}

void
TestBench(void)
{
    static const SIZE_T Sizes[] = { 32, 128, 2048, 4096, 65536, 0 };
    static const ULONG Threads[] = { 1, 2, 4, 8 };
    TEST_ARENA Arena;
    POOL_VA_REGION Region;
    PPOOL_HEAP Heap = NULL;
    ULONG s, t, i;

    ArenaCreate(&Arena, 2048 * POOL_UNIT_SIZE);
    CHECK(PoolVaRegionInitialize(&Region, Arena.Base, Arena.Bytes, FALSE, &Arena.Backing) == STATUS_SUCCESS);
    CHECK(PoolHeapCreate(&Heap, &Region, 0, 8, 1, 0) == STATUS_SUCCESS);

    printf("  %-8s %10s %10s %10s %10s   (alloc+free pairs per second, batch %u)\n",
           "size", "1t", "2t", "4t", "8t", (unsigned)BENCH_BATCH);

    for (s = 0; s < RTL_NUMBER_OF(Sizes); s++)
    {
        char Label[24];

        if (Sizes[s])
            snprintf(Label, sizeof(Label), "%zu", Sizes[s]);
        else
            snprintf(Label, sizeof(Label), "mixed");

        printf("  %-8s", Label);

        for (t = 0; t < RTL_NUMBER_OF(Threads); t++)
        {
            BENCH_CONTEXT Contexts[8];
            pthread_t Handles[8];
            volatile LONG Go = 0, Stop = 0;
            ULONG64 Total = 0;
            double Start, Elapsed;

            for (i = 0; i < Threads[t]; i++)
            {
                Contexts[i].Heap = Heap;
                Contexts[i].Size = Sizes[s];
                Contexts[i].Index = i;
                Contexts[i].Operations = 0;
                Contexts[i].Go = &Go;
                Contexts[i].Stop = &Stop;
                pthread_create(&Handles[i], NULL, BenchWorker, &Contexts[i]);
            }

            Start = NowSeconds();
            Go = 1;
            while (NowSeconds() - Start < BENCH_SECONDS)
                sched_yield();
            Stop = 1;

            for (i = 0; i < Threads[t]; i++)
            {
                pthread_join(Handles[i], NULL);
                Total += Contexts[i].Operations;
            }

            Elapsed = NowSeconds() - Start;
            printf(" %9.2fM", (double)Total / Elapsed / 1e6);
        }

        printf("\n");
    }

    CHECK(Arena.Errors == 0);
    ArenaDestroy(&Arena);
}
