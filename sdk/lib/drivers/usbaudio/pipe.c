/*
 * PROJECT:     LiberNT USB Audio Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Streams to and from a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <usbioctl.h>
#include <usbaudio/usbaudio.h>

#define CLASS1_SET_CUR 0x01
#define ENDPOINT_FREQUENCY 0x01
#define CLOCK_FREQUENCY 0x01

/* Microframes or frames that the host controller has in a second */
#define HIGH_SPEED_PACKETS 8000
#define FULL_SPEED_PACKETS 1000

static
NTSTATUS
NTAPI
FeedbackDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context);

static
USBD_PIPE_HANDLE *
EndpointHandle(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Address)
{
    return &Device->Endpoints[(Address & USB_ENDPOINT_ADDRESS_MASK) + (USB_ENDPOINT_DIRECTION_IN(Address) ? 16 : 0)];
}

static
PUA_INTERFACE
FindInterface(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Number)
{
    ULONG i;

    for (i = 0; i < Device->InterfaceCount; i++)
    {
        if (Device->Interfaces[i].Number == Number)
            return &Device->Interfaces[i];
    }
    return NULL;
}

static
NTSTATUS
NTAPI
SelectDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
PrepareIrp(
    _Inout_ PIRP Irp,
    _In_ PURB Urb,
    _In_ PIO_COMPLETION_ROUTINE Routine,
    _In_ PVOID Context)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(Irp);

    Next->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Next->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    Next->Parameters.Others.Argument1 = Urb;
    IoSetCompletionRoutine(Irp, Routine, Context, TRUE, TRUE, TRUE);
}

static
NTSTATUS
SendAndWait(
    _In_ PUA_DEVICE Device,
    _Inout_ PURB Urb)
{
    NTSTATUS Status;
    KEVENT Done;
    PIRP Irp;

    if (ReadAcquire(&Device->Gone))
        return STATUS_NO_SUCH_DEVICE;
    Irp = IoAllocateIrp(Device->Lower->StackSize, FALSE);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeInitializeEvent(&Done, NotificationEvent, FALSE);
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    PrepareIrp(Irp, Urb, SelectDone, &Done);
    Status = IoCallDriver(Device->Lower, Irp);
    if (Status == STATUS_PENDING)
        KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
    Status = Irp->IoStatus.Status;
    IoFreeIrp(Irp);
    if (NT_SUCCESS(Status) && !USBD_SUCCESS(Urb->UrbHeader.Status))
        Status = STATUS_UNSUCCESSFUL;
    return Status;
}

