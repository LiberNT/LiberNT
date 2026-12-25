/*
 * PROJECT:     LiberNT PCI Proxy Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Holds a PCI device that is set aside for virtual machines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <initguid.h>
#include <wdmguid.h>
#include <ntifs.h>
#include <libernt/hvpci.h>

#define NDEBUG
#include <debug.h>

#define PCIP_CAPABILITY_LIMIT ((sizeof(PCI_COMMON_CONFIG) - PCI_COMMON_HDR_LENGTH) / sizeof(ULONG))

typedef struct _PCIP_POWER_REQUEST
{
    KEVENT Event;
    NTSTATUS Status;
} PCIP_POWER_REQUEST, *PPCIP_POWER_REQUEST;

typedef struct _PCIP_EXTENSION
{
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT PhysicalDeviceObject;
    PDEVICE_OBJECT LowerDevice;
    UNICODE_STRING InterfaceName;
    IO_REMOVE_LOCK RemoveLock;
    BOOLEAN Started;
    volatile LONG Claimed;
    HV_PCI_BAR Bars[HV_PCI_BARS];
    BUS_INTERFACE_STANDARD Bus;
    DEVICE_RESET_INTERFACE_STANDARD Reset;
    ULONG MessageCount;
    PHV_PCI_MESSAGE_ROUTINE Routine;
    PVOID RoutineContext;
    PIO_INTERRUPT_MESSAGE_INFO Messages;
} PCIP_EXTENSION, *PPCIP_EXTENSION;

DRIVER_INITIALIZE DriverEntry;
static DRIVER_ADD_DEVICE PcipAddDevice;
static DRIVER_UNLOAD PcipUnload;
static _Dispatch_type_(IRP_MJ_CREATE) _Dispatch_type_(IRP_MJ_CLEANUP) _Dispatch_type_(IRP_MJ_CLOSE) DRIVER_DISPATCH PcipFile;
static _Dispatch_type_(IRP_MJ_INTERNAL_DEVICE_CONTROL) DRIVER_DISPATCH PcipInternalControl;
static _Dispatch_type_(IRP_MJ_PNP) DRIVER_DISPATCH PcipPnp;
static _Dispatch_type_(IRP_MJ_POWER) DRIVER_DISPATCH PcipPower;
static _Dispatch_type_(IRP_MJ_SYSTEM_CONTROL) DRIVER_DISPATCH PcipSystemControl;
static KMESSAGE_SERVICE_ROUTINE PcipMessage;
static REQUEST_POWER_COMPLETE PcipPowerChanged;

static
NTSTATUS
PcipComplete(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
PcipQueryInterface(
    _In_ PPCIP_EXTENSION Extension,
    _In_ const GUID *Type,
    _In_ USHORT Size,
    _Out_ PINTERFACE Interface)
{
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    PAGED_CODE();

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Extension->LowerDevice, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = Type;
    Stack->Parameters.QueryInterface.Size = Size;
    Stack->Parameters.QueryInterface.Version = 1;
    Stack->Parameters.QueryInterface.Interface = Interface;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    Status = IoCallDriver(Extension->LowerDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

/* Finds out which of the assigned ranges is behind each base address register */
static
NTSTATUS
PcipReadResources(
    _In_ PPCIP_EXTENSION Extension,
    _In_opt_ PCM_RESOURCE_LIST Raw,
    _In_opt_ PCM_RESOURCE_LIST Translated)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor, Translation;
    ULONG Registers[HV_PCI_BARS], Bar, Index;
    ULONG64 Address, Length;
    PHV_PCI_BAR Entry;

    PAGED_CODE();

    RtlZeroMemory(Extension->Bars, sizeof(Extension->Bars));
    Extension->MessageCount = 0;
    if (Raw == NULL || Translated == NULL || Raw->Count == 0)
        return STATUS_SUCCESS;

    if (Extension->Bus.GetBusData(Extension->Bus.Context,
                                  PCI_WHICHSPACE_CONFIG,
                                  Registers,
                                  FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.BaseAddresses),
                                  sizeof(Registers)) != sizeof(Registers))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    for (Bar = 0; Bar < HV_PCI_BARS; Bar++)
    {
        Entry = &Extension->Bars[Bar];
        if (Registers[Bar] & PCI_ADDRESS_IO_SPACE)
        {
            Address = Registers[Bar] & PCI_ADDRESS_IO_ADDRESS_MASK;
            Entry->Flags = HV_PCI_BAR_IO;
        }
        else
        {
            Address = Registers[Bar] & PCI_ADDRESS_MEMORY_ADDRESS_MASK;
            if (Registers[Bar] & PCI_ADDRESS_MEMORY_PREFETCHABLE)
                Entry->Flags |= HV_PCI_BAR_PREFETCHABLE;
            if ((Registers[Bar] & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT && Bar + 1 < HV_PCI_BARS)
            {
                Entry->Flags |= HV_PCI_BAR_64BIT;
                Address |= (ULONG64)Registers[Bar + 1] << 32;
            }
        }
        for (Index = 0; Address != 0 && Index < Raw->List[0].PartialResourceList.Count; Index++)
        {
            Descriptor = &Raw->List[0].PartialResourceList.PartialDescriptors[Index];
            Translation = &Translated->List[0].PartialResourceList.PartialDescriptors[Index];
            if ((Entry->Flags & HV_PCI_BAR_IO) != 0)
            {
                if (Descriptor->Type != CmResourceTypePort)
                    continue;
                Length = Descriptor->u.Port.Length;
            }
            else
            {
                if (Descriptor->Type != CmResourceTypeMemory && Descriptor->Type != CmResourceTypeMemoryLarge)
                    continue;
                Length = RtlCmDecodeMemIoResource(Descriptor, NULL);
            }
            if ((ULONG64)Descriptor->u.Generic.Start.QuadPart != Address)
                continue;
            Entry->Address = Translation->u.Generic.Start.QuadPart;
            Entry->Length = Length;
            break;
        }
        if (Entry->Length == 0)
            Entry->Flags = 0;
        else if (Entry->Flags & HV_PCI_BAR_64BIT)
            Bar++;
    }

    for (Index = 0; Index < Raw->List[0].PartialResourceList.Count; Index++)
    {
        Descriptor = &Raw->List[0].PartialResourceList.PartialDescriptors[Index];
        if (Descriptor->Type == CmResourceTypeInterrupt && (Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            Extension->MessageCount += Descriptor->u.MessageInterrupt.Raw.MessageCount;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
PcipStart(
    _In_ PPCIP_EXTENSION Extension,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;
    USHORT Command;

    PAGED_CODE();

    if (!IoForwardIrpSynchronously(Extension->LowerDevice, Irp))
        return STATUS_UNSUCCESSFUL;
    if (!NT_SUCCESS(Irp->IoStatus.Status))
        return Irp->IoStatus.Status;

    Status = PcipQueryInterface(Extension, &GUID_BUS_INTERFACE_STANDARD, sizeof(Extension->Bus), (PINTERFACE)&Extension->Bus);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = PcipQueryInterface(Extension,
                                &GUID_DEVICE_RESET_INTERFACE_STANDARD,
                                sizeof(Extension->Reset),
                                (PINTERFACE)&Extension->Reset);
    if (!NT_SUCCESS(Status))
        RtlZeroMemory(&Extension->Reset, sizeof(Extension->Reset));

    Status = PcipReadResources(Extension,
                               Stack->Parameters.StartDevice.AllocatedResources,
                               Stack->Parameters.StartDevice.AllocatedResourcesTranslated);
    if (NT_SUCCESS(Status))
    {
        /* Nothing that the device was told to do before may go on */
        if (Extension->Bus.GetBusData(Extension->Bus.Context, PCI_WHICHSPACE_CONFIG, &Command, 4, sizeof(Command)) == sizeof(Command))
        {
            Command &= ~PCI_ENABLE_BUS_MASTER;
            Extension->Bus.SetBusData(Extension->Bus.Context, PCI_WHICHSPACE_CONFIG, &Command, 4, sizeof(Command));
        }
        Status = IoSetDeviceInterfaceState(&Extension->InterfaceName, TRUE);
    }
    if (!NT_SUCCESS(Status))
    {
        Extension->Bus.InterfaceDereference(Extension->Bus.Context);
        if (Extension->Reset.InterfaceDereference != NULL)
            Extension->Reset.InterfaceDereference(Extension->Reset.Context);
        return Status;
    }
    Extension->Started = TRUE;
    DPRINT1("PCIP: %wZ is set aside for virtual machines, %lu message(s)\n", &Extension->InterfaceName, Extension->MessageCount);
    return STATUS_SUCCESS;
}

static
VOID
PcipStop(
    _In_ PPCIP_EXTENSION Extension)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (!Extension->Started)
        return;
    ASSERT(Extension->Messages == NULL);
    Extension->Started = FALSE;
    Status = IoSetDeviceInterfaceState(&Extension->InterfaceName, FALSE);
    if (!NT_SUCCESS(Status))
        DPRINT1("PCIP: the interface stays visible, status 0x%08lx\n", Status);
    Extension->Bus.InterfaceDereference(Extension->Bus.Context);
    if (Extension->Reset.InterfaceDereference != NULL)
        Extension->Reset.InterfaceDereference(Extension->Reset.Context);
}

static
BOOLEAN
NTAPI
PcipMessage(
    _In_ struct _KINTERRUPT *Interrupt,
    _In_ PVOID ServiceContext,
    _In_ ULONG MessageId)
{
    PPCIP_EXTENSION Extension = ServiceContext;

    UNREFERENCED_PARAMETER(Interrupt);
    Extension->Routine(Extension->RoutineContext, MessageId);
    return TRUE;
}

/* TODO: devices that have only an interrupt line */
static
NTSTATUS
NTAPI
PcipConnect(
    _In_ PVOID Context,
    _In_ PHV_PCI_MESSAGE_ROUTINE Routine,
    _In_ PVOID RoutineContext,
    _Out_ PIO_INTERRUPT_MESSAGE_INFO *Messages)
{
    IO_CONNECT_INTERRUPT_PARAMETERS Parameters;
    PPCIP_EXTENSION Extension = Context;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Extension->Claimed != 0);
    ASSERT(Extension->Messages == NULL);

    *Messages = NULL;
    if (Extension->MessageCount == 0)
        return STATUS_NOT_SUPPORTED;
    Extension->Routine = Routine;
    Extension->RoutineContext = RoutineContext;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Version = CONNECT_MESSAGE_BASED;
    Parameters.MessageBased.PhysicalDeviceObject = Extension->PhysicalDeviceObject;
    Parameters.MessageBased.ConnectionContext.InterruptMessageTable = &Extension->Messages;
    Parameters.MessageBased.MessageServiceRoutine = PcipMessage;
    Parameters.MessageBased.ServiceContext = Extension;
    Status = IoConnectInterruptEx(&Parameters);
    if (!NT_SUCCESS(Status))
    {
        Extension->Messages = NULL;
        return Status;
    }
    *Messages = Extension->Messages;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
PcipDisconnect(
    _In_ PVOID Context)
{
    IO_DISCONNECT_INTERRUPT_PARAMETERS Parameters;
    PPCIP_EXTENSION Extension = Context;

    PAGED_CODE();
    if (Extension->Messages == NULL)
        return;
    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Version = CONNECT_MESSAGE_BASED;
    Parameters.ConnectionContext.InterruptMessageTable = Extension->Messages;
    IoDisconnectInterruptEx(&Parameters);
    Extension->Messages = NULL;
}

static
VOID
NTAPI
PcipPowerChanged(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE PowerState,
    _In_opt_ PVOID Context,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    PPCIP_POWER_REQUEST Request = Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(MinorFunction);
    UNREFERENCED_PARAMETER(PowerState);
    Request->Status = IoStatus->Status;
    KeSetEvent(&Request->Event, IO_NO_INCREMENT, FALSE);
}

static
NTSTATUS
PcipSetPower(
    _In_ PPCIP_EXTENSION Extension,
    _In_ DEVICE_POWER_STATE DeviceState)
{
    PCIP_POWER_REQUEST Request;
    POWER_STATE State;
    NTSTATUS Status;

    PAGED_CODE();

    KeInitializeEvent(&Request.Event, NotificationEvent, FALSE);
    State.DeviceState = DeviceState;
    Status = PoRequestPowerIrp(Extension->PhysicalDeviceObject, IRP_MN_SET_POWER, State, PcipPowerChanged, &Request, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Status == STATUS_PENDING);
    KeWaitForSingleObject(&Request.Event, Executive, KernelMode, FALSE, NULL);
    return Request.Status;
}

static
BOOLEAN
PcipReadConfig(
    _In_ PPCIP_EXTENSION Extension,
    _In_ ULONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    return Extension->Bus.GetBusData(Extension->Bus.Context, PCI_WHICHSPACE_CONFIG, Buffer, Offset, Length) == Length;
}

static
BOOLEAN
PcipFindPowerCapability(
    _In_ PPCIP_EXTENSION Extension,
    _Out_ PULONG Offset)
{
    PCI_CAPABILITIES_HEADER Header;
    USHORT Status;
    ULONG Index;
    UCHAR Next;

    if (!PcipReadConfig(Extension, FIELD_OFFSET(PCI_COMMON_HEADER, Status), &Status, sizeof(Status)) ||
        !(Status & PCI_STATUS_CAPABILITIES_LIST) ||
        !PcipReadConfig(Extension, FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.CapabilitiesPtr), &Next, sizeof(Next)))
        return FALSE;
    for (Index = 0; Index < PCIP_CAPABILITY_LIMIT; Index++)
    {
        Next &= ~3;
        if (Next < PCI_COMMON_HDR_LENGTH || !PcipReadConfig(Extension, Next, &Header, sizeof(Header)))
            return FALSE;
        if (Header.CapabilityID == PCI_CAPABILITY_ID_POWER_MANAGEMENT)
        {
            *Offset = Next;
            return TRUE;
        }
        Next = Header.Next;
    }
    return FALSE;
}

/* A function resets itself on its way from D3hot to D0, unless it says that it does not */
static
NTSTATUS
PcipResetThroughPower(
    _In_ PPCIP_EXTENSION Extension)
{
    PCI_PMCSR Before, Asleep;
    NTSTATUS Status, WakeStatus;
    ULONG Offset;

    PAGED_CODE();

    if (!PcipFindPowerCapability(Extension, &Offset))
        return STATUS_NOT_SUPPORTED;
    Offset += FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR);
    if (!PcipReadConfig(Extension, Offset, &Before, sizeof(Before)) || Before.NoSoftReset)
        return STATUS_NOT_SUPPORTED;

    Status = PcipSetPower(Extension, PowerDeviceD3);
    /* A function without power answers with ones; the bus driver keeps some functions awake, as the debugger's */
    if (NT_SUCCESS(Status) && PcipReadConfig(Extension, Offset, &Asleep, sizeof(Asleep)) && Asleep.PowerState == 0)
        Status = STATUS_NOT_SUPPORTED;
    WakeStatus = PcipSetPower(Extension, PowerDeviceD0);
    return NT_SUCCESS(WakeStatus) ? Status : WakeStatus;
}

static
NTSTATUS
NTAPI
PcipReset(
    _In_ PVOID InterfaceContext,
    _In_ DEVICE_RESET_TYPE ResetType,
    _In_ ULONG Flags,
    _In_opt_ PVOID ResetParameters)
{
    PPCIP_EXTENSION Extension = InterfaceContext;
    NTSTATUS Status = STATUS_NOT_SUPPORTED;

    PAGED_CODE();
    ASSERT(Extension->Claimed != 0);
    ASSERT(ResetType == FunctionLevelDeviceReset);

    if (Extension->Reset.DeviceReset != NULL)
        Status = Extension->Reset.DeviceReset(Extension->Reset.Context, ResetType, Flags, ResetParameters);
    if (Status == STATUS_NOT_SUPPORTED)
        Status = PcipResetThroughPower(Extension);
    return Status;
}

static
NTSTATUS
NTAPI
PcipInternalControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PPCIP_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;
    PHV_PCI_PROXY Proxy;

    Irp->IoStatus.Information = 0;
    if (Irp->RequestorMode != KernelMode)
        return PcipComplete(Irp, STATUS_ACCESS_DENIED);

    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_INTERNAL_HV_PCI_CLAIM:
            if (Stack->Parameters.DeviceIoControl.OutputBufferLength != sizeof(*Proxy))
                return PcipComplete(Irp, STATUS_INFO_LENGTH_MISMATCH);
            if (InterlockedCompareExchange(&Extension->Claimed, 1, 0) != 0)
                return PcipComplete(Irp, STATUS_DEVICE_BUSY);
            Status = IoAcquireRemoveLock(&Extension->RemoveLock, Extension);
            if (NT_SUCCESS(Status) && !Extension->Started)
            {
                IoReleaseRemoveLock(&Extension->RemoveLock, Extension);
                Status = STATUS_DEVICE_NOT_READY;
            }
            if (!NT_SUCCESS(Status))
            {
                InterlockedExchange(&Extension->Claimed, 0);
                return PcipComplete(Irp, Status);
            }
            Proxy = Irp->UserBuffer;
            RtlZeroMemory(Proxy, sizeof(*Proxy));
            Proxy->Size = sizeof(*Proxy);
            Proxy->PhysicalDeviceObject = Extension->PhysicalDeviceObject;
            Proxy->Context = Extension;
            RtlCopyMemory(Proxy->Bars, Extension->Bars, sizeof(Proxy->Bars));
            Proxy->Connect = PcipConnect;
            Proxy->Disconnect = PcipDisconnect;
            Proxy->Bus = Extension->Bus;
            Proxy->Reset = Extension->Reset;
            Proxy->Reset.Context = Extension;
            Proxy->Reset.DeviceReset = PcipReset;
            return PcipComplete(Irp, STATUS_SUCCESS);

        case IOCTL_INTERNAL_HV_PCI_RELEASE:
            ASSERT(Extension->Messages == NULL);
            if (InterlockedCompareExchange(&Extension->Claimed, 0, 1) != 1)
                return PcipComplete(Irp, STATUS_INVALID_DEVICE_STATE);
            IoReleaseRemoveLock(&Extension->RemoveLock, Extension);
            return PcipComplete(Irp, STATUS_SUCCESS);

        default:
            return PcipComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }
}

