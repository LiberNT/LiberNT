/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AVStream pins, their states and their connections
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"

#define KSAV_PIN_TAG 'iPsK'

static DRIVER_DISPATCH KspPinIoControl;
static DRIVER_DISPATCH KspPinClose;

/* Between two pins of this driver; the argument that comes back is the other pin */
static const GUID KspConnectProtocol = { 0x6F8A37C4, 0x2D51, 0x4E0B, { 0x9C, 0x1E, 0x57, 0xA2, 0x3B, 0x90, 0xD4, 0x16 } };

static const KSDISPATCH_TABLE KspPinDispatch =
{
    KspPinIoControl, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KspPinClose,
    KsDispatchQuerySecurity, KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure, KsDispatchFastReadFailure, KsDispatchFastWriteFailure
};

/* What is left of a pin and can be let go only when no mutex is held any more */
typedef struct _KSAV_REMAINS
{
    KSAV_CONNECTION Connection;
    PFILE_OBJECT ParentFile;
} KSAV_REMAINS, *PKSAV_REMAINS;

static
const KSPIN_DISPATCH *
KspPinRoutines(
    _In_ PKSAV_PIN Pin)
{
    static const KSPIN_DISPATCH Nothing;

    return Pin->Public.Descriptor->Dispatch != NULL ? Pin->Public.Descriptor->Dispatch : &Nothing;
}

static
NTSTATUS
KspConnectSink(
    _In_ PKSAV_PIN Pin)
{
    NTSTATUS Status = STATUS_SUCCESS;

    KspAcquireMutex(&Pin->Filter->ControlMutex);
    if (!Pin->Public.ConnectionIsExternal)
        Status = STATUS_INVALID_DEVICE_REQUEST;
    else if (KspPinRoutines(Pin)->Connect != NULL)
        Status = KspPinRoutines(Pin)->Connect(&Pin->Public);
    if (NT_SUCCESS(Status))
        Pin->Public.ConnectionIsExternal = FALSE;
    KspReleaseMutex(&Pin->Filter->ControlMutex);
    return Status;
}

static
VOID
KspCloseConnection(
    _Inout_ PKSAV_CONNECTION Connection)
{
    PKSAV_PIN Pin = Connection->Pin;

    PAGED_CODE();
    if (Pin != NULL)
    {
        KspAcquireMutex(&Pin->Filter->ControlMutex);
        ASSERT(!Pin->Public.ConnectionIsExternal);
        if (KspPinRoutines(Pin)->Disconnect != NULL)
            KspPinRoutines(Pin)->Disconnect(&Pin->Public);
        Pin->Public.ConnectionIsExternal = TRUE;
        KspReleaseMutex(&Pin->Filter->ControlMutex);
    }
    if (Connection->File != NULL)
        ObDereferenceObject(Connection->File);
    RtlZeroMemory(Connection, sizeof(*Connection));
}

/* A sink knows its source from the end of the creation to the beginning of the close, under its own control mutex */
static
VOID
KspSetSource(
    _In_ PKSAV_PIN Pin,
    _In_ BOOLEAN Connected)
{
    PKSAV_PIN Sink = Pin->Connection.Pin;

    if (Sink == NULL)
        return;
    KspAcquireMutex(&Sink->Filter->ControlMutex);
    ASSERT(Sink->Source == NULL || Sink->Source == Pin);
    Sink->Source = Connected ? Pin : NULL;
    KspReleaseMutex(&Sink->Filter->ControlMutex);
}

static
VOID
KspReleaseRemains(
    _Inout_ PKSAV_REMAINS Remains)
{
    KspCloseConnection(&Remains->Connection);
    if (Remains->ParentFile != NULL)
        ObDereferenceObject(Remains->ParentFile);
}

