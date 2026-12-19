/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Object bags
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

#define KSP_BAG_TAG 'aBsK'

typedef struct _KSP_BAG_ITEM
{
    LIST_ENTRY BucketEntry;
    PVOID Item;
    PFNKSFREE Free;
    ULONG References;
} KSP_BAG_ITEM, *PKSP_BAG_ITEM;

typedef struct _KSP_BAG_ENTRY
{
    LIST_ENTRY ListEntry;
    PKSP_BAG_ITEM Item;
} KSP_BAG_ENTRY, *PKSP_BAG_ENTRY;

VOID
KspInitializeBagTable(
    _Out_ PKSP_BAG_TABLE Table)
{
    ULONG i;

    ExInitializeFastMutex(&Table->Mutex);
    for (i = 0; i < KSP_BAG_BUCKETS; i++)
        InitializeListHead(&Table->Buckets[i]);
}

VOID
KspInitializeBag(
    _Out_ PKSP_BAG Bag,
    _In_ PKSP_BAG_TABLE Table)
{
    Bag->Table = Table;
    InitializeListHead(&Bag->Entries);
}

NTSTATUS
KspAllocateBag(
    _In_ PKSP_BAG_TABLE Table,
    _Outptr_ PKSP_BAG *Bag)
{
    PAGED_CODE();

    *Bag = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(**Bag), KSP_BAG_TAG);
    if (*Bag == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    KspInitializeBag(*Bag, Table);
    return STATUS_SUCCESS;
}

static
PLIST_ENTRY
KspItemBucket(
    _In_ PKSP_BAG_TABLE Table,
    _In_ PVOID Item)
{
    ULONG_PTR Value = (ULONG_PTR)Item / MEMORY_ALLOCATION_ALIGNMENT;

    return &Table->Buckets[(Value ^ (Value >> 5) ^ (Value >> 10)) % KSP_BAG_BUCKETS];
}

static
PKSP_BAG_ENTRY
KspFindEntry(
    _In_ PKSP_BAG Bag,
    _In_ PVOID Item)
{
    PKSP_BAG_ENTRY Entry;
    PLIST_ENTRY Link;

    ASSERT(Bag->Table->Mutex.Owner == KeGetCurrentThread());
    for (Link = Bag->Entries.Flink; Link != &Bag->Entries; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, KSP_BAG_ENTRY, ListEntry);
        if (Entry->Item->Item == Item)
            return Entry;
    }
    return NULL;
}

BOOLEAN
KspIsInBag(
    _In_ PKSP_BAG Bag,
    _In_ PVOID Item)
{
    BOOLEAN Found;

    ExAcquireFastMutex(&Bag->Table->Mutex);
    Found = KspFindEntry(Bag, Item) != NULL;
    ExReleaseFastMutex(&Bag->Table->Mutex);
    return Found;
}

static
VOID
KspFreeItem(
    _In_ PKSP_BAG_ITEM Item)
{
    ASSERT(Item->References == 0);
    if (Item->Free != NULL)
        Item->Free(Item->Item);
    else
        ExFreePool(Item->Item);
}

