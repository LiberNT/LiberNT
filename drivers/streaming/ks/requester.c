/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Frames that AVStream source pins send to the pin they are connected to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"

#define KSAV_REQUESTER_TAG 'qRsK'
#define KSAV_DEFAULT_FRAMES 3

/* A frame with the packet that takes it to the other pin and back; the header, with its extension, comes last */
typedef struct _KSAV_CARRIER
{
    LIST_ENTRY ListEntry;
    LIST_ENTRY StateEntry;
    PKSAV_PIN Pin;
    PIRP Irp;
    PMDL Mdl;
    PVOID Data;
    ULONG Size;
    LONG References;
    BOOLEAN Injected;
    BOOLEAN Sent;
    BOOLEAN CancelSent;
    PMDL ClientMdl;
    PVOID Context;
    DECLSPEC_ALIGN(MEMORY_ALLOCATION_ALIGNMENT) KSSTREAM_HEADER Header;
} KSAV_CARRIER, *PKSAV_CARRIER;

struct _KSAV_REQUESTER
{
    KSPIN_LOCK Lock;
    LIST_ENTRY Carriers;
    LIST_ENTRY Parked;
    LIST_ENTRY Deferred;
    BOOLEAN Stopping;
    BOOLEAN Working;
    ULONG Busy;
    KEVENT Idle;
    WORK_QUEUE_ITEM WorkItem;
    KSALLOCATOR_FRAMING Framing;
    PFILE_OBJECT AllocatorFile;
    KSSTREAMALLOCATOR_FUNCTIONTABLE Allocator;
};

static WORKER_THREAD_ROUTINE KspSendDeferred;
static IO_COMPLETION_ROUTINE KspCarrierReturned;

/* The old kind of framing knows one kind of memory and one size */
VOID
KspFirstFraming(
    _In_ const KSALLOCATOR_FRAMING_EX *Framing,
    _Out_ PKSALLOCATOR_FRAMING First)
{
    const KS_FRAMING_ITEM *Item = &Framing->FramingItem[0];

    RtlZeroMemory(First, sizeof(*First));
    ASSERT(Framing->CountItems != 0);
    First->RequirementsFlags = Item->Flags;
    First->PoolType = IsEqualGUID(&Item->MemoryType, &KSMEMORY_TYPE_KERNEL_PAGED) ? PagedPool : NonPagedPoolNx;
    First->Frames = Item->Frames;
    First->FrameSize = Item->FramingRange.Range.MaxFrameSize;
    First->FileAlignment = Item->FileAlignment;
}

NTSTATUS
KspCreateRequester(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_REQUESTER Requester;

    PAGED_CODE();
    ASSERT(Pin->Connection.File != NULL);
    Requester = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Requester), KSAV_REQUESTER_TAG);
    if (Requester == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Requester, sizeof(*Requester));
    KeInitializeSpinLock(&Requester->Lock);
    InitializeListHead(&Requester->Carriers);
    InitializeListHead(&Requester->Parked);
    InitializeListHead(&Requester->Deferred);
    KeInitializeEvent(&Requester->Idle, NotificationEvent, TRUE);
    ExInitializeWorkItem(&Requester->WorkItem, KspSendDeferred, Pin);
    Requester->Stopping = TRUE;
    Pin->Requester = Requester;
    return STATUS_SUCCESS;
}

VOID
KspDeleteRequester(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_REQUESTER Requester = Pin->Requester;

    PAGED_CODE();
    ASSERT(Requester->Stopping);
    ASSERT(Requester->Busy == 0);
    ASSERT(IsListEmpty(&Requester->Carriers));
    Pin->Requester = NULL;
    ExFreePoolWithTag(Requester, KSAV_REQUESTER_TAG);
}

/* Something is busy from the moment a frame goes into the queue or to the other pin until it is parked or freed */
static
VOID
KspSetBusy(
    _Inout_ PKSAV_REQUESTER Requester,
    _In_ BOOLEAN Busy)
{
    if (Busy && Requester->Busy++ == 0)
        KeClearEvent(&Requester->Idle);
    ASSERT(Requester->Busy != 0);
    if (!Busy && --Requester->Busy == 0)
        KeSetEvent(&Requester->Idle, IO_NO_INCREMENT, FALSE);
}