/* Any file object of a kernel streaming pin will do; only AVStream pins answer the handshake */
static
NTSTATUS
KspOpenConnection(
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE Mode,
    _In_ KSPIN_DATAFLOW DataFlow,
    _Out_ PKSAV_CONNECTION Connection)
{
    KSHANDSHAKE In = { KspConnectProtocol, NULL, NULL }, Out;
    ACCESS_MASK Access = DataFlow == KSPIN_DATAFLOW_OUT ? FILE_WRITE_DATA : FILE_READ_DATA;
    NTSTATUS Status;
    ULONG Returned;

    PAGED_CODE();
    RtlZeroMemory(Connection, sizeof(*Connection));
    Status = ObReferenceObjectByHandle(Handle, Access, *IoFileObjectType, Mode, (PVOID *)&Connection->File, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Connection->Device = IoGetRelatedDeviceObject(Connection->File);
    if (Connection->Device->DeviceType != FILE_DEVICE_KS)
        return STATUS_SUCCESS;

    Status = KsSynchronousIoControlDevice(Connection->File, KernelMode, IOCTL_KS_HANDSHAKE, &In, sizeof(In), &Out, sizeof(Out), &Returned);
    if (NT_SUCCESS(Status) && Returned == sizeof(Out) && IsEqualGUID(&Out.ProtocolId, &KspConnectProtocol))
        Connection->Pin = Out.Argument1;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspCopyToBag(
    _In_ PKSAV_PIN Pin,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ ULONG Length,
    _Outptr_ PVOID *Copy)
{
    NTSTATUS Status;

    *Copy = ExAllocatePoolWithTag(NonPagedPoolNx, Length, KSAV_PIN_TAG);
    if (*Copy == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(*Copy, Source, Length);
    Status = KsAddItemToObjectBag(&Pin->Object.Bag, *Copy, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Copy, KSAV_PIN_TAG);
        *Copy = NULL;
    }
    return Status;
}

static
VOID
KspDropFormat(
    _In_ PKSAV_PIN Pin,
    _In_opt_ PKSDATAFORMAT Format,
    _In_opt_ PKSMULTIPLE_ITEM Attributes)
{
    if (Format != NULL)
        KsRemoveItemFromObjectBag(&Pin->Object.Bag, Format, TRUE);
    if (Attributes != NULL)
        KsRemoveItemFromObjectBag(&Pin->Object.Bag, Attributes, TRUE);
}

/* The driver sees the new format in the pin, once for every range of the pin that it matches */
static
NTSTATUS
KspOfferFormat(
    _In_ PKSAV_PIN Pin,
    _In_opt_ PKSDATAFORMAT OldFormat,
    _In_opt_ PKSMULTIPLE_ITEM OldAttributes)
{
    const KSPIN_DESCRIPTOR *Descriptor = &Pin->Public.Descriptor->PinDescriptor;
    PFNKSPINSETDATAFORMAT Routine = KspPinRoutines(Pin)->SetDataFormat;
    NTSTATUS Status = STATUS_NO_MATCH;
    const KSATTRIBUTE_LIST *Attributes;
    const KSDATARANGE *Range;
    ULONG Index = 0;

    while (Status == STATUS_NO_MATCH)
    {
        Range = KspNextMatch(Pin->Public.ConnectionFormat, TRUE, Descriptor->DataRangesCount, Descriptor->DataRanges, &Index);
        if (Range == NULL)
            return STATUS_NO_MATCH;
        if (Routine == NULL)
            return STATUS_SUCCESS;
        Attributes = NULL;
        if ((Range->Flags & KSDATARANGE_ATTRIBUTES) != 0 && Descriptor->DataRanges[Index - 1] != Range)
            Attributes = (const KSATTRIBUTE_LIST *)Descriptor->DataRanges[Index - 1];
        Status = Routine(&Pin->Public, OldFormat, OldAttributes, Range, Attributes);
        ASSERT(Status != STATUS_PENDING);
    }
    return Status;
}

static
NTSTATUS
KspChangeFormat(
    _In_ PKSAV_PIN Pin,
    _In_reads_bytes_(Available) const KSDATAFORMAT *Format,
    _In_ ULONG Available,
    _In_ BOOLEAN Keep)
{
    PKSDATAFORMAT OldFormat = Pin->Public.ConnectionFormat, NewFormat = NULL;
    PKSMULTIPLE_ITEM OldAttributes = Pin->Public.AttributeList, NewAttributes = NULL;
    const KSMULTIPLE_ITEM *Attributes;
    NTSTATUS Status;
    ULONG Length;

    PAGED_CODE();
    ASSERT(KspOwnsMutex(&Pin->Filter->ControlMutex));
    Status = KspMeasureRange(Format, Available, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KspCopyToBag(Pin, Format, Format->FormatSize, (PVOID *)&NewFormat);
    if (NT_SUCCESS(Status) && (Format->Flags & KSDATAFORMAT_ATTRIBUTES) != 0)
    {
        Attributes = (const KSMULTIPLE_ITEM *)((const UCHAR *)Format + ALIGN_UP_BY(Format->FormatSize, FILE_QUAD_ALIGNMENT + 1));
        Status = KspCopyToBag(Pin, Attributes, Attributes->Size, (PVOID *)&NewAttributes);
    }
    if (NT_SUCCESS(Status))
    {
        Pin->Public.ConnectionFormat = NewFormat;
        Pin->Public.AttributeList = NewAttributes;
        Status = KspOfferFormat(Pin, OldFormat, OldAttributes);
    }
    if (NT_SUCCESS(Status) && Keep)
    {
        KspDropFormat(Pin, OldFormat, OldAttributes);
        return Status;
    }
    Pin->Public.ConnectionFormat = OldFormat;
    Pin->Public.AttributeList = OldAttributes;
    KspDropFormat(Pin, NewFormat, NewAttributes);
    return Status;
}

/* One transition, which is a single step unless the pin has a transport of its own */
static
NTSTATUS
KspStepPin(
    _In_ PKSAV_PIN Pin,
    _In_ KSSTATE State,
    _In_ BOOLEAN Force)
{
    KSSTATE From = Pin->State;
    BOOLEAN Up = State > From;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(State != From);
    if (Up && From == KSSTATE_STOP)
    {
        if (Pin->Queue != NULL)
            KspStartQueue(Pin->Queue);
        Status = KspSetProcessState(Pin, KSSTATE_ACQUIRE);
        if (NT_SUCCESS(Status) && Pin->Requester != NULL)
            Status = KspCreateCarriers(Pin);
    }
    else if (!Up)
    {
        KspSetProcessState(Pin, State);
    }

    if (NT_SUCCESS(Status) && KspPinRoutines(Pin)->SetDeviceState != NULL)
        Status = KspPinRoutines(Pin)->SetDeviceState(&Pin->Public, State, From);
    ASSERT(Status != STATUS_PENDING);
    if (NT_SUCCESS(Status) || Force)
    {
        Pin->State = State;
        if (Up)
            KspSetProcessState(Pin, State);
    }
    else if (!Up)
    {
        KspSetProcessState(Pin, From);
        return Status;
    }

    if (Pin->State == KSSTATE_STOP)
    {
        if (Pin->ProcessState != KSSTATE_STOP)
            KspSetProcessState(Pin, KSSTATE_STOP);
        if (Pin->Requester != NULL)
            KspStopRequester(Pin);
        if (Pin->Queue != NULL)
            KspFlushQueue(Pin->Queue, TRUE);
        if (Pin->StandardTransport && KspPinRoutines(Pin)->Reset != NULL)
            KspPinRoutines(Pin)->Reset(&Pin->Public);
    }
    if (Pin->Clock != NULL)
        KsSetDefaultClockState(Pin->Clock, Pin->State);
    if (!NT_SUCCESS(Status) && !Force)
        return Status;

    if (Up && Pin->Requester != NULL)
        KspStartRequester(Pin);
    if (Up && Pin->StandardTransport && (Pin->Flags & KSPIN_FLAG_DO_NOT_INITIATE_PROCESSING) == 0)
        KspAttemptProcessing(KspPinProcessor(Pin), (Pin->Flags & KSPIN_FLAG_ASYNCHRONOUS_PROCESSING) != 0);
    return STATUS_SUCCESS;
}

static
KSSTATE
KspNextState(
    _In_ PKSAV_PIN Pin,
    _In_ KSSTATE Target)
{
    if (!Pin->StandardTransport)
        return Target;
    return Pin->State < Target ? Pin->State + 1 : Pin->State - 1;
}

/* TODO: pins that share a pipe do not wait for each other, every pin follows its own client */
static
NTSTATUS
KspSetPinState(
    _In_ PKSAV_PIN Pin,
    _In_ KSSTATE State)
{
    KSSTATE From = Pin->State;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(KspOwnsMutex(&Pin->Filter->ControlMutex));
    if (State < KSSTATE_STOP || State > KSSTATE_RUN)
        return STATUS_INVALID_PARAMETER;

    Pin->Public.ClientState = Pin->Public.DeviceState = State;
    while (Pin->State != State && NT_SUCCESS(Status))
        Status = KspStepPin(Pin, KspNextState(Pin, State), FALSE);
    if (NT_SUCCESS(Status))
        return Status;

    Pin->Public.ClientState = Pin->Public.DeviceState = From;
    while (Pin->State > From)
        KspStepPin(Pin, KspNextState(Pin, From), TRUE);
    Pin->Public.ClientState = Pin->Public.DeviceState = Pin->State;
    return Status;
}

static
VOID
KspStopPin(
    _In_ PKSAV_PIN Pin)
{
    Pin->Public.ClientState = Pin->Public.DeviceState = KSSTATE_STOP;
    while (Pin->State != KSSTATE_STOP)
        KspStepPin(Pin, KspNextState(Pin, KSSTATE_STOP), TRUE);
}

static
VOID
KspDestroyPin(
    _In_ PKSAV_PIN Pin,
    _Out_ PKSAV_REMAINS Remains)
{
    PAGED_CODE();
    ASSERT(KspOwnsMutex(&Pin->Filter->ControlMutex));
    ASSERT(Pin->State == KSSTATE_STOP);
    ASSERT(Pin->Source == NULL);

    if (Pin->FileObject != NULL)
        Pin->FileObject->FsContext = NULL;
    KsPinAttachAndGate(&Pin->Public, NULL);
    KspDisconnectInput(&Pin->StateInput);
    KspDeleteProcessor(&Pin->Processor);
    if (Pin->Requester != NULL)
        KspDeleteRequester(Pin);
    if (Pin->Queue != NULL)
        KspDeleteQueue(Pin);
    if (Pin->Clock != NULL)
        KsFreeDefaultClock(Pin->Clock);
    if (Pin->ClockFile != NULL)
        ObDereferenceObject(Pin->ClockFile);
    if (Pin->AllocatorFile != NULL)
        ObDereferenceObject(Pin->AllocatorFile);

    ASSERT(Pin->PinType->Count != 0);
    Pin->PinType->Count--;
    KspUnlinkObject(&Pin->Object);
    if (Pin->Object.File.Header != NULL)
        KsFreeObjectHeader(Pin->Object.File.Header);
    Remains->Connection = Pin->Connection;
    Remains->ParentFile = Pin->Object.File.ParentFile;
    KspDeleteAvObject(&Pin->Object);
}

static
NTSTATUS
NTAPI
KspCreateClock(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSAV_PIN Pin = KspPin(KSCREATE_ITEM_IRP_STORAGE(Irp)->Context);

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(Pin->Clock != NULL);
    return KspCompleteIrp(Irp, KsCreateDefaultClock(Irp, Pin->Clock));
}

/* The routines of the driver differ from those of an allocator only in the type of the context they begin with */
static
NTSTATUS
NTAPI
KspCreateAllocator(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSAV_PIN Pin = KspPin(KSCREATE_ITEM_IRP_STORAGE(Irp)->Context);
    const KSALLOCATOR_DISPATCH *Allocator = KspPinRoutines(Pin)->Allocator;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    if (Allocator == NULL)
        Status = KsCreateDefaultAllocatorEx(Irp, NULL, NULL, NULL, NULL, NULL);
    else
        Status = KsCreateDefaultAllocatorEx(Irp, &Pin->Public, Allocator->Allocate, Allocator->Free,
                                            (PFNKSINITIALIZEALLOCATOR)(PVOID)Allocator->InitializeAllocator, Allocator->DeleteAllocator);
    return KspCompleteIrp(Irp, Status);
}

static
NTSTATUS
KspCreatePinClock(
    _In_ PKSAV_PIN Pin)
{
    static const KSCLOCK_DISPATCH Nothing;
    const KSCLOCK_DISPATCH *Clock = KspPinRoutines(Pin)->Clock;
    KSRESOLUTION Resolution;

    if ((Pin->Flags & KSPIN_FLAG_IMPLEMENT_CLOCK) == 0)
        return STATUS_SUCCESS;
    if (Clock == NULL)
        Clock = &Nothing;
    if (Clock->Resolution != NULL)
        Clock->Resolution(&Pin->Public, &Resolution);
    return KsAllocateDefaultClockEx((PKSDEFAULTCLOCK *)&Pin->Clock, &Pin->Public, (PFNKSSETTIMER)(PVOID)Clock->SetTimer,
                                    (PFNKSCANCELTIMER)(PVOID)Clock->CancelTimer, (PFNKSCORRELATEDTIME)(PVOID)Clock->CorrelatedTime,
                                    Clock->Resolution != NULL ? &Resolution : NULL, 0);
}

static
VOID
KspAddCreateItem(
    _Inout_ PKSAV_PIN Pin,
    _Inout_ PULONG Count,
    _In_ PDRIVER_DISPATCH Create,
    _In_ PCWSTR Class)
{
    PKSOBJECT_CREATE_ITEM Item = &Pin->CreateItems[*Count];

    ASSERT(*Count < SIZEOF_ARRAY(Pin->CreateItems));
    Item->Create = Create;
    Item->Context = &Pin->Public;
    RtlInitUnicodeString(&Item->ObjectClass, Class);
    ++*Count;
}

static
BOOLEAN
KspIsStandardTransport(
    _In_ PKSAV_PIN Pin)
{
    if ((Pin->Flags & KSPIN_FLAG_USE_STANDARD_TRANSPORT) != 0)
        return TRUE;
    if ((Pin->Flags & KSPIN_FLAG_DO_NOT_USE_STANDARD_TRANSPORT) != 0)
        return FALSE;
    if (Pin->Public.Communication != KSPIN_COMMUNICATION_SINK && Pin->Public.Communication != KSPIN_COMMUNICATION_SOURCE)
        return FALSE;
    return IsEqualGUID(&Pin->Public.ConnectionInterface.Set, &KSINTERFACESETID_Standard) &&
           Pin->Public.ConnectionInterface.Id == KSINTERFACE_STANDARD_STREAMING &&
           IsEqualGUID(&Pin->Public.ConnectionMedium.Set, &KSMEDIUMSETID_Standard);
}

static
NTSTATUS
KspBuildPinParts(
    _Inout_ PKSAV_PIN Pin,
    _In_ PIRP Irp)
{
    ULONG ItemsCount = 0;
    NTSTATUS Status;

    Status = KspCreatePinClock(Pin);
    if (NT_SUCCESS(Status) && Pin->StandardTransport)
        Status = KspCreateQueue(Pin);
    if (NT_SUCCESS(Status) && Pin->StandardTransport && Pin->Connection.File != NULL)
        Status = KspCreateRequester(Pin);
    if (!NT_SUCCESS(Status))
        return Status;

    KspAddCreateItem(Pin, &ItemsCount, KspCreateNode, KSSTRING_TopologyNode);
    KspAddCreateItem(Pin, &ItemsCount, KspCreateAllocator, KSSTRING_Allocator);
    if (Pin->Clock != NULL)
        KspAddCreateItem(Pin, &ItemsCount, KspCreateClock, KSSTRING_Clock);
    return KsAllocateObjectHeader(&Pin->Object.File.Header, ItemsCount, Pin->CreateItems, Irp, &KspPinDispatch);
}

static
NTSTATUS
KspBuildPin(
    _In_ PKSAV_FILTER Filter,
    _In_ PIRP Irp,
    _In_ const KSPIN_CONNECT *Connect,
    _In_ ULONG Length,
    _Inout_ PKSAV_CONNECTION Connection,
    _Outptr_result_maybenull_ PKSAV_PIN *NewPin)
{
    const KSPIN_DESCRIPTOR_EX *Descriptor = KspPinDescriptor(Filter->Public.Descriptor, Connect->PinId);
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PKSAV_PIN_TYPE Type = Filter->PinTypes[Connect->PinId];
    PKSAV_OBJECT Object;
    NTSTATUS Status;
    PKSAV_PIN Pin;

    PAGED_CODE();
    *NewPin = NULL;
    if (Type->Count >= Descriptor->InstancesPossible)
        return STATUS_UNSUCCESSFUL;
    Object = KspCreateAvObject(KsObjectTypePin, sizeof(*Pin), &Filter->Object, Filter->Object.Device);
    if (Object == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    *NewPin = Pin = CONTAINING_RECORD(Object, KSAV_PIN, Object);

    Pin->Filter = Filter;
    Pin->PinType = Type;
    Pin->Flags = Descriptor->Flags;
    Pin->Connection = *Connection;
    RtlZeroMemory(Connection, sizeof(*Connection));
    ObReferenceObject(FileObject->RelatedFileObject);
    Pin->Object.File.ParentFile = FileObject->RelatedFileObject;

    Pin->Public.Descriptor = Descriptor;
    Pin->Public.Bag = &Pin->Object.Bag;
    Pin->Public.Context = Filter->Public.Context;
    Pin->Public.Id = Connect->PinId;
    Pin->Public.Communication = Descriptor->PinDescriptor.Communication;
    if (Pin->Public.Communication == KSPIN_COMMUNICATION_BOTH)
        Pin->Public.Communication = Pin->Connection.File != NULL ? KSPIN_COMMUNICATION_SOURCE : KSPIN_COMMUNICATION_SINK;
    Pin->Public.ConnectionIsExternal = Pin->Connection.Pin == NULL;
    Pin->Public.ConnectionInterface = Connect->Interface;
    Pin->Public.ConnectionMedium = Connect->Medium;
    Pin->Public.ConnectionPriority = Connect->Priority;
    Pin->Public.DataFlow = Descriptor->PinDescriptor.DataFlow;
    Pin->Public.DeviceState = Pin->Public.ClientState = KSSTATE_STOP;
    Pin->Public.ResetState = KSRESET_END;
    Pin->ProcessPin.Pin = &Pin->Public;
    Pin->StandardTransport = KspIsStandardTransport(Pin);

    KspInitializeProcessor(&Pin->Processor, &Pin->Object, Pin->Flags);
    Pin->Processor.PinRoutine = KspPinRoutines(Pin)->Process;
    KspConnectInput(&Pin->StateInput, &KspPinProcessor(Pin)->Gate, FALSE);
    KspSetInput(&Pin->StateInput, KspIsFilterCentric(Filter));
    Type->Count++;
    KspLinkObject(&Pin->Object, &Type->Pins);

    Status = KspBuildPinParts(Pin, Irp);
    if (!NT_SUCCESS(Status))
        return Status;
    Pin->FileObject = FileObject;
    FileObject->FsContext = &Pin->Object.File;
    return KspChangeFormat(Pin, (const KSDATAFORMAT *)(Connect + 1), Length - sizeof(*Connect), TRUE);
}

static
NTSTATUS
KspCheckConnect(
    _In_ PKSAV_FILTER Filter,
    _In_ PIRP Irp,
    _Outptr_ PKSPIN_CONNECT *Connect,
    _Out_ PULONG Length,
    _Out_ KSPIN_DATAFLOW *DataFlow)
{
    const KSPIN_DESCRIPTOR_EX *Descriptor;
    NTSTATUS Status;
    KSP_PINS Pins;

    KspDescribePins(Filter, &Pins);
    Status = KspValidateConnect(Irp, &Pins, Connect, Length);
    if (!NT_SUCCESS(Status))
        return Status;
    Descriptor = KspPinDescriptor(Filter->Public.Descriptor, (*Connect)->PinId);
    *DataFlow = Descriptor->PinDescriptor.DataFlow;
    if ((Descriptor->Flags & KSPIN_FLAG_DENY_USERMODE_ACCESS) != 0 && Irp->RequestorMode != KernelMode)
        return STATUS_ACCESS_DENIED;
    return STATUS_SUCCESS;
}

/* The other pin takes the mutex of its own filter, so it is asked while none is held here */
NTSTATUS
NTAPI
KspCreatePinObject(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSAV_FILTER Filter = KspFilter(KSCREATE_ITEM_IRP_STORAGE(Irp)->Context);
    KSAV_REMAINS Remains = { { NULL } };
    PKSPIN_CONNECT Connect;
    KSPIN_DATAFLOW DataFlow;
    PKSAV_PIN Pin = NULL;
    NTSTATUS Status;
    ULONG Length;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);

    KspAcquireMutex(&Filter->ControlMutex);
    Status = KspCheckConnect(Filter, Irp, &Connect, &Length, &DataFlow);
    KspReleaseMutex(&Filter->ControlMutex);
    if (NT_SUCCESS(Status) && Connect->PinToHandle != NULL)
        Status = KspOpenConnection(Connect->PinToHandle, Irp->RequestorMode, DataFlow, &Remains.Connection);
    if (!NT_SUCCESS(Status))
        return KspCompleteIrp(Irp, Status);

    KspAcquireMutex(&Filter->ControlMutex);
    Status = KspBuildPin(Filter, Irp, Connect, Length, &Remains.Connection, &Pin);
    if (NT_SUCCESS(Status) && KspPinRoutines(Pin)->Create != NULL)
        Status = KspPinRoutines(Pin)->Create(&Pin->Public, Irp);
    if (!NT_SUCCESS(Status) && Pin != NULL)
        KspDestroyPin(Pin, &Remains);
    KspReleaseMutex(&Filter->ControlMutex);
    if (Status == STATUS_PENDING)
        return Status;

    if (NT_SUCCESS(Status))
        KspSetSource(Pin, TRUE);
    else
        KspReleaseRemains(&Remains);
    return KspCompleteIrp(Irp, Status);
}

static
VOID
KspEndPin(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_FILTER Filter = Pin->Filter;
    KSAV_REMAINS Remains;

    ASSERT(KspOwnsMutex(&Filter->ControlMutex));
    KspDestroyPin(Pin, &Remains);
    KspReleaseMutex(&Filter->ControlMutex);
    KspReleaseRemains(&Remains);
}

VOID
KspFinishPin(
    _In_ PKSAV_PIN Pin,
    _In_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ BOOLEAN Create)
{
    PKSAV_FILTER Filter = Pin->Filter;

    if (Create && NT_SUCCESS(Status))
    {
        KspSetSource(Pin, TRUE);
    }
    else
    {
        KspAcquireMutex(&Filter->ControlMutex);
        KspEndPin(Pin);
    }
    KspCompleteIrp(Irp, Status);
}

static
NTSTATUS
NTAPI
KspPinClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PKSAV_PIN Pin = KspPin(KspPublic(KspFile(FileObject)->Object));
    PKSAV_FILTER Filter = Pin->Filter;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);

    KsFreeEventList(FileObject, &Pin->Object.Events, KSEVENTS_SPINLOCK, &Pin->Object.EventsLock);
    KspSetSource(Pin, FALSE);
    KspAcquireMutex(&Filter->ControlMutex);
    KspStopPin(Pin);
    if (KspPinRoutines(Pin)->Close != NULL)
        Status = KspPinRoutines(Pin)->Close(&Pin->Public, Irp);
    if (Status == STATUS_PENDING)
    {
        KspReleaseMutex(&Filter->ControlMutex);
        return Status;
    }
    KspEndPin(Pin);
    return KspCompleteIrp(Irp, Status);
}

/* A source pin of this driver comes with headers and memory that are ready, which also works at dispatch level */
static
NTSTATUS
KspPinStream(
    _In_ PKSAV_PIN Pin,
    _In_ PIRP Irp,
    _In_ ULONG ControlCode,
    _In_ ULONG Length)
{
    BOOLEAN Write = ControlCode == IOCTL_KS_WRITE_STREAM;
    ULONG Flags = KSPROBE_ALLOCATEMDL | KSPROBE_PROBEANDLOCK | KSPROBE_SYSTEMADDRESS;
    NTSTATUS Status;

    if (Pin->Queue == NULL || Pin->Requester != NULL || Write != (Pin->Public.DataFlow == KSPIN_DATAFLOW_IN))
        return STATUS_INVALID_DEVICE_REQUEST;
    if (Irp->RequestorMode != KernelMode || Irp->AssociatedIrp.SystemBuffer == NULL)
    {
        /* TODO: a write that brings a new format instead of data is refused */
        Status = KsProbeStreamIrp(Irp, Flags | (Write ? KSPROBE_STREAMWRITE : KSPROBE_STREAMREAD), KspHeaderSize(Pin));
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (Length == 0)
        return STATUS_SUCCESS;
    return KspQueueFrames(Pin->Queue, Irp, NULL, Irp->AssociatedIrp.SystemBuffer, Length);
}

static
NTSTATUS
KspResetPin(
    _In_ PKSAV_PIN Pin,
    _In_ PIRP Irp)
{
    KSRESET Reset;
    NTSTATUS Status;

    Status = KsAcquireResetValue(Irp, &Reset);
    if (!NT_SUCCESS(Status))
        return Status;

    KspAcquireMutex(&Pin->Filter->ControlMutex);
    if (Reset != Pin->Public.ResetState)
    {
        Pin->Public.ResetState = Reset;
        if (Reset == KSRESET_BEGIN && Pin->Queue != NULL)
            KspFlushQueue(Pin->Queue, FALSE);
        if (Reset == KSRESET_BEGIN && KspPinRoutines(Pin)->Reset != NULL)
            KspPinRoutines(Pin)->Reset(&Pin->Public);
        if (Reset == KSRESET_END && Pin->Requester != NULL && Pin->State != KSSTATE_STOP)
            KspStartRequester(Pin);
    }
    KspReleaseMutex(&Pin->Filter->ControlMutex);
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspAnswerHandshake(
    _In_ PKSAV_PIN Pin,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PKSHANDSHAKE In = IoStack->Parameters.DeviceIoControl.Type3InputBuffer, Out = Irp->UserBuffer;
    NTSTATUS Status = STATUS_INVALID_DEVICE_REQUEST;

    if (Irp->RequestorMode != KernelMode)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (IoStack->Parameters.DeviceIoControl.InputBufferLength != sizeof(*In) || IoStack->Parameters.DeviceIoControl.OutputBufferLength != sizeof(*Out))
        return STATUS_INVALID_BUFFER_SIZE;

    if (IsEqualGUID(&In->ProtocolId, &KspConnectProtocol))
    {
        Status = KspConnectSink(Pin);
        Out->ProtocolId = KspConnectProtocol;
        Out->Argument1 = Pin;
        Out->Argument2 = NULL;
    }
    else if (Pin->Handshake != NULL)
    {
        Status = Pin->Handshake(&Pin->Public, In, Out);
    }
    if (NT_SUCCESS(Status))
        Irp->IoStatus.Information = sizeof(*Out);
    return Status;
}

static
NTSTATUS
NTAPI
KspPinIoControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PKSAV_PIN Pin = KspPin(KspPublic(KspFile(IoStack->FileObject)->Object));
    ULONG ControlCode = IoStack->Parameters.DeviceIoControl.IoControlCode;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;
    switch (ControlCode)
    {
        case IOCTL_KS_READ_STREAM:
        case IOCTL_KS_WRITE_STREAM:
            Status = KspPinStream(Pin, Irp, ControlCode, IoStack->Parameters.DeviceIoControl.OutputBufferLength);
            break;
        case IOCTL_KS_RESET_STATE:
            Status = KspResetPin(Pin, Irp);
            break;
        case IOCTL_KS_HANDSHAKE:
            Status = KspAnswerHandshake(Pin, Irp);
            break;
        default:
            Status = KspObjectIoControl(&Pin->Object, Pin->Filter, Pin->PinType->Automation, Irp);
            break;
    }
    return Status == STATUS_PENDING ? Status : KspCompleteIrp(Irp, Status);
}

VOID
KspPowerPin(
    _In_ PKSAV_PIN Pin,
    _In_ DEVICE_POWER_STATE State,
    _In_ BOOLEAN Wake)
{
    PFNKSPINPOWER Routine = Wake ? Pin->Wake : Pin->Sleep;

    if (Routine == NULL || Pin->Processor.PinRoutine == NULL || KspIsFilterCentric(Pin->Filter))
        return;
    KspAcquireProcessing(&Pin->Processor);
    Routine(&Pin->Public, State);
    KspReleaseProcessing(&Pin->Processor);
}

/* The properties that every pin has */
static
PKSAV_PIN
KspRequestPin(
    _In_ PIRP Irp)
{
    PKSPIN Public = KsGetPinFromIrp(Irp);

    ASSERT(Public != NULL);
    return KspPin(Public);
}

static
NTSTATUS
NTAPI
KspGetState(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);

    *(PKSSTATE)Data = KspRequestPin(Irp)->Public.ClientState;
    Irp->IoStatus.Information = sizeof(KSSTATE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
KspSetState(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSAV_PIN Pin = KspRequestPin(Irp);
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Request);

    KspAcquireMutex(&Pin->Filter->ControlMutex);
    Status = KspSetPinState(Pin, *(PKSSTATE)Data);
    KspReleaseMutex(&Pin->Filter->ControlMutex);
    return Status;
}

static
NTSTATUS
NTAPI
KspGetPriority(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);

    *(PKSPRIORITY)Data = KspRequestPin(Irp)->Public.ConnectionPriority;
    Irp->IoStatus.Information = sizeof(KSPRIORITY);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
KspSetPriority(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);

    KspRequestPin(Irp)->Public.ConnectionPriority = *(PKSPRIORITY)Data;
    return STATUS_SUCCESS;
}

static
ULONG
KspDataLength(
    _In_ PIRP Irp)
{
    return IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
}

static
NTSTATUS
KspReturnData(
    _In_ PIRP Irp,
    _Out_writes_bytes_opt_(Length) PVOID Data,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ ULONG Length)
{
    NTSTATUS Status;

    Status = KspCheckDataLength(Irp, KspDataLength(Irp), Length);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlCopyMemory(Data, Source, Length);
    Irp->IoStatus.Information = Length;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
KspGetFormat(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSAV_PIN Pin = KspRequestPin(Irp);
    ULONG Length, AttributesAt;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Request);

    KspAcquireMutex(&Pin->Filter->ControlMutex);
    Length = Pin->Public.ConnectionFormat->FormatSize;
    AttributesAt = ALIGN_UP_BY(Length, FILE_QUAD_ALIGNMENT + 1);
    if (Pin->Public.AttributeList != NULL)
        Length = AttributesAt + Pin->Public.AttributeList->Size;
    Status = KspCheckDataLength(Irp, KspDataLength(Irp), Length);
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(Data, Length);
        RtlCopyMemory(Data, Pin->Public.ConnectionFormat, Pin->Public.ConnectionFormat->FormatSize);
        if (Pin->Public.AttributeList != NULL)
            RtlCopyMemory((PUCHAR)Data + AttributesAt, Pin->Public.AttributeList, Pin->Public.AttributeList->Size);
        Irp->IoStatus.Information = Length;
    }
    KspReleaseMutex(&Pin->Filter->ControlMutex);
    return Status;
}

