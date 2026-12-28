/*
 * PROJECT:     LiberNT USB Audio Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests to a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <usb.h>
#include <usbioctl.h>
#include <initguid.h>
#include <usbbusif.h>
#include <usbaudio/usbaudio.h>

/* A device has five seconds for a request (USB 2.0, 9.2.6.1) */
#define REQUEST_TIMEOUT (-5 * 10 * 1000 * 1000LL)
#define LARGEST_CONFIGURATION 0xFFFF

/* Class requests */
#define CLASS1_SET_CUR 0x01
#define CLASS1_GET_CUR 0x81
#define CLASS1_GET_MIN 0x82
#define CLASS1_GET_MAX 0x83
#define CLASS1_GET_RES 0x84
#define CLASS2_CUR 0x01
#define CLASS2_RANGE 0x02
#define CLOCK_FREQUENCY 0x01
#define CLOCK_SELECTION 0x01

/* A request block with the data behind it */
typedef struct _CLASS_REQUEST
{
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST Urb;
    DECLSPEC_ALIGN(8) UCHAR Data[ANYSIZE_ARRAY];
} CLASS_REQUEST, *PCLASS_REQUEST;

static
NTSTATUS
NTAPI
RequestDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* Sends a request block and waits; one that takes too long is cancelled */
static
NTSTATUS
SendUrb(
    _In_ PUA_DEVICE Device,
    _Inout_ PURB Urb)
{
    LARGE_INTEGER Timeout;
    PIO_STACK_LOCATION Next;
    NTSTATUS Status;
    KEVENT Done;
    PIRP Irp;

    PAGED_CODE();
    if (ReadAcquire(&Device->Gone))
        return STATUS_NO_SUCH_DEVICE;
    Irp = IoAllocateIrp(Device->Lower->StackSize, FALSE);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeInitializeEvent(&Done, NotificationEvent, FALSE);
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Next = IoGetNextIrpStackLocation(Irp);
    Next->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Next->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    Next->Parameters.Others.Argument1 = Urb;
    IoSetCompletionRoutine(Irp, RequestDone, &Done, TRUE, TRUE, TRUE);
    Status = IoCallDriver(Device->Lower, Irp);
    if (Status == STATUS_PENDING)
    {
        Timeout.QuadPart = REQUEST_TIMEOUT;
        if (KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, &Timeout) == STATUS_TIMEOUT)
        {
            IoCancelIrp(Irp);
            KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
        }
    }
    Status = Irp->IoStatus.Status;
    IoFreeIrp(Irp);
    if (NT_SUCCESS(Status) && !USBD_SUCCESS(Urb->UrbHeader.Status))
        Status = STATUS_UNSUCCESSFUL;
    return Status;
}

static
NTSTATUS
GetDescriptor(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Type,
    _In_ UCHAR Index,
    _In_ USHORT Language,
    _Out_writes_bytes_to_(Length, *Returned) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Returned)
{
    NTSTATUS Status;
    PURB Urb;

    *Returned = 0;
    Urb = ExAllocatePoolZero(NonPagedPoolNx, sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST), UA_TAG);
    if (Urb == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    UsbBuildGetDescriptorRequest(Urb, sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST), Type, Index, Language, Buffer, NULL, Length, NULL);
    Status = SendUrb(Device, Urb);
    if (NT_SUCCESS(Status))
        *Returned = min(Urb->UrbControlDescriptorRequest.TransferBufferLength, Length);
    ExFreePoolWithTag(Urb, UA_TAG);
    return Status;
}

