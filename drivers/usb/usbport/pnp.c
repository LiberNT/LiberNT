/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBPort plug and play functions
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "fdostart.h"

/* The answer of the drivers of a device to a request that begins at the top of its stack, where the filters are */
NTSTATUS
USBPORT_SendPnpRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ const IO_STACK_LOCATION *Request)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    PDEVICE_OBJECT TopDevice;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    PAGED_CODE();

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    TopDevice = IoGetAttachedDeviceReference(DeviceObject);

    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, TopDevice, NULL, 0, NULL, &Event, &IoStatus);
    if (!Irp)
    {
        ObDereferenceObject(TopDevice);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = Request->MinorFunction;
    Stack->Parameters = Request->Parameters;

    Status = IoCallDriver(TopDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    ObDereferenceObject(TopDevice);
    return Status;
}

/* A device on the way to such a file has to keep its power until the file is written */
static
VOID
USBPORT_CountUsage(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PUSBPORT_COMMON_DEVICE_EXTENSION CommonExtension,
    _In_ PIO_STACK_LOCATION Stack)
{
    switch (Stack->Parameters.UsageNotification.Type)
    {
        case DeviceUsageTypePaging:
        case DeviceUsageTypeHibernation:
        case DeviceUsageTypeDumpFile:
            break;

        default:
            return;
    }

    IoAdjustPagingPathCount(&CommonExtension->PagingPathCount, Stack->Parameters.UsageNotification.InPath);

    if (CommonExtension->PagingPathCount)
        InterlockedAnd((PLONG)&DeviceObject->Flags, ~DO_POWER_PAGABLE);
    else
        InterlockedOr((PLONG)&DeviceObject->Flags, DO_POWER_PAGABLE);
}

/* Only a use that the drivers below agree to is counted */
static
NTSTATUS
USBPORT_NotifyControllerUsage(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    if (!IoForwardIrpSynchronously(FdoExtension->CommonExtension.LowerDevice, Irp))
        return STATUS_UNSUCCESSFUL;

    if (!NT_SUCCESS(Irp->IoStatus.Status))
        return Irp->IoStatus.Status;

    USBPORT_CountUsage(FdoDevice, &FdoExtension->CommonExtension, Stack);

    if (Stack->Parameters.UsageNotification.Type == DeviceUsageTypeHibernation)
        IoAdjustPagingPathCount(&FdoExtension->HibernationPathCount, Stack->Parameters.UsageNotification.InPath);

    return Irp->IoStatus.Status;
}

/* The root hub is the first in the list, a filter above the controller can have devices of its own in it */
static
NTSTATUS
USBPORT_AddRootHub(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PDEVICE_RELATIONS Others = (PDEVICE_RELATIONS)Irp->IoStatus.Information;
    ULONG Count = Others ? Others->Count : 0;
    PDEVICE_RELATIONS Relations;
    NTSTATUS Status;

    if (!FdoExtension->RootHubPdo)
    {
        Status = USBPORT_CreateRootHubDevice(FdoDevice);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Relations = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(DEVICE_RELATIONS, Objects[Count + 1]), USB_PORT_TAG);
    if (!Relations)
        return STATUS_INSUFFICIENT_RESOURCES;

    ObReferenceObject(FdoExtension->RootHubPdo);
    Relations->Count = Count + 1;
    Relations->Objects[0] = FdoExtension->RootHubPdo;

    if (Others)
    {
        RtlCopyMemory(&Relations->Objects[1], Others->Objects, Count * sizeof(Others->Objects[0]));
        ExFreePool(Others);
    }

    Irp->IoStatus.Information = (ULONG_PTR)Relations;
    return STATUS_SUCCESS;
}

static
VOID
USBPORT_EndController(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    if (!(FdoExtension->CommonExtension.PnpStateFlags & USBPORT_PNP_STATE_STARTED))
        return;

    USBPORT_StopWorkerThread(FdoDevice);
    USBPORT_StopDevice(FdoDevice);

    if (FdoExtension->Flags & USBPORT_FLAG_REGISTERED_FDO)
        USBPORT_RemoveUSBxFdo(FdoDevice);

    FdoExtension->CommonExtension.PnpStateFlags &= ~USBPORT_PNP_STATE_STARTED;
}

static
VOID
USBPORT_LoseController(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    if (!(FdoExtension->CommonExtension.PnpStateFlags & USBPORT_PNP_STATE_FAILED))
        USBPORT_InvalidateControllerHandler(FdoDevice, USBPORT_INVALIDATE_CONTROLLER_SURPRISE_REMOVE);

    USBPORT_EndController(FdoDevice);
    FdoExtension->CommonExtension.PnpStateFlags |= USBPORT_PNP_STATE_FAILED;
}

static
NTSTATUS
USBPORT_RemoveController(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PDEVICE_OBJECT LowerDevice = FdoExtension->CommonExtension.LowerDevice;
    NTSTATUS Status;

    FdoExtension->CommonExtension.PnpStateFlags |= USBPORT_PNP_STATE_FAILED;
    USBPORT_DisarmHcWake(FdoDevice);

    USBPORT_FreeDumpContext(FdoExtension->Aux.DumpContext);
    FdoExtension->Aux.DumpContext = NULL;
    USBPORT_FreeDumpContext(InterlockedExchangePointer(&FdoExtension->Aux.KeyboardContext, NULL));

    USBPORT_EndController(FdoDevice);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(LowerDevice, Irp);

    IoDetachDevice(LowerDevice);
    USBPORT_DeleteRootHubDevice(FdoDevice);
    IoDeleteDevice(FdoDevice);

    return Status;
}

static
NTSTATUS
USBPORT_CompletePnp(
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return Status;
}

NTSTATUS
NTAPI
USBPORT_FdoPnP(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    PAGED_CODE();

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            return USBPORT_FdoStartDevice(FdoDevice, Irp);

        case IRP_MN_REMOVE_DEVICE:
            return USBPORT_RemoveController(FdoDevice, Irp);

        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            return USBPORT_CompletePnp(Irp, USBPORT_NotifyControllerUsage(FdoDevice, Irp));

        case IRP_MN_SURPRISE_REMOVAL:
            USBPORT_LoseController(FdoDevice);
            break;

        case IRP_MN_STOP_DEVICE:
            USBPORT_EndController(FdoDevice);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (Stack->Parameters.QueryDeviceRelations.Type != BusRelations)
                break;

            Status = USBPORT_AddRootHub(FdoDevice, Irp);
            if (!NT_SUCCESS(Status))
                return USBPORT_CompletePnp(Irp, Status);

            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            /* TODO: PNP_DEVICE_REMOVED for a controller whose registers cannot be read any more */
            if (FdoExtension->HasFailed)
            {
                Irp->IoStatus.Information |= PNP_DEVICE_FAILED;
                Irp->IoStatus.Status = STATUS_SUCCESS;
            }
            break;

        case IRP_MN_FILTER_RESOURCE_REQUIREMENTS:
            USBPORT_LimitMessageInterrupts((PIO_RESOURCE_REQUIREMENTS_LIST)Irp->IoStatus.Information);
            break;

        default:
            break;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(FdoExtension->CommonExtension.LowerDevice, Irp);
}

static
PCWSTR
USBPORT_GetRootHubId(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    ULONG MiniPortFlags = FdoExtension->MiniPortInterface->Packet.MiniPortFlags;

    if (MiniPortFlags & USB_MINIPORT_FLAGS_USB3)
        return L"USB\\ROOT_HUB30";

    return (MiniPortFlags & USB_MINIPORT_FLAGS_USB2) ? L"USB\\ROOT_HUB20" : L"USB\\ROOT_HUB";
}

/* The most exact ID is the first one. The root hub has the numbers of its controller */
static
NTSTATUS
USBPORT_QueryRootHubId(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ BUS_QUERY_ID_TYPE Type,
    _Inout_ PIO_STATUS_BLOCK IoStatus)
{
    PCWSTR Id = USBPORT_GetRootHubId(FdoExtension);
    WCHAR Buffer[128];
    PWSTR Next = Buffer;
    size_t Left = sizeof(Buffer);
    SIZE_T Length;
    PVOID Ids;

    switch (Type)
    {
        case BusQueryDeviceID:
        case BusQueryHardwareIDs:
            break;

        case BusQueryCompatibleIDs:
        case BusQueryInstanceID:
            IoStatus->Information = 0;
            return STATUS_SUCCESS;

        default:
            return IoStatus->Status;
    }

    RtlZeroMemory(Buffer, sizeof(Buffer));

    if (Type == BusQueryHardwareIDs)
    {
        RtlStringCbPrintfExW(Next, Left, &Next, &Left, 0, L"%ls&VID%04X&PID%04X&REV%04X", Id,
                             FdoExtension->VendorID, FdoExtension->DeviceID, FdoExtension->RevisionID);
        Next++;
        Left -= sizeof(UNICODE_NULL);

        RtlStringCbPrintfExW(Next, Left, &Next, &Left, 0, L"%ls&VID%04X&PID%04X", Id,
                             FdoExtension->VendorID, FdoExtension->DeviceID);
        Next++;
        Left -= sizeof(UNICODE_NULL);
    }

    RtlStringCbCopyExW(Next, Left, Id, NULL, &Left, 0);

    /* One terminator for the string, another one for a list of them */
    Length = sizeof(Buffer) - Left + sizeof(UNICODE_NULL);
    if (Type == BusQueryHardwareIDs)
        Length += sizeof(UNICODE_NULL);

    Ids = ExAllocatePoolWithTag(PagedPool, Length, USB_PORT_TAG);
    if (Ids)
        RtlCopyMemory(Ids, Buffer, Length);

    IoStatus->Information = (ULONG_PTR)Ids;
    return Ids ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

static
NTSTATUS
USBPORT_QueryRootHubRelations(
    _In_ PDEVICE_OBJECT PdoDevice,
    _Inout_ PIO_STATUS_BLOCK IoStatus)
{
    PDEVICE_RELATIONS Relations;

    Relations = ExAllocatePoolWithTag(PagedPool, sizeof(*Relations), USB_PORT_TAG);
    if (Relations)
    {
        ObReferenceObject(PdoDevice);
        Relations->Count = 1;
        Relations->Objects[0] = PdoDevice;
    }

    IoStatus->Information = (ULONG_PTR)Relations;
    return Relations ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

static
NTSTATUS
USBPORT_QueryRootHubBus(
    _Inout_ PIO_STATUS_BLOCK IoStatus)
{
    PPNP_BUS_INFORMATION Information;

    Information = ExAllocatePoolWithTag(PagedPool, sizeof(*Information), USB_PORT_TAG);
    if (!Information)
        return STATUS_INSUFFICIENT_RESOURCES;

    Information->BusTypeGuid = GUID_BUS_TYPE_USB;
    Information->LegacyBusType = PNPBus;
    Information->BusNumber = 0;

    IoStatus->Information = (ULONG_PTR)Information;
    return STATUS_SUCCESS;
}

static
NTSTATUS
USBPORT_BeginRootHub(
    _In_ PDEVICE_OBJECT PdoDevice)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PUSBPORT_COMMON_DEVICE_EXTENSION CommonExtension = &PdoExtension->CommonExtension;
    NTSTATUS Status;

    Status = USBPORT_RootHubCreateDevice(PdoExtension->FdoDevice, PdoDevice);
    if (!NT_SUCCESS(Status))
        return Status;

    USBPORT_EnableInterface(PdoDevice, CommonExtension, &GUID_DEVINTERFACE_USB_HUB);

    CommonExtension->DevicePowerState = PowerDeviceD0;
    CommonExtension->PnpStateFlags &= ~USBPORT_PNP_STATE_FAILED;
    CommonExtension->PnpStateFlags |= USBPORT_PNP_STATE_STARTED;

    return STATUS_SUCCESS;
}

static
VOID
USBPORT_EndRootHub(
    _In_ PDEVICE_OBJECT PdoDevice)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;

    if (!(PdoExtension->CommonExtension.PnpStateFlags & USBPORT_PNP_STATE_STARTED))
        return;

    USBPORT_StopRootHub(PdoDevice);
    PdoExtension->CommonExtension.PnpStateFlags &= ~USBPORT_PNP_STATE_STARTED;
}

/* The root hub has no driver below it, but the controller is on the way too and has to hear of it */
static
NTSTATUS
USBPORT_NotifyRootHubUsage(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIO_STACK_LOCATION Stack)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    NTSTATUS Status = USBPORT_SendPnpRequest(PdoExtension->FdoDevice, Stack);

    if (NT_SUCCESS(Status))
        USBPORT_CountUsage(PdoDevice, &PdoExtension->CommonExtension, Stack);

    return Status;
}