static
NTSTATUS
NTAPI
KspSetFormat(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSAV_PIN Pin = KspRequestPin(Irp);
    NTSTATUS Status;

    if ((Pin->Flags & KSPIN_FLAG_FIXED_FORMAT) != 0)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (KspDataLength(Irp) < sizeof(KSDATAFORMAT))
        return STATUS_BUFFER_TOO_SMALL;
    KspAcquireMutex(&Pin->Filter->ControlMutex);
    Status = KspChangeFormat(Pin, Data, KspDataLength(Irp), Request->Id == KSPROPERTY_CONNECTION_DATAFORMAT);
    KspReleaseMutex(&Pin->Filter->ControlMutex);
    return Status;
}

static
NTSTATUS
NTAPI
KspGetFraming(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    const KSALLOCATOR_FRAMING_EX *Framing = KspRequestPin(Irp)->Public.Descriptor->AllocatorFraming;
    KSALLOCATOR_FRAMING First;

    if (Framing == NULL)
        return STATUS_NOT_FOUND;
    if (Request->Id == KSPROPERTY_CONNECTION_ALLOCATORFRAMING_EX)
        return KspReturnData(Irp, Data, Framing, FIELD_OFFSET(KSALLOCATOR_FRAMING_EX, FramingItem) + Framing->CountItems * sizeof(KS_FRAMING_ITEM));
    KspFirstFraming(Framing, &First);
    return KspReturnData(Irp, Data, &First, sizeof(First));
}

