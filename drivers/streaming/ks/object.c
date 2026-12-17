/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hierarchy, lifetime and events of the AVStream objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"

#define KSAV_OBJECT_TAG 'bOsK'

PKSAV_OBJECT
KspCreateAvObject(
    _In_ KSOBJECTTYPE Type,
    _In_ SIZE_T Size,
    _In_opt_ PKSAV_OBJECT Parent,
    _In_opt_ PKSAV_DEVICE Device)
{
    PKSAV_OBJECT Object;

    PAGED_CODE();
    ASSERT(Size > sizeof(*Object));
    ASSERT((Parent == NULL) == (Type == KsObjectTypeDevice));

    Object = ExAllocatePoolWithTag(NonPagedPoolNx, Size, KSAV_OBJECT_TAG);
    if (Object == NULL)
        return NULL;
    RtlZeroMemory(Object, Size);
    Object->Signature = KSAV_OBJECT_SIGNATURE;
    Object->Type = Type;
    Object->References = 1;
    Object->Parent = Parent;
    Object->Device = Device != NULL ? Device : (PKSAV_DEVICE)Object;
    InitializeListHead(&Object->SiblingEntry);
    InitializeListHead(&Object->Children);
    KeInitializeSpinLock(&Object->EventsLock);
    InitializeListHead(&Object->Events);
    Object->File.Object = Object;
    Object->File.NodeId = KSFILTER_NODE;
    KspInitializeUnknown(Object);
    if (Type == KsObjectTypeDevice)
        KspInitializeBagTable(&Object->Device->Bags);
    KspInitializeBag(&Object->Bag, &Object->Device->Bags);
    return Object;
}

VOID
KspLinkObject(
    _Inout_ PKSAV_OBJECT Object,
    _Inout_ PLIST_ENTRY Siblings)
{
    ASSERT(Object->Siblings == NULL);
    Object->Siblings = Siblings;
    InsertTailList(Siblings, &Object->SiblingEntry);
}

VOID
KspUnlinkObject(
    _Inout_ PKSAV_OBJECT Object)
{
    if (Object->Siblings == NULL)
        return;
    RemoveEntryList(&Object->SiblingEntry);
    InitializeListHead(&Object->SiblingEntry);
    Object->Siblings = NULL;
}

VOID
KspDereferenceAvObject(
    _Inout_ PKSAV_OBJECT Object)
{
    LONG References = InterlockedDecrement(&Object->References);

    ASSERT(References >= 0);
    if (References != 0)
        return;
    Object->Signature = 0;
    ExFreePoolWithTag(Object, KSAV_OBJECT_TAG);
}

/* Interfaces that others still hold keep the memory, not the content */
VOID
KspDeleteAvObject(
    _Inout_ PKSAV_OBJECT Object)
{
    PKSAV_UNKNOWN Client;

    PAGED_CODE();
    ASSERT(Object->Siblings == NULL);
    ASSERT(IsListEmpty(&Object->Children));
    ASSERT(IsListEmpty(&Object->Events));

    Client = InterlockedExchangePointer((PVOID *)&Object->Client, NULL);
    if (Client != NULL)
        Client->Table->Release(Client);
    KspEmptyBag(&Object->Bag);
    KspDereferenceAvObject(Object);
}

PKSAV_FILE
KspFile(
    _In_ PFILE_OBJECT FileObject)
{
    PKSAV_FILE File = FileObject->FsContext;

    ASSERT(File != NULL);
    ASSERT(File->Object->Signature == KSAV_OBJECT_SIGNATURE);
    return File;
}

NTSTATUS
NTAPI
KsAllocateObjectBag(
    _In_ PKSDEVICE Device,
    _Out_ KSOBJECT_BAG *ObjectBag)
{
    return KspAllocateBag(&KspDevice(Device)->Bags, (PKSP_BAG *)ObjectBag);
}

PKSDEVICE
NTAPI
KsGetDevice(
    _In_ PVOID Object)
{
    return &KspObject(Object)->Device->Public;
}

PVOID
NTAPI
KsGetParent(
    _In_ PVOID Object)
{
    PKSAV_OBJECT Parent = KspObject(Object)->Parent;

    return Parent != NULL ? KspPublic(Parent) : NULL;
}

PVOID
NTAPI
KsGetFirstChild(
    _In_ PVOID Object)
{
    PKSAV_OBJECT Parent = KspObject(Object);
    PKSAV_FILTER Filter;
    ULONG i;

    PAGED_CODE();
    ASSERT(Parent->Type != KsObjectTypePin);

    if (Parent->Type != KsObjectTypeFilter)
    {
        if (IsListEmpty(&Parent->Children))
            return NULL;
        return KspPublic(CONTAINING_RECORD(Parent->Children.Flink, KSAV_OBJECT, SiblingEntry));
    }

    /* Pins are siblings of the pins of their own type */
    Filter = KspFilter(Object);
    for (i = 0; i < Filter->PinTypesCount; i++)
    {
        if (!IsListEmpty(&Filter->PinTypes[i]->Pins))
            return KspPublic(CONTAINING_RECORD(Filter->PinTypes[i]->Pins.Flink, KSAV_OBJECT, SiblingEntry));
    }
    return NULL;
}

