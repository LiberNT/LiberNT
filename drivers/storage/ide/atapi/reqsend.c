/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A request that has its slot is made ready and given to the channel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "ataqueue.h"

static DRIVER_LIST_CONTROL AtaReqListReady;
static DRIVER_CONTROL AtaReqControllerReady;

/* START **********************************************************************/

/* Called with the interrupt lock held. While the port thread handles an error, only its own commands start */
static
BOOLEAN
AtaReqStart(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATA_DEVICE_REQUEST Request)
{
    ULONG SlotBit = 1UL << Request->Slot;

    ASSERT(PortData->Slots[Request->Slot] == Request && !(PortData->ActiveSlotsBitmap & SlotBit));

    if (Request->Flags & REQUEST_FLAG_INTERNAL)
    {
        /* A channel that waits for its reset would never answer */
        if (PortData->Worker.EventsPending & ACTION_PORT_RESET)
            return FALSE;
    }
    else if (!(PortData->InterruptFlags & PORT_INT_FLAG_IS_IO_ACTIVE))
    {
        _InterlockedOr(&AtaReqDevice(Request)->QueueFlags, QUEUE_FLAG_FROZEN_PORT_BUSY);
        return FALSE;
    }

    PortData->ActiveSlotsBitmap |= SlotBit;

    /* The channel returns TRUE for a command that has ended by now, and that needs no time limit */
    if (!PortData->StartIo(PortData->ChannelContext, Request))
        PortData->TimerCount[Request->Slot] = Request->TimeOut;

    return TRUE;
}

static
VOID
AtaReqIssue(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_PORT_DATA PortData = AtaReqPort(Request);
    BOOLEAN IsStarted;
    KIRQL OldIrql;

    PortData->PrepareIo(PortData->ChannelContext, Request);

    OldIrql = KeAcquireInterruptSpinLock(PortData->InterruptObject);
    IsStarted = AtaReqStart(PortData, Request);
    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldIrql);

    /* A request that was started may be completed and gone */
    if (IsStarted)
        return;

    AtaReqEnd(Request,
              (Request->Flags & REQUEST_FLAG_INTERNAL) ? SRB_STATUS_BUS_RESET : SRB_STATUS_BUSY,
              REQUEST_STATE_REQUEUE);
}

static
VOID
AtaReqIssueDma(
    _In_ PATA_DEVICE_REQUEST Request,
    _In_ PSCATTER_GATHER_LIST SgList)
{
    PATAPORT_PORT_DATA PortData = AtaReqPort(Request);

    Request->Flags |= REQUEST_FLAG_HAS_SG_LIST;
    Request->SgList = SgList;
    PortData->PreparePrdTable(PortData->ChannelContext, Request, SgList);

    AtaReqIssue(Request);
}

/* The adapter calls this when it has enough map registers, which can be later */
static
VOID
NTAPI
AtaReqListReady(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PSCATTER_GATHER_LIST ScatterGather,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    AtaReqIssueDma(Context, ScatterGather);
}

static
BOOLEAN
AtaReqGetList(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATA_DEVICE_REQUEST Request)
{
    PDMA_ADAPTER Adapter = PortData->DmaAdapter;
    BOOLEAN WriteToDevice = (Request->Flags & REQUEST_FLAG_DATA_OUT) != 0;
    NTSTATUS Status;

    Status = Adapter->DmaOperations->GetScatterGatherList(Adapter, PortData->ChannelObject, Request->Mdl,
                                                          Request->DataBuffer, Request->DataTransferLength,
                                                          AtaReqListReady, Request, WriteToDevice);
    return NT_SUCCESS(Status);
}

static
PVOID
AtaReqMapReserved(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATA_DEVICE_REQUEST Request)
{
    PVOID Address;

    if (!PortData->ReservedVaSpace ||
        ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Request->Mdl),
                                       MmGetMdlByteCount(Request->Mdl)) > ATA_RESERVED_PAGES)
    {
        return NULL;
    }

    if (_InterlockedCompareExchange(&PortData->ReservedMappingLock, 1, 0) != 0)
        return NULL;

    Address = MmMapLockedPagesWithReservedMapping(PortData->ReservedVaSpace, ATAPORT_TAG, Request->Mdl, MmCached);
    if (!Address)
    {
        _InterlockedExchange(&PortData->ReservedMappingLock, 0);
        return NULL;
    }

    Request->Flags = Request->Flags | REQUEST_FLAG_HAS_RESERVED_MAPPING;
    return Address;
}