/* A client never gets the handle back, it only learns that the property is there */
static
NTSTATUS
NTAPI
KspGetNoHandle(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);

    *(PHANDLE)Data = NULL;
    Irp->IoStatus.Information = sizeof(HANDLE);
    return STATUS_SUCCESS;
}

/* Whatever is no clock or no allocator has no function table either */
static
NTSTATUS
KspCheckObject(
    _In_ PFILE_OBJECT File,
    _In_ ULONG Id)
{
    KSSTREAMALLOCATOR_FUNCTIONTABLE AllocatorTable;
    KSCLOCK_FUNCTIONTABLE ClockTable;
    KSPROPERTY Property;
    ULONG Returned;

    Property.Flags = KSPROPERTY_TYPE_GET;
    if (Id == KSPROPERTY_STREAM_ALLOCATOR)
    {
        Property.Set = KSPROPSETID_StreamAllocator;
        Property.Id = KSPROPERTY_STREAMALLOCATOR_FUNCTIONTABLE;
        return KsSynchronousIoControlDevice(File, KernelMode, IOCTL_KS_PROPERTY, &Property, sizeof(Property), &AllocatorTable, sizeof(AllocatorTable), &Returned);
    }
    Property.Set = KSPROPSETID_Clock;
    Property.Id = KSPROPERTY_CLOCK_FUNCTIONTABLE;
    return KsSynchronousIoControlDevice(File, KernelMode, IOCTL_KS_PROPERTY, &Property, sizeof(Property), &ClockTable, sizeof(ClockTable), &Returned);
}