PVOID
NTAPI
KsGetNextSibling(
    _In_ PVOID Object)
{
    PKSAV_OBJECT Current = KspObject(Object);

    PAGED_CODE();
    if (Current->Siblings == NULL || Current->SiblingEntry.Flink == Current->Siblings)
        return NULL;
    return KspPublic(CONTAINING_RECORD(Current->SiblingEntry.Flink, KSAV_OBJECT, SiblingEntry));
}

PKSPIN
NTAPI
KsPinGetNextSiblingPin(
    _In_ PKSPIN Pin)
{
    ASSERT(KspObject(Pin)->Type == KsObjectTypePin);
    return KsGetNextSibling(Pin);
}

PKSFILTER
NTAPI
KsPinGetParentFilter(
    _In_ PKSPIN Pin)
{
    return &KspPin(Pin)->Filter->Public;
}

static
PFAST_MUTEX
KspControlMutex(
    _In_ PVOID Object)
{
    PKSAV_OBJECT Current = KspObject(Object);

    ASSERT(Current->Type == KsObjectTypeFilter || Current->Type == KsObjectTypePin);
    if (Current->Type == KsObjectTypePin)
        return &KspPin(Object)->Filter->ControlMutex;
    return &KspFilter(Object)->ControlMutex;
}

VOID
NTAPI
KsAcquireControl(
    _In_ PVOID Object)
{
    KspAcquireMutex(KspControlMutex(Object));
}

VOID
NTAPI
KsReleaseControl(
    _In_ PVOID Object)
{
    KspReleaseMutex(KspControlMutex(Object));
}

PVOID
NTAPI
KsGetObjectFromFileObject(
    _In_ PFILE_OBJECT FileObject)
{
    return KspPublic(KspFile(FileObject)->Object);
}

KSOBJECTTYPE
NTAPI
KsGetObjectTypeFromFileObject(
    _In_ PFILE_OBJECT FileObject)
{
    return KspFile(FileObject)->Object->Type;
}

KSOBJECTTYPE
NTAPI
KsGetObjectTypeFromIrp(
    _In_ PIRP Irp)
{
    return KsGetObjectTypeFromFileObject(IoGetCurrentIrpStackLocation(Irp)->FileObject);
}

static
PKSAV_FILE
KspFileFromIrp(
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;

    if (FileObject == NULL || FileObject->FsContext == NULL)
        return NULL;
    return KspFile(FileObject);
}

PKSFILTER
NTAPI
KsGetFilterFromIrp(
    _In_ PIRP Irp)
{
    PKSAV_FILE File = KspFileFromIrp(Irp);

    if (File == NULL)
        return NULL;
    if (File->Object->Type == KsObjectTypePin)
        return &KspPin(KspPublic(File->Object))->Filter->Public;
    return KspPublic(File->Object);
}

PKSPIN
NTAPI
KsGetPinFromIrp(
    _In_ PIRP Irp)
{
    PKSAV_FILE File = KspFileFromIrp(Irp);

    if (File == NULL || File->NodeId != KSFILTER_NODE || File->Object->Type != KsObjectTypePin)
        return NULL;
    return KspPublic(File->Object);
}

/* The request has been captured and its node checked before a handler can ask */
ULONG
NTAPI
KsGetNodeIdFromIrp(
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PKSAV_FILE File = KspFileFromIrp(Irp);
    const KSP_NODE *Node;
    ULONG DataLength;

    if (File != NULL && File->NodeId != KSFILTER_NODE)
        return File->NodeId;
    if (IoStack->MajorFunction != IRP_MJ_DEVICE_CONTROL || Irp->AssociatedIrp.SystemBuffer == NULL)
        return KSFILTER_NODE;
    if (IoStack->Parameters.DeviceIoControl.IoControlCode != IOCTL_KS_PROPERTY &&
        IoStack->Parameters.DeviceIoControl.IoControlCode != IOCTL_KS_METHOD &&
        IoStack->Parameters.DeviceIoControl.IoControlCode != IOCTL_KS_ENABLE_EVENT)
    {
        return KSFILTER_NODE;
    }
    if (IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Node))
        return KSFILTER_NODE;

    DataLength = Irp->MdlAddress == NULL ? IoStack->Parameters.DeviceIoControl.OutputBufferLength : 0;
    Node = (const KSP_NODE *)((PUCHAR)Irp->AssociatedIrp.SystemBuffer + ALIGN_UP_BY(DataLength, FILE_QUAD_ALIGNMENT + 1));
    return (Node->Property.Flags & KSPROPERTY_TYPE_TOPOLOGY) != 0 ? Node->NodeId : KSFILTER_NODE;
}

