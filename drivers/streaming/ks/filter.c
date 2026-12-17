/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AVStream filters and their topology nodes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"

#define KSAV_FILTER_TAG 'iFsK'

static WORKER_THREAD_ROUTINE KspFinishPending;
static DRIVER_DISPATCH KspFilterIoControl;
static DRIVER_DISPATCH KspFilterClose;
static DRIVER_DISPATCH KspNodeIoControl;
static DRIVER_DISPATCH KspNodeClose;

static const KSDISPATCH_TABLE KspFilterDispatch =
{
    KspFilterIoControl, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KspFilterClose,
    KsDispatchQuerySecurity, KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure, KsDispatchFastReadFailure, KsDispatchFastWriteFailure
};

static const KSDISPATCH_TABLE KspNodeDispatch =
{
    KspNodeIoControl, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KspNodeClose,
    KsDispatchQuerySecurity, KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure, KsDispatchFastReadFailure, KsDispatchFastWriteFailure
};

static
const KSFILTER_DISPATCH *
KspFilterRoutines(
    _In_ PKSAV_FILTER Filter)
{
    static const KSFILTER_DISPATCH Nothing;

    return Filter->Public.Descriptor->Dispatch != NULL ? Filter->Public.Descriptor->Dispatch : &Nothing;
}

BOOLEAN
KspIsFilterCentric(
    _In_ PKSAV_FILTER Filter)
{
    return Filter->Processor.FilterRoutine != NULL;
}

const KSPIN_DESCRIPTOR_EX *
KspPinDescriptor(
    _In_ const KSFILTER_DESCRIPTOR *Descriptor,
    _In_ ULONG PinId)
{
    ASSERT(PinId < Descriptor->PinDescriptorsCount);
    return (const KSPIN_DESCRIPTOR_EX *)((const UCHAR *)Descriptor->PinDescriptors + (SIZE_T)PinId * Descriptor->PinDescriptorSize);
}

static
const KSNODE_DESCRIPTOR *
KspNodeDescriptor(
    _In_ const KSFILTER_DESCRIPTOR *Descriptor,
    _In_ ULONG NodeId)
{
    ASSERT(NodeId < Descriptor->NodeDescriptorsCount);
    return (const KSNODE_DESCRIPTOR *)((const UCHAR *)Descriptor->NodeDescriptors + (SIZE_T)NodeId * Descriptor->NodeDescriptorSize);
}

VOID
KspDescribePins(
    _In_ PKSAV_FILTER Filter,
    _Out_ PKSP_PINS Pins)
{
    const KSFILTER_DESCRIPTOR *Descriptor = Filter->Public.Descriptor;

    Pins->Count = Descriptor->PinDescriptorsCount;
    Pins->Size = Descriptor->PinDescriptorSize;
    Pins->First = Pins->Count != 0 ? &Descriptor->PinDescriptors->PinDescriptor : NULL;
}

