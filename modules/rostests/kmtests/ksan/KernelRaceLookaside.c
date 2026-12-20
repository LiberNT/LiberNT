/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests that two processors can use one lookaside list without racing on its statistics
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

ULONGLONG __cdecl __ksan_last_race(const void *Address);

#define LOOKASIDE_ROUNDS 200000

typedef struct _LOOKASIDE_RACE
{
    PAGED_LOOKASIDE_LIST Paged;
    NPAGED_LOOKASIDE_LIST NonPaged;
    KEVENT Ready;
    KEVENT Start;
    KAFFINITY Affinity;
} LOOKASIDE_RACE, *PLOOKASIDE_RACE;

static
VOID
UseLists(
    _Inout_ PLOOKASIDE_RACE Race)
{
    PVOID Entry;
    ULONG Round;

    for (Round = 0; Round < LOOKASIDE_ROUNDS; Round++)
    {
        Entry = ExAllocateFromPagedLookasideList(&Race->Paged);
        if (Entry != NULL)
            ExFreeToPagedLookasideList(&Race->Paged, Entry);

        Entry = ExAllocateFromNPagedLookasideList(&Race->NonPaged);
        if (Entry != NULL)
            ExFreeToNPagedLookasideList(&Race->NonPaged, Entry);
    }
}

static
VOID
NTAPI
SecondProcessor(
    _In_ PVOID Context)
{
    PLOOKASIDE_RACE Race = Context;

    KeSetSystemAffinityThread(Race->Affinity);
    KeSetEvent(&Race->Ready, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(&Race->Start, Executive, KernelMode, FALSE, NULL);
    UseLists(Race);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

START_TEST(KernelRaceLookaside)
{
    KAFFINITY Available = KeQueryActiveProcessors();
    KAFFINITY First = Available & (0 - Available);
    OBJECT_ATTRIBUTES Attributes;
    PLOOKASIDE_RACE Race;
    PULONG Counters[8];
    ULONGLONG Before[RTL_NUMBER_OF(Counters)];
    NTSTATUS Status;
    HANDLE Thread;
    ULONG i;

    Available &= ~First;
    if (skip(Available != 0, "Two processors are required\n"))
        return;

    Race = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Race), 'lScK');
    ok(Race != NULL, "Could not allocate the lists\n");
    if (Race == NULL)
        return;

    ExInitializePagedLookasideList(&Race->Paged, NULL, NULL, 0, 64, 'lScK', 0);
    ExInitializeNPagedLookasideList(&Race->NonPaged, NULL, NULL, 0, 64, 'lScK', 0);
    KeInitializeEvent(&Race->Ready, NotificationEvent, FALSE);
    KeInitializeEvent(&Race->Start, NotificationEvent, FALSE);
    Race->Affinity = Available & (0 - Available);

    Counters[0] = &Race->Paged.L.TotalAllocates;
    Counters[1] = &Race->Paged.L.AllocateMisses;
    Counters[2] = &Race->Paged.L.TotalFrees;
    Counters[3] = &Race->Paged.L.FreeMisses;
    Counters[4] = &Race->NonPaged.L.TotalAllocates;
    Counters[5] = &Race->NonPaged.L.AllocateMisses;
    Counters[6] = &Race->NonPaged.L.TotalFrees;
    Counters[7] = &Race->NonPaged.L.FreeMisses;
    for (i = 0; i < RTL_NUMBER_OF(Counters); i++)
        Before[i] = __ksan_last_race(Counters[i]);

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&Thread, SYNCHRONIZE, &Attributes, NULL, NULL, SecondProcessor, Race);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        KeWaitForSingleObject(&Race->Ready, Executive, KernelMode, FALSE, NULL);
        KeSetSystemAffinityThread(First);
        KeSetEvent(&Race->Start, IO_NO_INCREMENT, FALSE);
        UseLists(Race);
        KeRevertToUserAffinityThread();
        ZwWaitForSingleObject(Thread, FALSE, NULL);
        ZwClose(Thread);

        for (i = 0; i < RTL_NUMBER_OF(Counters); i++)
        {
            ok(__ksan_last_race(Counters[i]) == Before[i],
               "The processors raced on statistic %lu at %p\n", i, Counters[i]);
        }
        ok_eq_ulong(Race->Paged.L.TotalAllocates, 2UL * LOOKASIDE_ROUNDS);
        ok_eq_ulong(Race->Paged.L.TotalFrees, 2UL * LOOKASIDE_ROUNDS);
        ok_eq_ulong(Race->NonPaged.L.TotalAllocates, 2UL * LOOKASIDE_ROUNDS);
        ok_eq_ulong(Race->NonPaged.L.TotalFrees, 2UL * LOOKASIDE_ROUNDS);
    }

    ExDeletePagedLookasideList(&Race->Paged);
    ExDeleteNPagedLookasideList(&Race->NonPaged);
    ExFreePoolWithTag(Race, 'lScK');
}
