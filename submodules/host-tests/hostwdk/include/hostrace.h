/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs another context inside the removal of the last entry of a list, or where the lock first lets it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static PLIST_ENTRY HostRaceList;
static PKSPIN_LOCK HostRaceLock;
static VOID (*HostRaceRoutine)(VOID);
static BOOLEAN HostRaceWaiting;

static VOID HostRaceRun(VOID)
{
    HostRaceWaiting = FALSE;
    HostRaceList = NULL;
    HostRaceRoutine();
}

static PLIST_ENTRY HostRaceRemoveHeadList(PLIST_ENTRY ListHead)
{
    PLIST_ENTRY Entry = ListHead->Flink, Next = Entry->Flink;

    if (ListHead == HostRaceList && Next == ListHead)
    {
        if (*HostRaceLock)
            HostRaceWaiting = TRUE;
        else
            HostRaceRun();
    }
    ListHead->Flink = Next;
    Next->Blink = ListHead;
    return Entry;
}

VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    KeReleaseSpinLockFromDpcLevel(SpinLock);
    KeLowerIrql(NewIrql);
    if (HostRaceWaiting && SpinLock == HostRaceLock)
        HostRaceRun();
}

#define RemoveHeadList HostRaceRemoveHeadList
