/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The channel device: start, stop, remove and its PnP requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

/* START AND STOP *************************************************************/

static
CODE_SEG("PAGE")
VOID
PciIdeXFreeDma(
    _In_ PCHANNEL_DATA_COMMON ChanData)
{
    PAGED_CODE();

    if (!ChanData->DmaAdapter)
        return;

    ChanData->FreeMemory(ChanData);
    ChanData->DmaAdapter->DmaOperations->PutDmaAdapter(ChanData->DmaAdapter);
    ChanData->DmaAdapter = NULL;
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXAllocateDma(
    _In_ PFDO_DEVICE_EXTENSION FdoExt,
    _In_ PCHANNEL_DATA_COMMON ChanData)
{
    DEVICE_DESCRIPTION Description;
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(&Description, sizeof(Description));
    Description.Version = DEVICE_DESCRIPTION_VERSION;
    Description.Master = TRUE;
    Description.ScatterGather = TRUE;
    Description.InterfaceType = PCIBus;
    Description.MaximumLength = ChanData->MaximumTransferLength;
    if (ChanData->ChanInfo & CHANNEL_FLAG_64_BIT_DMA)
        Description.Dma64BitAddresses = TRUE;
    else
        Description.Dma32BitAddresses = TRUE;

    ChanData->DmaAdapter = IoGetDmaAdapter(FdoExt->Common.LowerDeviceObject,
                                           &Description,
                                           &ChanData->MaximumPhysicalPages);
    if (!ChanData->DmaAdapter)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = ChanData->AllocateMemory(ChanData);
    if (!NT_SUCCESS(Status))
    {
        PciIdeXFreeDma(ChanData);
        return Status;
    }

    /* The adapter can have fewer map registers than the longest transfer has pages */
    ChanData->Current.MaximumTransferLength = min(ChanData->Current.MaximumTransferLength,
                                                  ChanData->MaximumPhysicalPages << PAGE_SHIFT);
    return STATUS_SUCCESS;
}

/* Gives back all that a start has taken, a finished one as well as one that failed in the middle */
static
CODE_SEG("PAGE")
VOID
PciIdeXStopChannel(
    _In_ PPDO_DEVICE_EXTENSION PdoExt)
{
    PCHANNEL_DATA_COMMON ChanData = PdoExt->ChanData;

    PAGED_CODE();

    /* The controller was stopped before, and its channels with it */
    if (!ChanData)
        return;

    if (!(ChanData->Controller->Flags & CTRL_FLAG_IS_AHCI))
        PciIdeFreeResources(ChanData);

    PciIdeXFreeDma(ChanData);
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXAssignIdeRegisters(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _In_opt_ PCM_RESOURCE_LIST ResourcesTranslated)
{
    PCHANNEL_DATA_PATA ChanData = (PCHANNEL_DATA_PATA)PdoExt->ChanData;
    NTSTATUS Status;

    PAGED_CODE();

    if (!(ChanData->Controller->Flags & CTRL_FLAG_MANUAL_RES))
    {
        Status = PciIdeParseResources(ChanData, ResourcesTranslated);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    /* Only the first answer has the timings of the firmware, a later one those the driver has set */
    if (!(ChanData->ChanInfo & CHANNEL_FLAG_HAS_ACPI_GTM) &&
        AtaAcpiGetTimingMode(PdoExt->Common.Self, &ChanData->CurrentTimingMode))
    {
        ChanData->ChanInfo |= CHANNEL_FLAG_HAS_ACPI_GTM;
    }

    return STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXTakeResources(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _In_opt_ PCM_RESOURCE_LIST ResourcesTranslated)
{
    PCHANNEL_DATA_COMMON ChanData = PdoExt->ChanData;
    const BOOLEAN IsIde = !(ChanData->Controller->Flags & CTRL_FLAG_IS_AHCI);
    NTSTATUS Status;

    PAGED_CODE();

    if (IsIde)
    {
        Status = PciIdeXAssignIdeRegisters(PdoExt, ResourcesTranslated);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if ((ChanData->Current.TransferModeSupported & ~PIO_ALL) &&
        !NT_SUCCESS(PciIdeXAllocateDma(PdoExt->Common.FdoExt, ChanData)))
    {
        ChanData->Current.TransferModeSupported &= PIO_ALL;
    }

    if (!ChanData->DmaAdapter)
    {
        /* An AHCI port cannot do without */
        if (ChanData->ChanInfo & CHANNEL_FLAG_PIO_VIA_DMA)
            return STATUS_INSUFFICIENT_RESOURCES;

        ChanData->MaximumPhysicalPages = BYTES_TO_PAGES(ChanData->Current.MaximumTransferLength);
    }

    return IsIde ? PciIdeConnectInterrupt(ChanData) : STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXStartChannel(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _In_opt_ PCM_RESOURCE_LIST ResourcesTranslated)
{
    PCHANNEL_DATA_COMMON ChanData = PdoExt->ChanData;
    NTSTATUS Status;

    PAGED_CODE();

    if (!ChanData)
        return STATUS_DEVICE_NOT_READY;

    /* It is started already */
    if (ChanData->InterruptObject || ChanData->DmaAdapter)
        return STATUS_SUCCESS;

    if (ChanData->MaximumTransferLength == 0)
        ChanData->MaximumTransferLength = ATA_MAX_TRANSFER_LENGTH;
    ChanData->Current.MaximumTransferLength = ChanData->MaximumTransferLength;
    ChanData->Current.TransferModeSupported = ChanData->TransferModeSupported;

    Status = PciIdeXTakeResources(PdoExt, ResourcesTranslated);
    if (!NT_SUCCESS(Status))
        PciIdeXStopChannel(PdoExt);

    return Status;
}

/*
 * The caller holds the remove lock with the IRP as its tag, or with NULL if the controller takes its channels along.
 * A device that its controller still reports stays, and can be started again.
 */
CODE_SEG("PAGE")
NTSTATUS
PciIdeXPdoRemoveDevice(
    _In_ PPDO_DEVICE_EXTENSION PdoExtension,
    _In_ PIRP Irp,
    _In_ BOOLEAN FinalRemove)
{
    PFDO_DEVICE_EXTENSION FdoExt = PdoExtension->Common.FdoExt;
    const BOOLEAN IsMissing = FinalRemove && (PdoExtension->Flags & PDO_FLAG_REPORTED_MISSING);

    PAGED_CODE();

    PciIdeXStopChannel(PdoExtension);

    if (IsMissing)
    {
        IoReleaseRemoveLockAndWait(&PdoExtension->Common.RemoveLock, Irp);

        ExAcquireFastMutex(&FdoExt->PdoListSyncMutex);
        RemoveEntryList(&PdoExtension->ListEntry);
        ExReleaseFastMutex(&FdoExt->PdoListSyncMutex);

        IoDeleteDevice(PdoExtension->Common.Self);
    }

    if (Irp)
    {
        Irp->IoStatus.Status = STATUS_SUCCESS;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }

    if (!IsMissing)
        IoReleaseRemoveLock(&PdoExtension->Common.RemoveLock, Irp);

    return STATUS_SUCCESS;
}

/* PNP REQUESTS ***************************************************************/

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXReportTarget(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    PDEVICE_RELATIONS Relations;

    PAGED_CODE();

    Relations = ExAllocatePoolUninitialized(PagedPool, sizeof(*Relations), TAG_PCIIDEX);
    if (!Relations)
        return STATUS_INSUFFICIENT_RESOURCES;

    ObReferenceObject(PdoExt->Common.Self);
    Relations->Count = 1;
    Relations->Objects[0] = PdoExt->Common.Self;
    Irp->IoStatus.Information = (ULONG_PTR)Relations;

    return STATUS_SUCCESS;
}

/* The capabilities are the ones of the controller. The address is the one ACPI knows the channel or the port by */
static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryCapabilities(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _In_ PIRP Irp)
{
    PFDO_DEVICE_EXTENSION FdoExt = PdoExt->Common.FdoExt;
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    DEVICE_CAPABILITIES Capabilities;
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(&Capabilities, sizeof(Capabilities));
    Capabilities.Size = sizeof(Capabilities);
    Capabilities.Version = 1;
    Capabilities.Address = MAXULONG;
    Capabilities.UINumber = MAXULONG;

    Status = PciIdeXPnpRepeatRequest(&PdoExt->Common, Irp, &Capabilities);
    if (!NT_SUCCESS(Status))
        return Status;

    Capabilities.UniqueID = FALSE;
    Capabilities.Address = PdoExt->Channel;
    if (FdoExt->Controller.Flags & CTRL_FLAG_IS_AHCI)
        Capabilities.Address = (PdoExt->Channel << 16) | 0xFFFF;

    *IoStack->Parameters.DeviceCapabilities.Capabilities = Capabilities;
    return STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXDispatchChannelPnp(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoAcquireRemoveLock(&PdoExt->Common.RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    switch (IoStack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = PciIdeXStartChannel(PdoExt, IoStack->Parameters.StartDevice.AllocatedResourcesTranslated);
            break;

        case IRP_MN_STOP_DEVICE:
            PciIdeXStopChannel(PdoExt);
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            return PciIdeXPdoRemoveDevice(PdoExt, Irp, IoStack->MinorFunction == IRP_MN_REMOVE_DEVICE);

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
            Status = STATUS_SUCCESS;
            if (PdoExt->Common.PageFiles || PdoExt->Common.HibernateFiles || PdoExt->Common.DumpFiles)
                Status = STATUS_DEVICE_BUSY;
            break;

        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            Status = Irp->IoStatus.Status;
            if (IoStack->Parameters.QueryDeviceRelations.Type == TargetDeviceRelation)
                Status = PciIdeXReportTarget(PdoExt, Irp);
            break;

        case IRP_MN_QUERY_CAPABILITIES:
            Status = PciIdeXQueryCapabilities(PdoExt, Irp);
            break;

        case IRP_MN_QUERY_ID:
            Status = PciIdeXQueryChannelId(PdoExt, Irp);
            break;

        case IRP_MN_QUERY_DEVICE_TEXT:
            Status = PciIdeXQueryChannelText(PdoExt, Irp);
            break;

        case IRP_MN_QUERY_RESOURCES:
            Status = PciIdeXQueryChannelResources(PdoExt, Irp);
            break;

        case IRP_MN_QUERY_RESOURCE_REQUIREMENTS:
            Status = PciIdeXQueryChannelRequirements(PdoExt, Irp);
            break;

        case IRP_MN_QUERY_INTERFACE:
            Status = PciIdeXQueryChannelInterface(PdoExt, Irp);
            break;

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            Status = PciIdeXPnpQueryPnpDeviceState(&PdoExt->Common, Irp);
            break;

        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            Status = PciIdeXPnpQueryDeviceUsageNotification(&PdoExt->Common, Irp);
            break;

        default:
            Status = Irp->IoStatus.Status;
            break;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    IoReleaseRemoveLock(&PdoExt->Common.RemoveLock, Irp);
    return Status;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
PciIdeXDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PAGED_CODE();

    if (IS_FDO(DeviceObject->DeviceExtension))
        return PciIdeXFdoDispatchPnp(DeviceObject->DeviceExtension, Irp);

    return PciIdeXDispatchChannelPnp(DeviceObject->DeviceExtension, Irp);
}
