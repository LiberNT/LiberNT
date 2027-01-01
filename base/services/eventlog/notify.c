/*
 * PROJECT:     LiberNT EventLog Service
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tell the clients about new events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eventlog.h"
#include <ndk/exfuncs.h>
#include <evtnotify.h>

#define NDEBUG
#include <debug.h>

#define MAX_NOTIFICATIONS 5

typedef struct _LOGNOTIFICATION
{
    LIST_ENTRY ListEntry;
    PLOGHANDLE LogHandle;
    HANDLE Event;
    BOOLEAN Keep;
} LOGNOTIFICATION, *PLOGNOTIFICATION;

static BOOL
IsLogFileLocked(const LOGFILE *LogFile)
{
    return LogFile->Lock.NumberActive < 0 && LogFile->Lock.OwningThread == UlongToHandle(GetCurrentThreadId());
}

static NTSTATUS
CopyClientHandle(ULONG ProcessId, ULONG Handle, PHANDLE Copy)
{
    NTSTATUS Status = STATUS_SUCCESS;
    HANDLE Process;

    *Copy = NULL;
    if (RpcImpersonateClient(NULL) != RPC_S_OK)
        return STATUS_ACCESS_DENIED;
    Process = OpenProcess(PROCESS_DUP_HANDLE, FALSE, ProcessId);
    if (Process == NULL)
    {
        Status = STATUS_ACCESS_DENIED;
    }
    else
    {
        Status = NtDuplicateObject(Process, UlongToHandle(Handle), NtCurrentProcess(), Copy, 0, 0, DUPLICATE_SAME_ACCESS);
        CloseHandle(Process);
    }
    RpcRevertToSelf();
    return Status;
}

NTSTATUS
LogfAddNotification(
    _In_ PLOGHANDLE LogHandle,
    _In_ ULONG ProcessId,
    _In_ ULONG Event)
{
    PLOGFILE LogFile = LogHandle->LogFile;
    PLOGNOTIFICATION Notification;
    PLIST_ENTRY Entry;
    ULONG Count = 0;
    NTSTATUS Status;

    Notification = HeapAlloc(GetProcessHeap(), 0, sizeof(*Notification));
    if (Notification == NULL)
        return STATUS_NO_MEMORY;
    Notification->LogHandle = LogHandle;
    Notification->Keep = (Event & EVENTLOG_NOTIFY_KEEP) != 0;

    RtlAcquireResourceExclusive(&LogFile->Lock, TRUE);
    for (Entry = LogFile->Notifications.Flink; Entry != &LogFile->Notifications; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, LOGNOTIFICATION, ListEntry)->LogHandle == LogHandle)
            Count++;
    }
    ASSERT(Count <= MAX_NOTIFICATIONS);
    if (Count == MAX_NOTIFICATIONS)
        Status = STATUS_INSUFFICIENT_RESOURCES;
    else
        Status = CopyClientHandle(ProcessId, Event & ~EVENTLOG_NOTIFY_KEEP, &Notification->Event);
    if (NT_SUCCESS(Status))
        InsertTailList(&LogFile->Notifications, &Notification->ListEntry);
    RtlReleaseResource(&LogFile->Lock);

    if (!NT_SUCCESS(Status))
        HeapFree(GetProcessHeap(), 0, Notification);
    return Status;
}

VOID
LogfRemoveNotifications(
    _In_ PLOGHANDLE LogHandle)
{
    PLOGFILE LogFile = LogHandle->LogFile;
    PLOGNOTIFICATION Notification;
    PLIST_ENTRY Entry;

    RtlAcquireResourceExclusive(&LogFile->Lock, TRUE);
    Entry = LogFile->Notifications.Flink;
    while (Entry != &LogFile->Notifications)
    {
        Notification = CONTAINING_RECORD(Entry, LOGNOTIFICATION, ListEntry);
        Entry = Entry->Flink;
        if (Notification->LogHandle != LogHandle)
            continue;
        RemoveEntryList(&Notification->ListEntry);
        NtClose(Notification->Event);
        HeapFree(GetProcessHeap(), 0, Notification);
    }
    RtlReleaseResource(&LogFile->Lock);
}

VOID
LogfSendNotifications(
    _In_ PLOGFILE LogFile)
{
    PLOGNOTIFICATION Notification;
    PLIST_ENTRY Entry;

    ASSERT(IsLogFileLocked(LogFile));

    for (Entry = LogFile->Notifications.Flink; Entry != &LogFile->Notifications; Entry = Entry->Flink)
    {
        Notification = CONTAINING_RECORD(Entry, LOGNOTIFICATION, ListEntry);
        ASSERT(Notification->Event != NULL);
        if (Notification->Keep)
            NtSetEvent(Notification->Event, NULL);
        else
            NtPulseEvent(Notification->Event, NULL);
    }
}