static
NTSTATUS
KspBuildTopology(
    _Inout_ PKSAV_FILTER Filter)
{
    const KSFILTER_DESCRIPTOR *Descriptor = Filter->Public.Descriptor;
    ULONG Nodes = Descriptor->NodeDescriptorsCount, i;
    const KSNODE_DESCRIPTOR *Node;
    PGUID Types, Names;
    PVOID Data;
    SIZE_T Size;

    PAGED_CODE();
    Size = ((SIZE_T)Nodes * 2 + 1) * sizeof(GUID);
    Data = ExAllocatePoolWithTag(PagedPool, Size, KSAV_FILTER_TAG);
    if (Data == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Types = Data;
    Names = Types + Nodes;

    for (i = 0; i < Nodes; i++)
    {
        Node = KspNodeDescriptor(Descriptor, i);
        Types[i] = Node->Type != NULL ? *Node->Type : GUID_NULL;
        Names[i] = Node->Name != NULL ? *Node->Name : GUID_NULL;
    }
    if (Filter->TopologyData != NULL)
        ExFreePoolWithTag(Filter->TopologyData, KSAV_FILTER_TAG);
    Filter->TopologyData = Data;
    Filter->Topology.CategoriesCount = Descriptor->CategoriesCount;
    Filter->Topology.Categories = Descriptor->Categories;
    Filter->Topology.TopologyNodesCount = Nodes;
    Filter->Topology.TopologyNodes = Types;
    Filter->Topology.TopologyNodesNames = Names;
    Filter->Topology.TopologyConnectionsCount = Descriptor->ConnectionsCount;
    Filter->Topology.TopologyConnections = Descriptor->Connections;
    return STATUS_SUCCESS;
}

/* Makes room for pin types that the descriptor has and the filter does not have yet */
static
NTSTATUS
KspAddPinTypes(
    _Inout_ PKSAV_FILTER Filter)
{
    const KSFILTER_DESCRIPTOR *Descriptor = Filter->Public.Descriptor;
    ULONG Count = Descriptor->PinDescriptorsCount, i;
    KSPROCESSPIN_INDEXENTRY *Index;
    const KSPIN_DESCRIPTOR_EX *Pin;
    PKSAV_PIN_TYPE *Types, Type;
    NTSTATUS Status;
    BOOLEAN Owner;

    PAGED_CODE();
    ASSERT(Count >= Filter->PinTypesCount);
    if (Count == Filter->PinTypesCount)
        return STATUS_SUCCESS;

    Types = ExAllocatePoolWithTag(NonPagedPoolNx, Count * sizeof(*Types), KSAV_FILTER_TAG);
    Index = ExAllocatePoolWithTag(NonPagedPoolNx, Count * sizeof(*Index), KSAV_FILTER_TAG);
    if (Types == NULL || Index == NULL)
    {
        if (Types != NULL)
            ExFreePoolWithTag(Types, KSAV_FILTER_TAG);
        if (Index != NULL)
            ExFreePoolWithTag(Index, KSAV_FILTER_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(Index, Count * sizeof(*Index));

    /* The driver can hold the processing mutex while it changes the descriptor */
    Owner = KspOwnsMutex(&Filter->Processor.Mutex);
    if (!Owner)
        KspAcquireProcessing(&Filter->Processor);
    if (Filter->PinTypesCount != 0)
    {
        RtlCopyMemory(Types, Filter->PinTypes, Filter->PinTypesCount * sizeof(*Types));
        RtlCopyMemory(Index, Filter->ProcessIndex, Filter->PinTypesCount * sizeof(*Index));
        ExFreePoolWithTag(Filter->PinTypes, KSAV_FILTER_TAG);
        ExFreePoolWithTag(Filter->ProcessIndex, KSAV_FILTER_TAG);
    }
    Filter->PinTypes = Types;
    Filter->ProcessIndex = Index;
    if (!Owner)
        KspReleaseProcessing(&Filter->Processor);

    for (i = Filter->PinTypesCount; i < Count; i++)
    {
        Pin = KspPinDescriptor(Descriptor, i);
        Type = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Type), KSAV_FILTER_TAG);
        if (Type == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Type, sizeof(*Type));
        InitializeListHead(&Type->Pins);
        Status = KsMergeAutomationTables((PKSAUTOMATION_TABLE *)&Type->Automation, (PKSAUTOMATION_TABLE)Pin->AutomationTable,
                                         (PKSAUTOMATION_TABLE)&KspPinAutomation, &Filter->Object.Bag);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Type, KSAV_FILTER_TAG);
            return Status;
        }
        Types[i] = Type;
        Filter->PinTypesCount = i + 1;
        KspInitializePinType(Filter, Type, Pin);
    }
    return STATUS_SUCCESS;
}

/* The caller holds the device mutex; a filter that could not be built completely can be destroyed as well */
VOID
KspDestroyFilter(
    _In_ PKSAV_FILTER Filter)
{
    PKSAV_FACTORY Factory = Filter->Factory;
    ULONG i;

    PAGED_CODE();
    ASSERT(KspOwnsMutex(&Filter->Object.Device->Mutex));

    KspUnlinkObject(&Filter->Object);
    if (Filter->FileObject != NULL)
        Filter->FileObject->FsContext = NULL;
    if (Filter->Processor.Object != NULL)
        KspDeleteProcessor(&Filter->Processor);
    for (i = 0; i < Filter->PinTypesCount; i++)
    {
        ASSERT(IsListEmpty(&Filter->PinTypes[i]->Pins));
        ASSERT(Filter->PinTypes[i]->Count == 0);
        ASSERT(Filter->PinTypes[i]->ProcessPins == NULL);
        ExFreePoolWithTag(Filter->PinTypes[i], KSAV_FILTER_TAG);
    }
    if (Filter->PinTypes != NULL)
        ExFreePoolWithTag(Filter->PinTypes, KSAV_FILTER_TAG);
    if (Filter->ProcessIndex != NULL)
        ExFreePoolWithTag(Filter->ProcessIndex, KSAV_FILTER_TAG);
    if (Filter->TopologyData != NULL)
        ExFreePoolWithTag(Filter->TopologyData, KSAV_FILTER_TAG);
    if (Filter->Object.File.Header != NULL)
        KsFreeObjectHeader(Filter->Object.File.Header);
    KspDeleteAvObject(&Filter->Object);
    KspReleaseFactory(Factory);
}