NTSTATUS
UaRequest(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Recipient,
    _In_ UCHAR Request,
    _In_ USHORT Value,
    _In_ USHORT Index,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ USHORT Length,
    _Out_opt_ PULONG Returned)
{
    const ULONG Flags = (Recipient & UA_INPUT) ? USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK : 0;
    const USHORT Function = (Recipient & ~UA_INPUT) == UA_RECIPIENT_ENDPOINT ? URB_FUNCTION_CLASS_ENDPOINT : URB_FUNCTION_CLASS_INTERFACE;
    PCLASS_REQUEST Block;
    NTSTATUS Status;
    PURB Urb;

    PAGED_CODE();
    if (Returned != NULL)
        *Returned = 0;

    /* The buffer of the caller may be gone before a device that does not answer lets go of it, and it may be on a stack */
    Block = ExAllocatePoolZero(NonPagedPoolNx, FIELD_OFFSET(CLASS_REQUEST, Data) + Length, UA_TAG);
    if (Block == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (!(Recipient & UA_INPUT))
        RtlCopyMemory(Block->Data, Buffer, Length);
    Urb = (PURB)&Block->Urb;
    UsbBuildVendorRequest(Urb, Function, sizeof(Block->Urb), Flags, 0, Request, Value, Index, Block->Data, NULL, Length, NULL);
    Status = SendUrb(Device, Urb);
    if (NT_SUCCESS(Status) && (Recipient & UA_INPUT))
    {
        Length = (USHORT)min(Length, Block->Urb.TransferBufferLength);
        RtlCopyMemory(Buffer, Block->Data, Length);
        if (Returned != NULL)
            *Returned = Length;
    }
    ExFreePoolWithTag(Block, UA_TAG);
    return Status;
}

NTSTATUS
UaReadString(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Index,
    _Out_writes_z_(Count) PWCHAR Text,
    _In_ ULONG Count)
{
    DECLSPEC_ALIGN(2) UCHAR Buffer[MAXIMUM_USB_STRING_LENGTH + 1];
    PUSB_STRING_DESCRIPTOR Descriptor = (PUSB_STRING_DESCRIPTOR)Buffer;
    ULONG Returned, Length;
    USHORT Language = 0x0409;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Count != 0);
    Text[0] = UNICODE_NULL;
    if (Index == 0)
        return STATUS_NOT_FOUND;
    Status = GetDescriptor(Device, USB_STRING_DESCRIPTOR_TYPE, 0, 0, Buffer, sizeof(Buffer), &Returned);
    if (NT_SUCCESS(Status) && Returned >= 4)
        Language = Descriptor->bString[0];
    Status = GetDescriptor(Device, USB_STRING_DESCRIPTOR_TYPE, Index, Language, Buffer, sizeof(Buffer), &Returned);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Returned < 2 || Descriptor->bLength < 2)
        return STATUS_INVALID_PARAMETER;
    Length = min(min(Returned, Descriptor->bLength) - 2, (Count - 1) * sizeof(WCHAR)) / sizeof(WCHAR);
    RtlCopyMemory(Text, Descriptor->bString, Length * sizeof(WCHAR));
    Text[Length] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

/* Asks the bus driver how fast the device is connected; one that does not know is a full speed device */
static
BOOLEAN
IsHighSpeed(
    _In_ PUA_DEVICE Device)
{
    USB_BUS_INTERFACE_USBDI_V1 Interface;
    PIO_STACK_LOCATION Next;
    BOOLEAN High = FALSE;
    NTSTATUS Status;
    KEVENT Done;
    PIRP Irp;

    Irp = IoAllocateIrp(Device->Lower->StackSize, FALSE);
    if (Irp == NULL)
        return FALSE;
    RtlZeroMemory(&Interface, sizeof(Interface));
    KeInitializeEvent(&Done, NotificationEvent, FALSE);
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Next = IoGetNextIrpStackLocation(Irp);
    Next->MajorFunction = IRP_MJ_PNP;
    Next->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Next->Parameters.QueryInterface.InterfaceType = &USB_BUS_INTERFACE_USBDI_GUID;
    Next->Parameters.QueryInterface.Size = sizeof(Interface);
    Next->Parameters.QueryInterface.Version = USB_BUSIF_USBDI_VERSION_1;
    Next->Parameters.QueryInterface.Interface = (PINTERFACE)&Interface;
    IoSetCompletionRoutine(Irp, RequestDone, &Done, TRUE, TRUE, TRUE);
    Status = IoCallDriver(Device->Lower, Irp);
    if (Status == STATUS_PENDING)
        KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
    Status = Irp->IoStatus.Status;
    IoFreeIrp(Irp);
    if (!NT_SUCCESS(Status))
        return FALSE;
    if (Interface.IsDeviceHighSpeed != NULL)
        High = Interface.IsDeviceHighSpeed(Interface.BusContext);
    if (Interface.InterfaceDereference != NULL)
        Interface.InterfaceDereference(Interface.BusContext);
    return High;
}