/* Selects an alternate setting and notes the handles of its endpoints */
static
NTSTATUS
SelectSetting(
    _In_ PUA_DEVICE Device,
    _In_ PUA_INTERFACE Interface,
    _In_ UCHAR Alternate)
{
    PUSB_INTERFACE_DESCRIPTOR Descriptor;
    USHORT Size;
    NTSTATUS Status;
    ULONG i;
    PURB Urb;

    Descriptor = USBD_ParseConfigurationDescriptorEx(Device->Configuration, Device->Configuration, Interface->Number, Alternate, -1, -1, -1);
    if (Descriptor == NULL)
        return STATUS_INVALID_PARAMETER;
    Size = GET_SELECT_INTERFACE_REQUEST_SIZE(Descriptor->bNumEndpoints);
    Urb = ExAllocatePoolZero(NonPagedPoolNx, Size, UA_TAG);
    if (Urb == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    UsbBuildSelectInterfaceRequest(Urb, Size, Device->ConfigurationHandle, Interface->Number, Alternate);
    Urb->UrbSelectInterface.Interface.Length = GET_USBD_INTERFACE_SIZE(Descriptor->bNumEndpoints);
    Urb->UrbSelectInterface.Interface.NumberOfPipes = Descriptor->bNumEndpoints;
    for (i = 0; i < Descriptor->bNumEndpoints; i++)
        Urb->UrbSelectInterface.Interface.Pipes[i].MaximumTransferSize = USBD_DEFAULT_MAXIMUM_TRANSFER_SIZE;
    Status = SendAndWait(Device, Urb);
    if (NT_SUCCESS(Status))
    {
        Interface->Alternate = Alternate;
        Interface->Handle = Urb->UrbSelectInterface.Interface.InterfaceHandle;
        for (i = 0; i < Urb->UrbSelectInterface.Interface.NumberOfPipes; i++)
            *EndpointHandle(Device, Urb->UrbSelectInterface.Interface.Pipes[i].EndpointAddress) = Urb->UrbSelectInterface.Interface.Pipes[i].PipeHandle;
    }
    ExFreePoolWithTag(Urb, UA_TAG);
    return Status;
}

static
NTSTATUS
SetRate(
    _In_ PUA_DEVICE Device,
    _In_ const UA_SETTING *Setting,
    _In_ ULONG Rate)
{
    UCHAR Data[3] = { (UCHAR)Rate, (UCHAR)(Rate >> 8), (UCHAR)(Rate >> 16) };
    PUA_ENTITY Terminal, Clock;
    LONG Current = 0;

    if (Device->Function->Class != 2)
    {
        /* A device without this control has one rate per setting */
        if (!Setting->RateControl)
            return STATUS_SUCCESS;
        return UaRequest(Device, UA_RECIPIENT_ENDPOINT, CLASS1_SET_CUR, ENDPOINT_FREQUENCY << 8, Setting->Endpoint, Data, sizeof(Data), NULL);
    }

    Terminal = UaFindEntity(Device->Function, Setting->Terminal);
    Clock = Terminal != NULL ? UaFindClock(Device, Terminal->Clock) : NULL;
    if (Clock == NULL)
        return STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(UaGetControl(Device, Clock->Id, CLOCK_FREQUENCY, 0, 4, &Current)) && (ULONG)Current == Rate)
        return STATUS_SUCCESS;
    return UaSetControl(Device, Clock->Id, CLOCK_FREQUENCY, 0, 4, (LONG)Rate);
}

static
VOID
FreeTransfer(
    _Inout_ PUA_TRANSFER Transfer)
{
    ASSERT(!Transfer->Busy);
    if (Transfer->Irp != NULL)
        IoFreeIrp(Transfer->Irp);
    if (Transfer->Urb != NULL)
        ExFreePoolWithTag(Transfer->Urb, UA_TAG);
    if (Transfer->Buffer != NULL)
        ExFreePoolWithTag(Transfer->Buffer, UA_TAG);
    RtlZeroMemory(Transfer, sizeof(*Transfer));
}

static
NTSTATUS
AllocateTransfer(
    _In_ PUA_PIPE Pipe,
    _Out_ PUA_TRANSFER Transfer,
    _In_ ULONG Packets,
    _In_ ULONG PacketBytes)
{
    RtlZeroMemory(Transfer, sizeof(*Transfer));
    InitializeListHead(&Transfer->Link);
    Transfer->Pipe = Pipe;
    Transfer->Irp = IoAllocateIrp(Pipe->Device->Lower->StackSize, FALSE);
    Transfer->Urb = ExAllocatePoolZero(NonPagedPoolNx, Pipe->Setting != NULL ? GET_ISO_URB_SIZE(Packets) : sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER), UA_TAG);
    Transfer->Buffer = ExAllocatePoolZero(NonPagedPoolNx, Packets * PacketBytes, UA_TAG);
    if (Transfer->Irp == NULL || Transfer->Urb == NULL || Transfer->Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Pipe->Setting != NULL)
        Transfer->Urb->UrbIsochronousTransfer.NumberOfPackets = Packets;
    return STATUS_SUCCESS;
}

