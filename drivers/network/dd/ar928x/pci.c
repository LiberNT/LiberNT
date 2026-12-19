/*
 * PROJECT:     LiberNT Atheros AR928X PCIe Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI resources, interrupts and descriptor rings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ar928x.h"

#define NDEBUG
#include <debug.h>

C_ASSERT(sizeof(struct ar_tx_desc) == 128);
C_ASSERT(sizeof(struct ar_rx_desc) == 64);
C_ASSERT(ATHN_RXBUFSZ <= PAGE_SIZE);
C_ASSERT(ATHN_TXBUFSZ <= PAGE_SIZE);
C_ASSERT(ATHN_MAX_80211_FRAME + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN + ATHN_CRC_LENGTH <= ATHN_TXBUFSZ);

static
ULONG
AthnTxDescriptorAddress(
    _In_ PATHN_ADAPTER Adapter,
    _In_ ULONG Index)
{
    ASSERT(Index < ATHN_NTXBUFS);
    return Adapter->TxDescriptorsAddress.LowPart + Index * sizeof(struct ar_tx_desc);
}

static
ULONG
AthnRxDescriptorAddress(
    _In_ PATHN_ADAPTER Adapter,
    _In_ ULONG Index)
{
    ASSERT(Index < ATHN_NRXBUFS);
    return Adapter->RxDescriptorsAddress.LowPart + Index * sizeof(struct ar_rx_desc);
}

static
BOOLEAN
AthnAddressFits(
    _In_ NDIS_PHYSICAL_ADDRESS Address,
    _In_ ULONG Length)
{
    return Address.HighPart == 0 && Address.LowPart + Length >= Address.LowPart;
}

static
BOOLEAN
NTAPI
AthnSyncSetInterrupts(
    _In_ NDIS_HANDLE SynchronizeContext)
{
    PATHN_ADAPTER Adapter = SynchronizeContext;

    if (Adapter->InterruptsEnabled)
        AR_WRITE(Adapter, AR_IER, AR_IER_ENABLE);
    else
        AR_WRITE(Adapter, AR_IER, 0);
    (VOID)AR_READ(Adapter, AR_IER);
    return TRUE;
}

static
BOOLEAN
NTAPI
AthnSyncDisable(
    _In_ NDIS_HANDLE SynchronizeContext)
{
    PATHN_ADAPTER Adapter = SynchronizeContext;

    Adapter->InterruptsEnabled = FALSE;
    return AthnSyncSetInterrupts(Adapter);
}

static
BOOLEAN
NTAPI
AthnSyncEnable(
    _In_ NDIS_HANDLE SynchronizeContext)
{
    PATHN_ADAPTER Adapter = SynchronizeContext;

    Adapter->InterruptsEnabled = TRUE;
    AR_WRITE(Adapter, AR_IER, 0);
    return TRUE;
}

static
VOID
AthnSynchronize(
    _In_ PATHN_ADAPTER Adapter,
    _In_ MINIPORT_SYNCHRONIZE_INTERRUPT_HANDLER Routine)
{
    if (Adapter->InterruptHandle)
        (VOID)NdisMSynchronizeWithInterruptEx(Adapter->InterruptHandle, 0, Routine, Adapter);
    else
        (VOID)Routine(Adapter);
}

static
BOOLEAN
NTAPI
AthnMiniportInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _Out_ PBOOLEAN QueueDefaultInterruptDpc,
    _Out_ PULONG TargetProcessors)
{
    PATHN_ADAPTER Adapter = MiniportInterruptContext;
    ULONG Cause, SyncCause;

    *QueueDefaultInterruptDpc = FALSE;
    *TargetProcessors = 0;

    if (!Adapter->InterruptsEnabled)
        return FALSE;

    if (!AthnInterruptPending(Adapter, &Cause, &SyncCause))
        return FALSE;

    UNREFERENCED_PARAMETER(Cause);
    UNREFERENCED_PARAMETER(SyncCause);
    AR_WRITE(Adapter, AR_IER, 0);
    *QueueDefaultInterruptDpc = TRUE;
    return TRUE;
}

static
VOID
AthnRecycleRxDescriptor(
    _In_ PATHN_ADAPTER Adapter)
{
    struct ar_rx_desc* ds = &Adapter->RxDescriptors[Adapter->RxHead];
    ULONG Index = Adapter->RxHead;

    ASSERT(Adapter->RxTail == (Index + ATHN_NRXBUFS - 1) % ATHN_NRXBUFS);

    RtlZeroMemory(&ds->ds_status0, FIELD_OFFSET(struct ar_rx_desc, pad) - FIELD_OFFSET(struct ar_rx_desc, ds_status0));
    ds->ds_link = 0;
    ds->ds_ctl1 = SM(AR_RXC1_BUF_LEN, ATHN_RXBUFSZ);
    KeMemoryBarrier();
    Adapter->RxDescriptors[Adapter->RxTail].ds_link = AthnRxDescriptorAddress(Adapter, Index);
    Adapter->RxTail = Index;
    Adapter->RxHead = (Index + 1) % ATHN_NRXBUFS;
    KeMemoryBarrier();
    AthnKickRx(Adapter);
}

static
BOOLEAN
AthnRxProcessOne(
    _In_ PATHN_ADAPTER Adapter)
{
    struct ar_rx_desc* ds = &Adapter->RxDescriptors[Adapter->RxHead];
    struct ar_rx_desc* Next;
    ULONG Status1, Status4, Status8, Length, HeaderLength;
    PUCHAR Frame;
    LONG Rssi;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Adapter->RxHead < ATHN_NRXBUFS);

    Status8 = *(volatile ULONG*)&ds->ds_status8;
    if (!(Status8 & AR_RXS8_DONE))
    {
        Next = &Adapter->RxDescriptors[(Adapter->RxHead + 1) % ATHN_NRXBUFS];
        if (!(*(volatile ULONG*)&Next->ds_status8 & AR_RXS8_DONE))
            return FALSE;

        AR_WRITE(Adapter, AR_RXDP, AthnRxDescriptorAddress(Adapter, (Adapter->RxHead + 1) % ATHN_NRXBUFS));
        Adapter->RxError++;
        AthnRecycleRxDescriptor(Adapter);
        return TRUE;
    }

    KeMemoryBarrier();
    Status1 = ds->ds_status1;
    Status4 = ds->ds_status4;
    Length = MS(Status1, AR_RXS1_DATA_LEN);

    if ((Status1 & AR_RXS1_MORE) ||
        !(Status8 & AR_RXS8_FRAME_OK) ||
        (Status8 & (AR_RXS8_CRC_ERR | AR_RXS8_PHY_ERR | AR_RXS8_DECRYPT_CRC_ERR | AR_RXS8_MICHAEL_ERR)) ||
        Length < DOT11_ACK_LENGTH ||
        Length > ATHN_RXBUFSZ)
    {
        Adapter->RxError++;
        AthnRecycleRxDescriptor(Adapter);
        return TRUE;
    }

    Frame = Adapter->RxBufferVa[Adapter->RxHead];
    if ((Frame[0] & DOT11_FC0_TYPE_MASK) != DOT11_FC0_TYPE_CTRL)
    {
        HeaderLength = AthnFrameHeaderLength(Frame, Length);
        if ((HeaderLength & 3) && Length >= HeaderLength + 2)
        {
            RtlMoveMemory(Frame + 2, Frame, HeaderLength);
            Frame += 2;
            Length -= 2;
        }
    }

    ASSERT(Length > ATHN_CRC_LENGTH);
    Length -= ATHN_CRC_LENGTH;
    Rssi = (CHAR)MS(Status4, AR_RXS4_RSSI_COMBINED);
    if (Rssi < 0)
        Rssi = 0;
    Rssi += AR_DEFAULT_NOISE_FLOOR;
    Adapter->RxOk++;
    AthnProcessFrame(Adapter, Frame, Length, Rssi);

    AthnRecycleRxDescriptor(Adapter);
    return TRUE;
}

VOID
AthnRxInterrupt(
    _In_ PATHN_ADAPTER Adapter)
{
    ULONG Budget;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Budget = 0; Budget < ATHN_NRXBUFS; Budget++)
    {
        if (!AthnRxProcessOne(Adapter))
            break;
    }
}

static
VOID
AthnCompleteTxSlots(
    _In_ PATHN_ADAPTER Adapter,
    _In_ BOOLEAN Force,
    _In_ BOOLEAN AtDispatch)
{
    PNET_BUFFER_LIST Head = NULL, Tail = NULL, Nbl;
    struct ar_tx_desc* ds;
    ULONG Status1, Status9;
    BOOLEAN Ok;
    LONG Pending;

    NdisAcquireSpinLock(&Adapter->TxLock);
    while (Adapter->TxQueued != 0)
    {
        ASSERT(Adapter->TxQueued <= ATHN_NTXBUFS);
        ASSERT(Adapter->TxHead < ATHN_NTXBUFS);
        ASSERT(Adapter->Tx[Adapter->TxHead].InUse);

        ds = &Adapter->TxDescriptors[Adapter->TxHead];
        Status9 = *(volatile ULONG*)&ds->ds_status9;
        if (!(Status9 & AR_TXS9_DONE) && !Force)
            break;

        KeMemoryBarrier();
        Status1 = ds->ds_status1;
        Ok = (Status9 & AR_TXS9_DONE) && (Status1 & AR_TXS1_FRM_XMIT_OK);
        if (Ok)
        {
            Adapter->TxOk++;
        }
        else
        {
            Adapter->TxError++;
            if ((Status9 & AR_TXS9_DONE) && (Status1 & AR_TXS1_UNDERRUN))
                AthnIncreaseTxTriggerLevel(Adapter);
        }

        Nbl = Adapter->Tx[Adapter->TxHead].Nbl;
        Adapter->Tx[Adapter->TxHead].Nbl = NULL;
        Adapter->Tx[Adapter->TxHead].InUse = FALSE;
        Adapter->TxHead = (Adapter->TxHead + 1) % ATHN_NTXBUFS;
        Adapter->TxQueued--;
        Pending = InterlockedDecrement(&Adapter->TxPending);
        ASSERT(Pending >= 0);

        if (Nbl)
        {
            NET_BUFFER_LIST_STATUS(Nbl) = Ok ? NDIS_STATUS_SUCCESS : NDIS_STATUS_FAILURE;
            NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;
            if (Tail)
                NET_BUFFER_LIST_NEXT_NBL(Tail) = Nbl;
            else
                Head = Nbl;
            Tail = Nbl;
        }
    }
    NdisReleaseSpinLock(&Adapter->TxLock);

    if (Head)
    {
        NdisMSendNetBufferListsComplete(Adapter->MiniportAdapterHandle,
                                        Head,
                                        AtDispatch ? NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL : 0);
    }
}

VOID
AthnTxInterrupt(
    _In_ PATHN_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    AthnCompleteTxSlots(Adapter, FALSE, TRUE);
    if (!Adapter->Halting)
        AthnTxPump(Adapter, TRUE);
}

VOID
AthnTxReclaimAll(
    _In_ PATHN_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    AthnCompleteTxSlots(Adapter, TRUE, FALSE);
    ASSERT(Adapter->TxQueued == 0);
}

static
VOID
NTAPI
AthnMiniportInterruptDpc(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ PVOID MiniportDpcContext,
    _In_ PVOID ReceiveThrottleParameters,
    _In_ PVOID NdisReserved2)
{
    PATHN_ADAPTER Adapter = MiniportInterruptContext;

    UNREFERENCED_PARAMETER(MiniportDpcContext);
    UNREFERENCED_PARAMETER(ReceiveThrottleParameters);
    UNREFERENCED_PARAMETER(NdisReserved2);

    if (Adapter->InterruptsEnabled)
    {
        AthnRxInterrupt(Adapter);
        AthnTxInterrupt(Adapter);
    }

    AthnSynchronize(Adapter, AthnSyncSetInterrupts);
}

static
VOID
NTAPI
AthnMiniportDisableInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext)
{
    PATHN_ADAPTER Adapter = MiniportInterruptContext;

    AR_WRITE(Adapter, AR_IER, 0);
}

static
VOID
NTAPI
AthnMiniportEnableInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext)
{
    PATHN_ADAPTER Adapter = MiniportInterruptContext;

    if (Adapter->InterruptsEnabled)
        AR_WRITE(Adapter, AR_IER, AR_IER_ENABLE);
}

static
NDIS_STATUS
AthnMapRegisters(
    _In_ PATHN_ADAPTER Adapter,
    _In_opt_ PNDIS_RESOURCE_LIST Resources)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    NDIS_STATUS Status;
    ULONG i;

    for (i = 0; Resources && i < Resources->Count; i++)
    {
        Descriptor = &Resources->PartialDescriptors[i];
        if (Descriptor->Type != CmResourceTypeMemory)
            continue;

        if (Descriptor->u.Memory.Length < AR_SREV + sizeof(ULONG))
            continue;

        Status = NdisMMapIoSpace((PVOID*)&Adapter->Registers,
                                 Adapter->MiniportAdapterHandle,
                                 Descriptor->u.Memory.Start,
                                 Descriptor->u.Memory.Length);
        if (Status != NDIS_STATUS_SUCCESS)
        {
            Adapter->Registers = NULL;
            return Status;
        }

        Adapter->RegistersAddress = Descriptor->u.Memory.Start;
        Adapter->RegistersLength = Descriptor->u.Memory.Length;
        return NDIS_STATUS_SUCCESS;
    }

    return NDIS_STATUS_RESOURCE_CONFLICT;
}

static
VOID
NTAPI
AthnProcessSgList(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID Reserved,
    _In_ PSCATTER_GATHER_LIST ScatterGatherList,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Reserved);
    UNREFERENCED_PARAMETER(ScatterGatherList);
    UNREFERENCED_PARAMETER(Context);
}

static
PVOID
AthnAllocateShared(
    _In_ PATHN_ADAPTER Adapter,
    _In_ ULONG Length,
    _Out_ PNDIS_PHYSICAL_ADDRESS Address)
{
    PVOID Buffer = NULL;

    NdisMAllocateSharedMemory(Adapter->MiniportAdapterHandle, Length, TRUE, &Buffer, Address);
    if (!Buffer)
        return NULL;

    if (!AthnAddressFits(*Address, Length))
    {
        DPRINT1("AR928X: shared memory above 4 GB\n");
        NdisMFreeSharedMemory(Adapter->MiniportAdapterHandle, Length, TRUE, Buffer, *Address);
        return NULL;
    }

    RtlZeroMemory(Buffer, Length);
    return Buffer;
}

NDIS_STATUS
AthnPciInitialize(
    _In_ PATHN_ADAPTER Adapter,
    _In_ PNDIS_MINIPORT_INIT_PARAMETERS InitParameters)
{
    NDIS_MINIPORT_INTERRUPT_CHARACTERISTICS Interrupt;
    NDIS_SG_DMA_DESCRIPTION Dma;
    NDIS_STATUS Status;
    ULONG i;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = AthnMapRegisters(Adapter, InitParameters->AllocatedResources);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        DPRINT1("AR928X: no register BAR 0x%08lx\n", Status);
        return Status;
    }

    RtlZeroMemory(&Dma, sizeof(Dma));
    Dma.Header.Type = NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION;
    Dma.Header.Revision = NDIS_SG_DMA_DESCRIPTION_REVISION_1;
    Dma.Header.Size = NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1;
    Dma.MaximumPhysicalMapping = ATHN_TXBUFSZ;
    Dma.ProcessSGListHandler = AthnProcessSgList;
    Status = NdisMRegisterScatterGatherDma(Adapter->MiniportAdapterHandle, &Dma, &Adapter->DmaHandle);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        Adapter->DmaHandle = NULL;
        return Status;
    }

    Adapter->TxDescriptors = AthnAllocateShared(Adapter,
                                                ATHN_NTXBUFS * sizeof(struct ar_tx_desc),
                                                &Adapter->TxDescriptorsAddress);
    Adapter->RxDescriptors = AthnAllocateShared(Adapter,
                                                ATHN_NRXBUFS * sizeof(struct ar_rx_desc),
                                                &Adapter->RxDescriptorsAddress);
    if (!Adapter->TxDescriptors || !Adapter->RxDescriptors)
        return NDIS_STATUS_RESOURCES;

    for (i = 0; i < ATHN_NTXBUFS; i++)
    {
        Adapter->TxBufferVa[i] = AthnAllocateShared(Adapter, PAGE_SIZE, &Adapter->TxBufferPa[i]);
        if (!Adapter->TxBufferVa[i])
            return NDIS_STATUS_RESOURCES;
    }

    for (i = 0; i < ATHN_NRXBUFS; i++)
    {
        Adapter->RxBufferVa[i] = AthnAllocateShared(Adapter, PAGE_SIZE, &Adapter->RxBufferPa[i]);
        if (!Adapter->RxBufferVa[i])
            return NDIS_STATUS_RESOURCES;
    }

    RtlZeroMemory(&Interrupt, sizeof(Interrupt));
    Interrupt.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_INTERRUPT;
    Interrupt.Header.Revision = NDIS_MINIPORT_INTERRUPT_REVISION_1;
    Interrupt.Header.Size = NDIS_SIZEOF_MINIPORT_INTERRUPT_CHARACTERISTICS_REVISION_1;
    Interrupt.InterruptHandler = AthnMiniportInterrupt;
    Interrupt.InterruptDpcHandler = AthnMiniportInterruptDpc;
    Interrupt.DisableInterruptHandler = AthnMiniportDisableInterrupt;
    Interrupt.EnableInterruptHandler = AthnMiniportEnableInterrupt;
    Interrupt.MsiSupported = FALSE;

    Status = NdisMRegisterInterruptEx(Adapter->MiniportAdapterHandle, Adapter, &Interrupt, &Adapter->InterruptHandle);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        DPRINT1("AR928X: interrupt registration failed 0x%08lx\n", Status);
        Adapter->InterruptHandle = NULL;
        return Status;
    }

    return NDIS_STATUS_SUCCESS;
}

VOID
AthnPciCleanup(
    _In_ PATHN_ADAPTER Adapter)
{
    ULONG i;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Adapter->InterruptsEnabled);
    ASSERT(Adapter->TxQueued == 0);

    if (Adapter->InterruptHandle)
    {
        NdisMDeregisterInterruptEx(Adapter->InterruptHandle);
        Adapter->InterruptHandle = NULL;
    }

    for (i = 0; i < ATHN_NRXBUFS; i++)
    {
        if (Adapter->RxBufferVa[i])
        {
            NdisMFreeSharedMemory(Adapter->MiniportAdapterHandle, PAGE_SIZE, TRUE, Adapter->RxBufferVa[i], Adapter->RxBufferPa[i]);
            Adapter->RxBufferVa[i] = NULL;
        }
    }

    for (i = 0; i < ATHN_NTXBUFS; i++)
    {
        if (Adapter->TxBufferVa[i])
        {
            NdisMFreeSharedMemory(Adapter->MiniportAdapterHandle, PAGE_SIZE, TRUE, Adapter->TxBufferVa[i], Adapter->TxBufferPa[i]);
            Adapter->TxBufferVa[i] = NULL;
        }
    }

    if (Adapter->RxDescriptors)
    {
        NdisMFreeSharedMemory(Adapter->MiniportAdapterHandle,
                              ATHN_NRXBUFS * sizeof(struct ar_rx_desc),
                              TRUE,
                              Adapter->RxDescriptors,
                              Adapter->RxDescriptorsAddress);
        Adapter->RxDescriptors = NULL;
    }

    if (Adapter->TxDescriptors)
    {
        NdisMFreeSharedMemory(Adapter->MiniportAdapterHandle,
                              ATHN_NTXBUFS * sizeof(struct ar_tx_desc),
                              TRUE,
                              Adapter->TxDescriptors,
                              Adapter->TxDescriptorsAddress);
        Adapter->TxDescriptors = NULL;
    }

    if (Adapter->DmaHandle)
    {
        NdisMDeregisterScatterGatherDma(Adapter->DmaHandle);
        Adapter->DmaHandle = NULL;
    }

    if (Adapter->Registers)
    {
        NdisMUnmapIoSpace(Adapter->MiniportAdapterHandle, Adapter->Registers, Adapter->RegistersLength);
        Adapter->Registers = NULL;
    }
}

VOID
AthnRxEnable(
    _In_ PATHN_ADAPTER Adapter)
{
    struct ar_rx_desc* ds;
    ULONG i;

    ASSERT(!Adapter->InterruptsEnabled);

    for (i = 0; i < ATHN_NRXBUFS; i++)
    {
        ds = &Adapter->RxDescriptors[i];
        RtlZeroMemory(ds, sizeof(*ds));
        ds->ds_data = Adapter->RxBufferPa[i].LowPart;
        ds->ds_ctl1 = SM(AR_RXC1_BUF_LEN, ATHN_RXBUFSZ);
        ds->ds_link = i + 1 < ATHN_NRXBUFS ? AthnRxDescriptorAddress(Adapter, i + 1) : 0;
    }

    Adapter->RxHead = 0;
    Adapter->RxTail = ATHN_NRXBUFS - 1;
    KeMemoryBarrier();
    AthnStartRxQueue(Adapter, AthnRxDescriptorAddress(Adapter, 0));
}

VOID
AthnDmaQuiesce(
    _In_ PATHN_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    AthnSynchronize(Adapter, AthnSyncDisable);
    AthnDisableInterrupts(Adapter);
    KeFlushQueuedDpcs();

    NdisAcquireSpinLock(&Adapter->TxLock);
    Adapter->TxStopped = TRUE;
    NdisReleaseSpinLock(&Adapter->TxLock);

    AthnStopTxDma(Adapter);
    AthnTxReclaimAll(Adapter);
}

VOID
AthnDmaResume(
    _In_ PATHN_ADAPTER Adapter,
    _In_ BOOLEAN Running)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Adapter->InterruptsEnabled);

    if (!Running)
        return;

    NdisAcquireSpinLock(&Adapter->TxLock);
    ASSERT(Adapter->TxQueued == 0);
    Adapter->TxHead = 0;
    Adapter->TxStopped = FALSE;
    NdisReleaseSpinLock(&Adapter->TxLock);

    AthnSynchronize(Adapter, AthnSyncEnable);
    AthnEnableInterrupts(Adapter);

    if (!Adapter->Halting)
        AthnTxPump(Adapter, FALSE);
}

static
NTSTATUS
AthnSubmitTx(
    _In_ PATHN_ADAPTER Adapter,
    _In_reads_bytes_opt_(Length) const UCHAR* Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN Management,
    _In_ USHORT ExemptionAction,
    _In_opt_ PNET_BUFFER_LIST Nbl,
    _In_opt_ PNET_BUFFER NetBuffer)
{
    struct ar_tx_desc* Previous = NULL;
    ULONG Index;
    PUCHAR Buffer;
    PUCHAR Data;

    if (Length < DOT11_HEADER_LENGTH || Length > ATHN_MAX_80211_FRAME)
        return STATUS_INVALID_PARAMETER;

    NdisAcquireSpinLock(&Adapter->TxLock);
    if (Adapter->TxStopped || Adapter->TxQueued >= ATHN_NTXBUFS)
    {
        NdisReleaseSpinLock(&Adapter->TxLock);
        return STATUS_DEVICE_BUSY;
    }

    Index = (Adapter->TxHead + Adapter->TxQueued) % ATHN_NTXBUFS;
    ASSERT(!Adapter->Tx[Index].InUse);
    Buffer = Adapter->TxBufferVa[Index];

    if (NetBuffer)
    {
        Data = NdisGetDataBuffer(NetBuffer, Length, Buffer, 1, 0);
        if (!Data)
        {
            NdisReleaseSpinLock(&Adapter->TxLock);
            return STATUS_INVALID_PARAMETER;
        }
        if (Data != Buffer)
            RtlCopyMemory(Buffer, Data, Length);
    }
    else
    {
        ASSERT(Frame);
        RtlCopyMemory(Buffer, Frame, Length);
    }

    if (!Management && !AthnProtectFrame(Adapter, Buffer, &Length, ExemptionAction))
    {
        NdisReleaseSpinLock(&Adapter->TxLock);
        return STATUS_INVALID_DEVICE_STATE;
    }

    AthnSetupTxDescriptor(Adapter,
                          &Adapter->TxDescriptors[Index],
                          Adapter->TxBufferPa[Index].LowPart,
                          Buffer,
                          Length,
                          Management);

    if (Adapter->TxQueued != 0)
        Previous = &Adapter->TxDescriptors[(Index + ATHN_NTXBUFS - 1) % ATHN_NTXBUFS];

    Adapter->Tx[Index].InUse = TRUE;
    Adapter->Tx[Index].Nbl = Nbl;
    Adapter->TxQueued++;
    Adapter->TxBytes += Length;
    InterlockedIncrement(&Adapter->TxPending);

    AthnStartTxQueue(Adapter, Previous, AthnTxDescriptorAddress(Adapter, Index));
    NdisReleaseSpinLock(&Adapter->TxLock);

    return STATUS_PENDING;
}

NTSTATUS
AthnSendFrame(
    _In_ PATHN_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR* Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN Management,
    _In_opt_ PNET_BUFFER_LIST Nbl)
{
    return AthnSubmitTx(Adapter, Frame, Length, Management, DOT11_EXEMPT_NO_EXEMPTION, Nbl, NULL);
}

NTSTATUS
AthnSendNetBuffer(
    _In_ PATHN_ADAPTER Adapter,
    _In_ PNET_BUFFER NetBuffer,
    _In_ USHORT ExemptionAction,
    _In_opt_ PNET_BUFFER_LIST Nbl)
{
    return AthnSubmitTx(Adapter, NULL, NET_BUFFER_DATA_LENGTH(NetBuffer), FALSE, ExemptionAction, Nbl, NetBuffer);
}

ULONG
AthnFreeTxCount(
    _In_ PATHN_ADAPTER Adapter)
{
    ULONG Count;

    NdisAcquireSpinLock(&Adapter->TxLock);
    Count = Adapter->TxStopped ? 0 : ATHN_NTXBUFS - Adapter->TxQueued;
    NdisReleaseSpinLock(&Adapter->TxLock);

    return Count;
}