NTSTATUS
NTAPI
USBPORT_PdoPnP(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension = PdoDevice->DeviceExtension;
    PDEVICE_OBJECT FdoDevice = PdoExtension->FdoDevice;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;

    PAGED_CODE();

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = USBPORT_BeginRootHub(PdoDevice);
            break;

        case IRP_MN_STOP_DEVICE:
            USBPORT_EndRootHub(PdoDevice);
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            /* The device object stays: the controller still has this root hub, and it can be enabled again */
            USBPORT_EndRootHub(PdoDevice);
            PdoExtension->CommonExtension.PnpStateFlags |= USBPORT_PNP_STATE_FAILED;
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (Stack->Parameters.QueryDeviceRelations.Type == TargetDeviceRelation)
                Status = USBPORT_QueryRootHubRelations(PdoDevice, &Irp->IoStatus);
            break;

        case IRP_MN_QUERY_INTERFACE:
            Status = USBPORT_PdoQueryInterface(FdoDevice, PdoDevice, Irp);
            break;

        case IRP_MN_QUERY_CAPABILITIES:
            *Stack->Parameters.DeviceCapabilities.Capabilities = PdoExtension->Capabilities;
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_ID:
            Status = USBPORT_QueryRootHubId(FdoDevice->DeviceExtension, Stack->Parameters.QueryId.IdType,
                                            &Irp->IoStatus);
            break;

        case IRP_MN_QUERY_BUS_INFORMATION:
            Status = USBPORT_QueryRootHubBus(&Irp->IoStatus);
            break;

        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            Status = USBPORT_NotifyRootHubUsage(PdoDevice, Stack);
            break;

        case IRP_MN_READ_CONFIG:
        case IRP_MN_WRITE_CONFIG:
        case IRP_MN_EJECT:
        case IRP_MN_SET_LOCK:
            Status = STATUS_NOT_SUPPORTED;
            break;

        default:
            break;
    }

    return USBPORT_CompletePnp(Irp, Status);
}