static
NTSTATUS
NTAPI
KspSetObject(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSAV_PIN Pin = KspRequestPin(Irp);
    PFILE_OBJECT *Target = Request->Id == KSPROPERTY_STREAM_ALLOCATOR ? &Pin->AllocatorFile : &Pin->ClockFile;
    PFILE_OBJECT File = NULL, Old;
    HANDLE Handle = *(PHANDLE)Data;
    NTSTATUS Status = STATUS_SUCCESS;

    /* The handle is one of user mode, even when a driver sends the request */
    if (Handle != NULL)
    {
        Status = ObReferenceObjectByHandle(Handle, FILE_READ_DATA | SYNCHRONIZE, *IoFileObjectType, UserMode, (PVOID *)&File, NULL);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = KspCheckObject(File, Request->Id);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(File);
            return Status;
        }
    }

    KspAcquireMutex(&Pin->Filter->ControlMutex);
    Old = File;
    if (Pin->State != KSSTATE_STOP)
    {
        Status = STATUS_INVALID_DEVICE_STATE;
    }
    else
    {
        Old = *Target;
        *Target = File;
    }
    KspReleaseMutex(&Pin->Filter->ControlMutex);
    if (Old != NULL)
        ObDereferenceObject(Old);
    return Status;
}

static
NTSTATUS
NTAPI
KspGetHeaderSize(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);

    *(PULONG)Data = KspHeaderSize(KspRequestPin(Irp));
    Irp->IoStatus.Information = sizeof(ULONG);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
