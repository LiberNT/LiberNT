/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     I/O coalescing callback registration
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

typedef struct _POP_COALESCING_ENTRY
{
    LIST_ENTRY Link;
    PPO_COALESCING_CALLBACK Callback;
    PVOID Context;
    BOOLEAN Client;
} POP_COALESCING_ENTRY, *PPOP_COALESCING_ENTRY;

static LIST_ENTRY PopCoalescingCallbacks = { &PopCoalescingCallbacks, &PopCoalescingCallbacks };
static EX_PUSH_LOCK PopCoalescingLock;

/* TODO: no coalescing message is delivered to the registered callbacks */

NTSTATUS
NTAPI
PoRegisterCoalescingCallback(
    _In_ PPO_COALESCING_CALLBACK Callback,
    _In_ BOOLEAN Client,
    _Out_ PPO_COALESCING_REGISTRATION Registration,
    _In_opt_ PVOID Context)
{
    PPOP_COALESCING_ENTRY Entry;

    PAGED_CODE();
    ASSERT(Callback != NULL);

    Entry = ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(*Entry), 'CoPo');
    if (Entry == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Entry->Callback = Callback;
    Entry->Context = Context;
    Entry->Client = (Client != FALSE);

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&PopCoalescingLock);
    InsertTailList(&PopCoalescingCallbacks, &Entry->Link);
    ExReleasePushLockExclusive(&PopCoalescingLock);
    KeLeaveCriticalRegion();

    *Registration = Entry;
    return STATUS_SUCCESS;
}

VOID
NTAPI
PoUnregisterCoalescingCallback(
    _In_ PO_COALESCING_REGISTRATION Registration)
{
    PPOP_COALESCING_ENTRY Entry = Registration;

    PAGED_CODE();
    ASSERT(Entry != NULL);
    ASSERT(Entry->Callback != NULL);

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&PopCoalescingLock);
    ASSERT(Entry->Link.Flink->Blink == &Entry->Link);
    RemoveEntryList(&Entry->Link);
    ExReleasePushLockExclusive(&PopCoalescingLock);
    KeLeaveCriticalRegion();

    ExFreePoolWithTag(Entry, 'CoPo');
}
