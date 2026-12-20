/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Base Filtering Engine service state and its change notifications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "wfp.h"

typedef struct _WFP_STATE_SUBSCRIPTION
{
    LIST_ENTRY Link;
    PDEVICE_OBJECT DeviceObject;
    FWPM_SERVICE_STATE_CHANGE_CALLBACK0 Callback;
    PVOID Context;
} WFP_STATE_SUBSCRIPTION, *PWFP_STATE_SUBSCRIPTION;

static EX_PUSH_LOCK WfpStateLock;
static LIST_ENTRY WfpStateSubscriptions = { &WfpStateSubscriptions, &WfpStateSubscriptions };
static volatile LONG WfpServiceState = FWPM_SERVICE_STOPPED;

static
VOID
WfpLockState(VOID)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&WfpStateLock);
}

static
VOID
WfpUnlockState(VOID)
{
    ExReleasePushLockExclusive(&WfpStateLock);
    KeLeaveCriticalRegion();
}

VOID
WfpSetServiceState(
    _In_ FWPM_SERVICE_STATE NewState)
{
    PWFP_STATE_SUBSCRIPTION Subscription;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(NewState < FWPM_SERVICE_STATE_MAX);

    WfpLockState();
    if (InterlockedExchange(&WfpServiceState, NewState) != (LONG)NewState)
    {
        for (Entry = WfpStateSubscriptions.Flink; Entry != &WfpStateSubscriptions; Entry = Entry->Flink)
        {
            Subscription = CONTAINING_RECORD(Entry, WFP_STATE_SUBSCRIPTION, Link);
            Subscription->Callback(Subscription->Context, NewState);
            ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
        }
    }
    WfpUnlockState();
}

FWPM_SERVICE_STATE
NTAPI
FwpmBfeStateGet0(VOID)
{
    return (FWPM_SERVICE_STATE)ReadAcquire(&WfpServiceState);
}

NTSTATUS
NTAPI
FwpmBfeStateSubscribeChanges0(
    _Inout_ VOID *DeviceObject,
    _In_ FWPM_SERVICE_STATE_CHANGE_CALLBACK0 Callback,
    _In_opt_ VOID *Context,
    _Out_ HANDLE *ChangeHandle)
{
    PWFP_STATE_SUBSCRIPTION Subscription;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
    {
        return STATUS_NOT_SUPPORTED;
    }
    if (DeviceObject == NULL || Callback == NULL || ChangeHandle == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }

    Subscription = ExAllocatePoolWithTag(PagedPool, sizeof(*Subscription), WFP_TAG);
    if (Subscription == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    ObReferenceObject(DeviceObject);
    Subscription->DeviceObject = DeviceObject;
    Subscription->Callback = Callback;
    Subscription->Context = Context;

    WfpLockState();
    InsertTailList(&WfpStateSubscriptions, &Subscription->Link);
    *ChangeHandle = Subscription;
    WfpUnlockState();
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FwpmBfeStateUnsubscribeChanges0(
    _Inout_ HANDLE ChangeHandle)
{
    PWFP_STATE_SUBSCRIPTION Subscription = ChangeHandle;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
    {
        return STATUS_NOT_SUPPORTED;
    }
    if (Subscription == NULL)
    {
        return STATUS_SUCCESS;
    }

    WfpLockState();
    ASSERT(!IsListEmpty(&WfpStateSubscriptions));
    RemoveEntryList(&Subscription->Link);
    WfpUnlockState();

    ObDereferenceObject(Subscription->DeviceObject);
    ExFreePoolWithTag(Subscription, WFP_TAG);
    return STATUS_SUCCESS;
}