NTSTATUS
UaConfigureDevice(
    _Inout_ PUA_DEVICE Device)
{
    PUSBD_INTERFACE_LIST_ENTRY List;
    PUSB_INTERFACE_DESCRIPTOR Descriptor;
    PUSBD_PIPE_INFORMATION Endpoint;
    ULONG Count = 0, i, j;
    NTSTATUS Status;
    PURB Urb;

    PAGED_CODE();
    List = ExAllocatePoolZero(NonPagedPoolNx, (Device->InterfaceCount + 1) * sizeof(*List), UA_TAG);
    if (List == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (i = 0; i < Device->InterfaceCount; i++)
    {
        Descriptor = USBD_ParseConfigurationDescriptorEx(Device->Configuration, Device->Configuration, Device->Interfaces[i].Number, 0, -1, -1, -1);
        if (Descriptor != NULL)
            List[Count++].InterfaceDescriptor = Descriptor;
    }
    Urb = Count != 0 ? USBD_CreateConfigurationRequestEx(Device->Configuration, List) : NULL;
    if (Urb == NULL)
    {
        ExFreePoolWithTag(List, UA_TAG);
        return Count != 0 ? STATUS_INSUFFICIENT_RESOURCES : STATUS_INVALID_PARAMETER;
    }
    Status = SendUrb(Device, Urb);
    for (i = 0; i < Count && NT_SUCCESS(Status); i++)
    {
        Device->Interfaces[i].Number = List[i].Interface->InterfaceNumber;
        Device->Interfaces[i].Handle = List[i].Interface->InterfaceHandle;
        Device->Interfaces[i].Alternate = 0;
        for (j = 0; j < List[i].Interface->NumberOfPipes; j++)
        {
            Endpoint = &List[i].Interface->Pipes[j];
            Device->Endpoints[(Endpoint->EndpointAddress & USB_ENDPOINT_ADDRESS_MASK) + (USB_ENDPOINT_DIRECTION_IN(Endpoint->EndpointAddress) ? 16 : 0)] = Endpoint->PipeHandle;
        }
    }
    if (NT_SUCCESS(Status))
    {
        Device->InterfaceCount = Count;
        Device->ConfigurationHandle = Urb->UrbSelectConfiguration.ConfigurationHandle;
    }
    ExFreePool(Urb);
    ExFreePoolWithTag(List, UA_TAG);
    return Status;
}

/* The numbers of the interfaces, each once, in the order of the descriptors; with Interfaces NULL they are only counted */
static
ULONG
ListInterfaces(
    _In_ const USB_CONFIGURATION_DESCRIPTOR *Configuration,
    _In_ ULONG Length,
    _Out_writes_opt_(256) PUA_INTERFACE Interfaces)
{
    const UCHAR *Next = (const UCHAR *)Configuration, *End = Next + Length;
    ULONG Seen[8] = { 0 }, Count = 0;
    UCHAR Number;

    for (; End - Next >= 2 && Next[0] >= 2 && Next[0] <= End - Next; Next += Next[0])
    {
        if (Next[1] != USB_INTERFACE_DESCRIPTOR_TYPE || Next[0] < sizeof(USB_INTERFACE_DESCRIPTOR))
            continue;
        Number = ((const USB_INTERFACE_DESCRIPTOR *)Next)->bInterfaceNumber;
        if (Seen[Number / 32] & (1UL << (Number % 32)))
            continue;
        Seen[Number / 32] |= 1UL << (Number % 32);
        if (Interfaces != NULL)
            Interfaces[Count].Number = Number;
        Count++;
    }
    return Count;
}

static
NTSTATUS
ReadDevice(
    _Inout_ PUA_DEVICE Device)
{
    USB_CONFIGURATION_DESCRIPTOR Header;
    ULONG Returned, Length;
    NTSTATUS Status;

    Status = GetDescriptor(Device, USB_DEVICE_DESCRIPTOR_TYPE, 0, 0, &Device->Descriptor, sizeof(Device->Descriptor), &Returned);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Returned < sizeof(Device->Descriptor))
        return STATUS_INVALID_PARAMETER;
    Status = GetDescriptor(Device, USB_CONFIGURATION_DESCRIPTOR_TYPE, 0, 0, &Header, sizeof(Header), &Returned);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Returned < sizeof(Header) || Header.wTotalLength < sizeof(Header))
        return STATUS_INVALID_PARAMETER;

    Length = Header.wTotalLength;
    C_ASSERT(LARGEST_CONFIGURATION == MAXUSHORT);
    Device->Configuration = ExAllocatePoolZero(NonPagedPoolNx, Length, UA_TAG);
    if (Device->Configuration == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = GetDescriptor(Device, USB_CONFIGURATION_DESCRIPTOR_TYPE, 0, 0, Device->Configuration, Length, &Returned);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Returned < sizeof(Header) || Device->Configuration->bLength < sizeof(Header))
        return STATUS_INVALID_PARAMETER;

    /* What the device has not sent does not count, whatever its header says the second time */
    Device->Configuration->wTotalLength = (USHORT)min(Returned, Length);
    Status = UaReadFunction(Device->Configuration, Device->Configuration->wTotalLength, &Device->Function);
    if (!NT_SUCCESS(Status))
        return Status;
    Device->InterfaceCount = ListInterfaces(Device->Configuration, Device->Configuration->wTotalLength, NULL);
    if (Device->InterfaceCount == 0)
        return STATUS_INVALID_PARAMETER;
    Device->Interfaces = ExAllocatePoolZero(NonPagedPoolNx, Device->InterfaceCount * sizeof(UA_INTERFACE), UA_TAG);
    if (Device->Interfaces == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    ListInterfaces(Device->Configuration, Device->Configuration->wTotalLength, Device->Interfaces);
    Device->HighSpeed = IsHighSpeed(Device);
    return UaConfigureDevice(Device);
}