static
BOOLEAN
AtaReqMapData(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATA_DEVICE_REQUEST Request)
{
    PUCHAR Address;

    Address = MmGetSystemAddressForMdlSafe(Request->Mdl, HighPagePriority);
    if (!Address)
        Address = AtaReqMapReserved(PortData, Request);
    if (!Address)
        return FALSE;

    Request->DataBuffer = Address + ((PUCHAR)Request->DataBuffer - (PUCHAR)MmGetMdlVirtualAddress(Request->Mdl));
    return TRUE;
}

static
VOID
AtaReqSendLocalBuffer(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PATA_DEVICE_REQUEST Request)
{
    PSCATTER_GATHER_LIST SgList = (PSCATTER_GATHER_LIST)Device->PortData->LocalSgListBuffer;

    if (Request->Flags & REQUEST_FLAG_PROGRAM_DMA)
    {
        SgList->Elements[0].Length = Request->DataTransferLength;
        AtaReqIssueDma(Request, SgList);
    }
    else
    {
        Request->DataBuffer = Device->LocalBuffer;
        AtaReqIssue(Request);
    }
}

/* For a buffer of the driver, which has no MDL of the caller */
BOOLEAN
AtaReqAllocateMdl(
    _In_ PATA_DEVICE_REQUEST Request)
{
    Request->Mdl = IoAllocateMdl(Request->DataBuffer, Request->DataTransferLength, FALSE, FALSE, NULL);

    if (Request->Mdl)
    {
        Request->Flags |= REQUEST_FLAG_HAS_MDL;
        MmBuildMdlForNonPagedPool(Request->Mdl);
    }

    return Request->Mdl != NULL;
}

VOID
AtaReqSend(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_IO_CONTEXT Device = AtaReqDevice(Request);
    BOOLEAN DmaOnly = (Device->DeviceFlags & DEVICE_PIO_VIA_DMA) != 0;
    PULONG IdleCounter;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (DmaOnly)
        Request->Flags |= REQUEST_FLAG_PROGRAM_DMA;

    ASSERT(!(Request->Flags & REQUEST_FLAG_DMA) || (Request->Flags & REQUEST_FLAG_PROGRAM_DMA));

    /* A removal takes the counter away while the last command is sent */
    IdleCounter = ReadPointerNoFence((PVOID const volatile *)&Device->PowerIdleCounter);
    if (IdleCounter && !(Request->Flags & REQUEST_FLAG_NO_KEEP_AWAKE))
        PoSetDeviceBusy(IdleCounter);

    if (Request->Flags & REQUEST_FLAG_HAS_LOCAL_BUFFER)
    {
        AtaReqSendLocalBuffer(Device, Request);
        return;
    }

    if (Request->Flags & (REQUEST_FLAG_DATA_IN | REQUEST_FLAG_DATA_OUT))
    {
        if (Request->Flags & REQUEST_FLAG_PROGRAM_DMA)
        {
            if (AtaReqGetList(Device->PortData, Request))
                return;

            if (DmaOnly || !AtaReqDmaTransferToPioTransfer(Request))
            {
                AtaReqEnd(Request, SRB_STATUS_INSUFFICIENT_RESOURCES, REQUEST_STATE_REQUEUE);
                return;
            }
        }

        if (!AtaReqMapData(Device->PortData, Request))
        {
            AtaReqEnd(Request, SRB_STATUS_INSUFFICIENT_RESOURCES, REQUEST_STATE_REQUEUE);
            return;
        }
    }

    AtaReqIssue(Request);
}

/* The end of the request gives the controller back */
static
IO_ALLOCATION_ACTION
NTAPI
AtaReqControllerReady(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID Context)
{
    AtaReqSend(Context);
    return KeepObject;
}

/* The channels of a simplex adapter take turns */
VOID
AtaReqStartOnChannel(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_PORT_DATA PortData = AtaReqPort(Request);

    if (PortData->PortFlags & PORT_FLAG_IS_SIMPLEX)
        IoAllocateController(PortData->HwSyncObject, PortData->ChannelObject, AtaReqControllerReady, Request);
    else
        AtaReqSend(Request);
}