static
NTSTATUS
KspBuildFilter(
    _In_ PKSAV_FACTORY Factory,
    _In_ PIRP Irp,
    _Outptr_result_maybenull_ PKSAV_FILTER *NewFilter)
{
    const KSFILTER_DESCRIPTOR *Descriptor = Factory->Public.FilterDescriptor;
    PKSAV_FILTER Filter;
    NTSTATUS Status;

    *NewFilter = CONTAINING_RECORD(KspCreateAvObject(KsObjectTypeFilter, sizeof(*Filter), &Factory->Object, Factory->Object.Device), KSAV_FILTER, Object);
    if (*NewFilter == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Filter = *NewFilter;
    InterlockedIncrement(&Factory->Users);
    Filter->Factory = Factory;
    Filter->Public.Descriptor = Descriptor;
    Filter->Public.Bag = &Filter->Object.Bag;
    Filter->Public.Context = Factory->Public.Context;
    ExInitializeFastMutex(&Filter->ControlMutex);
    KeInitializeSpinLock(&Filter->SplitLock);
    KspLinkObject(&Filter->Object, &Factory->Object.Children);

    KspInitializeProcessor(&Filter->Processor, &Filter->Object, Descriptor->Flags);
    Filter->Processor.FilterRoutine = KspFilterRoutines(Filter)->Process;
    Status = KspAddPinTypes(Filter);
    if (NT_SUCCESS(Status))
        Status = KspBuildTopology(Filter);
    if (NT_SUCCESS(Status))
        Status = KsMergeAutomationTables((PKSAUTOMATION_TABLE *)&Filter->Automation, (PKSAUTOMATION_TABLE)Descriptor->AutomationTable,
                                         (PKSAUTOMATION_TABLE)&KspFilterAutomation, &Filter->Object.Bag);
    if (!NT_SUCCESS(Status))
        return Status;

    Filter->CreateItems[0].Create = KspCreatePinObject;
    Filter->CreateItems[1].Create = KspCreateNode;
    Filter->CreateItems[0].Context = Filter->CreateItems[1].Context = &Filter->Public;
    RtlInitUnicodeString(&Filter->CreateItems[0].ObjectClass, KSSTRING_Pin);
    RtlInitUnicodeString(&Filter->CreateItems[1].ObjectClass, KSSTRING_TopologyNode);
    Status = KsAllocateObjectHeader(&Filter->Object.File.Header, SIZEOF_ARRAY(Filter->CreateItems), Filter->CreateItems, Irp, &KspFilterDispatch);
    if (!NT_SUCCESS(Status))
        return Status;
    Filter->FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    Filter->FileObject->FsContext = &Filter->Object.File;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspFinishFilterCreate(
    _In_opt_ PKSAV_FILTER Filter,
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    if (!NT_SUCCESS(Status) && Filter != NULL)
        KspDestroyFilter(Filter);
    return KspCompleteIrp(Irp, Status);
}

static
NTSTATUS
KspCallFilter(
    _In_ PKSAV_FILTER Filter,
    _In_opt_ PFNKSFILTERIRP Routine,
    _In_ PIRP Irp)
{
    NTSTATUS Status;

    if (Routine == NULL)
        return STATUS_SUCCESS;
    KspAcquireMutex(&Filter->ControlMutex);
    Status = Routine(&Filter->Public, Irp);
    KspReleaseMutex(&Filter->ControlMutex);
    return Status;
}

NTSTATUS
NTAPI
KspCreateFilter(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSAV_FACTORY Factory = KspFactory(KSCREATE_ITEM_IRP_STORAGE(Irp)->Context);
    PKSAV_DEVICE Device = Factory->Object.Device;
    PKSAV_FILTER Filter = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device->Public.FunctionalDeviceObject == DeviceObject);
    DBG_UNREFERENCED_PARAMETER(DeviceObject);

    Status = KspHoldCreate(Device, Irp);
    if (Status == STATUS_PENDING)
        return Status;
    if (!NT_SUCCESS(Status))
        return KspCompleteIrp(Irp, Status);
    if ((Factory->Public.FilterDescriptor->Flags & KSFILTER_FLAG_DENY_USERMODE_ACCESS) != 0 && Irp->RequestorMode != KernelMode)
        return KspCompleteIrp(Irp, STATUS_ACCESS_DENIED);

    KspAcquireMutex(&Device->Mutex);
    Status = KspBuildFilter(Factory, Irp, &Filter);
    if (NT_SUCCESS(Status))
        Status = KspCallFilter(Filter, KspFilterRoutines(Filter)->Create, Irp);
    if (Status != STATUS_PENDING)
        Status = KspFinishFilterCreate(Filter, Irp, Status);
    KspReleaseMutex(&Device->Mutex);
    return Status;
}

static
NTSTATUS
NTAPI
KspFilterClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PKSAV_FILTER Filter = KspFilter(KspPublic(KspFile(FileObject)->Object));
    PKSAV_DEVICE Device = Filter->Object.Device;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);

    KsFreeEventList(FileObject, &Filter->Object.Events, KSEVENTS_SPINLOCK, &Filter->Object.EventsLock);
    KspAcquireMutex(&Device->Mutex);
    Status = KspCallFilter(Filter, KspFilterRoutines(Filter)->Close, Irp);
    if (Status != STATUS_PENDING)
    {
        KspDestroyFilter(Filter);
        KspCompleteIrp(Irp, Status);
    }
    KspReleaseMutex(&Device->Mutex);
    return Status;
}

/* What was left to do when a create or close routine returned that it would finish later */
static
VOID
NTAPI
KspFinishPending(
    _In_ PVOID Context)
{
    PKSAV_OBJECT Object = Context;
    PKSAV_DEVICE Device = Object->Device;
    PIRP Irp = Object->FinishIrp;
    NTSTATUS Status = Irp->IoStatus.Status;
    BOOLEAN Create = IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_CREATE;

    Object->FinishIrp = NULL;
    if (Object->Type == KsObjectTypePin)
    {
        KspFinishPin(KspPin(KspPublic(Object)), Irp, Status, Create);
        return;
    }

    KspAcquireMutex(&Device->Mutex);
    if (Create)
    {
        KspFinishFilterCreate(KspFilter(KspPublic(Object)), Irp, Status);
    }
    else
    {
        KspDestroyFilter(KspFilter(KspPublic(Object)));
        KspCompleteIrp(Irp, Status);
    }
    KspReleaseMutex(&Device->Mutex);
}