NTSTATUS
UaOpenDevice(
    _In_ PDEVICE_OBJECT Lower,
    _Outptr_ PUA_DEVICE *Device)
{
    PUA_DEVICE New;
    NTSTATUS Status;

    PAGED_CODE();
    *Device = NULL;
    New = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*New), UA_TAG);
    if (New == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    New->Lower = Lower;
    KeInitializeMutex(&New->Mutex, 0);
    Status = ReadDevice(New);
    if (!NT_SUCCESS(Status))
    {
        UaCloseDevice(New);
        return Status;
    }
    *Device = New;
    return STATUS_SUCCESS;
}

VOID
UaCloseDevice(
    _In_ PUA_DEVICE Device)
{
    PAGED_CODE();
    if (Device->Interfaces != NULL)
        ExFreePoolWithTag(Device->Interfaces, UA_TAG);
    if (Device->Function != NULL)
        UaFreeFunction(Device->Function);
    if (Device->Configuration != NULL)
        ExFreePoolWithTag(Device->Configuration, UA_TAG);
    ExFreePoolWithTag(Device, UA_TAG);
}

static
LONG
ReadValue(
    _In_reads_bytes_(Size) const UCHAR *Data,
    _In_ ULONG Size)
{
    switch (Size)
    {
        case 1: return (CHAR)Data[0];
        case 2: return (SHORT)(Data[0] | (Data[1] << 8));
        default: return (LONG)(Data[0] | (Data[1] << 8) | ((ULONG)Data[2] << 16) | ((ULONG)Data[3] << 24));
    }
}