static
VOID
BuildTransfer(
    _Inout_ PUA_TRANSFER Transfer,
    _In_ USBD_PIPE_HANDLE Handle,
    _In_ BOOLEAN Input,
    _In_ ULONG Length)
{
    struct _URB_ISOCH_TRANSFER *Urb = &Transfer->Urb->UrbIsochronousTransfer;

    Urb->Hdr.Length = (USHORT)GET_ISO_URB_SIZE(Urb->NumberOfPackets);
    Urb->Hdr.Function = URB_FUNCTION_ISOCH_TRANSFER;
    Urb->Hdr.Status = 0;
    Urb->PipeHandle = Handle;
    Urb->TransferFlags = USBD_START_ISO_TRANSFER_ASAP | (Input ? USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK : USBD_TRANSFER_DIRECTION_OUT);
    Urb->TransferBufferLength = Length;
    Urb->TransferBuffer = Transfer->Buffer;
    Urb->TransferBufferMDL = NULL;
    Urb->UrbLink = NULL;
    Urb->StartFrame = 0;
    Urb->ErrorCount = 0;
}

/* Counts a transfer that goes out; none does any more once the pipe is stopping */
static
BOOLEAN
Begin(
    _Inout_ PUA_PIPE Pipe,
    _Inout_ PUA_TRANSFER Transfer)
{
    KIRQL OldIrql;
    BOOLEAN Go;

    KeAcquireSpinLock(&Pipe->Lock, &OldIrql);
    Go = !Pipe->Stopping && !ReadAcquire(&Pipe->Device->Gone);
    if (Go)
    {
        ASSERT(!Transfer->Busy);
        ASSERT(Pipe->Pending >= 0);
        Transfer->Busy = TRUE;
        if (Pipe->Pending++ == 0)
            KeClearEvent(&Pipe->Idle);
    }
    KeReleaseSpinLock(&Pipe->Lock, OldIrql);
    return Go;
}

static
VOID
End(
    _Inout_ PUA_PIPE Pipe)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Pipe->Lock, &OldIrql);
    ASSERT(Pipe->Pending > 0);

    /* The pipe may be freed as soon as the stop routine sees the event, which the lock delays until this routine has left the pipe */
    if (--Pipe->Pending == 0)
        KeSetEvent(&Pipe->Idle, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&Pipe->Lock, OldIrql);
}

/* Moves the packets of an input transfer together and counts their bytes */
static
VOID
JoinPackets(
    _Inout_ PUA_TRANSFER Transfer)
{
    struct _URB_ISOCH_TRANSFER *Urb = &Transfer->Urb->UrbIsochronousTransfer;
    const ULONG Size = Transfer->Pipe->Setting->MaximumPacket, FrameBytes = Transfer->Pipe->Pace.FrameBytes;
    ULONG i, Length;

    Transfer->Bytes = 0;
    for (i = 0; i < Urb->NumberOfPackets; i++)
    {
        if (!USBD_SUCCESS(Urb->IsoPacket[i].Status))
            continue;
        Length = min(Urb->IsoPacket[i].Length, Size);
        Length -= Length % FrameBytes;
        if (Transfer->Bytes != i * Size)
            RtlMoveMemory(Transfer->Buffer + Transfer->Bytes, Transfer->Buffer + i * Size, Length);
        Transfer->Bytes += Length;
    }
}

/* The frames of the transfer were over before the host controller got it, which says nothing about the device */
static
BOOLEAN
IsLate(
    _In_ const struct _URB_ISOCH_TRANSFER *Urb)
{
    ULONG i;

    if (Urb->Hdr.Status != USBD_STATUS_ISOCH_REQUEST_FAILED)
        return FALSE;
    for (i = 0; i < Urb->NumberOfPackets; i++)
    {
        if (Urb->IsoPacket[i].Status != USBD_STATUS_ISO_NOT_ACCESSED_LATE && Urb->IsoPacket[i].Status != USBD_STATUS_ISO_NA_LATE_USBPORT)
            return FALSE;
    }
    return TRUE;
}