KspAddEndOfStreamEvent(
    _In_ PIRP Irp,
    _In_ PKSEVENTDATA EventData,
    _Inout_ PKSEVENT_ENTRY EventEntry)
{
    if ((KspRequestPin(Irp)->Flags & KSPIN_FLAG_GENERATE_EOS_EVENTS) == 0)
        return STATUS_NOT_FOUND;
    return KsDefaultAddEventHandler(Irp, EventData, EventEntry);
}

static DEFINE_KSPROPERTY_TABLE(KspPinConnectionItems)
{
    DEFINE_KSPROPERTY_ITEM_CONNECTION_STATE(KspGetState, KspSetState),
    DEFINE_KSPROPERTY_ITEM_CONNECTION_PRIORITY(KspGetPriority, KspSetPriority),
    DEFINE_KSPROPERTY_ITEM_CONNECTION_DATAFORMAT(KspGetFormat, KspSetFormat),
    DEFINE_KSPROPERTY_ITEM_CONNECTION_ALLOCATORFRAMING(KspGetFraming),
    DEFINE_KSPROPERTY_ITEM_CONNECTION_ALLOCATORFRAMING_EX(KspGetFraming)
};

static DEFINE_KSPROPERTY_TABLE(KspPinStreamItems)
{
    DEFINE_KSPROPERTY_ITEM_STREAM_ALLOCATOR(KspGetNoHandle, KspSetObject),
    DEFINE_KSPROPERTY_ITEM_STREAM_MASTERCLOCK(KspGetNoHandle, KspSetObject)
};

