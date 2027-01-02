/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Deliver new events to subscribers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include "wevtapi_private.h"

#define NDEBUG
#include <libernt/debug.h>

typedef enum _SUBSCRIPTION_STATE
{
    SubscriptionReadable,
    SubscriptionWaiting,
    SubscriptionCancelled
} SUBSCRIPTION_STATE;

struct _SUBSCRIPTION
{
    LONG References;
    SRWLOCK Lock;
    struct channel_path *Channels;
    PEVENT_QUERY Query;
    HANDLE Arrival;
    PTP_WAIT Wait;
    HANDLE Signal;
    EVT_SUBSCRIBE_CALLBACK Callback;
    PVOID Context;
    SUBSCRIPTION_STATE State;
    BOOL Drained;
    BOOL Closing;
    DWORD CallbackThread;
};

static VOID
FreeSubscription(PSUBSCRIPTION Subscription)
{
    ASSERT(Subscription->References == 0);

    if (Subscription->Wait != NULL)
        CloseThreadpoolWait(Subscription->Wait);
    CloseEventQuery(Subscription->Query);
    free_channel_paths(Subscription->Channels);
    if (Subscription->Arrival != NULL)
        CloseHandle(Subscription->Arrival);
    if (Subscription->Signal != NULL)
        CloseHandle(Subscription->Signal);
    HeapFree(GetProcessHeap(), 0, Subscription);
}

VOID
ReleaseSubscription(
    _In_opt_ PSUBSCRIPTION Subscription)
{
    LONG References;

    if (Subscription == NULL)
        return;
    References = InterlockedDecrement(&Subscription->References);
    ASSERT(References >= 0);
    if (References == 0)
        FreeSubscription(Subscription);
}

PEVENT_QUERY
GetSubscriptionQuery(
    _In_ const SUBSCRIPTION *Subscription)
{
    return Subscription->Query;
}

static BOOL
IsDeliveryStopped(PSUBSCRIPTION Subscription, PBOOL Cancelled)
{
    BOOL Stopped;

    AcquireSRWLockShared(&Subscription->Lock);
    *Cancelled = !Subscription->Closing && Subscription->State == SubscriptionCancelled;
    Stopped = Subscription->Closing || *Cancelled;
    ReleaseSRWLockShared(&Subscription->Lock);
    return Stopped;
}

static BOOL
DeliverEvents(PSUBSCRIPTION Subscription)
{
    EVT_HANDLE Event;
    BOOL Cancelled;
    DWORD Error;

    while (!IsDeliveryStopped(Subscription, &Cancelled))
    {
        Error = OpenNextEvent(Subscription->Query, &Event);
        if (Error == ERROR_NO_MORE_ITEMS)
            return TRUE;
        if (Error != ERROR_SUCCESS)
        {
            Subscription->Callback(EvtSubscribeActionError, Subscription->Context, (EVT_HANDLE)(ULONG_PTR)Error);
            return TRUE;
        }
        Subscription->Callback(EvtSubscribeActionDeliver, Subscription->Context, Event);
        EvtClose(Event);
    }
    if (Cancelled)
        Subscription->Callback(EvtSubscribeActionError, Subscription->Context, (EVT_HANDLE)(ULONG_PTR)RPC_S_CALL_CANCELLED);
    return FALSE;
}

static VOID
SignalSubscriber(PSUBSCRIPTION Subscription)
{
    AcquireSRWLockExclusive(&Subscription->Lock);
    /* A query that cannot be read any more is readable too, so that EvtNext reports the error */
    if (Subscription->State == SubscriptionWaiting && PeekQueryEvent(Subscription->Query) != ERROR_NO_MORE_ITEMS)
    {
        Subscription->State = SubscriptionReadable;
        SetEvent(Subscription->Signal);
    }
    ReleaseSRWLockExclusive(&Subscription->Lock);
}

static VOID CALLBACK
EventsArrived(PTP_CALLBACK_INSTANCE Instance, PVOID Context, PTP_WAIT Wait, TP_WAIT_RESULT Result)
{
    PSUBSCRIPTION Subscription = Context;
    BOOL Continue = TRUE;
    LONG References;

    References = InterlockedIncrement(&Subscription->References);
    ASSERT(References > 1);
    if (Subscription->Callback != NULL)
    {
        ASSERT(Subscription->CallbackThread == 0);
        WriteNoFence((PLONG)&Subscription->CallbackThread, GetCurrentThreadId());
        Continue = DeliverEvents(Subscription);
        WriteNoFence((PLONG)&Subscription->CallbackThread, 0);
    }
    else
    {
        SignalSubscriber(Subscription);
    }

    AcquireSRWLockExclusive(&Subscription->Lock);
    if (!Subscription->Closing && Continue)
        SetThreadpoolWait(Wait, Subscription->Arrival, NULL);
    ReleaseSRWLockExclusive(&Subscription->Lock);
    ReleaseSubscription(Subscription);
}

