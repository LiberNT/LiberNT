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

/* FUNCTIONS ******************************************************************/

static
VOID
AtaReqReturnToQueue(
    _In_ PATA_DEVICE_REQUEST Request,
    _In_ UCHAR SrbStatus)
{
    Request->SrbStatus = SrbStatus;
    Request->InternalState = REQUEST_STATE_REQUEUE;

    AtaReqStartCompletionDpc(Request);
}

static
VOID
AtaReqIssue(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_IO_CONTEXT Device = (PATAPORT_IO_CONTEXT)Request->Device;
    PATAPORT_PORT_DATA PortData = Device->PortData;
    BOOLEAN IsInternal = (Request->Flags & REQUEST_FLAG_INTERNAL) != 0;
    BOOLEAN Accepted;
    KIRQL OldIrql;

    ASSERT(PortData->Slots[Request->Slot] == Request);

    PortData->PrepareIo(PortData->ChannelContext, Request);

    OldIrql = KeAcquireInterruptSpinLock(PortData->InterruptObject);

    /* A channel that waits for its reset would never answer the command of the port thread */
    if (IsInternal)
        Accepted = !(PortData->Worker.EventsPending & ACTION_PORT_RESET);
    else
        Accepted = (PortData->InterruptFlags & PORT_INT_FLAG_IS_IO_ACTIVE) != 0;

    if (Accepted)
    {
        ASSERT(!(PortData->ActiveSlotsBitmap & (1UL << Request->Slot)));
        PortData->ActiveSlotsBitmap |= 1UL << Request->Slot;

        if (!PortData->StartIo(PortData->ChannelContext, Request))
            PortData->TimerCount[Request->Slot] = Request->TimeOut;
    }
    else if (!IsInternal)
    {
        _InterlockedOr(&Device->QueueFlags, QUEUE_FLAG_FROZEN_PORT_BUSY);
    }

    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldIrql);

    if (!Accepted)
        AtaReqReturnToQueue(Request, IsInternal ? SRB_STATUS_BUS_RESET : SRB_STATUS_BUSY);
}

static
VOID
NTAPI
AtaReqListReady(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PSCATTER_GATHER_LIST SgList,
    _In_ PVOID Context)
{
    PATA_DEVICE_REQUEST Request = Context;
    PATAPORT_PORT_DATA PortData = ((PATAPORT_IO_CONTEXT)Request->Device)->PortData;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    Request->SgList = SgList;
    Request->Flags |= REQUEST_FLAG_HAS_SG_LIST;

    PortData->PreparePrdTable(PortData->ChannelContext, Request, SgList);
    AtaReqIssue(Request);
}

static
BOOLEAN
AtaReqGetList(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATA_DEVICE_REQUEST Request)
{
    PDMA_ADAPTER DmaAdapter = PortData->DmaAdapter;

    return NT_SUCCESS(DmaAdapter->DmaOperations->GetScatterGatherList(DmaAdapter,
                                                                      PortData->ChannelObject,
                                                                      Request->Mdl,
                                                                      Request->DataBuffer,
                                                                      Request->DataTransferLength,
                                                                      AtaReqListReady,
                                                                      Request,
                                                                      !!(Request->Flags & REQUEST_FLAG_DATA_OUT)));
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
    if (Address)
        Request->Flags |= REQUEST_FLAG_HAS_RESERVED_MAPPING;
    else
        _InterlockedExchange(&PortData->ReservedMappingLock, 0);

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
        AtaReqListReady(Device->PortData->ChannelObject, NULL, SgList, Request);
    }
    else
    {
        Request->DataBuffer = Device->LocalBuffer;
        AtaReqIssue(Request);
    }
}

BOOLEAN
AtaReqAllocateMdl(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PMDL Mdl = IoAllocateMdl(Request->DataBuffer, Request->DataTransferLength, FALSE, FALSE, NULL);

    if (!Mdl)
        return FALSE;

    MmBuildMdlForNonPagedPool(Mdl);

    Request->Mdl = Mdl;
    Request->Flags |= REQUEST_FLAG_HAS_MDL;
    return TRUE;
}

VOID
AtaReqSendRequest(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_IO_CONTEXT Device = (PATAPORT_IO_CONTEXT)Request->Device;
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
                AtaReqReturnToQueue(Request, SRB_STATUS_INSUFFICIENT_RESOURCES);
                return;
            }
        }

        if (!AtaReqMapData(Device->PortData, Request))
        {
            AtaReqReturnToQueue(Request, SRB_STATUS_INSUFFICIENT_RESOURCES);
            return;
        }
    }

    AtaReqIssue(Request);
}

static
IO_ALLOCATION_ACTION
NTAPI
AtaReqControllerReady(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(MapRegisterBase);

    AtaReqSendRequest(Context);
    return KeepObject;
}

VOID
AtaReqStartOnChannel(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_PORT_DATA PortData = ((PATAPORT_IO_CONTEXT)Request->Device)->PortData;

    if (PortData->PortFlags & PORT_FLAG_IS_SIMPLEX)
        IoAllocateController(PortData->HwSyncObject, PortData->ChannelObject, AtaReqControllerReady, Request);
    else
        AtaReqSendRequest(Request);
}