static
NTSTATUS
NTAPI
TransferDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PUA_TRANSFER Transfer = Context;
    PUA_PIPE Pipe = Transfer->Pipe;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(Transfer->Irp == Irp);
    ASSERT(Transfer->Busy);
    Transfer->Status = Irp->IoStatus.Status;
    if (NT_SUCCESS(Transfer->Status) && !USBD_SUCCESS(Transfer->Urb->UrbHeader.Status))
        Transfer->Status = STATUS_UNSUCCESSFUL;
    if (!NT_SUCCESS(Transfer->Status))
    {
        Transfer->Bytes = 0;
        if (Pipe->Cable == NULL && IsLate(&Transfer->Urb->UrbIsochronousTransfer))
            Transfer->Status = STATUS_SUCCESS;
    }
    else if (Pipe->Cable != NULL)
        Transfer->Bytes = min(Transfer->Bytes, Transfer->Urb->UrbBulkOrInterruptTransfer.TransferBufferLength);
    else if (Pipe->Input)
        JoinPackets(Transfer);
    Transfer->Busy = FALSE;
    Pipe->Completed(Pipe->Context, Transfer);
    End(Pipe);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

VOID
UaPrepareTransfer(
    _Inout_ PUA_TRANSFER Transfer)
{
    struct _URB_ISOCH_TRANSFER *Urb = &Transfer->Urb->UrbIsochronousTransfer;
    PUA_PIPE Pipe = Transfer->Pipe;
    ULONG i, Offset = 0;
    KIRQL OldIrql;

    ASSERT(Pipe->Setting != NULL);
    ASSERT(!Pipe->Input);
    ASSERT(!Transfer->Busy);
    KeAcquireSpinLock(&Pipe->Lock, &OldIrql);
    for (i = 0; i < Urb->NumberOfPackets; i++)
    {
        Urb->IsoPacket[i].Offset = Offset;
        Urb->IsoPacket[i].Length = 0;
        Urb->IsoPacket[i].Status = 0;
        Offset += UaPaceNext(&Pipe->Pace) * Pipe->Pace.FrameBytes;
    }
    KeReleaseSpinLock(&Pipe->Lock, OldIrql);
    ASSERT(Offset <= Urb->NumberOfPackets * Pipe->Setting->MaximumPacket);
    Transfer->Bytes = Offset;
}

/* An input transfer asks for full packets */
static
VOID
BuildInput(
    _Inout_ PUA_TRANSFER Transfer)
{
    struct _URB_ISOCH_TRANSFER *Urb = &Transfer->Urb->UrbIsochronousTransfer;
    const ULONG Size = Transfer->Pipe->Setting->MaximumPacket;
    ULONG i;

    Transfer->Bytes = Urb->NumberOfPackets * Size;
    for (i = 0; i < Urb->NumberOfPackets; i++)
    {
        Urb->IsoPacket[i].Offset = i * Size;
        Urb->IsoPacket[i].Length = 0;
        Urb->IsoPacket[i].Status = 0;
    }
}

BOOLEAN
UaSubmitTransfer(
    _Inout_ PUA_TRANSFER Transfer)
{
    PUA_PIPE Pipe = Transfer->Pipe;

    if (!Begin(Pipe, Transfer))
        return FALSE;
    if (Pipe->Cable != NULL)
    {
        if (Pipe->Input)
            Transfer->Bytes = Pipe->Cable->MaximumPacket;
        UsbBuildInterruptOrBulkTransferRequest(Transfer->Urb, sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER), Pipe->Data, Transfer->Buffer, NULL, Transfer->Bytes,
                                               Pipe->Input ? USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK : USBD_TRANSFER_DIRECTION_OUT, NULL);
    }
    else
    {
        if (Pipe->Input)
            BuildInput(Transfer);
        BuildTransfer(Transfer, Pipe->Data, Pipe->Input, Transfer->Bytes);
    }
    IoReuseIrp(Transfer->Irp, STATUS_NOT_SUPPORTED);
    PrepareIrp(Transfer->Irp, Transfer->Urb, TransferDone, Transfer);
    IoCallDriver(Pipe->Device->Lower, Transfer->Irp);
    return TRUE;
}

