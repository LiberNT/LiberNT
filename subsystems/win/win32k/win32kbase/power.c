/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The power requests of a session: queued by the kernel's callout, handled on the csrss power thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"

#define W32K_TAG_POWER 'wP3W'

typedef struct _W32K_POWER_REQUEST
{
    LIST_ENTRY Link;
    ULONG Event;
    ULONG_PTR Code;
    ULONG_PTR Argument;
} W32K_POWER_REQUEST, *PW32K_POWER_REQUEST;

/* The kernel attaches to the session; the request waits for csrss, which gave its event to NtUserInitialize */
NTSTATUS
W32kPowerEventCallout(
    _In_ PW32_POWER_EVENT_CALLOUT Parameters)
{
    PW32K_POWER_REQUEST Request;
    PKEVENT Event;

    PAGED_CODE();
    ASSERT(Parameters != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (W32GetUserSessionState() == NULL)
        return STATUS_SUCCESS;
    Request = ExAllocatePoolZero(PagedPool, sizeof(*Request), W32K_TAG_POWER);
    if (Request == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Request->Event = Parameters->Event;
    Request->Code = Parameters->Code;
    Request->Argument = Parameters->Argument;

    ExAcquireFastMutex(&W32kSession.PowerRequestLock);
    InsertTailList(&W32kSession.PowerRequests, &Request->Link);
    ExReleaseFastMutex(&W32kSession.PowerRequestLock);

    W32kEnterUserShared();
    Event = W32kSession.PowerRequestEvent;
    W32kLeaveUser();
    /* Before csrss connects the request stays queued; its first wait finds it once the event is given */
    if (Event != NULL)
        KeSetEvent(Event, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

/* The oldest queued request of the session, for the power thread of csrss */
BOOLEAN
NTAPI
W32kDequeuePowerRequest(
    _Out_ PULONG Event,
    _Out_ PULONG_PTR Code,
    _Out_ PULONG_PTR Argument)
{
    PW32K_POWER_REQUEST Request = NULL;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    ExAcquireFastMutex(&W32kSession.PowerRequestLock);
    if (!IsListEmpty(&W32kSession.PowerRequests))
        Request = CONTAINING_RECORD(RemoveHeadList(&W32kSession.PowerRequests), W32K_POWER_REQUEST, Link);
    ExReleaseFastMutex(&W32kSession.PowerRequestLock);
    if (Request == NULL)
        return FALSE;
    *Event = Request->Event;
    *Code = Request->Code;
    *Argument = Request->Argument;
    ExFreePoolWithTag(Request, W32K_TAG_POWER);
    return TRUE;
}