static DEFINE_KSPROPERTY_STREAMINTERFACESET(KspPinInterfaceItems, KspGetHeaderSize);

static DEFINE_KSPROPERTY_SET_TABLE(KspPinProperties)
{
    DEFINE_KSPROPERTY_SET(&KSPROPSETID_Connection, SIZEOF_ARRAY(KspPinConnectionItems), KspPinConnectionItems, 0, NULL),
    DEFINE_KSPROPERTY_SET(&KSPROPSETID_Stream, SIZEOF_ARRAY(KspPinStreamItems), KspPinStreamItems, 0, NULL),
    DEFINE_KSPROPERTY_SET(&KSPROPSETID_StreamInterface, SIZEOF_ARRAY(KspPinInterfaceItems), KspPinInterfaceItems, 0, NULL)
};

static DEFINE_KSEVENT_TABLE(KspPinConnectionEvents)
{
    DEFINE_KSEVENT_ITEM(KSEVENT_CONNECTION_ENDOFSTREAM, sizeof(KSEVENTDATA), 0, KspAddEndOfStreamEvent, NULL, NULL)
};

static DEFINE_KSEVENT_SET_TABLE(KspPinEvents)
{
    DEFINE_KSEVENT_SET(&KSEVENTSETID_Connection, SIZEOF_ARRAY(KspPinConnectionEvents), KspPinConnectionEvents)
};

