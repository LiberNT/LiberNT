/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBPort interface functions
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* The bus context is the root hub. The hub driver is above it in the stack, so it is gone before the root hub is */
static
PDEVICE_OBJECT
USBPORT_GetBusController(
    _In_ PVOID BusContext)
{
    PUSBPORT_RHDEVICE_EXTENSION RootHubExtension = ((PDEVICE_OBJECT)BusContext)->DeviceExtension;

    return RootHubExtension->FdoDevice;
}

static
VOID
NTAPI
USBPORT_BusReference(
    _In_ PVOID BusContext)
{
    UNREFERENCED_PARAMETER(BusContext);
}

static
VOID
NTAPI
USBPORT_BusDereference(
    _In_ PVOID BusContext)
{
    UNREFERENCED_PARAMETER(BusContext);
}

static
NTSTATUS
USB_BUSIFFN
USBPORT_BusCreateDevice(
    _In_ PVOID BusContext,
    _Out_ PUSB_DEVICE_HANDLE *DeviceHandle,
    _In_ PUSB_DEVICE_HANDLE HubDeviceHandle,
    _In_ USHORT PortStatus,
    _In_ USHORT PortNumber)
{
    PDEVICE_OBJECT FdoDevice = USBPORT_GetBusController(BusContext);

    return USBPORT_CreateDevice(DeviceHandle, FdoDevice, HubDeviceHandle, PortStatus, PortNumber);
}

static
NTSTATUS
USB_BUSIFFN
USBPORT_BusInitializeDevice(
    _In_ PVOID BusContext,
    _Inout_ PUSB_DEVICE_HANDLE DeviceHandle)
{
    return USBPORT_InitializeDevice(DeviceHandle, USBPORT_GetBusController(BusContext));
}

static
NTSTATUS
USB_BUSIFFN
USBPORT_BusRemoveDevice(
    _In_ PVOID BusContext,
    _Inout_ PUSB_DEVICE_HANDLE DeviceHandle,
    _In_ ULONG Flags)
{
    return USBPORT_RemoveDevice(USBPORT_GetBusController(BusContext), DeviceHandle, Flags);
}

static
NTSTATUS
USB_BUSIFFN
USBPORT_BusRestoreDevice(
    _In_ PVOID BusContext,
    _Inout_ PUSB_DEVICE_HANDLE OldDeviceHandle,
    _Inout_ PUSB_DEVICE_HANDLE NewDeviceHandle)
{
    return USBPORT_RestoreDevice(USBPORT_GetBusController(BusContext), OldDeviceHandle, NewDeviceHandle);
}

static
NTSTATUS
USB_BUSIFFN
USBPORT_BusInitializeUsb2Hub(
    _In_ PVOID BusContext,
    _In_ PUSB_DEVICE_HANDLE HubDeviceHandle,
    _In_ ULONG TtCount)
{
    return USBPORT_Initialize20Hub(USBPORT_GetBusController(BusContext), HubDeviceHandle, TtCount);
}

/* The device descriptor is known. The configuration descriptor comes from the device, if the caller wants it */
static
NTSTATUS
USB_BUSIFFN
USBPORT_BusGetDescriptors(
    _In_ PVOID BusContext,
    _In_ PUSB_DEVICE_HANDLE DeviceHandle,
    _Out_writes_bytes_opt_(*DeviceLength) PUCHAR DeviceDescriptor,
    _Inout_opt_ PULONG DeviceLength,
    _Out_writes_bytes_opt_(*ConfigurationLength) PUCHAR ConfigurationDescriptor,
    _Inout_opt_ PULONG ConfigurationLength)
{
    PUSBPORT_DEVICE_HANDLE Device = DeviceHandle;

    if (DeviceDescriptor && DeviceLength)
    {
        *DeviceLength = min(*DeviceLength, sizeof(Device->DeviceDescriptor));
        RtlCopyMemory(DeviceDescriptor, &Device->DeviceDescriptor, *DeviceLength);
    }

    if (!ConfigurationDescriptor || !ConfigurationLength || !*ConfigurationLength)
        return STATUS_SUCCESS;

    return USBPORT_GetUsbDescriptor(Device,
                                    USBPORT_GetBusController(BusContext),
                                    USB_CONFIGURATION_DESCRIPTOR_TYPE,
                                    ConfigurationDescriptor,
                                    ConfigurationLength);
}

