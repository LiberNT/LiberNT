/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device and object headers and their create items
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

#define KSP_HEADER_TAG 'dHsK'

static
VOID
KspInitializeCreateItems(
    _Out_ PKSP_CREATE_ITEMS Items,
    _In_ ULONG SlotsCount,
    _In_reads_opt_(SlotsCount) PKSOBJECT_CREATE_ITEM Slots)
{
    ASSERT(Slots != NULL || SlotsCount == 0);
    ExInitializeFastMutex(&Items->Mutex);
    Items->SlotsCount = Slots != NULL ? SlotsCount : 0;
    Items->Slots = Slots;
    InitializeListHead(&Items->Entries);
}

static
VOID
KspFreeCreateEntry(
    _In_ PKSP_CREATE_ENTRY Entry)
{
    if (Entry->FreeCallback != NULL)
        Entry->FreeCallback(Entry->Item);
    if (Entry->Item == &Entry->Copy && Entry->Copy.SecurityDescriptor != NULL)
        ExFreePool(Entry->Copy.SecurityDescriptor);
    ExFreePoolWithTag(Entry, KSP_HEADER_TAG);
}

static
VOID
KspFreeCreateItems(
    _Inout_ PKSP_CREATE_ITEMS Items)
{
    PKSP_CREATE_ENTRY Entry;

    while (!IsListEmpty(&Items->Entries))
    {
        Entry = CONTAINING_RECORD(RemoveHeadList(&Items->Entries), KSP_CREATE_ENTRY, ListEntry);
        KspFreeCreateEntry(Entry);
    }
}

static
NTSTATUS
KspFillFreeSlot(
    _Inout_ PKSP_CREATE_ITEMS Items,
    _In_ PDRIVER_DISPATCH Create,
    _In_opt_ PVOID Context,
    _In_ PCWSTR ObjectClass,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor)
{
    PKSOBJECT_CREATE_ITEM Slot;
    ULONG i;

    ASSERT(Create != NULL);
    for (i = 0; i < Items->SlotsCount; i++)
    {
        Slot = &Items->Slots[i];
        if (Slot->Create != NULL)
            continue;

        Slot->Context = Context;
        RtlInitUnicodeString(&Slot->ObjectClass, ObjectClass);
        Slot->SecurityDescriptor = SecurityDescriptor;
        Slot->Flags = 0;
        WritePointerRelease((PVOID volatile *)&Slot->Create, Create);
        return STATUS_SUCCESS;
    }
    return STATUS_ALLOTTED_SPACE_EXCEEDED;
}

static
BOOLEAN
KspNameMatches(
    _In_ const KSOBJECT_CREATE_ITEM *Item,
    _In_ PCUNICODE_STRING Name)
{
    USHORT Class = Item->ObjectClass.Length;

    if ((Item->Flags & KSCREATE_ITEM_WILDCARD) != 0 || Name->Length < Class)
        return FALSE;
    if (Name->Length > Class && Name->Buffer[Class / sizeof(WCHAR)] != OBJ_NAME_PATH_SEPARATOR)
        return FALSE;
    return RtlPrefixUnicodeString(&Item->ObjectClass, Name, TRUE);
}

/* The class is everything up to the separator; the parameters after it belong to the create handler */
PKSOBJECT_CREATE_ITEM
KspFindCreateItem(
    _In_ PKSP_CREATE_ITEMS Items,
    _In_ PCUNICODE_STRING Name)
{
    PKSOBJECT_CREATE_ITEM Item, Wildcard = NULL, Found = NULL;
    PLIST_ENTRY Current;
    ULONG i;

    ExAcquireFastMutex(&Items->Mutex);
    for (i = 0; i < Items->SlotsCount && Found == NULL; i++)
    {
        Item = &Items->Slots[i];
        if (ReadPointerAcquire((PVOID volatile *)&Item->Create) == NULL)
            continue;
        if (KspNameMatches(Item, Name))
            Found = Item;
        else if ((Item->Flags & KSCREATE_ITEM_WILDCARD) != 0)
            Wildcard = Item;
    }
    for (Current = Items->Entries.Flink; Current != &Items->Entries && Found == NULL; Current = Current->Flink)
    {
        Item = CONTAINING_RECORD(Current, KSP_CREATE_ENTRY, ListEntry)->Item;
        if (Item->Create == NULL)
            continue;
        if (KspNameMatches(Item, Name))
            Found = Item;
        else if ((Item->Flags & KSCREATE_ITEM_WILDCARD) != 0)
            Wildcard = Item;
    }
    ExReleaseFastMutex(&Items->Mutex);

    return Found != NULL ? Found : Wildcard;
}