VOID
CloseSubscription(
    _Inout_ PSUBSCRIPTION Subscription)
{
    AcquireSRWLockExclusive(&Subscription->Lock);
    ASSERT(!Subscription->Closing);
    Subscription->Closing = TRUE;
    ReleaseSRWLockExclusive(&Subscription->Lock);

    /* The callback may close its own subscription, the pool callback then drops the last reference */
    if ((DWORD)ReadNoFence((PLONG)&Subscription->CallbackThread) == GetCurrentThreadId())
        return;
    SetThreadpoolWait(Subscription->Wait, NULL, NULL);
    WaitForThreadpoolWaitCallbacks(Subscription->Wait, TRUE);
}

VOID
CancelSubscription(
    _Inout_ PSUBSCRIPTION Subscription)
{
    AcquireSRWLockExclusive(&Subscription->Lock);
    if (Subscription->State != SubscriptionCancelled)
    {
        Subscription->Drained = Subscription->State == SubscriptionWaiting;
        Subscription->State = SubscriptionCancelled;
        SetEvent(Subscription->Arrival);
    }
    ReleaseSRWLockExclusive(&Subscription->Lock);
}

BOOL
ReadSubscription(
    _Inout_ PSUBSCRIPTION Subscription,
    _In_ DWORD Size,
    _Out_writes_to_(Size, *Count) EVT_HANDLE *Events,
    _Out_ PDWORD Count)
{
    DWORD Read = 0, Error = ERROR_SUCCESS;

    if (Subscription->Callback != NULL)
        Error = ERROR_INVALID_HANDLE;
    else if (Size == 0)
        Error = ERROR_INVALID_PARAMETER;
    if (Error != ERROR_SUCCESS)
    {
        SetLastError(Error);
        return FALSE;
    }

    AcquireSRWLockExclusive(&Subscription->Lock);
    if (Subscription->State == SubscriptionWaiting)
        Error = ERROR_INVALID_OPERATION;
    else if (Subscription->State == SubscriptionCancelled)
        Error = Subscription->Drained ? RPC_S_CALL_CANCELLED : ERROR_CANCELLED;
    while (Error == ERROR_SUCCESS && Read < Size)
    {
        Error = OpenNextEvent(Subscription->Query, &Events[Read]);
        if (Error == ERROR_SUCCESS)
            Read++;
    }
    if (Read == 0 && Error == ERROR_NO_MORE_ITEMS)
        Subscription->State = SubscriptionWaiting;
    ReleaseSRWLockExclusive(&Subscription->Lock);

    if (Read != 0)
        Error = ERROR_SUCCESS;
    if (Error != ERROR_INVALID_OPERATION && Error != RPC_S_CALL_CANCELLED)
        *Count = Read;
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static DWORD
StartSubscription(PSUBSCRIPTION Subscription, PCWSTR Path, PCWSTR Text, const BOOKMARK *Bookmark, DWORD Flags)
{
    const DWORD Tolerate = (Flags & EvtSubscribeTolerateQueryErrors) ? EvtQueryTolerateQueryErrors : 0;
    DWORD Error;

    Error = collect_channels(&Subscription->Channels);
    if (Error == ERROR_SUCCESS)
        Error = OpenEventQuery(Subscription->Channels, Path, Text, EvtQueryChannelPath | Tolerate, &Subscription->Query);
    if (Error != ERROR_SUCCESS)
        return Error;
    Subscription->Arrival = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (Subscription->Arrival == NULL)
        return GetLastError();
    Subscription->Wait = CreateThreadpoolWait(EventsArrived, Subscription, NULL);
    if (Subscription->Wait == NULL)
        return GetLastError();
    if ((Flags & EvtSubscribeOriginMask) == EvtSubscribeToFutureEvents)
        Error = SkipOldEvents(Subscription->Query);
    else if (Bookmark != NULL)
        Error = SkipToEventAfter(Subscription->Query, Bookmark, (Flags & EvtSubscribeStrict) != 0);
    if (Error == ERROR_SUCCESS)
        Error = WatchEventQuery(Subscription->Query, Subscription->Arrival);
    if (Error != ERROR_SUCCESS)
        return Error;
    /* Events may be there already: old ones, and those written before the query was watched */
    SetEvent(Subscription->Arrival);
    SetThreadpoolWait(Subscription->Wait, Subscription->Arrival, NULL);
    return ERROR_SUCCESS;
}

static DWORD
CheckArguments(HANDLE Signal, EVT_HANDLE Bookmark, EVT_SUBSCRIBE_CALLBACK Callback, DWORD Flags)
{
    const DWORD Known = EvtSubscribeOriginMask | EvtSubscribeTolerateQueryErrors | EvtSubscribeStrict;
    const DWORD Origin = Flags & EvtSubscribeOriginMask;

    if ((Flags & ~Known) != 0 || Origin == 0 || (Signal == NULL) == (Callback == NULL) || Signal == INVALID_HANDLE_VALUE ||
        (Bookmark != NULL) != (Origin == EvtSubscribeStartAfterBookmark))
        return ERROR_INVALID_PARAMETER;
    return ERROR_SUCCESS;
}

EVT_HANDLE
WINAPI
EvtSubscribe(
    _In_opt_ EVT_HANDLE Session,
    _In_opt_ HANDLE SignalEvent,
    _In_opt_ PCWSTR ChannelPath,
    _In_opt_ PCWSTR Query,
    _In_opt_ EVT_HANDLE Bookmark,
    _In_opt_ PVOID Context,
    _In_opt_ EVT_SUBSCRIBE_CALLBACK Callback,
    _In_ DWORD Flags)
{
    struct channel_handle *Handle, *Mark;
    PSUBSCRIPTION Subscription;
    PBOOKMARK Snapshot = NULL;
    DWORD Error;

    Error = Session != NULL ? ERROR_INVALID_HANDLE : CheckArguments(SignalEvent, Bookmark, Callback, Flags);
    if (Error != ERROR_SUCCESS)
    {
        SetLastError(Error);
        return NULL;
    }
    if (Bookmark != NULL)
    {
        Mark = acquire_channel(Bookmark, CHANNEL_BOOKMARK);
        if (Mark == NULL)
            return NULL;
        Snapshot = AcquireHandleBookmark(Mark);
        release_channel(Mark);
    }

    Subscription = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Subscription));
    Handle = Subscription != NULL ? alloc_channel(CHANNEL_SUBSCRIPTION) : NULL;
    if (Handle == NULL)
    {
        if (Subscription != NULL)
            HeapFree(GetProcessHeap(), 0, Subscription);
        ReleaseBookmark(Snapshot);
        SetLastError(ERROR_OUTOFMEMORY);
        return NULL;
    }
    Subscription->References = 1;
    InitializeSRWLock(&Subscription->Lock);
    Subscription->Callback = Callback;
    Subscription->Context = Context;
    Handle->subscription = Subscription;

    if (SignalEvent != NULL && !DuplicateHandle(GetCurrentProcess(), SignalEvent, GetCurrentProcess(), &Subscription->Signal,
                                                0, FALSE, DUPLICATE_SAME_ACCESS))
        Error = GetLastError();
    if (Error == ERROR_SUCCESS)
        Error = StartSubscription(Subscription, ChannelPath, Query, Snapshot, Flags);
    ReleaseBookmark(Snapshot);
    if (Error != ERROR_SUCCESS)
    {
        release_channel(Handle);
        SetLastError(Error);
        return NULL;
    }
    return register_channel(Handle);
}

BOOL
WINAPI
EvtCancel(
    _In_opt_ EVT_HANDLE Object)
{
    struct channel_handle *Handle;

    if (Object == NULL)
    {
        SetLastError(ERROR_SUCCESS);
        return TRUE;
    }
    Handle = acquire_any_channel(Object);
    if (Handle == NULL)
        return FALSE;
    if (Handle->kind == CHANNEL_SUBSCRIPTION)
        CancelSubscription(Handle->subscription);
    else if (Handle->kind == CHANNEL_QUERY)
        InterlockedExchange(&Handle->cancelled, TRUE);
    else
    {
        release_channel(Handle);
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    release_channel(Handle);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}