const KSAUTOMATION_TABLE KspPinAutomation =
{
    SIZEOF_ARRAY(KspPinProperties), sizeof(KSPROPERTY_ITEM), KspPinProperties,
    0, sizeof(KSMETHOD_ITEM), NULL,
    SIZEOF_ARRAY(KspPinEvents), sizeof(KSEVENT_ITEM), KspPinEvents
};

PFILE_OBJECT
NTAPI
KsPinGetConnectedPinFileObject(
    _In_ PKSPIN Pin)
{
    return KspPin(Pin)->Connection.File;
}

PDEVICE_OBJECT
NTAPI
KsPinGetConnectedPinDeviceObject(
    _In_ PKSPIN Pin)
{
    return KspPin(Pin)->Connection.Device;
}

VOID
NTAPI
KsPinRegisterHandshakeCallback(
    _In_ PKSPIN Pin,
    _In_ PFNKSPINHANDSHAKE Handshake)
{
    KspPin(Pin)->Handshake = Handshake;
}

VOID
NTAPI
KsPinRegisterIrpCompletionCallback(
    _In_ PKSPIN Pin,
    _In_ PFNKSPINIRPCOMPLETION IrpCompletion)
{
    ASSERT(KspPin(Pin)->State == KSSTATE_STOP);
    KspPin(Pin)->IrpCompletion = IrpCompletion;
}

VOID
NTAPI
KsPinRegisterFrameReturnCallback(
    _In_ PKSPIN Pin,
    _In_ PFNKSPINFRAMERETURN FrameReturn)
{
    ASSERT(KspPin(Pin)->State == KSSTATE_STOP);
    KspPin(Pin)->FrameReturn = FrameReturn;
}

VOID
NTAPI
KsPinRegisterPowerCallbacks(
    _In_ PKSPIN Pin,
    _In_opt_ PFNKSPINPOWER Sleep,
    _In_opt_ PFNKSPINPOWER Wake)
{
    PKSAV_PIN Target = KspPin(Pin);

    PAGED_CODE();
    Target->Sleep = Sleep;
    Target->Wake = Wake;
}