static
NTSTATUS
NTAPI
PcipFile(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PPCIP_EXTENSION Extension = DeviceObject->DeviceExtension;
    PSECURITY_SUBJECT_CONTEXT Subject;

    PAGED_CODE();
    Irp->IoStatus.Information = 0;
    if (Stack->MajorFunction == IRP_MJ_CREATE)
    {
        Subject = &Stack->Parameters.Create.SecurityContext->AccessState->SubjectSecurityContext;
        if (!SeTokenIsAdmin(SeQuerySubjectContextToken(Subject)))
            return PcipComplete(Irp, STATUS_ACCESS_DENIED);
        if (!Extension->Started || Stack->FileObject->FileName.Length != 0)
            return PcipComplete(Irp, STATUS_NO_SUCH_DEVICE);
    }
    return PcipComplete(Irp, STATUS_SUCCESS);
}

static
NTSTATUS
NTAPI
PcipPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PPCIP_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
        return PcipComplete(Irp, Status);

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = PcipStart(Extension, Irp);
            IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
            return PcipComplete(Irp, Status);

        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
            if (Extension->Claimed != 0)
            {
                IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
                return PcipComplete(Irp, STATUS_DEVICE_BUSY);
            }
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        /* TODO: tell the virtual machine about a device that was pulled out */
        case IRP_MN_SURPRISE_REMOVAL:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_STOP_DEVICE:
            PcipStop(Extension);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            IoReleaseRemoveLockAndWait(&Extension->RemoveLock, Irp);
            PcipStop(Extension);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Extension->LowerDevice, Irp);
            RtlFreeUnicodeString(&Extension->InterfaceName);
            IoDetachDevice(Extension->LowerDevice);
            IoDeleteDevice(DeviceObject);
            return Status;

        default:
            break;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Extension->LowerDevice, Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return Status;
}