VOID
NTAPI
KsCompletePendingRequest(
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PKSAV_OBJECT Object;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Irp->IoStatus.Status != STATUS_PENDING);
    if (IoStack->MajorFunction != IRP_MJ_CREATE && IoStack->MajorFunction != IRP_MJ_CLOSE)
    {
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return;
    }

    /* The caller can hold a mutex that the rest of the work needs */
    Object = KspFile(IoStack->FileObject)->Object;
    ASSERT(Object->FinishIrp == NULL);
    Object->FinishIrp = Irp;
    ExInitializeWorkItem(&Object->FinishItem, KspFinishPending, Object);
    ExQueueWorkItem(&Object->FinishItem, DelayedWorkQueue);
}

/* The node is read before the request is captured, and the capture compares it once more */
static
NTSTATUS
KspRequestedNode(
    _In_ PIRP Irp,
    _Out_ PULONG NodeId)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    const KSP_NODE *Request = IoStack->Parameters.DeviceIoControl.Type3InputBuffer;
    ULONG Length = IoStack->Parameters.DeviceIoControl.InputBufferLength;
    NTSTATUS Status = STATUS_SUCCESS;

    *NodeId = KSFILTER_NODE;
    if (Length < sizeof(KSIDENTIFIER))
        return STATUS_SUCCESS;
    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead((PVOID)Request, Length, sizeof(ULONG));
        if ((Request->Property.Flags & KSPROPERTY_TYPE_TOPOLOGY) != 0)
        {
            if (Length < sizeof(*Request))
                Status = STATUS_INVALID_BUFFER_SIZE;
            else
                *NodeId = Request->NodeId;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
NTSTATUS
KspHandleControl(
    _In_ PKSAV_OBJECT Object,
    _In_opt_ const KSAUTOMATION_TABLE *Automation,
    _In_ PIRP Irp,
    _In_ ULONG NodeId)
{
    static const KSAUTOMATION_TABLE Nothing;
    const KSAUTOMATION_TABLE *Table = Automation != NULL ? Automation : &Nothing;

    switch (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_KS_PROPERTY:
            return KspHandleProperty(Irp, Table->PropertySetsCount, Table->PropertySets, NULL, Table->PropertyItemSize, NodeId);
        case IOCTL_KS_METHOD:
            return KspHandleMethod(Irp, Table->MethodSetsCount, Table->MethodSets, NULL, Table->MethodItemSize, NodeId);
        case IOCTL_KS_ENABLE_EVENT:
            return KspHandleEvent(Irp, Table->EventSetsCount, Table->EventSets, &Object->Events, KSEVENTS_SPINLOCK, &Object->EventsLock,
                                  NULL, Table->EventItemSize, NodeId);
        case IOCTL_KS_DISABLE_EVENT:
            return KsDisableEvent(Irp, &Object->Events, KSEVENTS_SPINLOCK, &Object->EventsLock);
        default:
            return STATUS_INVALID_DEVICE_REQUEST;
    }
}

/* Handles a request to a filter or a pin, or to a node when the request names one */
NTSTATUS
KspObjectIoControl(
    _In_ PKSAV_OBJECT Object,
    _In_ PKSAV_FILTER Filter,
    _In_ const KSAUTOMATION_TABLE *Automation,
    _In_ PIRP Irp)
{
    const KSFILTER_DESCRIPTOR *Descriptor = Filter->Public.Descriptor;
    ULONG ControlCode = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode;
    ULONG NodeId = KSFILTER_NODE;
    NTSTATUS Status;

    PAGED_CODE();
    if (ControlCode == IOCTL_KS_PROPERTY || ControlCode == IOCTL_KS_METHOD || ControlCode == IOCTL_KS_ENABLE_EVENT)
    {
        Irp->IoStatus.Information = 0;
        Status = KspRequestedNode(Irp, &NodeId);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (NodeId == KSFILTER_NODE)
        return KspHandleControl(Object, Automation, Irp, KSFILTER_NODE);
    if (Descriptor->NodeDescriptorsCount == 0)
        return KspHandleControl(Object, NULL, Irp, NodeId);
    if (NodeId >= Descriptor->NodeDescriptorsCount)
        return STATUS_INVALID_DEVICE_REQUEST;
    return KspHandleControl(Object, KspNodeDescriptor(Descriptor, NodeId)->AutomationTable, Irp, NodeId);
}

static
NTSTATUS
NTAPI
KspFilterIoControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSAV_FILTER Filter = KspFilter(KspPublic(KspFile(IoGetCurrentIrpStackLocation(Irp)->FileObject)->Object));
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    Status = KspObjectIoControl(&Filter->Object, Filter, Filter->Automation, Irp);
    return Status == STATUS_PENDING ? Status : KspCompleteIrp(Irp, Status);
}

static
PKSAV_FILTER
KspOwnerFilter(
    _In_ PKSAV_OBJECT Object)
{
    if (Object->Type == KsObjectTypePin)
        return KspPin(KspPublic(Object))->Filter;
    return KspFilter(KspPublic(Object));
}

/* A node can be opened on a filter and on a pin, and keeps what it was opened on */
NTSTATUS
NTAPI
KspCreateNode(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PKSAV_OBJECT Object = KspObject(KSCREATE_ITEM_IRP_STORAGE(Irp)->Context);
    PKSAV_FILTER Filter = KspOwnerFilter(Object);
    PKSNODE_CREATE Request;
    PKSAV_FILE File;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);

    KspAcquireMutex(&Filter->ControlMutex);
    Status = KsValidateTopologyNodeCreateRequest(Irp, &Filter->Topology, &Request);
    KspReleaseMutex(&Filter->ControlMutex);
    if (!NT_SUCCESS(Status))
        return KspCompleteIrp(Irp, Status);

    File = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*File), KSAV_FILTER_TAG);
    if (File == NULL)
        return KspCompleteIrp(Irp, STATUS_INSUFFICIENT_RESOURCES);
    File->Object = Object;
    File->NodeId = Request->Node;
    Status = KsAllocateObjectHeader(&File->Header, 0, NULL, Irp, &KspNodeDispatch);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(File, KSAV_FILTER_TAG);
        return KspCompleteIrp(Irp, Status);
    }
    ObReferenceObject(FileObject->RelatedFileObject);
    File->ParentFile = FileObject->RelatedFileObject;
    FileObject->FsContext = File;
    return KspCompleteIrp(Irp, STATUS_SUCCESS);
}