static
NTSTATUS
ReadControl(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Request,
    _In_ UCHAR Entity,
    _In_ UCHAR Selector,
    _In_ UCHAR Channel,
    _In_ ULONG Size,
    _Out_ PLONG Value)
{
    UCHAR Data[4] = { 0 };
    ULONG Returned;
    NTSTATUS Status;

    ASSERT(Size == 1 || Size == 2 || Size == 4);
    *Value = 0;
    Status = UaRequest(Device, UA_RECIPIENT_INTERFACE | UA_INPUT, Request, (USHORT)((Selector << 8) | Channel),
                       (USHORT)((Entity << 8) | Device->Function->ControlInterface), Data, (USHORT)Size, &Returned);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Returned < Size)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    *Value = ReadValue(Data, Size);
    return STATUS_SUCCESS;
}

NTSTATUS
UaGetControl(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Entity,
    _In_ UCHAR Selector,
    _In_ UCHAR Channel,
    _In_ ULONG Size,
    _Out_ PLONG Value)
{
    return ReadControl(Device, Device->Function->Class == 2 ? CLASS2_CUR : CLASS1_GET_CUR, Entity, Selector, Channel, Size, Value);
}

NTSTATUS
UaSetControl(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Entity,
    _In_ UCHAR Selector,
    _In_ UCHAR Channel,
    _In_ ULONG Size,
    _In_ LONG Value)
{
    UCHAR Data[4] = { (UCHAR)Value, (UCHAR)(Value >> 8), (UCHAR)(Value >> 16), (UCHAR)(Value >> 24) };

    ASSERT(Size == 1 || Size == 2 || Size == 4);
    return UaRequest(Device, UA_RECIPIENT_INTERFACE, Device->Function->Class == 2 ? CLASS2_CUR : CLASS1_SET_CUR, (USHORT)((Selector << 8) | Channel),
                     (USHORT)((Entity << 8) | Device->Function->ControlInterface), Data, (USHORT)Size, NULL);
}

BOOLEAN
UaHasConnector(
    _In_ const UA_ENTITY *Terminal)
{
    ASSERT(Terminal->Type == UaInputTerminal || Terminal->Type == UaOutputTerminal);
    return (Terminal->Controls[0] & (1UL << (UA_TERMINAL_CONNECTOR - 1))) != 0;
}

/* The answer names the channels of the plug: their number, four bytes of places and one for a text */
BOOLEAN
UaIsConnected(
    _In_ PUA_DEVICE Device,
    _In_ const UA_ENTITY *Terminal)
{
    UCHAR Data[6] = { 0 };
    ULONG Returned;

    if (!UaHasConnector(Terminal))
        return TRUE;
    if (!NT_SUCCESS(UaRequest(Device, UA_RECIPIENT_INTERFACE | UA_INPUT, CLASS2_CUR, UA_TERMINAL_CONNECTOR << 8,
                              (USHORT)((Terminal->Id << 8) | Device->Function->ControlInterface), Data, sizeof(Data), &Returned)) || Returned == 0)
    {
        return TRUE;
    }
    return Data[0] != 0;
}

