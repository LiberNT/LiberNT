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
    _In_ ATA_CONTROLLER_ROUTINE *Routine)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Controller->Lock, &OldIrql);
    Routine(Controller);
    KeReleaseSpinLock(&Controller->Lock, OldIrql);
}

static
CODE_SEG("PAGE")
VOID
PciIdeXFreeBlock(
    _Inout_ PVOID *Block)
{
    PAGED_CODE();

    if (*Block)
        ExFreePoolWithTag(*Block, TAG_PCIIDEX);
    *Block = NULL;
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

    PciIdeXFreeBlock(&Controller->ChanDataBlock);
    PciIdeXFreeBlock(&Controller->HwExt);

    if (Controller->SimplexObject)
        IoDeleteController(Controller->SimplexObject);
    Controller->SimplexObject = NULL;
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

    return Status == STATUS_NO_MATCH ? PciIdeProbeController(Controller) : Status;
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXFdoStartDevice(
    _In_ PVOID Context,
    _In_ PCM_RESOURCE_LIST Resources)
{
    PFDO_DEVICE_EXTENSION FdoExt = Context;
    PATA_CONTROLLER Controller = &FdoExt->Controller;
    NTSTATUS Status;

    PAGED_CODE();

    /* What the chip files leave as it is. Only the way the controller was found outlives a stop */
    Controller->Flags = (Controller->Flags & CTRL_FLAG_NON_PNP) | CTRL_FLAG_NATIVE_PCI;
    Controller->QueueDepth = PATA_CHANNEL_QUEUE_DEPTH;
    Controller->AlignmentRequirement = ATA_MIN_BUFFER_ALIGNMENT;
    Controller->AttachChannel = PataAttachChannel;
    Controller->ChannelEnableBits = NULL;

    Status = PciIdeXMatchController(Controller, Resources);
    if (NT_SUCCESS(Status))
    {
        PciIdeXBindChannels(FdoExt);
        if (Controller->Start)
            PciIdeXCallWithLock(Controller, Controller->Start);
    }
    else
    {
        PciIdeXStopController(FdoExt);
    }

    return Status;
}

CODE_SEG("PAGE")
VOID
PciIdeXFdoRemoveDevice(
    _In_ PVOID Context)
{
    PFDO_DEVICE_EXTENSION FdoExt = Context;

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

    PAGED_CODE();

    if (!IoForwardIrpSynchronously(FdoExt->Common.LowerDeviceObject, Irp))
        return STATUS_UNSUCCESSFUL;
    if (Irp->IoStatus.Status != STATUS_NOT_SUPPORTED)
        return Irp->IoStatus.Status;

    return PciIdeXReturnText(Irp, GenericId, sizeof(GenericId));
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
PciIdeXPassDown(
    _In_ PDEVICE_OBJECT LowerDeviceObject,
    _Inout_ PIRP Irp)
{
    PAGED_CODE();

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(LowerDeviceObject, Irp);
}

/* The controller device is gone when this returns */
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
    Status = PciIdeXPassDown(LowerDeviceObject, Irp);

    IoDetachDevice(LowerDeviceObject);
    IoDeleteDevice(FdoExt->Common.Self);

    return Status;
}

/* Called with the remove lock held. The bus gets each request that is not answered here, with its status so far */
CODE_SEG("PAGE")
NTSTATUS
PciIdeXControllerPnp(
    _In_ PFDO_DEVICE_EXTENSION FdoExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN IsAnswered = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    switch (IoStack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = PciIdeXStartRequest(FdoExt, Irp);
            IsAnswered = TRUE;
            break;

        case IRP_MN_STOP_DEVICE:
            PciIdeXStopController(FdoExt);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            return PciIdeXRemoveRequest(FdoExt, Irp);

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

            Status = PciIdeXReportChannels(FdoExt, Irp);
            if (NT_SUCCESS(Status))
                Irp->IoStatus.Status = Status;
            else
                IsAnswered = TRUE;
            break;

        case IRP_MN_QUERY_INTERFACE:
            Status = PciIdeXQueryInterruptTranslator(&FdoExt->Controller, IoStack);
            if (Status != STATUS_NOT_SUPPORTED)
                Irp->IoStatus.Status = Status;
            break;

        case IRP_MN_QUERY_ID:
            if (IoStack->Parameters.QueryId.IdType == BusQueryHardwareIDs ||
                IoStack->Parameters.QueryId.IdType == BusQueryCompatibleIDs)
            {
                Status = PciIdeXQueryControllerId(FdoExt, Irp);
                IsAnswered = TRUE;
            }
            break;

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            PciIdeXPnpQueryPnpDeviceState(&FdoExt->Common, Irp);
            break;

        /* The bus counts the request too, and has had it when this returns */
        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            Status = PciIdeXPnpQueryDeviceUsageNotification(&FdoExt->Common, Irp);
            IsAnswered = TRUE;
            break;

        default:
            break;
    }

    Status = IsAnswered ? PciIdeXCompleteIrp(Irp, Status) : PciIdeXPassDown(FdoExt->Common.LowerDeviceObject, Irp);

    IoReleaseRemoveLock(&FdoExt->Common.RemoveLock, Irp);
    return Status;
}
