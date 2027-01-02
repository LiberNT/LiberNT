/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Check event log notifications with and without a waiting client
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "base/services/eventlog/notify.c"
#include <stdio.h>

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: %s\n", __LINE__, #e); } } while (0)

static unsigned Checks, Failures, Pulses, Signals, Wakes;
static BOOL ClientWaiting;
static LOGFILE Log;
static LOGNOTIFICATION Pulse, Keep;

DWORD WINAPI GetCurrentThreadId(void)
{
    return 4;
}

NTSTATUS NTAPI NtPulseEvent(HANDLE Event, PLONG Previous)
{
    CHECK(Event == &Pulse);
    Pulses++;
    if (ClientWaiting)
    {
        Wakes++;
        ClientWaiting = FALSE;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtSetEvent(HANDLE Event, PLONG Previous)
{
    CHECK(Event == &Keep);
    Signals++;
    return STATUS_SUCCESS;
}

int main(void)
{
    Log.Lock.NumberActive = -1;
    Log.Lock.OwningThread = UlongToHandle(GetCurrentThreadId());
    InitializeListHead(&Log.Notifications);
    Pulse.Event = &Pulse;
    Keep.Event = &Keep;
    Keep.Keep = TRUE;
    InsertTailList(&Log.Notifications, &Pulse.ListEntry);
    InsertTailList(&Log.Notifications, &Keep.ListEntry);

    LogfSendNotifications(&Log);
    CHECK(Pulses == 1);
    CHECK(Wakes == 0);
    CHECK(Signals == 1);

    ClientWaiting = TRUE;
    LogfSendNotifications(&Log);
    CHECK(Pulses == 2);
    CHECK(Wakes == 1);
    CHECK(Signals == 2);

    RemoveEntryList(&Pulse.ListEntry);
    ClientWaiting = TRUE;
    LogfSendNotifications(&Log);
    CHECK(Pulses == 2);
    CHECK(Wakes == 1);
    CHECK(Signals == 3);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