/* Class 2: a list of ranges, each with a lower end, an upper end and a step; entries that do not fit are left out */
static
NTSTATUS
ReadRanges(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Entity,
    _In_ UCHAR Selector,
    _In_ UCHAR Channel,
    _In_ ULONG Size,
    _Out_writes_to_(Capacity, *Count) PUA_RANGE Ranges,
    _In_ ULONG Capacity,
    _Out_ PULONG Count)
{
    ULONG Length = 2 + Capacity * 3 * Size, Returned, i;
    const UCHAR *Next;
    NTSTATUS Status;
    PUCHAR Data;

    *Count = 0;
    ASSERT(Length <= MAXUSHORT);
    Data = ExAllocatePoolZero(PagedPool, Length, UA_TAG);
    if (Data == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = UaRequest(Device, UA_RECIPIENT_INTERFACE | UA_INPUT, CLASS2_RANGE, (USHORT)((Selector << 8) | Channel),
                       (USHORT)((Entity << 8) | Device->Function->ControlInterface), Data, (USHORT)Length, &Returned);
    if (NT_SUCCESS(Status) && Returned < 2 + 3 * Size)
        Status = STATUS_DEVICE_PROTOCOL_ERROR;
    if (NT_SUCCESS(Status))
    {
        *Count = min(min((ULONG)(Data[0] | (Data[1] << 8)), Capacity), (Returned - 2) / (3 * Size));
        for (i = 0, Next = Data + 2; i < *Count; i++, Next += 3 * Size)
        {
            Ranges[i].Minimum = ReadValue(Next, Size);
            Ranges[i].Maximum = ReadValue(Next + Size, Size);
            Ranges[i].Step = ReadValue(Next + 2 * Size, Size);
        }
        if (*Count == 0)
            Status = STATUS_DEVICE_PROTOCOL_ERROR;
    }
    ExFreePoolWithTag(Data, UA_TAG);
    return Status;
}

NTSTATUS
UaGetControlRange(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Entity,
    _In_ UCHAR Selector,
    _In_ UCHAR Channel,
    _In_ ULONG Size,
    _Out_ PUA_RANGE Range)
{
    NTSTATUS Status;
    ULONG Count;

    RtlZeroMemory(Range, sizeof(*Range));
    if (Device->Function->Class == 2)
    {
        Status = ReadRanges(Device, Entity, Selector, Channel, Size, Range, 1, &Count);
    }
    else
    {
        Status = ReadControl(Device, CLASS1_GET_MIN, Entity, Selector, Channel, Size, &Range->Minimum);
        if (NT_SUCCESS(Status))
            Status = ReadControl(Device, CLASS1_GET_MAX, Entity, Selector, Channel, Size, &Range->Maximum);

        /* A device without steps of its own can take every value */
        if (NT_SUCCESS(Status) && !NT_SUCCESS(ReadControl(Device, CLASS1_GET_RES, Entity, Selector, Channel, Size, &Range->Step)))
            Range->Step = 1;
    }
    if (NT_SUCCESS(Status) && Range->Step <= 0)
        Range->Step = 1;
    if (NT_SUCCESS(Status) && Range->Minimum >= Range->Maximum)
        Status = STATUS_DEVICE_PROTOCOL_ERROR;
    return Status;
}

PUA_ENTITY
UaFindClock(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Clock)
{
    PUA_ENTITY Entity;
    LONG Selected;
    ULONG i;

    /* A chain that is longer than the number of entities is a circle */
    for (i = 0; i < Device->Function->EntityCount; i++)
    {
        Entity = UaFindEntity(Device->Function, Clock);
        if (Entity == NULL || Entity->Type < UaClockSource)
            return NULL;
        if (Entity->Type == UaClockSource)
            return Entity;
        Selected = 1;
        if (Entity->Type == UaClockSelector && !NT_SUCCESS(UaGetControl(Device, Entity->Id, CLOCK_SELECTION, 0, 1, &Selected)))
            Selected = 1;
        if (Selected < 1 || Selected > Entity->SourceCount)
            return NULL;
        Clock = Entity->Sources[Selected - 1];
    }
    return NULL;
}

NTSTATUS
UaReadClockRates(
    _In_ PUA_DEVICE Device,
    _In_ UCHAR Clock,
    _Out_writes_to_(Capacity, *Count) PUA_RANGE Rates,
    _In_ ULONG Capacity,
    _Out_ PULONG Count)
{
    return ReadRanges(Device, Clock, CLOCK_FREQUENCY, 0, 4, Rates, Capacity, Count);
}