static
VOID
KspDereferenceCarrier(
    _In_ PKSAV_CARRIER Carrier)
{
    LONG References = InterlockedDecrement(&Carrier->References);

    ASSERT(References >= 0);
    if (References != 0)
        return;
    if (Carrier->Irp != NULL)
        IoFreeIrp(Carrier->Irp);
    if (Carrier->Mdl != NULL && Carrier->Mdl != Carrier->ClientMdl)
        IoFreeMdl(Carrier->Mdl);
    ExFreePoolWithTag(Carrier, KSAV_REQUESTER_TAG);
}

static
PKSAV_CARRIER
KspAllocateCarrier(
    _In_ PKSAV_PIN Pin)
{
    ULONG HeaderSize = KspHeaderSize(Pin);
    PKSAV_CARRIER Carrier;

    ASSERT(HeaderSize >= sizeof(KSSTREAM_HEADER));
    Carrier = ExAllocatePoolWithTag(NonPagedPoolNx, FIELD_OFFSET(KSAV_CARRIER, Header) + HeaderSize, KSAV_REQUESTER_TAG);
    if (Carrier == NULL)
        return NULL;
    RtlZeroMemory(Carrier, FIELD_OFFSET(KSAV_CARRIER, Header) + HeaderSize);
    Carrier->Pin = Pin;
    Carrier->References = 1;
    Carrier->Header.Size = HeaderSize;
    Carrier->Irp = IoAllocateIrp(Pin->Connection.Device->StackSize, FALSE);
    if (Carrier->Irp == NULL)
    {
        KspDereferenceCarrier(Carrier);
        return NULL;
    }
    return Carrier;
}

static
VOID
KspFreeFrame(
    _In_ PKSAV_REQUESTER Requester,
    _In_ PVOID Data)
{
    if (Requester->AllocatorFile != NULL)
        Requester->Allocator.FreeFrame(Requester->AllocatorFile, Data);
    else
        ExFreePoolWithTag(Data, KSAV_REQUESTER_TAG);
}