/* FIXME: a device that a virtual machine uses loses its state when the system sleeps */
static
NTSTATUS
NTAPI
PcipPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PPCIP_EXTENSION Extension = DeviceObject->DeviceExtension;

    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Extension->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
PcipSystemControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PPCIP_EXTENSION Extension = DeviceObject->DeviceExtension;

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
PcipAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PPCIP_EXTENSION Extension;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoCreateDevice(DriverObject,
                            sizeof(PCIP_EXTENSION),
                            NULL,
                            FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN,
                            FALSE,
                            &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    Extension = DeviceObject->DeviceExtension;
    RtlZeroMemory(Extension, sizeof(*Extension));
    Extension->DeviceObject = DeviceObject;
    Extension->PhysicalDeviceObject = PhysicalDeviceObject;
    IoInitializeRemoveLock(&Extension->RemoveLock, 'picP', 0, 0);

    Status = IoRegisterDeviceInterface(PhysicalDeviceObject, &GUID_DEVINTERFACE_HV_PCI_DEVICE, NULL, &Extension->InterfaceName);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(DeviceObject);
        return Status;
    }
    Extension->LowerDevice = IoAttachDeviceToDeviceStack(DeviceObject, PhysicalDeviceObject);
    if (Extension->LowerDevice == NULL)
    {
        RtlFreeUnicodeString(&Extension->InterfaceName);
        IoDeleteDevice(DeviceObject);
        return STATUS_NO_SUCH_DEVICE;
    }
    DeviceObject->Flags |= DO_POWER_PAGABLE;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
PcipUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    DriverObject->DriverExtension->AddDevice = PcipAddDevice;
    DriverObject->DriverUnload = PcipUnload;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = PcipFile;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = PcipFile;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = PcipFile;
    DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = PcipInternalControl;
    DriverObject->MajorFunction[IRP_MJ_PNP] = PcipPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = PcipPower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = PcipSystemControl;
    return STATUS_SUCCESS;
}