/* Returns the number of pipes, and describes them if there is a place for that */
static
ULONG
USBPORT_DescribePipes(
    _In_opt_ PUSBPORT_CONFIGURATION_HANDLE Configuration,
    _Out_opt_ PUSB_PIPE_INFORMATION_0 Pipes)
{
    PUSBPORT_INTERFACE_HANDLE Interface;
    PUSBPORT_PIPE_HANDLE Pipe;
    PLIST_ENTRY Entry;
    ULONG Count = 0;
    ULONG i;

    if (!Configuration)
        return 0;

    for (Entry = Configuration->InterfaceHandleList.Flink;
         Entry != &Configuration->InterfaceHandleList;
         Entry = Entry->Flink)
    {
        Interface = CONTAINING_RECORD(Entry, USBPORT_INTERFACE_HANDLE, InterfaceLink);

        for (i = 0; Pipes && i < Interface->InterfaceDescriptor.bNumEndpoints; i++)
        {
            Pipe = &Interface->PipeHandle[i];
            Pipes[Count + i].EndpointDescriptor = Pipe->EndpointDescriptor;

            /* A pipe for packets of no length has no endpoint at the controller */
            if (Pipe->Endpoint && !(Pipe->Flags & (PIPE_HANDLE_FLAG_CLOSED | PIPE_HANDLE_FLAG_NULL_PACKET_SIZE)))
                Pipes[Count + i].ScheduleOffset = Pipe->Endpoint->EndpointProperties.ScheduleOffset;
            else
                Pipes[Count + i].ScheduleOffset = 1;
        }

        Count += Interface->InterfaceDescriptor.bNumEndpoints;
    }

    return Count;
}