NTSTATUS
NTAPI
KsAllocateDeviceHeader(
    _Out_ KSDEVICE_HEADER *Header,
    _In_ ULONG ItemsCount,
    _In_reads_opt_(ItemsCount) PKSOBJECT_CREATE_ITEM ItemsList)
{
    PKSP_DEVICE_HEADER NewHeader;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    *Header = NULL;
    NewHeader = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*NewHeader), KSP_HEADER_TAG);
    if (NewHeader == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(NewHeader, sizeof(*NewHeader));
    Status = ExInitializeResourceLite(&NewHeader->SecurityLock);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(NewHeader, KSP_HEADER_TAG);
        return Status;
    }
    NewHeader->Type = KSP_DEVICE_HEADER_TYPE;
    KspInitializeCreateItems(&NewHeader->CreateItems, ItemsCount, ItemsList);
    KeInitializeSpinLock(&NewHeader->TargetLock);
    InitializeListHead(&NewHeader->Targets);
    KeInitializeMutex(&NewHeader->PowerMutex, 0);
    InitializeListHead(&NewHeader->PowerDispatches);
    *Header = NewHeader;
    return STATUS_SUCCESS;
}

VOID
NTAPI
KsFreeDeviceHeader(
    _In_ KSDEVICE_HEADER Header)
{
    PKSP_DEVICE_HEADER OldHeader = Header;

    ASSERT(OldHeader->Type == KSP_DEVICE_HEADER_TYPE);
    ASSERT(IsListEmpty(&OldHeader->Targets));
    ASSERT(IsListEmpty(&OldHeader->PowerDispatches));

    KspFreeCreateItems(&OldHeader->CreateItems);
    if (OldHeader->BusReference != NULL)
        KspFreeBusReference(OldHeader->BusReference);
    ExDeleteResourceLite(&OldHeader->SecurityLock);
    OldHeader->Type = 0;
    ExFreePoolWithTag(OldHeader, KSP_HEADER_TAG);
}

NTSTATUS
NTAPI
KsAllocateObjectHeader(
    _Out_ KSOBJECT_HEADER *Header,
    _In_ ULONG ItemsCount,
    _In_reads_opt_(ItemsCount) PKSOBJECT_CREATE_ITEM ItemsList,
    _In_ PIRP Irp,
    _In_ const KSDISPATCH_TABLE *Table)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PIO_SECURITY_CONTEXT SecurityContext;
    PKSP_OBJECT_HEADER NewHeader;

    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    ASSERT(Table != NULL);
    ASSERT(IoStack->MajorFunction == IRP_MJ_CREATE);

    *Header = NULL;
    NewHeader = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*NewHeader), KSP_HEADER_TAG);
    if (NewHeader == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(NewHeader, sizeof(*NewHeader));
    NewHeader->DispatchTable = Table;
    NewHeader->Type = KSP_OBJECT_HEADER_TYPE;
    NewHeader->CreateItem = KSCREATE_ITEM_IRP_STORAGE(Irp);
    NewHeader->DeviceObject = IoStack->DeviceObject;
    NewHeader->TargetState = KSTARGET_STATE_DISABLED;
    SecurityContext = IoStack->Parameters.Create.SecurityContext;
    if (SecurityContext != NULL)
        NewHeader->AccessMask = SecurityContext->AccessState->PreviouslyGrantedAccess | SecurityContext->DesiredAccess;
    KspInitializeCreateItems(&NewHeader->CreateItems, ItemsCount, ItemsList);
    InitializeListHead(&NewHeader->TargetEntry);
    InitializeListHead(&NewHeader->PowerEntry);
    *Header = NewHeader;
    return STATUS_SUCCESS;
}

