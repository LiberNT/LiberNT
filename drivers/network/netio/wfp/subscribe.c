/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Windows Filtering Platform change notifications for user-mode clients
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wfp.h"

typedef struct _WFP_SUBSCRIPTION
{
    LIST_ENTRY Link;
    LIST_ENTRY Changes;
    PVOID Owner;
    PKEVENT Event;
    ULONG Id;
    WFP_IOCTL_CALLOUT_SUBSCRIPTION Filter;
} WFP_SUBSCRIPTION, *PWFP_SUBSCRIPTION;

typedef struct _WFP_CHANGE
{
    LIST_ENTRY Link;
    WFP_IOCTL_CALLOUT_CHANGE Data;
} WFP_CHANGE, *PWFP_CHANGE;

static LIST_ENTRY WfpSubscriptions = { &WfpSubscriptions, &WfpSubscriptions };
static ULONG WfpNextSubscriptionId;

static
PWFP_SUBSCRIPTION
WfpFindSubscriptionLocked(
    _In_ PVOID Owner,
    _In_ ULONG Id)
{
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    for (Entry = WfpSubscriptions.Flink; Entry != &WfpSubscriptions; Entry = Entry->Flink)
    {
        PWFP_SUBSCRIPTION Subscription = CONTAINING_RECORD(Entry, WFP_SUBSCRIPTION, Link);

        if (Subscription->Owner == Owner && (Id == 0 || Subscription->Id == Id))
            return Subscription;
    }
    return NULL;
}

NTSTATUS
WfpSubscribeCallouts(
    _In_ PVOID Owner,
    _In_ const WFP_IOCTL_CALLOUT_SUBSCRIPTION *Input,
    _Out_ PULONG Id)
{
    PWFP_SUBSCRIPTION Subscription;
    NTSTATUS Status;
    KIRQL OldIrql;

    if (Input->HasProvider > 1)
        return STATUS_INVALID_PARAMETER;
    if (Input->Flags & ~(FWPM_SUBSCRIPTION_FLAG_NOTIFY_ON_ADD | FWPM_SUBSCRIPTION_FLAG_NOTIFY_ON_DELETE))
        return STATUS_FWP_INVALID_FLAGS;
    Subscription = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Subscription), WFP_TAG);
    if (Subscription == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Input->Event,
                                       EVENT_MODIFY_STATE,
                                       *ExEventObjectType,
                                       ExGetPreviousMode(),
                                       (PVOID *)&Subscription->Event,
                                       NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Subscription, WFP_TAG);
        return Status;
    }
    Subscription->Owner = Owner;
    Subscription->Filter = *Input;
    InitializeListHead(&Subscription->Changes);

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    do
    {
        Subscription->Id = ++WfpNextSubscriptionId;
    } while (Subscription->Id == 0 || WfpFindSubscriptionLocked(Owner, Subscription->Id) != NULL);
    *Id = Subscription->Id;
    InsertTailList(&WfpSubscriptions, &Subscription->Link);
    KeReleaseSpinLock(&WfpLock, OldIrql);
    return STATUS_SUCCESS;
}

NTSTATUS
WfpUnsubscribeCallouts(
    _In_ PVOID Owner,
    _In_ ULONG Id)
{
    PWFP_SUBSCRIPTION Subscription;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Subscription = WfpFindSubscriptionLocked(Owner, Id);
    if (Subscription != NULL)
        RemoveEntryList(&Subscription->Link);
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (Subscription == NULL)
        return STATUS_NOT_FOUND;

    while (!IsListEmpty(&Subscription->Changes))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Subscription->Changes), WFP_CHANGE, Link), WFP_TAG);
    ObDereferenceObject(Subscription->Event);
    ExFreePoolWithTag(Subscription, WFP_TAG);
    return STATUS_SUCCESS;
}

NTSTATUS
WfpReadCalloutChange(
    _In_ PVOID Owner,
    _In_ ULONG Id,
    _Out_ PWFP_IOCTL_CALLOUT_CHANGE Change)
{
    PWFP_SUBSCRIPTION Subscription;
    PWFP_CHANGE Entry = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Subscription = WfpFindSubscriptionLocked(Owner, Id);
    if (Subscription == NULL)
        Status = STATUS_NOT_FOUND;
    else if (IsListEmpty(&Subscription->Changes))
        Status = STATUS_NO_MORE_ENTRIES;
    else
        Entry = CONTAINING_RECORD(RemoveHeadList(&Subscription->Changes), WFP_CHANGE, Link);
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (Entry == NULL)
        return Status;

    *Change = Entry->Data;
    ExFreePoolWithTag(Entry, WFP_TAG);
    return STATUS_SUCCESS;
}

VOID
WfpQueueCalloutChangeLocked(
    _In_ PWFP_CALLOUT Callout,
    _In_ FWPM_CHANGE_TYPE Type)
{
    static const GUID NullKey;
    const ULONG Flag = Type == FWPM_CHANGE_ADD ? FWPM_SUBSCRIPTION_FLAG_NOTIFY_ON_ADD :
                                                 FWPM_SUBSCRIPTION_FLAG_NOTIFY_ON_DELETE;
    PLIST_ENTRY Entry;
    PWFP_CHANGE Change;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Callout->Management != NULL);
    for (Entry = WfpSubscriptions.Flink; Entry != &WfpSubscriptions; Entry = Entry->Flink)
    {
        PWFP_SUBSCRIPTION Subscription = CONTAINING_RECORD(Entry, WFP_SUBSCRIPTION, Link);
        const WFP_IOCTL_CALLOUT_SUBSCRIPTION *Filter = &Subscription->Filter;

        if (!(Filter->Flags & Flag))
            continue;
        if (Filter->HasProvider && (!Callout->Management->HasProvider ||
                                    !IsEqualGUID(&Callout->Management->ProviderKey, &Filter->ProviderKey)))
            continue;
        if (!IsEqualGUID(&Filter->LayerKey, &NullKey) &&
            !IsEqualGUID(&Filter->LayerKey, &WfpLayers[Callout->LayerId].Key))
            continue;

        Change = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Change), WFP_TAG);
        if (Change == NULL)
            continue;
        Change->Data.Key = Callout->Key;
        Change->Data.Id = Callout->Id;
        Change->Data.Type = Type;
        InsertTailList(&Subscription->Changes, &Change->Link);
        KeSetEvent(Subscription->Event, IO_NO_INCREMENT, FALSE);
    }
}