/* The caller holds DeviceSemaphore, so the device keeps its configuration */
static
NTSTATUS
USBPORT_DescribeDevice(
    _In_ PUSBPORT_DEVICE_HANDLE Device,
    _Out_writes_bytes_to_(BufferLength, *CopiedLength) PUSB_DEVICE_INFORMATION_0 Information,
    _In_ ULONG BufferLength,
    _Out_ PULONG CopiedLength)
{
    ULONG PipeCount = USBPORT_DescribePipes(Device->ConfigHandle, NULL);
    ULONG Length = FIELD_OFFSET(USB_DEVICE_INFORMATION_0, PipeList) + PipeCount * sizeof(USB_PIPE_INFORMATION_0);

    if (BufferLength < Length)
    {
        Information->ActualLength = Length;
        *CopiedLength = sizeof(USB_LEVEL_INFORMATION);
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(Information, Length);
    Information->ActualLength = Length;
    Information->DeviceAddress = Device->DeviceAddress;
    Information->DeviceDescriptor = Device->DeviceDescriptor;
    Information->DeviceSpeed = Device->DeviceSpeed;
    /* FIXME: a USB 2.0 device at full speed is an Usb20Device too, but the hub driver takes the type for the speed */
    Information->DeviceType = Device->DeviceSpeed >= UsbHighSpeed ? Usb20Device : Usb11Device;
    Information->NumberOfOpenPipes = PipeCount;

    if (Device->ConfigHandle)
    {
        Information->CurrentConfigurationValue = Device->ConfigHandle->ConfigurationDescriptor->bConfigurationValue;
        USBPORT_DescribePipes(Device->ConfigHandle, Information->PipeList);
    }

    *CopiedLength = Length;
    return STATUS_SUCCESS;
}

static
NTSTATUS
USB_BUSIFFN
USBPORT_BusQueryDeviceInformation(
    _In_ PVOID BusContext,
    _In_ PUSB_DEVICE_HANDLE DeviceHandle,
    _Out_writes_bytes_to_(BufferLength, *CopiedLength) PVOID Buffer,
    _In_ ULONG BufferLength,
    _Inout_ PULONG CopiedLength)
{
    PDEVICE_OBJECT FdoDevice = USBPORT_GetBusController(BusContext);
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    NTSTATUS Status = STATUS_DEVICE_NOT_CONNECTED;

    *CopiedLength = 0;

    if (BufferLength < sizeof(USB_LEVEL_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    if (((PUSB_LEVEL_INFORMATION)Buffer)->InformationLevel != 0)
        return STATUS_NOT_SUPPORTED;

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore, Executive, KernelMode, FALSE, NULL);

    if (USBPORT_ValidateDeviceHandle(FdoDevice, DeviceHandle))
        Status = USBPORT_DescribeDevice(DeviceHandle, Buffer, BufferLength, CopiedLength);

    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    return Status;
}

static
NTSTATUS
USB_BUSIFFN
USBPORT_BusGetControllerInformation(
    _In_ PVOID BusContext,
    _Inout_updates_bytes_to_(BufferLength, *CopiedLength) PVOID Buffer,
    _In_ ULONG BufferLength,
    _Inout_ PULONG CopiedLength)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = USBPORT_GetBusController(BusContext)->DeviceExtension;
    PUSB_CONTROLLER_INFORMATION_0 Information = Buffer;

    *CopiedLength = 0;

    if (BufferLength < sizeof(USB_LEVEL_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    *CopiedLength = sizeof(USB_LEVEL_INFORMATION);

    if (Information->InformationLevel != 0)
        return STATUS_NOT_SUPPORTED;

    Information->ActualLength = sizeof(*Information);
    *CopiedLength = sizeof(*Information);

    if (BufferLength < sizeof(*Information))
        return STATUS_BUFFER_OVERFLOW;

    Information->SelectiveSuspendEnabled = (FdoExtension->Flags & USBPORT_FLAG_SELECTIVE_SUSPEND) != 0;
    return STATUS_SUCCESS;
}

/* The user switches it in the registry, not a hub driver */
static
NTSTATUS
USB_BUSIFFN
USBPORT_BusSelectiveSuspend(
    _In_ PVOID BusContext,
    _In_ BOOLEAN Enable)
{
    UNREFERENCED_PARAMETER(BusContext);
    UNREFERENCED_PARAMETER(Enable);

    return STATUS_NOT_SUPPORTED;
}

static
NTSTATUS
USB_BUSIFFN
USBPORT_BusGetExtendedHubInformation(
    _In_ PVOID BusContext,
    _In_ PDEVICE_OBJECT HubDevice,
    _Inout_updates_bytes_to_(BufferLength, *CopiedLength) PVOID Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG CopiedLength)
{
    *CopiedLength = 0;

    /* Nothing is known here about the ports of an external hub */
    if (HubDevice != BusContext)
        return STATUS_NOT_SUPPORTED;

    if (BufferLength < sizeof(USB_EXTHUB_INFORMATION_0))
        return STATUS_BUFFER_TOO_SMALL;

    USBPORT_DescribeRootHubPorts(HubDevice, Buffer);
    *CopiedLength = sizeof(USB_EXTHUB_INFORMATION_0);

    return STATUS_SUCCESS;
}

/* The name has no terminator. ActualLength is the length of the whole name also when it does not fit */
static
NTSTATUS
USB_BUSIFFN
USBPORT_BusGetRootHubName(
    _In_ PVOID BusContext,
    _Out_writes_bytes_to_(BufferLength, *ActualLength) PVOID Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG ActualLength)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    *ActualLength = 0;

    Status = USBPORT_GetSymbolicName(BusContext, &Name);
    if (!NT_SUCCESS(Status))
        return Status;

    *ActualLength = Name.Length;

    if (BufferLength >= Name.Length)
    {
        RtlCopyMemory(Buffer, Name.Buffer, Name.Length);
    }
    else
    {
        if (BufferLength >= sizeof(UNICODE_NULL))
            *(PWCHAR)Buffer = UNICODE_NULL;
        Status = STATUS_BUFFER_OVERFLOW;
    }

    RtlFreeUnicodeString(&Name);

    return Status;
}

/* TODO: a bus context for each device, for the bandwidth of the translator that it is behind */
static
PVOID
USB_BUSIFFN
USBPORT_BusGetDeviceContext(
    _In_ PVOID BusContext,
    _In_ PVOID DeviceHandle)
{
    UNREFERENCED_PARAMETER(DeviceHandle);

    return BusContext;
}

/*
 * The callback comes once, when the hub driver can look for devices: USBPORT_StartRootHub. A callback of NULL takes the
 * one back that has not come yet.
 */
static
NTSTATUS
USB_BUSIFFN
USBPORT_BusNotifyRootHubStart(
    _In_ PVOID BusContext,
    _In_opt_ PVOID CallbackContext,
    _In_opt_ PRH_INIT_CALLBACK Callback)
{
    PDEVICE_OBJECT FdoDevice = USBPORT_GetBusController(BusContext);
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_RHDEVICE_EXTENSION RootHubExtension = ((PDEVICE_OBJECT)BusContext)->DeviceExtension;
    PUSBPORT_ROOT_HUB_CALLBACK_DATA CallbackData = RootHubExtension->RootHubCallbackData;
    KIRQL OldIrql;

    if (!CallbackData)
        return STATUS_INVALID_DEVICE_STATE;

    KeAcquireSpinLock(&CallbackData->Lock, &OldIrql);
    CallbackData->Callback = Callback;
    CallbackData->Context = Callback ? CallbackContext : NULL;
    CallbackData->Timestamp = Callback ? KeQueryInterruptTime() : 0;
    KeReleaseSpinLock(&CallbackData->Lock, OldIrql);

    /* The timer starts the root hub of a companion */
    if (Callback && !(FdoExtension->Flags & USBPORT_FLAG_COMPANION_HC))
    {
        InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_RH_INIT_CALLBACK);
        USBPORT_SignalWorkerThread(FdoDevice);
    }

    /* FIXME: the hub driver is not told that a callback runs already, so it does not wait for its end */
    return STATUS_SUCCESS;
}

static
VOID
USB_BUSIFFN
USBPORT_BusFlushTransfers(
    _In_ PVOID BusContext,
    _In_ PVOID DeviceHandle)
{
    UNREFERENCED_PARAMETER(BusContext);
    UNREFERENCED_PARAMETER(DeviceHandle);
}

/* TODO: keep the device object and the name of its driver for traces */
static
VOID
USB_BUSIFFN
USBPORT_BusSetDeviceData(
    _In_ PVOID BusContext,
    _In_ PVOID DeviceHandle,
    _In_ PDEVICE_OBJECT DevicePdo)
{
    UNREFERENCED_PARAMETER(BusContext);
    UNREFERENCED_PARAMETER(DeviceHandle);
    UNREFERENCED_PARAMETER(DevicePdo);
}

static
BOOLEAN
USB_BUSIFFN
USBPORT_BusIsHighSpeed(
    _In_opt_ PVOID BusContext)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = USBPORT_GetBusController(BusContext)->DeviceExtension;

    return (FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2) != 0;
}

