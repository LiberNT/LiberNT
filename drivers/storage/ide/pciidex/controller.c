/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The controller device: start, stop, remove and its PnP requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

/* START AND STOP *************************************************************/

static
DECLSPEC_NOINLINE_FROM_PAGED
VOID
PciIdeXCallWithLock(
    _In_ PATA_CONTROLLER Controller,
    _In_ PCONTROLLER_START Routine)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Controller->Lock, &OldIrql);
    Routine(Controller);
    KeReleaseSpinLock(&Controller->Lock, OldIrql);
}

/* Undoes a start, a finished one as well as one that failed in the middle */
static
CODE_SEG("PAGE")
VOID
PciIdeXStopController(
    _In_ PFDO_DEVICE_EXTENSION FdoExt)
{
    PATA_CONTROLLER Controller = &FdoExt->Controller;

    PAGED_CODE();

    if (Controller->Stop)
        PciIdeXCallWithLock(Controller, Controller->Stop);
    if (Controller->FreeResources)
        Controller->FreeResources(Controller);

    Controller->Start = NULL;
    Controller->Stop = NULL;
    Controller->FreeResources = NULL;
    Controller->InterruptObject = NULL;

    PciIdeXUnbindChannels(FdoExt);
    PciIdeXReleaseAddressRanges(Controller);

    if (Controller->HwSyncObject)
    {
        IoDeleteController(Controller->HwSyncObject);
        Controller->HwSyncObject = NULL;
    }

    if (Controller->ChanDataBlock)
    {
        ExFreePoolWithTag(Controller->ChanDataBlock, TAG_PCIIDEX);
        Controller->ChanDataBlock = NULL;
    }

    if (Controller->HwExt)
    {
        ExFreePoolWithTag(Controller->HwExt, TAG_PCIIDEX);
        Controller->HwExt = NULL;
    }
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXMatchController(
    _Inout_ PATA_CONTROLLER Controller,
    _In_opt_ PCM_RESOURCE_LIST ResourcesTranslated)
{
    NTSTATUS Status;

    PAGED_CODE();

#if defined(ATA_DETECT_LEGACY_DEVICES)
    if (Controller->Flags & CTRL_FLAG_NON_PNP)
        return PataGetControllerProperties(Controller, ResourcesTranslated);
#endif

    Status = PciIdeXReadConfiguration(Controller, ResourcesTranslated);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = AhciGetControllerProperties(Controller);
    if (Status == STATUS_NO_MATCH)
        Status = PciIdeGetControllerProperties(Controller);

    return Status;
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXFdoStartDevice(
    _In_ PVOID ControllerContext,
    _In_ PCM_RESOURCE_LIST ResourcesTranslated)
{
    PFDO_DEVICE_EXTENSION FdoExt = ControllerContext;
    PATA_CONTROLLER Controller = &FdoExt->Controller;
    NTSTATUS Status;

    PAGED_CODE();

    Controller->Flags &= CTRL_FLAG_NON_PNP;
    Controller->Flags |= CTRL_FLAG_NATIVE_PCI;
    Controller->QueueDepth = PATA_CHANNEL_QUEUE_DEPTH;
    Controller->AlignmentRequirement = ATA_MIN_BUFFER_ALIGNMENT;
    Controller->AttachChannel = PciIdeAttachChannel;
    Controller->ChannelEnableBits = NULL;

    Status = PciIdeXMatchController(Controller, ResourcesTranslated);
    if (!NT_SUCCESS(Status))
    {
        PciIdeXStopController(FdoExt);
        return Status;
    }

    PciIdeXBindChannels(FdoExt);
    if (Controller->Start)
        PciIdeXCallWithLock(Controller, Controller->Start);

    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
VOID
PciIdeXFdoRemoveDevice(
    _In_ PVOID ControllerContext)
{
    PFDO_DEVICE_EXTENSION FdoExt = ControllerContext;

    PAGED_CODE();

    PciIdeXRemoveChannels(FdoExt);
    PciIdeXStopController(FdoExt);

    if (FdoExt->Controller.BusInterfaceDereference)
        FdoExt->Controller.BusInterfaceDereference(FdoExt->Controller.BusInterfaceContext);
}

/* PNP REQUESTS ***************************************************************/

/* The channels of a controller in compatibility mode have ISA interrupts, which the HAL translates for the bus */
static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryInterruptTranslator(
    _In_ PATA_CONTROLLER Controller,
    _In_ PIO_STACK_LOCATION IoStack)
{
    ULONG BusNumber;

    PAGED_CODE();

    if (!IsEqualGUIDAligned(IoStack->Parameters.QueryInterface.InterfaceType, &GUID_TRANSLATOR_INTERFACE_STANDARD) ||
        PtrToUlong(IoStack->Parameters.QueryInterface.InterfaceSpecificData) != CmResourceTypeInterrupt ||
        IoStack->Parameters.QueryInterface.Size < sizeof(TRANSLATOR_INTERFACE) ||
        (Controller->Flags & (CTRL_FLAG_NATIVE_PCI | CTRL_FLAG_NON_PNP)))
    {
        return STATUS_NOT_SUPPORTED;
    }

    return HalGetInterruptTranslator(PCIBus,
                                     0,
                                     InterfaceTypeUndefined,
                                     sizeof(TRANSLATOR_INTERFACE),
                                     IoStack->Parameters.QueryInterface.Version,
                                     (PTRANSLATOR_INTERFACE)IoStack->Parameters.QueryInterface.Interface,
                                     &BusNumber);
}

/* A controller on a bus that gives it no IDs is installed by the generic one */
static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryControllerId(
    _In_ PFDO_DEVICE_EXTENSION FdoExt,
    _Inout_ PIRP Irp)
{
    static const WCHAR GenericId[] = L"*PNP0600\0";
    PWCHAR Buffer;

    PAGED_CODE();

    if (!IoForwardIrpSynchronously(FdoExt->Common.LowerDeviceObject, Irp))
        return STATUS_UNSUCCESSFUL;
    if (Irp->IoStatus.Status != STATUS_NOT_SUPPORTED)
        return Irp->IoStatus.Status;

    Buffer = ExAllocatePoolUninitialized(PagedPool, sizeof(GenericId), TAG_PCIIDEX);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(Buffer, GenericId, sizeof(GenericId));
    Irp->IoStatus.Information = (ULONG_PTR)Buffer;

    return STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXStartRequest(
    _In_ PFDO_DEVICE_EXTENSION FdoExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);

    PAGED_CODE();

    /* The bus first */
    if (!IoForwardIrpSynchronously(FdoExt->Common.LowerDeviceObject, Irp))
        return STATUS_UNSUCCESSFUL;
    if (!NT_SUCCESS(Irp->IoStatus.Status))
        return Irp->IoStatus.Status;

    return PciIdeXFdoStartDevice(FdoExt, IoStack->Parameters.StartDevice.AllocatedResourcesTranslated);
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXRemoveRequest(
    _In_ PFDO_DEVICE_EXTENSION FdoExt,
    _Inout_ PIRP Irp)
{
    PDEVICE_OBJECT LowerDeviceObject = FdoExt->Common.LowerDeviceObject;
    NTSTATUS Status;

    PAGED_CODE();

    IoReleaseRemoveLockAndWait(&FdoExt->Common.RemoveLock, Irp);
    PciIdeXFdoRemoveDevice(FdoExt);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(LowerDeviceObject, Irp);

    IoDetachDevice(LowerDeviceObject);
    IoDeleteDevice(FdoExt->Common.Self);

    return Status;
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXFdoDispatchPnp(
    _In_ PFDO_DEVICE_EXTENSION FdoExtension,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN IsAnswered = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoAcquireRemoveLock(&FdoExtension->Common.RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    switch (IoStack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = PciIdeXStartRequest(FdoExtension, Irp);
            IsAnswered = TRUE;
            break;

        case IRP_MN_STOP_DEVICE:
            PciIdeXStopController(FdoExtension);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            return PciIdeXRemoveRequest(FdoExtension, Irp);

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (IoStack->Parameters.QueryDeviceRelations.Type != BusRelations)
                break;

            Status = PciIdeXReportChannels(FdoExtension, Irp);
            if (NT_SUCCESS(Status))
                Irp->IoStatus.Status = Status;
            else
                IsAnswered = TRUE;
            break;

        case IRP_MN_QUERY_INTERFACE:
            Status = PciIdeXQueryInterruptTranslator(&FdoExtension->Controller, IoStack);
            if (Status != STATUS_NOT_SUPPORTED)
                Irp->IoStatus.Status = Status;
            break;

        case IRP_MN_QUERY_ID:
            if (IoStack->Parameters.QueryId.IdType == BusQueryHardwareIDs ||
                IoStack->Parameters.QueryId.IdType == BusQueryCompatibleIDs)
            {
                Status = PciIdeXQueryControllerId(FdoExtension, Irp);
                IsAnswered = TRUE;
            }
            break;

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            PciIdeXPnpQueryPnpDeviceState(&FdoExtension->Common, Irp);
            break;

        /* The bus counts the request too, and has had it when this returns */
        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            Status = PciIdeXPnpQueryDeviceUsageNotification(&FdoExtension->Common, Irp);
            IsAnswered = TRUE;
            break;

        default:
            break;
    }

    if (IsAnswered)
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    else
    {
        IoSkipCurrentIrpStackLocation(Irp);
        Status = IoCallDriver(FdoExtension->Common.LowerDeviceObject, Irp);
    }

    IoReleaseRemoveLock(&FdoExtension->Common.RemoveLock, Irp);
    return Status;
}