static
NTSTATUS
NTAPI
KspNodeClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PKSAV_FILE File = KspFile(FileObject);

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(File->NodeId != KSFILTER_NODE);

    KsFreeEventList(FileObject, &File->Object->Events, KSEVENTS_SPINLOCK, &File->Object->EventsLock);
    FileObject->FsContext = NULL;
    KsFreeObjectHeader(File->Header);
    ObDereferenceObject(File->ParentFile);
    ExFreePoolWithTag(File, KSAV_FILTER_TAG);
    return KspCompleteIrp(Irp, STATUS_SUCCESS);
}

static
NTSTATUS
NTAPI
KspNodeIoControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSAV_FILE File = KspFile(IoGetCurrentIrpStackLocation(Irp)->FileObject);
    const KSFILTER_DESCRIPTOR *Descriptor = KspOwnerFilter(File->Object)->Public.Descriptor;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(File->NodeId < Descriptor->NodeDescriptorsCount);

    Status = KspHandleControl(File->Object, KspNodeDescriptor(Descriptor, File->NodeId)->AutomationTable, Irp, KSP_ANY_NODE);
    return Status == STATUS_PENDING ? Status : KspCompleteIrp(Irp, Status);
}

/* The properties that every filter has */
static
NTSTATUS
NTAPI
KspFilterPinProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSAV_FILTER Filter = KspFilter(KsGetFilterFromIrp(Irp));
    NTSTATUS Status;
    KSP_PINS Pins;

    KspAcquireMutex(&Filter->ControlMutex);
    KspDescribePins(Filter, &Pins);

    /* Here, unlike in the routine for other drivers, a pin without constrained ranges does not have the property */
    if (Request->Id == KSPROPERTY_PIN_CONSTRAINEDDATARANGES && ((PKSP_PIN)Request)->PinId < Pins.Count &&
        KspPinOfId(&Pins, ((PKSP_PIN)Request)->PinId)->ConstrainedDataRangesCount == 0)
        Status = STATUS_NOT_FOUND;
    else
        Status = KspPinProperty(Irp, Request, Data, &Pins);
    KspReleaseMutex(&Filter->ControlMutex);
    return Status;
}

static
NTSTATUS
NTAPI
KspFilterPinInstances(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSAV_FILTER Filter = KspFilter(KsGetFilterFromIrp(Irp));
    const KSPIN_DESCRIPTOR_EX *Descriptor;
    ULONG PinId = ((PKSP_PIN)Request)->PinId;
    PKSPIN_CINSTANCES Instances = Data;

    KspAcquireMutex(&Filter->ControlMutex);
    if (PinId >= Filter->PinTypesCount)
    {
        KspReleaseMutex(&Filter->ControlMutex);
        return STATUS_INVALID_PARAMETER;
    }
    Descriptor = KspPinDescriptor(Filter->Public.Descriptor, PinId);
    if (Request->Id == KSPROPERTY_PIN_NECESSARYINSTANCES)
    {
        *(PULONG)Data = Descriptor->InstancesNecessary;
        Irp->IoStatus.Information = sizeof(ULONG);
    }
    else
    {
        Instances->PossibleCount = Descriptor->InstancesPossible;
        Instances->CurrentCount = Filter->PinTypes[PinId]->Count;
        Irp->IoStatus.Information = sizeof(*Instances);
    }
    KspReleaseMutex(&Filter->ControlMutex);
    return STATUS_SUCCESS;
}

typedef struct _KSAV_INTERSECT
{
    PKSAV_FILTER Filter;
    PFNKSINTERSECTHANDLEREX Handler;
} KSAV_INTERSECT, *PKSAV_INTERSECT;