VOID
NTAPI
KsFreeObjectHeader(
    _In_ KSOBJECT_HEADER Header)
{
    PKSP_OBJECT_HEADER OldHeader = Header;

    ASSERT(OldHeader->Type == KSP_OBJECT_HEADER_TYPE);
    if (OldHeader->TargetDevice != NULL)
        KsSetTargetDeviceObject(Header, NULL);
    if (OldHeader->PowerDispatch != NULL)
        KsSetPowerDispatch(Header, NULL, NULL);

    KspFreeCreateItems(&OldHeader->CreateItems);
    OldHeader->Type = 0;
    ExFreePoolWithTag(OldHeader, KSP_HEADER_TAG);
}

NTSTATUS
NTAPI
KsAddObjectCreateItemToDeviceHeader(
    _In_ KSDEVICE_HEADER Header,
    _In_ PDRIVER_DISPATCH Create,
    _In_ PVOID Context,
    _In_ PWSTR ObjectClass,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor)
{
    PKSP_DEVICE_HEADER DeviceHeader = Header;

    ASSERT(DeviceHeader->Type == KSP_DEVICE_HEADER_TYPE);
    return KspFillFreeSlot(&DeviceHeader->CreateItems, Create, Context, ObjectClass, SecurityDescriptor);
}

NTSTATUS
NTAPI
KsAddObjectCreateItemToObjectHeader(
    _In_ KSOBJECT_HEADER Header,
    _In_ PDRIVER_DISPATCH Create,
    _In_ PVOID Context,
    _In_ PWSTR ObjectClass,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor)
{
    PKSP_OBJECT_HEADER ObjectHeader = Header;

    ASSERT(ObjectHeader->Type == KSP_OBJECT_HEADER_TYPE);
    return KspFillFreeSlot(&ObjectHeader->CreateItems, Create, Context, ObjectClass, SecurityDescriptor);
}

static
NTSTATUS
KspCopyCreateItem(
    _Inout_ PKSP_CREATE_ENTRY Entry,
    _In_ const KSOBJECT_CREATE_ITEM *CreateItem)
{
    PSECURITY_DESCRIPTOR Descriptor;
    ULONG Length;

    Entry->Copy = *CreateItem;
    Entry->Item = &Entry->Copy;
    Entry->Copy.ObjectClass.Buffer = (PWSTR)(Entry + 1);
    Entry->Copy.ObjectClass.MaximumLength = CreateItem->ObjectClass.Length;
    RtlCopyMemory(Entry->Copy.ObjectClass.Buffer, CreateItem->ObjectClass.Buffer, CreateItem->ObjectClass.Length);
    if (CreateItem->SecurityDescriptor == NULL)
        return STATUS_SUCCESS;

    /* Setting the security replaces the descriptor, so the copy owns one */
    Length = RtlLengthSecurityDescriptor(CreateItem->SecurityDescriptor);
    Descriptor = ExAllocatePoolWithTag(PagedPool, Length, KSP_HEADER_TAG);
    if (Descriptor == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Descriptor, CreateItem->SecurityDescriptor, Length);
    Entry->Copy.SecurityDescriptor = Descriptor;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsAllocateObjectCreateItem(
    _In_ KSDEVICE_HEADER Header,
    _In_ PKSOBJECT_CREATE_ITEM CreateItem,
    _In_ BOOLEAN AllocateEntry,
    _In_opt_ PFNKSITEMFREECALLBACK ItemFreeCallback)
{
    PKSP_DEVICE_HEADER DeviceHeader = Header;
    PKSP_CREATE_ENTRY Entry;
    NTSTATUS Status;
    SIZE_T Size;

    ASSERT(DeviceHeader->Type == KSP_DEVICE_HEADER_TYPE);
    ASSERT(CreateItem->Create != NULL);
    if (!AllocateEntry && ItemFreeCallback != NULL)
        return STATUS_INVALID_PARAMETER;

    Size = sizeof(*Entry) + (AllocateEntry ? CreateItem->ObjectClass.Length : 0);
    Entry = ExAllocatePoolWithTag(NonPagedPoolNx, Size, KSP_HEADER_TAG);
    if (Entry == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Entry, sizeof(*Entry));
    Entry->Item = CreateItem;
    if (AllocateEntry)
    {
        Status = KspCopyCreateItem(Entry, CreateItem);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Entry, KSP_HEADER_TAG);
            return Status;
        }
        Entry->FreeCallback = ItemFreeCallback;
    }

    ExAcquireFastMutex(&DeviceHeader->CreateItems.Mutex);
    InsertTailList(&DeviceHeader->CreateItems.Entries, &Entry->ListEntry);
    ExReleaseFastMutex(&DeviceHeader->CreateItems.Mutex);
    return STATUS_SUCCESS;
}

