/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The power requests of a session: queued by the kernel's callout, handled on the csrss power thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"

#include <debug.h>

#define W32K_TAG_POWER 'wP3W'

/* The event is read and set under the lock of the queue: a power setting arrives with or without the user lock held */
VOID
W32kSetPowerRequestEvent(
    _In_opt_ PKEVENT Event)
{
    PAGED_CODE();

    ExAcquireFastMutex(&W32kSession.PowerRequestLock);
    ASSERT(Event == NULL || W32kSession.PowerRequestEvent == NULL);
    W32kSession.PowerRequestEvent = Event;
    if (Event != NULL && !IsListEmpty(&W32kSession.PowerRequests))
        KeSetEvent(Event, IO_NO_INCREMENT, FALSE);
    ExReleaseFastMutex(&W32kSession.PowerRequestLock);
}

/* Before csrss connects a request stays queued, and its first wait finds it; one that has to be taken now is refused */
static
BOOLEAN
W32kQueuePowerRequest(
    _Inout_ PW32K_SESSION Session,
    _Inout_ PW32K_POWER_REQUEST Request,
    _In_ BOOLEAN Connected)
{
    BOOLEAN Queued;

    PAGED_CODE();
    ASSERT(Session != NULL);

    ExAcquireFastMutex(&Session->PowerRequestLock);
    Queued = !Connected || Session->PowerRequestEvent != NULL;
    if (Queued)
        InsertTailList(&Session->PowerRequests, &Request->Link);
    if (Queued && Session->PowerRequestEvent != NULL)
        KeSetEvent(Session->PowerRequestEvent, IO_NO_INCREMENT, FALSE);
    ExReleaseFastMutex(&Session->PowerRequestLock);
    return Queued;
}

/* The kernel attaches to the session */
NTSTATUS
W32kPowerEventCallout(
    _Inout_ PW32_POWER_EVENT_CALLOUT Parameters)
{
    PW32K_POWER_REQUEST Request;
    KEVENT Done;
    BOOLEAN Task;

    PAGED_CODE();
    ASSERT(Parameters != NULL);
    ASSERT(!Parameters->Taken);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (W32GetUserSessionState() == NULL)
        return STATUS_SUCCESS;
    Request = ExAllocatePoolZero(PagedPool, sizeof(*Request), W32K_TAG_POWER);
    if (Request == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Task = Parameters->Event == W32_POWER_TASK;
    Request->Event = Parameters->Event;
    Request->Code = Parameters->Code;
    Request->Argument = Parameters->Argument;
    if (Task)
    {
        ASSERT(!W32kIsUserLocked());
        KeInitializeEvent(&Done, NotificationEvent, FALSE);
        Request->Done = &Done;
    }
    if (!W32kQueuePowerRequest(&W32kSession, Request, Task || Parameters->Argument == W32_POWER_EVENT_SHUTDOWN))
    {
        ExFreePoolWithTag(Request, W32K_TAG_POWER);
        return STATUS_SUCCESS;
    }
    if (Task)
    {
        KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
        ExFreePoolWithTag(Request, W32K_TAG_POWER);
    }
    Parameters->Taken = TRUE;
    return STATUS_SUCCESS;
}

static
VOID
W32kQueuePowerSettingOf(
    _Inout_ PW32K_SESSION Session,
    _In_ const GUID *Setting,
    _In_ ULONG Cookie,
    _In_reads_bytes_opt_(Length) const VOID *Value,
    _In_ ULONG Length)
{
    PW32K_POWER_REQUEST Request;

    PAGED_CODE();

    if (Length > W32K_POWER_VALUE_MAX)
        return;
    Request = ExAllocatePoolZero(PagedPool, sizeof(*Request), W32K_TAG_POWER);
    if (Request == NULL)
        return;
    Request->Event = W32K_POWER_REQUEST_SETTING;
    Request->Setting = *Setting;
    Request->Cookie = Cookie;
    Request->HasValue = Value != NULL;
    Request->Length = Length;
    if (Value != NULL)
        RtlCopyMemory(Request->Value, Value, Length);
    (VOID)W32kQueuePowerRequest(Session, Request, FALSE);
}

VOID
NTAPI
W32kQueuePowerSetting(
    _In_ const GUID *Setting,
    _In_ ULONG Cookie,
    _In_reads_bytes_opt_(Length) const VOID *Value,
    _In_ ULONG Length)
{
    PAGED_CODE();
    W32kQueuePowerSettingOf(&W32kSession, Setting, Cookie, Value, Length);
}

/* The power manager calls this on a system thread that is in no session: the context is the session that watches */
static
NTSTATUS
NTAPI
W32kPowerSettingChanged(
    _In_ LPCGUID Setting,
    _In_reads_bytes_(Length) PVOID Value,
    _In_ ULONG Length,
    _Inout_opt_ PVOID Context)
{
    PAGED_CODE();
    ASSERT(Context != NULL);

    W32kQueuePowerSettingOf(Context, Setting, 0, Value, Length);
    return STATUS_SUCCESS;
}

/* The state of a session is never freed, so a callback can still hold it after the end of the session */
NTSTATUS
NTAPI
W32kWatchPowerSetting(
    _In_ const GUID *Setting,
    _Outptr_ PVOID *Registration)
{
    PAGED_CODE();
    return PoRegisterPowerSettingCallback(NULL, Setting, W32kPowerSettingChanged, &W32kSession, Registration);
}

/* The oldest queued request of the session, for the power thread of csrss, which gives it back when it is done */
PW32K_POWER_REQUEST
NTAPI
W32kDequeuePowerRequest(VOID)
{
    PW32K_POWER_REQUEST Request = NULL;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    ExAcquireFastMutex(&W32kSession.PowerRequestLock);
    if (!IsListEmpty(&W32kSession.PowerRequests))
        Request = CONTAINING_RECORD(RemoveHeadList(&W32kSession.PowerRequests), W32K_POWER_REQUEST, Link);
    ExReleaseFastMutex(&W32kSession.PowerRequestLock);
    return Request;
}

VOID
NTAPI
W32kCompletePowerRequest(
    _In_ PW32K_POWER_REQUEST Request)
{
    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    if (Request->Done != NULL)
        KeSetEvent(Request->Done, IO_NO_INCREMENT, FALSE);
    else
        ExFreePoolWithTag(Request, W32K_TAG_POWER);
}

ULONG
NTAPI
W32kGetConsoleDisplayState(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kSession.DisplayState;
}

VOID
NTAPI
W32kSetConsoleDisplayState(
    _In_ ULONG State)
{
    ASSERT(W32kIsUserLockedExclusive());
    W32kSession.DisplayState = State;
}

VOID
NTAPI
W32kRequestConsoleDisplayState(
    _In_ ULONG State)
{
    NTSTATUS Status;

    PAGED_CODE();

    Status = ZwPowerInformation(SessionDisplayState, &State, sizeof(State), NULL, 0);
    if (!NT_SUCCESS(Status))
        DPRINT1("win32kbase: console display state %lu not requested: 0x%08lx\n", State, Status);
}

/* The power manager owns the display state and compares; this session learns of a change only after it is over */
VOID
W32kReportConsoleInput(VOID)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (PsGetCurrentProcessSessionId() == RtlGetActiveConsoleId())
        PoSetSystemState(ES_USER_PRESENT);
}