/* Ranges that are only a type have one format in common; others need the driver */
static
NTSTATUS
KspIntersectTypes(
    _In_ const KSDATARANGE *Range,
    _In_ const KSDATARANGE *Known,
    _In_ ULONG Length,
    _Out_writes_bytes_to_opt_(Length, *Size) PVOID Data,
    _Out_ PULONG Size)
{
    const KSDATARANGE *Specific;
    PKSDATAFORMAT Format = Data;

    *Size = 0;
    if (Range->FormatSize != sizeof(*Range) || Known->FormatSize != sizeof(*Known))
        return STATUS_NO_MATCH;
    *Size = sizeof(*Format);
    if (Length == 0)
        return STATUS_BUFFER_OVERFLOW;
    if (Length < sizeof(*Format))
        return STATUS_BUFFER_TOO_SMALL;

    RtlCopyMemory(Format, Known, sizeof(*Format));
    Format->Flags = 0;
    Specific = IsEqualGUID(&Known->MajorFormat, &GUID_NULL) ? Range : Known;
    Format->MajorFormat = Specific->MajorFormat;
    Specific = IsEqualGUID(&Known->SubFormat, &GUID_NULL) ? Range : Known;
    Format->SubFormat = Specific->SubFormat;
    Specific = IsEqualGUID(&Known->Specifier, &GUID_NULL) ? Range : Known;
    Format->Specifier = Specific->Specifier;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspCallIntersect(
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _In_ PKSDATARANGE Range,
    _In_ PKSDATARANGE MatchingRange,
    _Out_opt_ PVOID Data,
    _In_ PVOID Context)
{
    ULONG Length = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength, Size = 0;
    PKSAV_INTERSECT Intersect = Context;
    NTSTATUS Status;

    if (Intersect->Handler != NULL)
        Status = Intersect->Handler(&Intersect->Filter->Public, Irp, Pin, Range, MatchingRange, Length, Data, &Size);
    else
        Status = KspIntersectTypes(Range, MatchingRange, Length, Data, &Size);
    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW)
        Irp->IoStatus.Information = Size;
    return Status;
}

static
NTSTATUS
NTAPI
KspFilterIntersection(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSAV_FILTER Filter = KspFilter(KsGetFilterFromIrp(Irp));
    ULONG PinId = ((PKSP_PIN)Request)->PinId;
    KSAV_INTERSECT Intersect = { Filter, NULL };
    KSP_PINS Pins;

    KspAcquireMutex(&Filter->ControlMutex);
    KspDescribePins(Filter, &Pins);
    if (PinId < Pins.Count)
        Intersect.Handler = KspPinDescriptor(Filter->Public.Descriptor, PinId)->IntersectHandler;
    KspReleaseMutex(&Filter->ControlMutex);
    return KspIntersectRanges(Irp, (PKSP_PIN)Request, Data, &Pins, KspCallIntersect, &Intersect);
}

static
NTSTATUS
NTAPI
KspFilterTopology(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSAV_FILTER Filter = KspFilter(KsGetFilterFromIrp(Irp));
    NTSTATUS Status;

    KspAcquireMutex(&Filter->ControlMutex);
    Status = KsTopologyPropertyHandler(Irp, Request, Data, &Filter->Topology);
    KspReleaseMutex(&Filter->ControlMutex);
    return Status;
}

static
NTSTATUS
NTAPI
KspFilterComponent(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    const KSCOMPONENTID *Component = KspFilter(KsGetFilterFromIrp(Irp))->Public.Descriptor->ComponentId;

    UNREFERENCED_PARAMETER(Request);

    if (Component == NULL)
        return STATUS_NOT_FOUND;
    *(PKSCOMPONENTID)Data = *Component;
    Irp->IoStatus.Information = sizeof(*Component);
    return STATUS_SUCCESS;
}