static
VOID
USB_BUSIFFN
USBPORT_BusGetVersion(
    _In_ PVOID BusContext,
    _Out_opt_ PUSBD_VERSION_INFORMATION Version,
    _Out_opt_ PULONG Capabilities)
{
    if (Version)
    {
        Version->USBDI_Version = USBDI_VERSION;
        Version->Supported_USB_Version = USBPORT_BusIsHighSpeed(BusContext) ? 0x200 : 0x110;
    }

    /* Only USB_HCD_CAPS_SUPPORTS_RT_THREADS is defined, SubmitIsoOutUrb would have to work for that */
    if (Capabilities)
        *Capabilities = 0;
}

/* The time is 0 while the controller sleeps */
static
NTSTATUS
USB_BUSIFFN
USBPORT_BusQueryTime(
    _In_ PVOID BusContext,
    _Out_opt_ PULONG CurrentFrame)
{
    if (!CurrentFrame)
        return STATUS_INVALID_PARAMETER;

    if (!USBPORT_GetCurrentFrame(USBPORT_GetBusController(BusContext)->DeviceExtension, CurrentFrame))
        *CurrentFrame = 0;

    return STATUS_SUCCESS;
}

static
NTSTATUS
USB_BUSIFFN
USBPORT_BusSubmitIsoOutUrb(
    _In_ PVOID BusContext,
    _In_ PURB Urb)
{
    UNREFERENCED_PARAMETER(BusContext);
    UNREFERENCED_PARAMETER(Urb);

    return STATUS_NOT_SUPPORTED;
}