NTSTATUS
NTAPI
KsAddItemToObjectBag(
    _In_ KSOBJECT_BAG ObjectBag,
    _In_ __drv_aliasesMem PVOID Item,
    _In_opt_ PFNKSFREE Free)
{
    PKSP_BAG Bag = ObjectBag;
    PLIST_ENTRY Bucket = KspItemBucket(Bag->Table, Item), Link;
    PKSP_BAG_ITEM NewItem, Shared = NULL;
    PKSP_BAG_ENTRY Entry;

    PAGED_CODE();
    ASSERT(Item != NULL);

    Entry = ExAllocatePoolWithTag(PagedPool, sizeof(*Entry), KSP_BAG_TAG);
    NewItem = ExAllocatePoolWithTag(PagedPool, sizeof(*NewItem), KSP_BAG_TAG);
    if (Entry == NULL || NewItem == NULL)
    {
        if (Entry != NULL)
            ExFreePoolWithTag(Entry, KSP_BAG_TAG);
        if (NewItem != NULL)
            ExFreePoolWithTag(NewItem, KSP_BAG_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    ExAcquireFastMutex(&Bag->Table->Mutex);
    for (Link = Bucket->Flink; Link != Bucket && Shared == NULL; Link = Link->Flink)
    {
        if (CONTAINING_RECORD(Link, KSP_BAG_ITEM, BucketEntry)->Item == Item)
            Shared = CONTAINING_RECORD(Link, KSP_BAG_ITEM, BucketEntry);
    }
    if (Shared == NULL)
    {
        Shared = NewItem;
        Shared->Item = Item;
        Shared->Free = Free;
        Shared->References = 0;
        InsertHeadList(Bucket, &Shared->BucketEntry);
    }
    Shared->References++;
    Entry->Item = Shared;
    InsertHeadList(&Bag->Entries, &Entry->ListEntry);
    ExReleaseFastMutex(&Bag->Table->Mutex);

    if (Shared != NewItem)
        ExFreePoolWithTag(NewItem, KSP_BAG_TAG);
    return STATUS_SUCCESS;
}

/* The item is freed without the lock, because its free routine can use the bags again */
static
ULONG
KspRemoveEntry(
    _In_ PKSP_BAG Bag,
    _In_ PKSP_BAG_ENTRY Entry,
    _In_ BOOLEAN Free)
{
    PKSP_BAG_ITEM Item = Entry->Item;
    ULONG References = Item->References;

    ASSERT(Bag->Table->Mutex.Owner == KeGetCurrentThread());
    ASSERT(References != 0);
    RemoveEntryList(&Entry->ListEntry);
    Item->References--;
    if (References == 1)
        RemoveEntryList(&Item->BucketEntry);
    ExReleaseFastMutex(&Bag->Table->Mutex);

    ExFreePoolWithTag(Entry, KSP_BAG_TAG);
    if (References == 1)
    {
        if (Free)
            KspFreeItem(Item);
        ExFreePoolWithTag(Item, KSP_BAG_TAG);
    }
    return References;
}

ULONG
NTAPI
KsRemoveItemFromObjectBag(
    _In_ KSOBJECT_BAG ObjectBag,
    _In_ PVOID Item,
    _In_ BOOLEAN Free)
{
    PKSP_BAG Bag = ObjectBag;
    PKSP_BAG_ENTRY Entry;

    PAGED_CODE();

    ExAcquireFastMutex(&Bag->Table->Mutex);
    Entry = KspFindEntry(Bag, Item);
    if (Entry != NULL)
        return KspRemoveEntry(Bag, Entry, Free);
    ExReleaseFastMutex(&Bag->Table->Mutex);
    return 0;
}

VOID
KspEmptyBag(
    _Inout_ PKSP_BAG Bag)
{
    PAGED_CODE();

    ExAcquireFastMutex(&Bag->Table->Mutex);
    while (!IsListEmpty(&Bag->Entries))
    {
        KspRemoveEntry(Bag, CONTAINING_RECORD(Bag->Entries.Flink, KSP_BAG_ENTRY, ListEntry), TRUE);
        ExAcquireFastMutex(&Bag->Table->Mutex);
    }
    ExReleaseFastMutex(&Bag->Table->Mutex);
}

VOID
NTAPI
KsFreeObjectBag(
    _In_ KSOBJECT_BAG ObjectBag)
{
    KspEmptyBag(ObjectBag);
    ExFreePoolWithTag(ObjectBag, KSP_BAG_TAG);
}

NTSTATUS
NTAPI
KsCopyObjectBagItems(
    _In_ KSOBJECT_BAG ObjectBagDestination,
    _In_ KSOBJECT_BAG ObjectBagSource)
{
    PKSP_BAG Source = ObjectBagSource;
    PKSP_BAG_ENTRY Entry;
    NTSTATUS Status;
    PLIST_ENTRY Link;

    PAGED_CODE();
    ASSERT(Source->Table == ((PKSP_BAG)ObjectBagDestination)->Table);

    /* The caller holds the mutex of both bags, so that the list does not change */
    for (Link = Source->Entries.Blink; Link != &Source->Entries; Link = Link->Blink)
    {
        Entry = CONTAINING_RECORD(Link, KSP_BAG_ENTRY, ListEntry);
        if (KspIsInBag(ObjectBagDestination, Entry->Item->Item))
            continue;
        Status = KsAddItemToObjectBag(ObjectBagDestination, Entry->Item->Item, Entry->Item->Free);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
_KsEdit(
    _In_ KSOBJECT_BAG ObjectBag,
    _Inout_ PVOID *PointerToPointerToItem,
    _In_ ULONG NewSize,
    _In_ ULONG OldSize,
    _In_ ULONG Tag)
{
    PVOID Old = *PointerToPointerToItem, New;
    BOOLEAN InBag = Old != NULL && KspIsInBag(ObjectBag, Old);
    NTSTATUS Status;

    PAGED_CODE();

    if (InBag && NewSize <= OldSize)
        return STATUS_SUCCESS;

    New = ExAllocatePoolWithTag(NonPagedPoolNx, NewSize, Tag);
    if (New == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(New, NewSize);
    if (Old != NULL)
        RtlCopyMemory(New, Old, min(OldSize, NewSize));

    Status = KsAddItemToObjectBag(ObjectBag, New, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(New, Tag);
        return Status;
    }
    *PointerToPointerToItem = New;
    if (InBag)
        KsRemoveItemFromObjectBag(ObjectBag, Old, TRUE);
    return STATUS_SUCCESS;
}