static
VOID
SubmitFeedback(
    _Inout_ PUA_PIPE Pipe)
{
    PUA_TRANSFER Transfer = &Pipe->Feedback;
    struct _URB_ISOCH_TRANSFER *Urb;
    ULONG i;

    if (Transfer->Irp == NULL || !Begin(Pipe, Transfer))
        return;
    Urb = &Transfer->Urb->UrbIsochronousTransfer;
    for (i = 0; i < Urb->NumberOfPackets; i++)
    {
        Urb->IsoPacket[i].Offset = i * Pipe->Setting->FeedbackPacket;
        Urb->IsoPacket[i].Length = 0;
        Urb->IsoPacket[i].Status = 0;
    }
    BuildTransfer(Transfer, Pipe->FeedbackPipe, TRUE, Urb->NumberOfPackets * Pipe->Setting->FeedbackPacket);
    IoReuseIrp(Transfer->Irp, STATUS_NOT_SUPPORTED);
    PrepareIrp(Transfer->Irp, Transfer->Urb, FeedbackDone, Transfer);
    IoCallDriver(Pipe->Device->Lower, Transfer->Irp);
}

static
NTSTATUS
NTAPI
FeedbackDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PUA_TRANSFER Transfer = Context;
    struct _URB_ISOCH_TRANSFER *Urb = &Transfer->Urb->UrbIsochronousTransfer;
    PUA_PIPE Pipe = Transfer->Pipe;
    BOOLEAN Again;
    KIRQL OldIrql;
    ULONG i, Length;

    UNREFERENCED_PARAMETER(DeviceObject);
    Again = (NT_SUCCESS(Irp->IoStatus.Status) && USBD_SUCCESS(Urb->Hdr.Status)) || IsLate(Urb);
    if (Again)
    {
        KeAcquireSpinLock(&Pipe->Lock, &OldIrql);
        for (i = 0; i < Urb->NumberOfPackets; i++)
        {
            Length = min(Urb->IsoPacket[i].Length, Pipe->Setting->FeedbackPacket);
            if (USBD_SUCCESS(Urb->IsoPacket[i].Status) && Length != 0)
                UaPaceFeedback(&Pipe->Pace, Transfer->Buffer + i * Pipe->Setting->FeedbackPacket, Length);
        }
        KeReleaseSpinLock(&Pipe->Lock, OldIrql);
    }
    Transfer->Busy = FALSE;

    /* Without feedback the nominal rate goes on */
    if (Again)
        SubmitFeedback(Pipe);
    End(Pipe);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

VOID
UaStopPipe(
    _Inout_ PUA_PIPE Pipe,
    _In_ BOOLEAN Cancel)
{
    KIRQL OldIrql;
    ULONG i;

    PAGED_CODE();
    KeAcquireSpinLock(&Pipe->Lock, &OldIrql);
    Pipe->Stopping = TRUE;
    KeReleaseSpinLock(&Pipe->Lock, OldIrql);

    /* No transfer starts any more. One that is about to start may miss its cancellation; it comes back by itself when its frames are over */
    for (i = 0; i < Pipe->TransferCount && Cancel; i++)
        IoCancelIrp(Pipe->Transfers[i].Irp);
    if (Pipe->Feedback.Irp != NULL)
        IoCancelIrp(Pipe->Feedback.Irp);
    KeWaitForSingleObject(&Pipe->Idle, Executive, KernelMode, FALSE, NULL);

    /* The routine that set the event still holds the lock */
    KeAcquireSpinLock(&Pipe->Lock, &OldIrql);
    ASSERT(Pipe->Pending == 0);
    KeReleaseSpinLock(&Pipe->Lock, OldIrql);
}

VOID
UaStartPipe(
    _Inout_ PUA_PIPE Pipe)
{
    KIRQL OldIrql;

    PAGED_CODE();
    KeAcquireSpinLock(&Pipe->Lock, &OldIrql);
    ASSERT(Pipe->Pending == 0);
    Pipe->Stopping = FALSE;
    Pipe->Pace.Owed = 0;
    Pipe->Pace.Feedback = 0;
    KeReleaseSpinLock(&Pipe->Lock, OldIrql);
    SubmitFeedback(Pipe);
}

