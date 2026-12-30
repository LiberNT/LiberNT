/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs another context inside a change of a list, or where the lock of the list first lets it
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

static VOID HostRacePoint(VOID)
{
    if (*HostRaceLock)
        HostRaceWaiting = TRUE;
    else
        HostRaceRun();
}

/* The other context runs where the last entry of the list has been read but not yet taken off */
static __inline PLIST_ENTRY HostRaceRemoveHeadList(PLIST_ENTRY ListHead)
{
    PLIST_ENTRY Entry = ListHead->Flink, Next = Entry->Flink;

    if (ListHead == HostRaceList && Next == ListHead)
        HostRacePoint();
    ListHead->Flink = Next;
    Next->Blink = ListHead;
    return Entry;
}

/* The other context runs where the end of the list has been read but the entry is not yet linked */
static __inline VOID HostRaceInsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY Entry)
{
    PLIST_ENTRY Last = ListHead->Blink;

    if (ListHead == HostRaceList)
        HostRacePoint();
    Entry->Flink = ListHead;
    Entry->Blink = Last;
    Last->Flink = Entry;
    ListHead->Blink = Entry;
}

VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    KeReleaseSpinLockFromDpcLevel(SpinLock);
    KeLowerIrql(NewIrql);
    if (HostRaceWaiting && SpinLock == HostRaceLock)
        HostRaceRun();
}

#define RemoveHeadList HostRaceRemoveHeadList
#define InsertTailList HostRaceInsertTailList