static
BOOLEAN
KspItemSelected(
    _In_ const KSOBJECT_CREATE_ITEM *Item,
    _In_opt_ PCUNICODE_STRING Name,
    _In_opt_ PVOID Context)
{
    if (Item->Create == NULL)
        return FALSE;
    return Name != NULL ? RtlEqualUnicodeString(&Item->ObjectClass, Name, TRUE) : Item->Context == Context;
}

/* Takes the items of this name, or of this context when there is no name, off the header */
static
NTSTATUS
KspFreeSelectedItems(
    _Inout_ PKSP_CREATE_ITEMS Items,
    _In_opt_ PCUNICODE_STRING Name,
    _In_opt_ PVOID Context)
{
    PLIST_ENTRY Current, Next;
    PKSP_CREATE_ENTRY Entry;
    LIST_ENTRY Removed;
    BOOLEAN Found = FALSE;
    ULONG i;

    InitializeListHead(&Removed);
    ExAcquireFastMutex(&Items->Mutex);
    for (i = 0; i < Items->SlotsCount; i++)
    {
        if (!KspItemSelected(&Items->Slots[i], Name, Context))
            continue;
        WritePointerRelease((PVOID volatile *)&Items->Slots[i].Create, NULL);
        Found = TRUE;
    }
    for (Current = Items->Entries.Flink; Current != &Items->Entries; Current = Next)
    {
        Next = Current->Flink;
        Entry = CONTAINING_RECORD(Current, KSP_CREATE_ENTRY, ListEntry);
        if (!KspItemSelected(Entry->Item, Name, Context))
            continue;
        RemoveEntryList(Current);
        InsertTailList(&Removed, Current);
        Found = TRUE;
    }
    ExReleaseFastMutex(&Items->Mutex);

    while (!IsListEmpty(&Removed))
        KspFreeCreateEntry(CONTAINING_RECORD(RemoveHeadList(&Removed), KSP_CREATE_ENTRY, ListEntry));
    return Found ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS
NTAPI
KsFreeObjectCreateItem(
    _In_ KSDEVICE_HEADER Header,
    _In_ PUNICODE_STRING CreateItem)
{
    PKSP_DEVICE_HEADER DeviceHeader = Header;

    ASSERT(DeviceHeader->Type == KSP_DEVICE_HEADER_TYPE);
    return KspFreeSelectedItems(&DeviceHeader->CreateItems, CreateItem, NULL);
}

NTSTATUS
NTAPI
KsFreeObjectCreateItemsByContext(
    _In_ KSDEVICE_HEADER Header,
    _In_ PVOID Context)
{
    PKSP_DEVICE_HEADER DeviceHeader = Header;

    ASSERT(DeviceHeader->Type == KSP_DEVICE_HEADER_TYPE);
    return KspFreeSelectedItems(&DeviceHeader->CreateItems, NULL, Context);
}

BOOLEAN
NTAPI
KsiQueryObjectCreateItemsPresent(
    _In_ KSDEVICE_HEADER Header)
{
    PKSP_CREATE_ITEMS Items = &((PKSP_DEVICE_HEADER)Header)->CreateItems;
    BOOLEAN Present;

    ASSERT(((PKSP_DEVICE_HEADER)Header)->Type == KSP_DEVICE_HEADER_TYPE);
    ExAcquireFastMutex(&Items->Mutex);
    Present = Items->SlotsCount != 0 || !IsListEmpty(&Items->Entries);
    ExReleaseFastMutex(&Items->Mutex);
    return Present;
}

ACCESS_MASK
NTAPI
KsQueryObjectAccessMask(
    _In_ KSOBJECT_HEADER Header)
{
    ASSERT(((PKSP_OBJECT_HEADER)Header)->Type == KSP_OBJECT_HEADER_TYPE);
    return ((PKSP_OBJECT_HEADER)Header)->AccessMask;
}

PKSOBJECT_CREATE_ITEM
NTAPI
KsQueryObjectCreateItem(
    _In_ KSOBJECT_HEADER Header)
{
    ASSERT(((PKSP_OBJECT_HEADER)Header)->Type == KSP_OBJECT_HEADER_TYPE);
    return ((PKSP_OBJECT_HEADER)Header)->CreateItem;
}

VOID
NTAPI
KsSetDevicePnpAndBaseObject(
    _In_ KSDEVICE_HEADER Header,
    _In_ PDEVICE_OBJECT PnpDeviceObject,
    _In_ PDEVICE_OBJECT BaseObject)
{
    PKSP_DEVICE_HEADER DeviceHeader = Header;

    ASSERT(DeviceHeader->Type == KSP_DEVICE_HEADER_TYPE);
    DeviceHeader->PnpDeviceObject = PnpDeviceObject;
    DeviceHeader->BaseObject = BaseObject;
}

PDEVICE_OBJECT
NTAPI
KsQueryDevicePnpObject(
    _In_ KSDEVICE_HEADER Header)
{
    ASSERT(((PKSP_DEVICE_HEADER)Header)->Type == KSP_DEVICE_HEADER_TYPE);
    return ((PKSP_DEVICE_HEADER)Header)->PnpDeviceObject;
}

VOID
NTAPI
KsSetTargetDeviceObject(
    _In_ KSOBJECT_HEADER Header,
    _In_opt_ PDEVICE_OBJECT TargetDevice)
{
    PKSP_OBJECT_HEADER ObjectHeader = Header;
    PKSP_DEVICE_HEADER DeviceHeader;
    KIRQL OldIrql;

    ASSERT(ObjectHeader->Type == KSP_OBJECT_HEADER_TYPE);
    DeviceHeader = KspDeviceHeader(ObjectHeader->DeviceObject);

    KeAcquireSpinLock(&DeviceHeader->TargetLock, &OldIrql);
    if (ObjectHeader->TargetDevice == NULL && TargetDevice != NULL)
        InsertTailList(&DeviceHeader->Targets, &ObjectHeader->TargetEntry);
    if (ObjectHeader->TargetDevice != NULL && TargetDevice == NULL)
        RemoveEntryList(&ObjectHeader->TargetEntry);
    ObjectHeader->TargetDevice = TargetDevice;
    KeReleaseSpinLock(&DeviceHeader->TargetLock, OldIrql);
}

VOID
NTAPI
KsSetTargetState(
    _In_ KSOBJECT_HEADER Header,
    _In_ KSTARGET_STATE TargetState)
{
    PKSP_OBJECT_HEADER ObjectHeader = Header;
    PKSP_DEVICE_HEADER DeviceHeader;
    KIRQL OldIrql;

    ASSERT(ObjectHeader->Type == KSP_OBJECT_HEADER_TYPE);
    ASSERT(TargetState == KSTARGET_STATE_DISABLED || TargetState == KSTARGET_STATE_ENABLED);
    DeviceHeader = KspDeviceHeader(ObjectHeader->DeviceObject);

    KeAcquireSpinLock(&DeviceHeader->TargetLock, &OldIrql);
    ObjectHeader->TargetState = TargetState;
    KeReleaseSpinLock(&DeviceHeader->TargetLock, OldIrql);
}

VOID
NTAPI
KsRecalculateStackDepth(
    _In_ KSDEVICE_HEADER Header,
    _In_ BOOLEAN ReuseStackLocation)
{
    PKSP_DEVICE_HEADER DeviceHeader = Header;
    PKSP_OBJECT_HEADER Target;
    PLIST_ENTRY Current;
    CCHAR Depth = 0;
    KIRQL OldIrql;

    ASSERT(DeviceHeader->Type == KSP_DEVICE_HEADER_TYPE);
    ASSERT(DeviceHeader->BaseObject != NULL);

    KeAcquireSpinLock(&DeviceHeader->TargetLock, &OldIrql);
    if (DeviceHeader->PnpDeviceObject != NULL)
        Depth = DeviceHeader->PnpDeviceObject->StackSize;
    for (Current = DeviceHeader->Targets.Flink; Current != &DeviceHeader->Targets; Current = Current->Flink)
    {
        Target = CONTAINING_RECORD(Current, KSP_OBJECT_HEADER, TargetEntry);
        ASSERT(Target->TargetDevice != NULL);
        if (Target->TargetState == KSTARGET_STATE_ENABLED)
            Depth = max(Depth, Target->TargetDevice->StackSize);
    }
    if (!ReuseStackLocation || Depth == 0)
        Depth++;
    ASSERT(Depth > 0);
    DeviceHeader->BaseObject->StackSize = Depth;
    KeReleaseSpinLock(&DeviceHeader->TargetLock, OldIrql);
}

VOID
NTAPI
KsSetPowerDispatch(
    _In_ KSOBJECT_HEADER Header,
    _In_opt_ PFNKSCONTEXT_DISPATCH PowerDispatch,
    _In_opt_ PVOID PowerContext)
{
    PKSP_OBJECT_HEADER ObjectHeader = Header;
    PKSP_DEVICE_HEADER DeviceHeader;

    ASSERT(ObjectHeader->Type == KSP_OBJECT_HEADER_TYPE);
    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    DeviceHeader = KspDeviceHeader(ObjectHeader->DeviceObject);

    /* A power dispatch routine can change its own entry: the mutex is recursive */
    KeWaitForSingleObject(&DeviceHeader->PowerMutex, Executive, KernelMode, FALSE, NULL);
    if (ObjectHeader->PowerDispatch == NULL && PowerDispatch != NULL)
        InsertTailList(&DeviceHeader->PowerDispatches, &ObjectHeader->PowerEntry);
    if (ObjectHeader->PowerDispatch != NULL && PowerDispatch == NULL)
        RemoveEntryList(&ObjectHeader->PowerEntry);
    ObjectHeader->PowerDispatch = PowerDispatch;
    ObjectHeader->PowerContext = PowerContext;
    KeReleaseMutex(&DeviceHeader->PowerMutex, FALSE);
}

VOID
NTAPI
KsAcquireDeviceSecurityLock(
    _In_ KSDEVICE_HEADER Header,
    _In_ BOOLEAN Exclusive)
{
    PKSP_DEVICE_HEADER DeviceHeader = Header;

    ASSERT(DeviceHeader->Type == KSP_DEVICE_HEADER_TYPE);
    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    KeEnterCriticalRegion();
    if (Exclusive)
        ExAcquireResourceExclusiveLite(&DeviceHeader->SecurityLock, TRUE);
    else
        ExAcquireResourceSharedLite(&DeviceHeader->SecurityLock, TRUE);
}

VOID
NTAPI
KsReleaseDeviceSecurityLock(
    _In_ KSDEVICE_HEADER Header)
{
    PKSP_DEVICE_HEADER DeviceHeader = Header;

    ASSERT(DeviceHeader->Type == KSP_DEVICE_HEADER_TYPE);
    ASSERT(ExIsResourceAcquiredSharedLite(&DeviceHeader->SecurityLock));
    ExReleaseResourceLite(&DeviceHeader->SecurityLock);
    KeLeaveCriticalRegion();
}