static
VOID
FreePipe(
    _In_ PUA_PIPE Pipe)
{
    ULONG i;

    for (i = 0; i < Pipe->TransferCount; i++)
        FreeTransfer(&Pipe->Transfers[i]);
    FreeTransfer(&Pipe->Feedback);
    ExFreePoolWithTag(Pipe, UA_TAG);
}

/* Packets that the endpoint takes in a second */
static
ULONG
PacketsPerSecond(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Interval)
{
    ULONG Packets = Device->HighSpeed ? HIGH_SPEED_PACKETS : FULL_SPEED_PACKETS;

    return Packets >> (min(max(Interval, 1), 16) - 1);
}

BOOLEAN
UaSettingCarries(
    _In_ PUA_DEVICE Device,
    _In_ const UA_SETTING *Setting,
    _In_ ULONG Rate)
{
    const ULONG Packets = PacketsPerSecond(Device, Setting->Interval);
    UA_PACE Pace;

    return Packets >= 1000 && NT_SUCCESS(UaPaceStart(&Pace, Rate, Packets, (ULONG)Setting->Channels * Setting->ContainerBytes, Setting->MaximumPacket));
}

NTSTATUS
UaOpenPipe(
    _In_ PUA_DEVICE Device,
    _In_ const UA_SETTING *Setting,
    _In_ ULONG Rate,
    _In_ ULONG TransferCount,
    _In_ ULONG Milliseconds,
    _In_ UA_COMPLETED *Completed,
    _In_ PVOID Context,
    _Outptr_ PUA_PIPE *Pipe)
{
    const ULONG Packets = PacketsPerSecond(Device, Setting->Interval);
    PUA_INTERFACE Interface;
    ULONG i, Feedback;
    NTSTATUS Status;
    PUA_PIPE New;

    PAGED_CODE();
    ASSERT(TransferCount != 0 && TransferCount <= UA_MAXIMUM_TRANSFERS);
    *Pipe = NULL;
    Interface = FindInterface(Device, Setting->Interface);

    /* Each transfer must fill whole frames of the bus */
    if (Interface == NULL || Packets < 1000)
        return STATUS_NOT_SUPPORTED;
    New = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*New), UA_TAG);
    if (New == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    New->Device = Device;
    New->Setting = Setting;
    New->Input = Setting->Input;
    New->Completed = Completed;
    New->Context = Context;
    New->Stopping = TRUE;
    New->TransferCount = TransferCount;
    New->PacketsPerTransfer = Packets / 1000 * Milliseconds;
    New->NominalBytes = Rate * Milliseconds / 1000 * Setting->Channels * Setting->ContainerBytes;
    KeInitializeSpinLock(&New->Lock);
    KeInitializeEvent(&New->Idle, NotificationEvent, TRUE);
    Status = UaPaceStart(&New->Pace, Rate, Packets, (ULONG)Setting->Channels * Setting->ContainerBytes, Setting->MaximumPacket);
    for (i = 0; i < TransferCount && NT_SUCCESS(Status); i++)
        Status = AllocateTransfer(New, &New->Transfers[i], New->PacketsPerTransfer, Setting->MaximumPacket);
    if (NT_SUCCESS(Status) && Setting->FeedbackEndpoint != 0 && Setting->FeedbackPacket >= 3)
    {
        Feedback = PacketsPerSecond(Device, Device->HighSpeed ? Setting->FeedbackInterval : 1);
        Status = AllocateTransfer(New, &New->Feedback, max(Feedback / 1000, 1), Setting->FeedbackPacket);
    }
    if (!NT_SUCCESS(Status))
    {
        FreePipe(New);
        return Status;
    }

    /* Some devices take the rate only with the setting selected, others only before; the first order is the one of the specification */
    KeWaitForSingleObject(&Device->Mutex, Executive, KernelMode, FALSE, NULL);
    Status = Interface->Alternate == 0 ? SelectSetting(Device, Interface, Setting->Alternate) : STATUS_DEVICE_BUSY;
    if (NT_SUCCESS(Status))
    {
        Status = SetRate(Device, Setting, Rate);
        if (!NT_SUCCESS(Status))
            SelectSetting(Device, Interface, 0);
    }
    KeReleaseMutex(&Device->Mutex, FALSE);
    if (!NT_SUCCESS(Status))
    {
        FreePipe(New);
        return Status;
    }
    New->Data = *EndpointHandle(Device, Setting->Endpoint);
    if (Setting->FeedbackEndpoint != 0)
        New->FeedbackPipe = *EndpointHandle(Device, Setting->FeedbackEndpoint);
    if (New->FeedbackPipe == NULL)
        FreeTransfer(&New->Feedback);
    *Pipe = New;
    return STATUS_SUCCESS;
}

