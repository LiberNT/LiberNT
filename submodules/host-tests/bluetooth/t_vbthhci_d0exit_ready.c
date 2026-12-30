/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The virtual HCI radio leaves D0 while a write still moves a reply to the ready queue
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostrace.h>
#include "drivers/bluetooth/vbthhci/vbthhci.c"
#include <hostrt.h>
#include <hostwdf.h>

static VBTH_DEVICE Dev;
static PVOID Packets[4];
static int Allocated, Freed[4];
static UCHAR Pool[4][sizeof(VBTH_PACKET) + 16];

/* The packets stay readable after they are freed, so that a late write into one is seen */
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    Packets[Allocated] = Pool[Allocated];
    return Packets[Allocated++];
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    int Index;

    for (Index = 0; Index < Allocated; Index++)
    {
        if (P == Packets[Index])
        {
            Freed[Index]++;
            RtlFillMemory(P, sizeof(LIST_ENTRY), 0xEE);
        }
    }
}

static PVOID NTAPI GetTypedContext(PWDF_DRIVER_GLOBALS DriverGlobals, WDFOBJECT Handle, PCWDF_OBJECT_CONTEXT_TYPE_INFO TypeInfo)
{
    return &Dev;
}

static BOOLEAN NTAPI TimerStop(PWDF_DRIVER_GLOBALS DriverGlobals, WDFTIMER Timer, BOOLEAN Wait)
{
    return FALSE;
}

/* A write got past the check of Running: it schedules its reply, completes, and only then pumps the queues */
static VOID LateWrite(VOID)
{
    static const UCHAR Reply[4] = { 0x0E, 2, 1, 0 };

    VBthSchedule(&Dev, VBthKindEvent, 0, VBTH_TAG_NONE, Reply, sizeof(Reply));
    VBthPump(&Dev);
}

int main(void)
{
    static const UCHAR Poison[sizeof(LIST_ENTRY)] = { [0 ... sizeof(LIST_ENTRY) - 1] = 0xEE };
    static const UCHAR Data[4];
    PLIST_ENTRY Entry;
    int Index, OnList = 0, Released = 0, Written = 0;

    HostWdfSet(WdfObjectGetTypedContextWorker, GetTypedContext);
    HostWdfSet(WdfTimerStop, TimerStop);
    KeInitializeSpinLock(&Dev.Lock);
    InitializeListHead(&Dev.Pending);
    for (Index = 0; Index < VBthKinds; Index++)
        InitializeListHead(&Dev.Ready[Index]);
    Dev.Running = TRUE;
    VBthSchedule(&Dev, VBthKindEvent, 0, VBTH_TAG_NONE, Data, sizeof(Data));
    VBthSchedule(&Dev, VBthKindEvent, 0, VBTH_TAG_NONE, Data, sizeof(Data));
    VBthPump(&Dev);
    HOST_CHECK_MSG(Dev.ReadyCount[VBthKindEvent] == 2, "%u packets became ready", (unsigned)Dev.ReadyCount[VBthKindEvent]);
    HostRaceList = &Dev.Ready[VBthKindEvent];
    HostRaceLock = &Dev.Lock;
    HostRaceRoutine = LateWrite;

    VBthEvtD0Exit((WDFDEVICE)&Dev, WdfPowerDeviceD3);

    for (Index = 0; Index < Allocated; Index++)
    {
        Released += Freed[Index];
        Written += Freed[Index] && memcmp(Packets[Index], Poison, sizeof(Poison));
    }
    for (Entry = Dev.Ready[VBthKindEvent].Flink; Entry != &Dev.Ready[VBthKindEvent] && OnList < Allocated; Entry = Entry->Flink)
    {
        HOST_CHECK_MSG(Entry->Flink->Blink == Entry, "the ready queue is not linked both ways");
        OnList++;
    }
    HOST_CHECK_MSG(Allocated == 3 && !HostRaceWaiting, "the late write queued no reply");
    HOST_CHECK_MSG(!Written, "%d freed packets were written", Written);
    HOST_CHECK_MSG(Released + OnList == Allocated, "%d packets: %d freed and %d still queued", Allocated, Released, OnList);
    HOST_CHECK_MSG(Dev.ReadyCount[VBthKindEvent] == (ULONG)OnList, "%u packets counted, %d queued",
                   (unsigned)Dev.ReadyCount[VBthKindEvent], OnList);
    return HOST_CHECK_DONE();
}