/*
 * Level 1 has the two values of level 0 and the name of the controller, without a terminator. A caller that wants to
 * know the length has no buffer yet.
 */
static
NTSTATUS
USB_BUSIFFN
USBPORT_BusQueryInformation(
    _In_ PVOID BusContext,
    _In_ ULONG Level,
    _Out_writes_bytes_opt_(*BufferLength) PVOID Buffer,
    _Inout_ PULONG BufferLength,
    _Out_opt_ PULONG ActualLength)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = USBPORT_GetBusController(BusContext)->DeviceExtension;
    PUNICODE_STRING Name = &FdoExtension->CommonExtension.SymbolicLinkName;
    PUSB_BUS_INFORMATION_LEVEL_1 Information = Buffer;
    ULONG Length;

    if (Level > 1)
        return STATUS_NOT_SUPPORTED;

    if (!BufferLength)
        return STATUS_INVALID_PARAMETER;

    Length = Level == 0 ? sizeof(USB_BUS_INFORMATION_LEVEL_0) : sizeof(USB_BUS_INFORMATION_LEVEL_1) + Name->Length;

    if (ActualLength)
        *ActualLength = Length;

    if (*BufferLength < Length)
        return STATUS_BUFFER_TOO_SMALL;

    if (!Buffer)
        return STATUS_INVALID_PARAMETER;

    *BufferLength = Length;
    Information->TotalBandwidth = FdoExtension->TotalBusBandwidth;
    Information->ConsumedBandwidth = USBPORT_GetConsumedBandwidth(FdoExtension);

    if (Level == 1)
    {
        Information->ControllerNameLength = Name->Length;
        RtlCopyMemory(Information->ControllerNameUnicodeString, Name->Buffer, Name->Length);
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
USB_BUSIFFN
USBPORT_BusLogEntry(
    _In_ PVOID BusContext,
    _In_ ULONG DriverTag,
    _In_ ULONG EnumTag,
    _In_ ULONG P1,
    _In_ ULONG P2)
{
    UNREFERENCED_PARAMETER(BusContext);
    UNREFERENCED_PARAMETER(DriverTag);
    UNREFERENCED_PARAMETER(EnumTag);
    UNREFERENCED_PARAMETER(P1);
    UNREFERENCED_PARAMETER(P2);

    return STATUS_SUCCESS;
}

static const USB_BUS_INTERFACE_HUB_V5 USBPORT_HubInterface =
{
    .InterfaceReference = USBPORT_BusReference,
    .InterfaceDereference = USBPORT_BusDereference,
    .CreateUsbDevice = USBPORT_BusCreateDevice,
    .InitializeUsbDevice = USBPORT_BusInitializeDevice,
    .GetUsbDescriptors = USBPORT_BusGetDescriptors,
    .RemoveUsbDevice = USBPORT_BusRemoveDevice,
    .RestoreUsbDevice = USBPORT_BusRestoreDevice,
    .QueryDeviceInformation = USBPORT_BusQueryDeviceInformation,
    .GetControllerInformation = USBPORT_BusGetControllerInformation,
    .ControllerSelectiveSuspend = USBPORT_BusSelectiveSuspend,
    .GetExtendedHubInformation = USBPORT_BusGetExtendedHubInformation,
    .GetRootHubSymbolicName = USBPORT_BusGetRootHubName,
    .GetDeviceBusContext = USBPORT_BusGetDeviceContext,
    .Initialize20Hub = USBPORT_BusInitializeUsb2Hub,
    .RootHubInitNotification = USBPORT_BusNotifyRootHubStart,
    .FlushTransfers = USBPORT_BusFlushTransfers,
    .SetDeviceHandleData = USBPORT_BusSetDeviceData,
};

static const USB_BUS_INTERFACE_USBDI_V2 USBPORT_BusInterface =
{
    .InterfaceReference = USBPORT_BusReference,
    .InterfaceDereference = USBPORT_BusDereference,
    .GetUSBDIVersion = USBPORT_BusGetVersion,
    .QueryBusTime = USBPORT_BusQueryTime,
    .SubmitIsoOutUrb = USBPORT_BusSubmitIsoOutUrb,
    .QueryBusInformation = USBPORT_BusQueryInformation,
    .IsDeviceHighSpeed = USBPORT_BusIsHighSpeed,
    .EnumLogEntry = USBPORT_BusLogEntry,
};

/* A version begins with all of the version before it */
static const USHORT USBPORT_HubInterfaceSizes[] =
{
    sizeof(USB_BUS_INTERFACE_HUB_V0),
    sizeof(USB_BUS_INTERFACE_HUB_V1),
    sizeof(USB_BUS_INTERFACE_HUB_V2),
    sizeof(USB_BUS_INTERFACE_HUB_V3),
    sizeof(USB_BUS_INTERFACE_HUB_V4),
    sizeof(USB_BUS_INTERFACE_HUB_V5),
};

static const USHORT USBPORT_BusInterfaceSizes[] =
{
    sizeof(USB_BUS_INTERFACE_USBDI_V0),
    sizeof(USB_BUS_INTERFACE_USBDI_V1),
    sizeof(USB_BUS_INTERFACE_USBDI_V2),
};

NTSTATUS
NTAPI
USBPORT_PdoQueryInterface(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    const GUID *Type = IoStack->Parameters.QueryInterface.InterfaceType;
    PINTERFACE Interface = IoStack->Parameters.QueryInterface.Interface;
    USHORT Version = IoStack->Parameters.QueryInterface.Version;
    const VOID *Source;
    USHORT Size;

    UNREFERENCED_PARAMETER(FdoDevice);

    if (IsEqualGUID(Type, &USB_BUS_INTERFACE_HUB_GUID) && Version < RTL_NUMBER_OF(USBPORT_HubInterfaceSizes))
    {
        Source = &USBPORT_HubInterface;
        Size = USBPORT_HubInterfaceSizes[Version];
    }
    else if (IsEqualGUID(Type, &USB_BUS_INTERFACE_USBDI_GUID) && Version < RTL_NUMBER_OF(USBPORT_BusInterfaceSizes))
    {
        Source = &USBPORT_BusInterface;
        Size = USBPORT_BusInterfaceSizes[Version];
    }
    else
    {
        /* TODO: hub versions 6 to 9, device version 3, the interfaces for location, minidump and SuperSpeed hubs */
        return Irp->IoStatus.Status;
    }

    RtlCopyMemory(Interface, Source, Size);
    Interface->Size = Size;
    Interface->Version = Version;
    Interface->Context = PdoDevice;
    Interface->InterfaceReference(Interface->Context);

    return STATUS_SUCCESS;
}