static DEFINE_KSPROPERTY_TABLE(KspFilterPinItems)
{
    DEFINE_KSPROPERTY_ITEM_PIN_CINSTANCES(KspFilterPinInstances),
    DEFINE_KSPROPERTY_ITEM_PIN_CTYPES(KspFilterPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_DATAFLOW(KspFilterPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_DATARANGES(KspFilterPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_DATAINTERSECTION(KspFilterIntersection),
    DEFINE_KSPROPERTY_ITEM_PIN_INTERFACES(KspFilterPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_MEDIUMS(KspFilterPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_COMMUNICATION(KspFilterPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_NECESSARYINSTANCES(KspFilterPinInstances),
    DEFINE_KSPROPERTY_ITEM_PIN_CATEGORY(KspFilterPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_NAME(KspFilterPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_CONSTRAINEDDATARANGES(KspFilterPinProperty)
};

DEFINE_KSPROPERTY_TOPOLOGYSET(KspFilterTopologyItems, KspFilterTopology);

static DEFINE_KSPROPERTY_TABLE(KspFilterGeneralItems)
{
    DEFINE_KSPROPERTY_ITEM_GENERAL_COMPONENTID(KspFilterComponent)
};

static DEFINE_KSPROPERTY_SET_TABLE(KspFilterProperties)
{
    DEFINE_KSPROPERTY_SET(&KSPROPSETID_Pin, SIZEOF_ARRAY(KspFilterPinItems), KspFilterPinItems, 0, NULL),
    DEFINE_KSPROPERTY_SET(&KSPROPSETID_Topology, SIZEOF_ARRAY(KspFilterTopologyItems), KspFilterTopologyItems, 0, NULL),
    DEFINE_KSPROPERTY_SET(&KSPROPSETID_General, SIZEOF_ARRAY(KspFilterGeneralItems), KspFilterGeneralItems, 0, NULL)
};

const KSAUTOMATION_TABLE KspFilterAutomation =
{
    SIZEOF_ARRAY(KspFilterProperties), sizeof(KSPROPERTY_ITEM), KspFilterProperties,
    0, sizeof(KSMETHOD_ITEM), NULL,
    0, sizeof(KSEVENT_ITEM), NULL
};

/* Descriptors belong to the driver, so a filter that grows gets copies of its own */
static
NTSTATUS
KspAppend(
    _In_ PKSAV_FILTER Filter,
    _Inout_ const VOID **Table,
    _Inout_ PULONG Count,
    _In_ ULONG ItemSize,
    _In_ ULONG NewCount,
    _In_ ULONG NewSize,
    _In_reads_bytes_(NewCount * NewSize) const VOID *NewItems)
{
    const UCHAR *Source = NewItems;
    NTSTATUS Status;
    PUCHAR Target;
    ULONG i;

    Status = _KsEdit(&Filter->Object.Bag, (PVOID *)Table, (*Count + NewCount) * ItemSize, *Count * ItemSize, KSAV_FILTER_TAG);
    if (!NT_SUCCESS(Status))
        return Status;
    Target = (PUCHAR)*Table + *Count * ItemSize;
    RtlZeroMemory(Target, NewCount * ItemSize);
    for (i = 0; i < NewCount; i++)
        RtlCopyMemory(Target + i * ItemSize, Source + i * NewSize, min(ItemSize, NewSize));
    *Count += NewCount;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspEditDescriptor(
    _In_ PKSAV_FILTER Filter,
    _Outptr_ PKSFILTER_DESCRIPTOR *Descriptor)
{
    NTSTATUS Status;

    ASSERT(KspOwnsMutex(&Filter->ControlMutex));
    Status = _KsEdit(&Filter->Object.Bag, (PVOID *)&Filter->Public.Descriptor, sizeof(KSFILTER_DESCRIPTOR), sizeof(KSFILTER_DESCRIPTOR), KSAV_FILTER_TAG);
    *Descriptor = (PKSFILTER_DESCRIPTOR)Filter->Public.Descriptor;
    return Status;
}

static
NTSTATUS
KspAppendPinFactory(
    _In_ PKSAV_FILTER Filter,
    _In_ const KSPIN_DESCRIPTOR_EX *const PinDescriptor,
    _Out_ PULONG PinID)
{
    PKSFILTER_DESCRIPTOR Descriptor;
    NTSTATUS Status;

    Status = KspEditDescriptor(Filter, &Descriptor);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Descriptor->PinDescriptorsCount == 0 && Descriptor->PinDescriptorSize < sizeof(*PinDescriptor))
        Descriptor->PinDescriptorSize = sizeof(*PinDescriptor);

    Status = KspAppend(Filter, (const VOID **)&Descriptor->PinDescriptors, &Descriptor->PinDescriptorsCount, Descriptor->PinDescriptorSize,
                       1, sizeof(*PinDescriptor), PinDescriptor);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KspAddPinTypes(Filter);
    if (NT_SUCCESS(Status))
        Status = KspBuildTopology(Filter);
    if (!NT_SUCCESS(Status) && Filter->PinTypesCount < Descriptor->PinDescriptorsCount)
        Descriptor->PinDescriptorsCount = Filter->PinTypesCount;
    if (NT_SUCCESS(Status))
        *PinID = Descriptor->PinDescriptorsCount - 1;
    return Status;
}

static
NTSTATUS
KspAppendNode(
    _In_ PKSAV_FILTER Filter,
    _In_ const KSNODE_DESCRIPTOR *const NodeDescriptor,
    _Out_ PULONG NodeID)
{
    PKSFILTER_DESCRIPTOR Descriptor;
    NTSTATUS Status;

    Status = KspEditDescriptor(Filter, &Descriptor);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Descriptor->NodeDescriptorsCount == 0 && Descriptor->NodeDescriptorSize < sizeof(*NodeDescriptor))
        Descriptor->NodeDescriptorSize = sizeof(*NodeDescriptor);

    Status = KspAppend(Filter, (const VOID **)&Descriptor->NodeDescriptors, &Descriptor->NodeDescriptorsCount, Descriptor->NodeDescriptorSize,
                       1, sizeof(*NodeDescriptor), NodeDescriptor);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KspBuildTopology(Filter);
    if (!NT_SUCCESS(Status))
    {
        Descriptor->NodeDescriptorsCount--;
        return Status;
    }
    *NodeID = Descriptor->NodeDescriptorsCount - 1;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspAppendConnections(
    _In_ PKSAV_FILTER Filter,
    _In_ ULONG NewConnectionsCount,
    _In_reads_(NewConnectionsCount) const KSTOPOLOGY_CONNECTION *const NewTopologyConnections)
{
    PKSFILTER_DESCRIPTOR Descriptor;
    NTSTATUS Status;

    Status = KspEditDescriptor(Filter, &Descriptor);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KspAppend(Filter, (const VOID **)&Descriptor->Connections, &Descriptor->ConnectionsCount, sizeof(KSTOPOLOGY_CONNECTION),
                       NewConnectionsCount, sizeof(KSTOPOLOGY_CONNECTION), NewTopologyConnections);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KspBuildTopology(Filter);
    if (!NT_SUCCESS(Status))
        Descriptor->ConnectionsCount -= NewConnectionsCount;
    return Status;
}

/* Drivers add to a filter with its control mutex held, as they should, and without it, when they answer a request */
NTSTATUS
NTAPI
KsFilterCreatePinFactory(
    _In_ PKSFILTER Filter,
    _In_ const KSPIN_DESCRIPTOR_EX *const PinDescriptor,
    _Out_ PULONG PinID)
{
    PKSAV_FILTER Target = KspFilter(Filter);
    BOOLEAN Entered;
    NTSTATUS Status;

    PAGED_CODE();
    Entered = KspEnterControl(&Target->ControlMutex);
    Status = KspAppendPinFactory(Target, PinDescriptor, PinID);
    KspLeaveControl(&Target->ControlMutex, Entered);
    return Status;
}

NTSTATUS
NTAPI
KsFilterCreateNode(
    _In_ PKSFILTER Filter,
    _In_ const KSNODE_DESCRIPTOR *const NodeDescriptor,
    _Out_ PULONG NodeID)
{
    PKSAV_FILTER Target = KspFilter(Filter);
    BOOLEAN Entered;
    NTSTATUS Status;

    PAGED_CODE();
    Entered = KspEnterControl(&Target->ControlMutex);
    Status = KspAppendNode(Target, NodeDescriptor, NodeID);
    KspLeaveControl(&Target->ControlMutex, Entered);
    return Status;
}

NTSTATUS
NTAPI
KsFilterAddTopologyConnections(
    _In_ PKSFILTER Filter,
    _In_ ULONG NewConnectionsCount,
    _In_reads_(NewConnectionsCount) const KSTOPOLOGY_CONNECTION *const NewTopologyConnections)
{
    PKSAV_FILTER Target = KspFilter(Filter);
    BOOLEAN Entered;
    NTSTATUS Status;

    PAGED_CODE();
    Entered = KspEnterControl(&Target->ControlMutex);
    Status = KspAppendConnections(Target, NewConnectionsCount, NewTopologyConnections);
    KspLeaveControl(&Target->ControlMutex, Entered);
    return Status;
}

ULONG
NTAPI
KsFilterGetChildPinCount(
    _In_ PKSFILTER Filter,
    _In_ ULONG PinId)
{
    PKSAV_FILTER Target = KspFilter(Filter);

    PAGED_CODE();
    ASSERT(PinId < Target->PinTypesCount);
    return PinId < Target->PinTypesCount ? Target->PinTypes[PinId]->Count : 0;
}

PKSPIN
NTAPI
KsFilterGetFirstChildPin(
    _In_ PKSFILTER Filter,
    _In_ ULONG PinId)
{
    PKSAV_FILTER Target = KspFilter(Filter);

    PAGED_CODE();
    ASSERT(PinId < Target->PinTypesCount);
    if (PinId >= Target->PinTypesCount || IsListEmpty(&Target->PinTypes[PinId]->Pins))
        return NULL;
    return KspPublic(CONTAINING_RECORD(Target->PinTypes[PinId]->Pins.Flink, KSAV_OBJECT, SiblingEntry));
}

VOID
NTAPI
KsFilterRegisterPowerCallbacks(
    _In_ PKSFILTER Filter,
    _In_opt_ PFNKSFILTERPOWER Sleep,
    _In_opt_ PFNKSFILTERPOWER Wake)
{
    PKSAV_FILTER Target = KspFilter(Filter);

    PAGED_CODE();
    Target->Sleep = Sleep;
    Target->Wake = Wake;
}

VOID
KspPowerFilter(
    _In_ PKSAV_FILTER Filter,
    _In_ DEVICE_POWER_STATE State,
    _In_ BOOLEAN Wake)
{
    PFNKSFILTERPOWER Routine = Wake ? Filter->Wake : Filter->Sleep;
    PLIST_ENTRY Current;
    ULONG i;

    if (Wake && Routine != NULL && KspIsFilterCentric(Filter))
        Routine(&Filter->Public, State);
    KspAcquireMutex(&Filter->ControlMutex);
    for (i = 0; i < Filter->PinTypesCount; i++)
    {
        for (Current = Filter->PinTypes[i]->Pins.Flink; Current != &Filter->PinTypes[i]->Pins; Current = Current->Flink)
            KspPowerPin(CONTAINING_RECORD(Current, KSAV_PIN, Object.SiblingEntry), State, Wake);
    }
    KspReleaseMutex(&Filter->ControlMutex);
    if (!Wake && Routine != NULL && KspIsFilterCentric(Filter))
        Routine(&Filter->Public, State);
}
