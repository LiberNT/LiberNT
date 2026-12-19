/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A2DP shutdown frees its pending events while a late read completion queues one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostrace.h>
#include "drivers/bluetooth/btha2dp/a2dp.c"
#include <hostrt.h>

static A2DP_CONTEXT Context;
static PVOID Events[4];
static int Allocated, Freed[4];
static UCHAR Pool[4][sizeof(A2DP_EVENT) + 16];

/* The events stay readable after they are freed, so that a late write into one is seen */
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    Events[Allocated] = Pool[Allocated];
    return Events[Allocated++];
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    int Index;

    for (Index = 0; Index < Allocated; Index++)
    {
        if (P == Events[Index])
        {
            Freed[Index]++;
            RtlFillMemory(P, sizeof(LIST_ENTRY), 0xEE);
        }
    }
}

/* The cancelled read does not complete before the shutdown stops waiting for it */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    return STATUS_TIMEOUT;
}

static VOID LateReadCompletion(VOID)
{
    static const UCHAR Data[4] = { 1, 2, 3, 4 };

    A2dpQueueEvent(&Context, 0, NULL, Data, sizeof(Data));
}

int main(void)
{
    static const UCHAR Poison[sizeof(LIST_ENTRY)] = { [0 ... sizeof(LIST_ENTRY) - 1] = 0xEE };
    PLIST_ENTRY Entry;
    int Index, OnList = 0, Released = 0, Written = 0;

    KeInitializeSpinLock(&Context.Lock);
    InitializeListHead(&Context.Events);
    KeInitializeEvent(&Context.Wake, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Context.IoDrained, NotificationEvent, TRUE);
    A2dpQueueEvent(&Context, 0, NULL, NULL, 0);
    A2dpQueueEvent(&Context, 0, NULL, NULL, 0);
    Context.IoOutstanding = 1;
    HostRaceList = &Context.Events;
    HostRaceLock = &Context.Lock;
    HostRaceRoutine = LateReadCompletion;

    A2dpShutdown(&Context);

    for (Index = 0; Index < Allocated; Index++)
    {
        Released += Freed[Index];
        Written += Freed[Index] && memcmp(Events[Index], Poison, sizeof(Poison));
    }
    for (Entry = Context.Events.Flink; Entry != &Context.Events && OnList < Allocated; Entry = Entry->Flink)
    {
        HOST_CHECK_MSG(Entry->Flink->Blink == Entry, "the event list is not linked both ways");
        OnList++;
    }
    HOST_CHECK_MSG(Allocated == 3 && !HostRaceWaiting, "the late completion queued no event");
    HOST_CHECK_MSG(!Written, "%d freed events were written", Written);
    HOST_CHECK_MSG(Released + OnList == Allocated, "%d events: %d freed and %d still queued", Allocated, Released, OnList);
    return HOST_CHECK_DONE();
}