VOID
NTAPI
KsAddEvent(
    _In_ PVOID Object,
    _In_ PKSEVENT_ENTRY EventEntry)
{
    PKSAV_OBJECT Target = KspObject(Object);

    ExInterlockedInsertTailList(&Target->Events, &EventEntry->ListEntry, &Target->EventsLock);
}

NTSTATUS
NTAPI
KsDefaultAddEventHandler(
    _In_ PIRP Irp,
    _In_ PKSEVENTDATA EventData,
    _Inout_ PKSEVENT_ENTRY EventEntry)
{
    UNREFERENCED_PARAMETER(EventData);

    KsAddEvent(KsGetObjectFromFileObject(IoGetCurrentIrpStackLocation(Irp)->FileObject), EventEntry);
    return STATUS_SUCCESS;
}

VOID
NTAPI
KsGenerateEvents(
    _In_ PVOID Object,
    _In_opt_ const GUID *EventSet,
    _In_ ULONG EventId,
    _In_ ULONG DataSize,
    _In_reads_bytes_opt_(DataSize) PVOID Data,
    _In_opt_ PFNKSGENERATEEVENTCALLBACK CallBack,
    _In_opt_ PVOID CallBackContext)
{
    PKSAV_OBJECT Source = KspObject(Object);
    PLIST_ENTRY Current, Next;
    PKSEVENT_ENTRY Entry;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeAcquireSpinLock(&Source->EventsLock, &OldIrql);
    for (Current = Source->Events.Flink; Current != &Source->Events; Current = Next)
    {
        Next = Current->Flink;
        Entry = CONTAINING_RECORD(Current, KSEVENT_ENTRY, ListEntry);
        if ((Entry->Flags & KSEVENT_ENTRY_DELETED) != 0 || Entry->EventItem->EventId != EventId)
            continue;
        if (EventSet != NULL && !IsEqualGUID(Entry->EventSet->Set, EventSet))
            continue;
        if (CallBack == NULL || CallBack(CallBackContext, Entry))
            KsGenerateDataEvent(Entry, DataSize, Data);
    }
    KeReleaseSpinLock(&Source->EventsLock, OldIrql);
}

NTSTATUS
NTAPI
KsDeviceRegisterThermalDispatch(
    _In_ PKSDEVICE KsDevice,
    _In_ PKSDEVICE_THERMAL_DISPATCH KsDeviceThermalDispatch)
{
    PKSAV_DEVICE Device;

    PAGED_CODE();
    if (KsDevice == NULL || KsDeviceThermalDispatch == NULL)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (KsDeviceThermalDispatch->ActiveCooling == NULL && KsDeviceThermalDispatch->PassiveCooling == NULL)
        return STATUS_INVALID_DEVICE_REQUEST;

    /* TODO: the routines are called by the cooling interface of the device, which is not offered yet */
    Device = KspDevice(KsDevice);
    Device->Thermal = *KsDeviceThermalDispatch;
    return STATUS_SUCCESS;
}

static
VOID
KspGenerateThermal(
    _In_ PKSAV_OBJECT Object,
    _In_ ULONG EventId)
{
    PLIST_ENTRY Current;
    PVOID Child;

    if (Object->Type == KsObjectTypeFilter || Object->Type == KsObjectTypePin)
        KsGenerateEvents(KspPublic(Object), &KSEVENTSETID_Device, EventId, 0, NULL, NULL, NULL);
    if (Object->Type == KsObjectTypePin || Object->Type == KsObjectTypeFilter)
        return;
    for (Current = Object->Children.Flink; Current != &Object->Children; Current = Current->Flink)
    {
        Child = CONTAINING_RECORD(Current, KSAV_OBJECT, SiblingEntry);
        KspGenerateThermal(Child, EventId);
    }
}

NTSTATUS
NTAPI
KsGenerateThermalEvent(
    _In_ PVOID Object,
    _In_ KSDEVICE_THERMAL_STATE Value)
{
    PAGED_CODE();
    if (Object == NULL || (Value != KSDEVICE_THERMAL_STATE_LOW && Value != KSDEVICE_THERMAL_STATE_HIGH))
        return STATUS_INVALID_DEVICE_REQUEST;

    KspGenerateThermal(KspObject(Object), Value == KSDEVICE_THERMAL_STATE_HIGH ? KSEVENT_DEVICE_THERMAL_HIGH : KSEVENT_DEVICE_THERMAL_LOW);
    return STATUS_SUCCESS;
}
