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
    PDMA_ADAPTER DmaAdapter = ChanData->DmaAdapter;

    PAGED_CODE();

    if (DmaAdapter)
    {
        ChanData->FreeMemory(ChanData);
        ChanData->DmaAdapter = NULL;
        DmaAdapter->DmaOperations->PutDmaAdapter(DmaAdapter);
    }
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
    Description.MaximumLength = ChanData->StartedLength;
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
    ChanData->StartedLength = min(ChanData->StartedLength, ChanData->MaximumPhysicalPages << PAGE_SHIFT);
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
        PataReleaseChannel((PCHANNEL_DATA_PATA)ChanData);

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
        AtaAcpiGetTimingMode(PdoExt->Common.Self, &ChanData->FirmwareTimings))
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

    if ((ChanData->StartedModes & ~PIO_ALL) && !NT_SUCCESS(PciIdeXAllocateDma(PdoExt->Common.FdoExt, ChanData)))
        ChanData->StartedModes &= PIO_ALL;

    if (!ChanData->DmaAdapter)
    {
        /* An AHCI port cannot do without */
        if (ChanData->ChanInfo & CHANNEL_FLAG_PIO_VIA_DMA)
            return STATUS_INSUFFICIENT_RESOURCES;

        ChanData->MaximumPhysicalPages = BYTES_TO_PAGES(ChanData->StartedLength);
    }

    return IsIde ? PataConnectInterrupt((PCHANNEL_DATA_PATA)ChanData) : STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXStartChannel(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _In_opt_ PCM_RESOURCE_LIST ResourcesTranslated)
{
    PCHANNEL_DATA_COMMON Channel = PdoExt->ChanData;
    NTSTATUS Status;

    PAGED_CODE();

    if (!Channel)
        return STATUS_DEVICE_NOT_READY;

    /* It is started already */
    if (Channel->InterruptObject || Channel->DmaAdapter)
        return STATUS_SUCCESS;

    Channel->StartedModes = Channel->TransferModeSupported;
    Channel->StartedLength = Channel->MaximumTransferLength;
    if (!Channel->StartedLength)
        Channel->StartedLength = ATA_MAX_TRANSFER_LENGTH;

    Status = PciIdeXTakeResources(PdoExt, ResourcesTranslated);
    if (!NT_SUCCESS(Status))
        PciIdeXStopChannel(PdoExt);

    return Status;
}

CODE_SEG("PAGE")
VOID
PciIdeXDeleteChannel(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _In_opt_ PVOID LockTag)
{
    PFDO_DEVICE_EXTENSION FdoExt = PdoExt->Common.FdoExt;

    PAGED_CODE();

    PciIdeXStopChannel(PdoExt);
    IoReleaseRemoveLockAndWait(&PdoExt->Common.Users, LockTag);

    ExAcquireFastMutex(&FdoExt->ChannelsMutex);
    RemoveEntryList(&PdoExt->Link);
    ExReleaseFastMutex(&FdoExt->ChannelsMutex);

    IoDeleteDevice(PdoExt->Common.Self);
}

/* PNP REQUESTS ***************************************************************/

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXReportTarget(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Request = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_RELATIONS Relations;

    PAGED_CODE();

    /* A channel has no other relations */
    if (Request->Parameters.QueryDeviceRelations.Type != TargetDeviceRelation)
        return Irp->IoStatus.Status;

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

/* Called with the remove lock held */
static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXChannelPnp(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status; /* the answer to every request that is not known here */

    PAGED_CODE();

    switch (IoStack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = PciIdeXStartChannel(PdoExt, IoStack->Parameters.StartDevice.AllocatedResourcesTranslated);
            break;

        /* A device that its controller still reports outlives its remove, and can be started again */
        case IRP_MN_REMOVE_DEVICE:
            if (PdoExt->IsReportedGone)
            {
                PciIdeXDeleteChannel(PdoExt, Irp);
                return PciIdeXCompleteIrp(Irp, STATUS_SUCCESS);
            }

            PciIdeXStopChannel(PdoExt);
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            PciIdeXStopChannel(PdoExt);
            Status = STATUS_SUCCESS;
            break;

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
    }

    PciIdeXCompleteIrp(Irp, Status);

    IoReleaseRemoveLock(&PdoExt->Common.Users, Irp);
    return Status;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
PciIdeXDispatchPnp(
    _In_ PDEVICE_OBJECT Device,
    _Inout_ PIRP Irp)
{
    PCOMMON_DEVICE_EXTENSION DeviceExtension = Device->DeviceExtension;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoAcquireRemoveLock(&DeviceExtension->Users, Irp);
    if (!NT_SUCCESS(Status))
        return PciIdeXCompleteIrp(Irp, Status);

    if (IS_FDO(DeviceExtension))
        return PciIdeXControllerPnp((PFDO_DEVICE_EXTENSION)DeviceExtension, Irp);

    return PciIdeXChannelPnp((PPDO_DEVICE_EXTENSION)DeviceExtension, Irp);
}