NTSTATUS
UaOpenCable(
    _In_ PUA_DEVICE Device,
    _In_ const UA_CABLE *Cable,
    _In_ ULONG TransferCount,
    _In_ UA_COMPLETED *Completed,
    _In_ PVOID Context,
    _Outptr_ PUA_PIPE *Pipe)
{
    PUA_INTERFACE Interface = FindInterface(Device, Cable->Interface);
    NTSTATUS Status = STATUS_SUCCESS;
    PUA_PIPE New;
    ULONG i;

    PAGED_CODE();
    ASSERT(TransferCount != 0 && TransferCount <= UA_MAXIMUM_TRANSFERS);
    *Pipe = NULL;
    if (Interface == NULL || Cable->MaximumPacket < UA_EVENT_BYTES)
        return STATUS_NOT_SUPPORTED;
    New = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*New), UA_TAG);
    if (New == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    New->Device = Device;
    New->Cable = Cable;
    New->Input = Cable->Input;
    New->Completed = Completed;
    New->Context = Context;
    New->Stopping = TRUE;
    New->TransferCount = TransferCount;
    New->NominalBytes = Cable->MaximumPacket;
    KeInitializeSpinLock(&New->Lock);
    KeInitializeEvent(&New->Idle, NotificationEvent, TRUE);
    for (i = 0; i < TransferCount && NT_SUCCESS(Status); i++)
        Status = AllocateTransfer(New, &New->Transfers[i], 1, Cable->MaximumPacket);

    /* All cables of an interface share its setting, which stays selected */
    if (NT_SUCCESS(Status))
    {
        KeWaitForSingleObject(&Device->Mutex, Executive, KernelMode, FALSE, NULL);
        if (Interface->Alternate != Cable->Alternate)
            Status = SelectSetting(Device, Interface, Cable->Alternate);
        KeReleaseMutex(&Device->Mutex, FALSE);
    }
    if (NT_SUCCESS(Status))
    {
        New->Data = *EndpointHandle(Device, Cable->Endpoint);
        if (New->Data == NULL)
            Status = STATUS_INVALID_PARAMETER;
    }
    if (!NT_SUCCESS(Status))
    {
        FreePipe(New);
        return Status;
    }
    *Pipe = New;
    return STATUS_SUCCESS;
}

VOID
UaClosePipe(
    _In_ PUA_PIPE Pipe)
{
    PUA_DEVICE Device = Pipe->Device;
    PUA_INTERFACE Interface;

    PAGED_CODE();
    UaStopPipe(Pipe, TRUE);
    if (Pipe->Cable != NULL)
    {
        FreePipe(Pipe);
        return;
    }
    Interface = FindInterface(Device, Pipe->Setting->Interface);
    KeWaitForSingleObject(&Device->Mutex, Executive, KernelMode, FALSE, NULL);
    ASSERT(Interface != NULL);

    /* A device that is gone, or has been configured again, has no bandwidth to give back */
    if (Interface->Alternate == Pipe->Setting->Alternate)
    {
        SelectSetting(Device, Interface, 0);
        Interface->Alternate = 0;
    }
    KeReleaseMutex(&Device->Mutex, FALSE);
    FreePipe(Pipe);
}