static
NTSTATUS
KspAddCarrier(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_REQUESTER Requester = Pin->Requester;
    ULONG Size = Requester->Framing.FrameSize;
    PKSAV_CARRIER Carrier;
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID Data = NULL;

    if (Requester->AllocatorFile != NULL)
        Status = Requester->Allocator.AllocateFrame(Requester->AllocatorFile, &Data);
    else
        Data = ExAllocatePoolWithTag(NonPagedPoolNx, max(Size, Requester->Framing.FileAlignment + 1), KSAV_REQUESTER_TAG);
    if (!NT_SUCCESS(Status) || Data == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Carrier = KspAllocateCarrier(Pin);
    if (Carrier != NULL)
        Carrier->Mdl = IoAllocateMdl(Data, Size, FALSE, FALSE, NULL);
    if (Carrier == NULL || Carrier->Mdl == NULL)
    {
        if (Carrier != NULL)
            KspDereferenceCarrier(Carrier);
        KspFreeFrame(Requester, Data);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    MmBuildMdlForNonPagedPool(Carrier->Mdl);
    Carrier->Data = Data;
    Carrier->Size = Size;
    InsertTailList(&Requester->Carriers, &Carrier->ListEntry);
    InsertTailList(&Requester->Parked, &Carrier->StateEntry);
    return STATUS_SUCCESS;
}

/* The allocator that the client has assigned decides about the frames, otherwise the two pins do */
static
NTSTATUS
KspChooseFraming(
    _In_ PKSAV_PIN Pin)
{
    const KSALLOCATOR_FRAMING_EX *Own = Pin->Public.Descriptor->AllocatorFraming;
    PKSAV_REQUESTER Requester = Pin->Requester;
    KSSTREAMALLOCATOR_STATUS Allocator;
    KSPROPERTY Property;
    NTSTATUS Status;
    ULONG Returned;

    Property.Flags = KSPROPERTY_TYPE_GET;
    Requester->AllocatorFile = Pin->AllocatorFile;
    if (Pin->AllocatorFile != NULL)
    {
        Property.Set = KSPROPSETID_StreamAllocator;
        Property.Id = KSPROPERTY_STREAMALLOCATOR_FUNCTIONTABLE;
        Status = KsSynchronousIoControlDevice(Pin->AllocatorFile, KernelMode, IOCTL_KS_PROPERTY, &Property, sizeof(Property),
                                              &Requester->Allocator, sizeof(Requester->Allocator), &Returned);
        if (!NT_SUCCESS(Status))
            return Status;
        Property.Id = KSPROPERTY_STREAMALLOCATOR_STATUS;
        Status = KsSynchronousIoControlDevice(Pin->AllocatorFile, KernelMode, IOCTL_KS_PROPERTY, &Property, sizeof(Property),
                                              &Allocator, sizeof(Allocator), &Returned);
        if (NT_SUCCESS(Status))
            Requester->Framing = Allocator.Framing;
        return Status;
    }

    Property.Set = KSPROPSETID_Connection;
    Property.Id = KSPROPERTY_CONNECTION_ALLOCATORFRAMING;
    Status = KsSynchronousIoControlDevice(Pin->Connection.File, KernelMode, IOCTL_KS_PROPERTY, &Property, sizeof(Property),
                                          &Requester->Framing, sizeof(Requester->Framing), &Returned);
    if (Own != NULL)
        KspFirstFraming(Own, &Requester->Framing);
    else if (!NT_SUCCESS(Status))
        return Status;
    if (Requester->Framing.Frames == 0)
        Requester->Framing.Frames = KSAV_DEFAULT_FRAMES;
    return STATUS_SUCCESS;
}

static
VOID
KspFreeCarriers(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_REQUESTER Requester = Pin->Requester;
    PKSAV_CARRIER Carrier;

    while (!IsListEmpty(&Requester->Parked))
    {
        Carrier = CONTAINING_RECORD(RemoveHeadList(&Requester->Parked), KSAV_CARRIER, StateEntry);
        RemoveEntryList(&Carrier->ListEntry);
        KspFreeFrame(Requester, Carrier->Data);
        KspDereferenceCarrier(Carrier);
    }
}

NTSTATUS
KspCreateCarriers(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_REQUESTER Requester = Pin->Requester;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();
    ASSERT(IsListEmpty(&Requester->Carriers));
    Requester->Stopping = FALSE;
    if (Pin->FrameReturn != NULL)
        return STATUS_SUCCESS;

    Status = KspChooseFraming(Pin);
    if (NT_SUCCESS(Status) && Requester->Framing.FrameSize == 0)
        Status = STATUS_INVALID_DEVICE_STATE;
    for (i = 0; i < Requester->Framing.Frames && NT_SUCCESS(Status); i++)
        Status = KspAddCarrier(Pin);
    if (!NT_SUCCESS(Status))
        KspFreeCarriers(Pin);
    return Status;
}

static
VOID
KspPark(
    _In_ PKSAV_CARRIER Carrier)
{
    PKSAV_REQUESTER Requester = Carrier->Pin->Requester;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    InsertTailList(&Requester->Parked, &Carrier->StateEntry);
    KspSetBusy(Requester, FALSE);
    KeReleaseSpinLock(&Requester->Lock, OldIrql);
}

static
VOID
KspClearHeader(
    _Inout_ PKSAV_CARRIER Carrier)
{
    ULONG Size = Carrier->Header.Size;

    RtlZeroMemory(&Carrier->Header, Size);
    Carrier->Header.Size = Size;
    Carrier->Header.Data = Carrier->Data;
    Carrier->Header.FrameExtent = Carrier->Size;
}

/* An AVStream pin takes the headers and the memory as they are; others probe the request like one of a kernel client */
static
VOID
KspCallPeer(
    _In_ PKSAV_CARRIER Carrier)
{
    PKSAV_PIN Pin = Carrier->Pin;
    PIRP Irp = Carrier->Irp;
    PIO_STACK_LOCATION IoStack;

    IoReuseIrp(Irp, STATUS_NOT_SUPPORTED);
    Irp->RequestorMode = KernelMode;
    Irp->UserBuffer = &Carrier->Header;
    if (Pin->Connection.Pin != NULL)
    {
        Irp->AssociatedIrp.SystemBuffer = &Carrier->Header;
        Irp->MdlAddress = Carrier->Mdl;
    }
    IoStack = IoGetNextIrpStackLocation(Irp);
    IoStack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    IoStack->FileObject = Pin->Connection.File;
    IoStack->Parameters.DeviceIoControl.IoControlCode = Pin->Public.DataFlow == KSPIN_DATAFLOW_OUT ? IOCTL_KS_WRITE_STREAM : IOCTL_KS_READ_STREAM;
    IoStack->Parameters.DeviceIoControl.OutputBufferLength = Carrier->Header.Size;
    IoSetCompletionRoutine(Irp, KspCarrierReturned, Carrier, TRUE, TRUE, TRUE);
    IoCallDriver(Pin->Connection.Device, Irp);
}

static
VOID
NTAPI
KspSendDeferred(
    _In_ PVOID Context)
{
    PKSAV_REQUESTER Requester = ((PKSAV_PIN)Context)->Requester;
    PKSAV_CARRIER Carrier;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    while (!IsListEmpty(&Requester->Deferred))
    {
        Carrier = CONTAINING_RECORD(RemoveHeadList(&Requester->Deferred), KSAV_CARRIER, StateEntry);
        KeReleaseSpinLock(&Requester->Lock, OldIrql);
        KspCallPeer(Carrier);
        KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    }
    Requester->Working = FALSE;
    KspSetBusy(Requester, FALSE);
    KeReleaseSpinLock(&Requester->Lock, OldIrql);
}

/* A pin that is not of this driver probes the request, which it cannot do at dispatch level */
static
BOOLEAN
KspSend(
    _In_ PKSAV_CARRIER Carrier)
{
    PKSAV_PIN Pin = Carrier->Pin;
    PKSAV_REQUESTER Requester = Pin->Requester;
    BOOLEAN Defer, Start = FALSE;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    if (Requester->Stopping)
    {
        KeReleaseSpinLock(&Requester->Lock, OldIrql);
        return FALSE;
    }
    Carrier->Sent = TRUE;
    Carrier->CancelSent = FALSE;
    Defer = Pin->Connection.Pin == NULL && (OldIrql >= DISPATCH_LEVEL || Requester->Working);
    if (Defer)
    {
        InsertTailList(&Requester->Deferred, &Carrier->StateEntry);
        Start = !Requester->Working;
    }
    if (Start)
    {
        Requester->Working = TRUE;
        KspSetBusy(Requester, TRUE);
    }
    KeReleaseSpinLock(&Requester->Lock, OldIrql);
    if (Start)
        ExQueueWorkItem(&Requester->WorkItem, CriticalWorkQueue);
    if (!Defer)
        KspCallPeer(Carrier);
    return TRUE;
}

VOID
KspSendCarrier(
    _In_ PKSAV_PIN Pin,
    _In_ PVOID Context,
    _In_ NTSTATUS Status)
{
    PKSAV_CARRIER Carrier = Context;

    ASSERT(Carrier->Pin == Pin);
    DBG_UNREFERENCED_PARAMETER(Pin);
    if (!NT_SUCCESS(Status))
    {
        KspPark(Carrier);
        return;
    }
    if (Carrier->Pin->Public.DataFlow == KSPIN_DATAFLOW_IN)
        KspClearHeader(Carrier);
    if (!KspSend(Carrier))
        KspPark(Carrier);
}

/* What the other driver allocated to probe the request is freed here, because the I/O manager never sees the end of it */
static
VOID
KspCleanPacket(
    _In_ PKSAV_CARRIER Carrier)
{
    PIRP Irp = Carrier->Irp;
    PMDL Mdl, Next;

    if (Irp->MdlAddress != Carrier->Mdl)
    {
        for (Mdl = Irp->MdlAddress; Mdl != NULL; Mdl = Next)
        {
            Next = Mdl->Next;
            if ((Mdl->MdlFlags & MDL_PAGES_LOCKED) != 0)
                MmUnlockPages(Mdl);
            IoFreeMdl(Mdl);
        }
    }
    Irp->MdlAddress = NULL;
    if (Irp->AssociatedIrp.SystemBuffer != NULL && Irp->AssociatedIrp.SystemBuffer != &Carrier->Header)
    {
        if ((Irp->Flags & IRP_INPUT_OPERATION) != 0 && NT_SUCCESS(Irp->IoStatus.Status))
            RtlCopyMemory(&Carrier->Header, Irp->AssociatedIrp.SystemBuffer, Carrier->Header.Size);
        if ((Irp->Flags & IRP_DEALLOCATE_BUFFER) != 0)
            ExFreePool(Irp->AssociatedIrp.SystemBuffer);
    }
    Irp->AssociatedIrp.SystemBuffer = NULL;
}

static
VOID
KspReturnInjected(
    _In_ PKSAV_CARRIER Carrier,
    _In_ NTSTATUS Status)
{
    PKSAV_PIN Pin = Carrier->Pin;
    PKSAV_REQUESTER Requester = Pin->Requester;
    KIRQL OldIrql;

    Pin->FrameReturn(&Pin->Public, Carrier->Data, Carrier->Size, Carrier->ClientMdl, Carrier->Context, Status);
    KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    RemoveEntryList(&Carrier->ListEntry);
    KspSetBusy(Requester, FALSE);
    KeReleaseSpinLock(&Requester->Lock, OldIrql);
    KspDereferenceCarrier(Carrier);
}

/* Frames that the other pin refuses stay here until the next change of state, they would only be refused again */
static
NTSTATUS
NTAPI
KspCarrierReturned(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PKSAV_CARRIER Carrier = Context;
    PKSAV_PIN Pin = Carrier->Pin;
    NTSTATUS Status = Irp->IoStatus.Status;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    KspCleanPacket(Carrier);
    KeAcquireSpinLock(&Pin->Requester->Lock, &OldIrql);
    Carrier->Sent = FALSE;
    KeReleaseSpinLock(&Pin->Requester->Lock, OldIrql);
    if (Pin->IrpCompletion != NULL)
        Pin->IrpCompletion(&Pin->Public, Irp);
    if (Carrier->Injected)
    {
        KspReturnInjected(Carrier, Status);
        return STATUS_MORE_PROCESSING_REQUIRED;
    }

    if (Pin->Public.DataFlow == KSPIN_DATAFLOW_OUT)
        KspClearHeader(Carrier);
    Irp->MdlAddress = Carrier->Mdl;
    if (NT_SUCCESS(Status))
        Status = KspQueueFrames(Pin->Queue, Irp, Carrier, &Carrier->Header, Carrier->Header.Size);
    if (Status != STATUS_PENDING)
        KspPark(Carrier);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* An output pin begins with empty frames in its queue, an input pin asks the other one to fill them */
VOID
KspStartRequester(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_REQUESTER Requester = Pin->Requester;
    PKSAV_CARRIER Carrier;
    LIST_ENTRY Parked;
    NTSTATUS Status;
    KIRQL OldIrql;

    if (Pin->Public.ResetState == KSRESET_BEGIN)
        return;
    InitializeListHead(&Parked);
    KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    while (!IsListEmpty(&Requester->Parked))
    {
        InsertTailList(&Parked, RemoveHeadList(&Requester->Parked));
        KspSetBusy(Requester, TRUE);
    }
    KeReleaseSpinLock(&Requester->Lock, OldIrql);

    while (!IsListEmpty(&Parked))
    {
        Carrier = CONTAINING_RECORD(RemoveHeadList(&Parked), KSAV_CARRIER, StateEntry);
        KspClearHeader(Carrier);
        if (Pin->Public.DataFlow == KSPIN_DATAFLOW_IN)
        {
            KspSendCarrier(Pin, Carrier, STATUS_SUCCESS);
            continue;
        }
        Carrier->Irp->MdlAddress = Carrier->Mdl;
        Status = KspQueueFrames(Pin->Queue, Carrier->Irp, Carrier, &Carrier->Header, Carrier->Header.Size);
        if (Status != STATUS_PENDING)
            KspPark(Carrier);
    }
}

static
PKSAV_CARRIER
KspNextToCancel(
    _In_ PKSAV_REQUESTER Requester)
{
    PKSAV_CARRIER Carrier, Found = NULL;
    PLIST_ENTRY Current;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    for (Current = Requester->Carriers.Flink; Current != &Requester->Carriers && Found == NULL; Current = Current->Flink)
    {
        Carrier = CONTAINING_RECORD(Current, KSAV_CARRIER, ListEntry);
        if (!Carrier->Sent || Carrier->CancelSent)
            continue;
        Carrier->CancelSent = TRUE;
        InterlockedIncrement(&Carrier->References);
        Found = Carrier;
    }
    KeReleaseSpinLock(&Requester->Lock, OldIrql);
    return Found;
}

/* The other pin can be stopped after this one, so the frames it still has are called back */
VOID
KspStopRequester(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_REQUESTER Requester = Pin->Requester;
    PKSAV_CARRIER Carrier;
    KIRQL OldIrql;

    PAGED_CODE();
    KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    Requester->Stopping = TRUE;
    KeReleaseSpinLock(&Requester->Lock, OldIrql);
    KspFlushQueue(Pin->Queue, TRUE);
    while ((Carrier = KspNextToCancel(Requester)) != NULL)
    {
        IoCancelIrp(Carrier->Irp);
        KspDereferenceCarrier(Carrier);
    }
    KeWaitForSingleObject(&Requester->Idle, Executive, KernelMode, FALSE, NULL);

    KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    ASSERT(Requester->Busy == 0);
    KeReleaseSpinLock(&Requester->Lock, OldIrql);
    KspFreeCarriers(Pin);
    ASSERT(IsListEmpty(&Requester->Carriers));
    Requester->AllocatorFile = NULL;
}

static
NTSTATUS
KspInject(
    _In_ PKSPIN Public,
    _In_opt_ PVOID Data,
    _In_ ULONG Size,
    _In_opt_ PMDL Mdl,
    _In_opt_ PKSSTREAM_HEADER Header,
    _In_opt_ PVOID Context)
{
    PKSAV_PIN Pin = KspPin(Public);
    PKSAV_REQUESTER Requester = Pin->Requester;
    ULONG HeaderSize = KspHeaderSize(KspPin(Public));
    PKSAV_CARRIER Carrier;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Requester == NULL || Pin->FrameReturn == NULL || Public->DataFlow != KSPIN_DATAFLOW_OUT)
        return STATUS_INVALID_DEVICE_REQUEST;
    Carrier = KspAllocateCarrier(Pin);
    if (Carrier == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Carrier->Injected = TRUE;
    Carrier->ClientMdl = Carrier->Mdl = Mdl;
    Carrier->Data = Data;
    Carrier->Size = Size;
    Carrier->Context = Context;
    if (Mdl == NULL && Size != 0)
    {
        Carrier->Mdl = IoAllocateMdl(Data, Size, FALSE, FALSE, NULL);
        if (Carrier->Mdl == NULL)
        {
            KspDereferenceCarrier(Carrier);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        MmBuildMdlForNonPagedPool(Carrier->Mdl);
    }
    if (Header != NULL)
        RtlCopyMemory(&Carrier->Header, Header, min(Header->Size, HeaderSize));
    Carrier->Header.Size = HeaderSize;
    Carrier->Header.Data = Mdl != NULL ? MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute) : Data;
    Carrier->Header.FrameExtent = Mdl != NULL ? MmGetMdlByteCount(Mdl) : Size;
    if (Header == NULL)
        Carrier->Header.DataUsed = Carrier->Header.FrameExtent;

    KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    InsertTailList(&Requester->Carriers, &Carrier->ListEntry);
    KspSetBusy(Requester, TRUE);
    KeReleaseSpinLock(&Requester->Lock, OldIrql);
    if (KspSend(Carrier))
        return STATUS_SUCCESS;

    KeAcquireSpinLock(&Requester->Lock, &OldIrql);
    RemoveEntryList(&Carrier->ListEntry);
    KspSetBusy(Requester, FALSE);
    KeReleaseSpinLock(&Requester->Lock, OldIrql);
    KspDereferenceCarrier(Carrier);

    /* The owner of the frame gets it back in the same way as behind the circuit */
    Pin->FrameReturn(Public, Data, Size, Mdl, Context, STATUS_DEVICE_NOT_READY);
    return STATUS_DEVICE_NOT_READY;
}

NTSTATUS
NTAPI
KsPinSubmitFrame(
    _In_ PKSPIN Pin,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_opt_ ULONG Size,
    _In_opt_ PKSSTREAM_HEADER StreamHeader,
    _In_opt_ PVOID Context)
{
    ASSERT((Data == NULL) == (Size == 0));
    return KspInject(Pin, Data, Size, NULL, StreamHeader, Context);
}

NTSTATUS
NTAPI
KsPinSubmitFrameMdl(
    _In_ PKSPIN Pin,
    _In_opt_ PMDL Mdl,
    _In_opt_ PKSSTREAM_HEADER StreamHeader,
    _In_opt_ PVOID Context)
{
    return KspInject(Pin, NULL, 0, Mdl, StreamHeader, Context);
}
