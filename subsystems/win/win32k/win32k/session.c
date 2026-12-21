/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The slot that finds each session's window manager state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <ndk/psfuncs.h>
#define _W32K_SESSION_
#include "../include/w32ksession.h"
#include "w32ksessp.h"

#define NDEBUG
#include <debug.h>

#define W32K_TAG_SESSION 'SS3W'
#define W32K_TAG_SESSION_SLOTS 'SL3W'
#define W32K_FIRST_SESSION_SLOTS 16UL

typedef struct _W32K_SESSION_SLOTS
{
    ULONG Count;
    PW32K_SESSION_STATE Slots[ANYSIZE_ARRAY];
} W32K_SESSION_SLOTS, *PW32K_SESSION_SLOTS;

/* A table a larger one replaced stays allocated: a reader may still hold it */
static PW32K_SESSION_SLOTS W32kSessionSlots;
static ULONG_PTR W32kSessionLock;

static
PW32K_SESSION_STATE
W32kSessionStateOf(
    _In_ ULONG SessionId)
{
    PW32K_SESSION_SLOTS Slots;

    Slots = ReadPointerAcquire((PVOID volatile *)&W32kSessionSlots);
    if (Slots == NULL || SessionId >= Slots->Count)
        return NULL;

    return ReadPointerAcquire((PVOID volatile *)&Slots->Slots[SessionId]);
}

PW32K_SESSION_STATE
NTAPI
W32GetSessionState(VOID)
{
    ULONG SessionId = PsGetProcessSessionIdEx(PsGetCurrentProcess());

    if (SessionId == (ULONG)-1)
        return NULL;

    return W32kSessionStateOf(SessionId);
}

PVOID
NTAPI
W32GetUserSessionState(VOID)
{
    PW32K_SESSION_STATE State = W32GetSessionState();

    if (State == NULL)
        return NULL;

    return ReadPointerAcquire((PVOID volatile *)&State->UserState);
}

VOID
W32kLockSessions(VOID)
{
    PAGED_CODE();
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&W32kSessionLock);
}

VOID
W32kUnlockSessions(VOID)
{
    PAGED_CODE();
    ExReleasePushLockExclusive(&W32kSessionLock);
    KeLeaveCriticalRegion();
}

static
NTSTATUS
W32kReserveSessionSlot(
    _In_ ULONG SessionId)
{
    PW32K_SESSION_SLOTS Slots = W32kSessionSlots;
    PW32K_SESSION_SLOTS Larger;
    ULONG Count;
    SIZE_T Bytes;

    if (Slots != NULL && SessionId < Slots->Count)
        return STATUS_SUCCESS;

    Count = Slots == NULL ? W32K_FIRST_SESSION_SLOTS : Slots->Count;
    while (Count <= SessionId)
    {
        if (Count > MAXULONG / 2)
            return STATUS_INTEGER_OVERFLOW;
        Count *= 2;
    }

    Bytes = FIELD_OFFSET(W32K_SESSION_SLOTS, Slots) + (SIZE_T)Count * sizeof(PW32K_SESSION_STATE);
    Larger = ExAllocatePoolZero(NonPagedPoolNx, Bytes, W32K_TAG_SESSION_SLOTS);
    if (Larger == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Larger->Count = Count;
    if (Slots != NULL)
    {
        ASSERT(Slots->Count < Count);
        RtlCopyMemory(Larger->Slots, Slots->Slots, Slots->Count * sizeof(PW32K_SESSION_STATE));
    }

    WritePointerRelease((PVOID volatile *)&W32kSessionSlots, Larger);
    return STATUS_SUCCESS;
}

NTSTATUS
W32kCreateSessionState(
    _Outptr_ PW32K_SESSION_STATE *Created)
{
    PW32K_SESSION_STATE State;
    ULONG SessionId;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Created != NULL);
    *Created = NULL;

    SessionId = PsGetProcessSessionIdEx(PsGetCurrentProcess());
    if (SessionId == (ULONG)-1)
        return STATUS_INVALID_PARAMETER;

    ASSERT(W32kSessionStateOf(SessionId) == NULL);
    Status = W32kReserveSessionSlot(SessionId);
    if (!NT_SUCCESS(Status))
        return Status;

    State = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*State), W32K_TAG_SESSION);
    if (State == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    State->SessionId = SessionId;

    ASSERT(W32kSessionSlots != NULL && SessionId < W32kSessionSlots->Count);
    ASSERT(W32kSessionSlots->Slots[SessionId] == NULL);
    WritePointerRelease((PVOID volatile *)&W32kSessionSlots->Slots[SessionId], State);

    ASSERT(W32GetSessionState() == State);
    *Created = State;
    return STATUS_SUCCESS;
}

BOOLEAN
W32kSessionHasState(VOID)
{
    return (BOOLEAN)(W32GetSessionState() != NULL);
}
