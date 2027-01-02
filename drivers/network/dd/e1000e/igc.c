/*
 * PROJECT:     LiberNT Intel Gigabit Ethernet Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Intel 82576 and I225/I226 Ethernet controllers: reset, queue start and link
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "e1000.h"

#define E1000_IGC_RESET_POLL_COUNT      100
#define E1000_IGC_AUTO_READ_POLL_COUNT  100
#define E1000_IGC_QUEUE_POLL_COUNT      1000
#define E1000_IGC_PCI_MSIX_ENABLE       0x8000
#define E1000_IGB_PHY_POLL_COUNT        64

static const USHORT E1000IgcDevices[] =
{
    0x0D9F, 0x125B, 0x125C, 0x125D, 0x125E, 0x15F2, 0x15F3, 0x15F7,
    0x15F8, 0x3100, 0x3101, 0x3102, 0x5502, 0x5503
};

/* TODO: the fiber and SerDes 82576 (0x10E6, 0x10E7, 0x150D, 0x1518) and the 82575 */
static const USHORT E1000IgbDevices[] =
{
    0x10C9, 0x10E8, 0x150A, 0x1526
};

static
VOID
E1000IgcDelay(
    _In_ ULONG Microseconds)
{
    if (Microseconds >= 1000 && KeGetCurrentIrql() < DISPATCH_LEVEL)
    {
        NdisMSleep(Microseconds);
        return;
    }

    while (Microseconds > 50)
    {
        NdisStallExecution(50);
        Microseconds -= 50;
    }
    NdisStallExecution(Microseconds);
}

static
VOID
E1000IgcEnableQueue(
    _In_ PE1000_ADAPTER Adapter,
    _In_ ULONG Register,
    _In_ ULONG Thresholds)
{
    ULONG Control;

    Control = E1000_READ_REG(Adapter, Register);
    Control = (Control & ~E1000_IGC_DCTL_THRESHOLD_MASK) | Thresholds | E1000_IGC_DCTL_ENABLE;
    E1000_WRITE_REG(Adapter, Register, Control);
}

static
BOOLEAN
E1000IgcWaitForQueue(
    _In_ PE1000_ADAPTER Adapter,
    _In_ ULONG Register)
{
    ULONG Poll;

    for (Poll = 0; Poll < E1000_IGC_QUEUE_POLL_COUNT; Poll++)
    {
        if (E1000_READ_REG(Adapter, Register) & E1000_IGC_DCTL_ENABLE)
            return TRUE;
        NdisStallExecution(10);
    }

    DPRINT1("E1000: Queue control 0x%x did not enable\n", Register);
    return FALSE;
}

static
BOOLEAN
E1000IgbAccessPhy(
    _In_ PE1000_ADAPTER Adapter,
    _In_ ULONG Register,
    _In_ ULONG Operation,
    _Inout_ PUSHORT Data)
{
    ULONG Value;
    ULONG Poll;

    ASSERT(Adapter->IsIgb);
    ASSERT(Operation == E1000_MDIC_OP_READ || Operation == E1000_MDIC_OP_WRITE);

    /* TODO: hold the PHY through SW_FW_SYNC while a management controller shares it */
    Value = Operation | (Register << E1000_MDIC_REGADD_SHIFT) |
            (E1000_MDIC_PHYADD_GIGABIT << E1000_MDIC_PHYADD_SHIFT);
    if (Operation == E1000_MDIC_OP_WRITE)
        Value |= *Data;
    E1000_WRITE_REG(Adapter, E1000_REG_MDIC, Value);
    for (Poll = 0; Poll < E1000_IGB_PHY_POLL_COUNT; Poll++)
    {
        NdisStallExecution(50);
        Value = E1000_READ_REG(Adapter, E1000_REG_MDIC);
        if (Value & E1000_MDIC_R)
            break;
    }
    if (!(Value & E1000_MDIC_R) || (Value & E1000_MDIC_E))
    {
        DPRINT1("E1000: 82576 PHY register %lu access failed\n", Register);
        return FALSE;
    }

    if (Operation == E1000_MDIC_OP_READ)
        *Data = (USHORT)(Value & E1000_MDIC_DATA_MASK);
    return TRUE;
}

static
VOID
E1000IgbStartLink(
    _In_ PE1000_ADAPTER Adapter)
{
    USHORT Control;

    if (!E1000IgbAccessPhy(Adapter, E1000_IGB_PHY_CONTROL, E1000_MDIC_OP_READ, &Control))
        return;
    Control &= ~E1000_IGB_PHY_CONTROL_POWER_DOWN;
    Control |= E1000_IGB_PHY_CONTROL_AUTONEG | E1000_IGB_PHY_CONTROL_RESTART;
    E1000IgbAccessPhy(Adapter, E1000_IGB_PHY_CONTROL, E1000_MDIC_OP_WRITE, &Control);
}

BOOLEAN
E1000IgcRecognize(
    _Inout_ PE1000_ADAPTER Adapter)
{
    ULONG Index;

    Adapter->IsIgc = FALSE;
    Adapter->IsIgb = FALSE;
    for (Index = 0; Index < ARRAYSIZE(E1000IgbDevices); Index++)
    {
        if (E1000IgbDevices[Index] == Adapter->DeviceId)
        {
            Adapter->IsIgc = TRUE;
            Adapter->IsIgb = TRUE;
            Adapter->IsPCIe = FALSE;
            return TRUE;
        }
    }
    for (Index = 0; Index < ARRAYSIZE(E1000IgcDevices); Index++)
    {
        if (E1000IgcDevices[Index] == Adapter->DeviceId)
        {
            Adapter->IsIgc = TRUE;
            Adapter->IsPCIe = FALSE;
            return TRUE;
        }
    }

    return FALSE;
}

NDIS_STATUS
E1000IgcResetHardware(
    _Inout_ PE1000_ADAPTER Adapter)
{
    const ULONG Reset = Adapter->IsIgb ? E1000_CTRL_RST : E1000_IGC_CTRL_DEV_RST;
    ULONG Value;
    ULONG Poll;

    ASSERT(Adapter->IsIgc);
    ASSERT(Adapter->IoBase != NULL);

    E1000_WRITE_REG(Adapter, E1000_REG_IMC, 0xFFFFFFFF);
    E1000_WRITE_REG(Adapter, E1000_REG_RCTL, 0);
    E1000_WRITE_REG(Adapter, E1000_REG_TCTL, E1000_TCTL_PSP);
    E1000_READ_REG(Adapter, E1000_REG_STATUS);
    E1000IgcDelay(10000);

    Value = E1000_READ_REG(Adapter, E1000_REG_CTRL);
    E1000_WRITE_REG(Adapter, E1000_REG_CTRL, Value | Reset);
    E1000IgcDelay(5000);
    for (Poll = 0; Poll < E1000_IGC_RESET_POLL_COUNT; Poll++)
    {
        if (!(E1000_READ_REG(Adapter, E1000_REG_CTRL) & Reset))
            break;
        E1000IgcDelay(1000);
    }
    if (Poll == E1000_IGC_RESET_POLL_COUNT)
    {
        DPRINT1("E1000: Device 0x%04x reset did not complete\n", Adapter->DeviceId);
        return NDIS_STATUS_HARD_ERRORS;
    }

    for (Poll = 0; Poll < E1000_IGC_AUTO_READ_POLL_COUNT; Poll++)
    {
        if (E1000_READ_REG(Adapter, E1000_REG_EECD) & E1000_IGC_EECD_AUTO_RD)
            break;
        E1000IgcDelay(1000);
    }
    if (Poll == E1000_IGC_AUTO_READ_POLL_COUNT)
        DPRINT1("E1000: Device 0x%04x NVM auto-read did not complete\n", Adapter->DeviceId);

    E1000_WRITE_REG(Adapter, E1000_REG_IGC_EIMC, 0xFFFFFFFF);
    E1000_WRITE_REG(Adapter, E1000_REG_IMC, 0xFFFFFFFF);
    E1000_READ_REG(Adapter, E1000_REG_ICR);

    Value = E1000_READ_REG(Adapter, E1000_REG_CTRL);
    Value &= ~(E1000_CTRL_LRST | E1000_CTRL_VME | E1000_CTRL_FRCSPD | E1000_CTRL_FRCDPLX);
    Value |= E1000_CTRL_ASDE | E1000_CTRL_SLU;
    E1000_WRITE_REG(Adapter, E1000_REG_CTRL, Value);
    if (Adapter->IsIgb)
    {
        E1000IgbStartLink(Adapter);
    }
    else
    {
        E1000_WRITE_REG(Adapter, E1000_REG_IGC_PHPM,
                        E1000_READ_REG(Adapter, E1000_REG_IGC_PHPM) & ~E1000_IGC_PHPM_GO_LINKD);
    }

    Adapter->CurrentPowerState = E1000PowerStateD0;
    Adapter->NdisPowerState = NdisDeviceStateD0;
    return NDIS_STATUS_SUCCESS;
}

static
VOID
E1000IgcReverseSends(
    _Inout_ PE1000_TX_QUEUE TxQueue,
    _In_ ULONG First,
    _In_ ULONG End)
{
    E1000_TRANSMIT_DESCRIPTOR Descriptor;
    E1000_TX_BUFFER Buffer;

    ASSERT(First <= End);
    ASSERT(End <= TxQueue->Count);

    while (First + 1 < End)
    {
        End--;
        Descriptor = TxQueue->Descriptors[First];
        TxQueue->Descriptors[First] = TxQueue->Descriptors[End];
        TxQueue->Descriptors[End] = Descriptor;
        Buffer = TxQueue->Buffers[First];
        TxQueue->Buffers[First] = TxQueue->Buffers[End];
        TxQueue->Buffers[End] = Buffer;
        First++;
    }
}

static
VOID
E1000IgcRewindTransmit(
    _Inout_ PE1000_TX_QUEUE TxQueue)
{
    ULONG Pending;

    ASSERT(TxQueue->Head < TxQueue->Count);
    ASSERT(TxQueue->Tail < TxQueue->Count);

    if (TxQueue->Head == 0)
        return;

    Pending = (TxQueue->Tail + TxQueue->Count - TxQueue->Head) % TxQueue->Count;
    E1000IgcReverseSends(TxQueue, 0, TxQueue->Head);
    E1000IgcReverseSends(TxQueue, TxQueue->Head, TxQueue->Count);
    E1000IgcReverseSends(TxQueue, 0, TxQueue->Count);
    TxQueue->Head = 0;
    TxQueue->Tail = Pending;
}

static
VOID
E1000IgcRewindReceive(
    _Inout_ PE1000_RX_QUEUE RxQueue)
{
    volatile E1000_ADV_RECEIVE_DESCRIPTOR *RxDesc;
    ULONG Index;

    for (Index = 0; Index < RxQueue->Count; Index++)
    {
        RxDesc = (volatile E1000_ADV_RECEIVE_DESCRIPTOR *)&RxQueue->Descriptors[Index];
        RxDesc->Address = RxQueue->Buffers[Index].PhysicalAddress.QuadPart;
        RxDesc->StatusError = 0;
        RxDesc->Length = 0;
        RxDesc->Vlan = 0;
    }

    RxQueue->Head = 0;
    RxQueue->Tail = 0;
    while (RxQueue->Tail + 1 < RxQueue->Count && !(RxQueue->Buffers[RxQueue->Tail].Flags & E1000_RX_BUFFER_IN_USE))
        RxQueue->Tail++;
    RxQueue->CleanedCount = 0;
}

/* The tails read 0 after a reset and stay there until the queues run, so both rings start at their first descriptor */
VOID
E1000IgcPrepareQueues(
    _Inout_ PE1000_ADAPTER Adapter)
{
    PE1000_RX_QUEUE RxQueue = &Adapter->RxQueues[0];
    PE1000_TX_QUEUE TxQueue = &Adapter->TxQueues[0];
    ULONG Value;

    ASSERT(Adapter->IsIgc);
    ASSERT(Adapter->RxQueueCount == 1);
    ASSERT(Adapter->TxQueueCount == 1);
    ASSERT(RxQueue->Descriptors != NULL);
    ASSERT(TxQueue->Descriptors != NULL);
    ASSERT(!(E1000_READ_REG(Adapter, E1000_REG_RCTL) & E1000_RCTL_EN));
    ASSERT(!(E1000_READ_REG(Adapter, E1000_REG_TCTL) & E1000_TCTL_EN));

    NdisAcquireSpinLock(&RxQueue->Lock);
    E1000IgcRewindReceive(RxQueue);
    NdisReleaseSpinLock(&RxQueue->Lock);

    NdisAcquireSpinLock(&TxQueue->Lock);
    E1000IgcRewindTransmit(TxQueue);
    NdisReleaseSpinLock(&TxQueue->Lock);
    KeMemoryBarrier();

    E1000_WRITE_REG(Adapter, E1000_REG_RDBAL, RxQueue->DescriptorsPa.LowPart);
    E1000_WRITE_REG(Adapter, E1000_REG_RDBAH, (ULONG)RxQueue->DescriptorsPa.HighPart);
    E1000_WRITE_REG(Adapter, E1000_REG_RDLEN, RxQueue->Count * sizeof(E1000_ADV_RECEIVE_DESCRIPTOR));
    E1000_WRITE_REG(Adapter, E1000_REG_RDH, 0);
    Value = E1000_READ_REG(Adapter, E1000_REG_IGC_SRRCTL);
    Value &= ~(E1000_IGC_SRRCTL_BSIZEPKT_MASK | E1000_IGC_SRRCTL_DESCTYPE_MASK);
    Value |= E1000_IGC_SRRCTL_BSIZEPKT_2K | E1000_IGC_SRRCTL_DESCTYPE_ADV1;
    E1000_WRITE_REG(Adapter, E1000_REG_IGC_SRRCTL, Value);
    E1000IgcEnableQueue(Adapter, E1000_REG_IGC_RXDCTL,
                        Adapter->IsIgb ? E1000_IGB_RXDCTL_THRESHOLDS : E1000_IGC_RXDCTL_THRESHOLDS);

    E1000_WRITE_REG(Adapter, E1000_REG_TDBAL, TxQueue->DescriptorsPa.LowPart);
    E1000_WRITE_REG(Adapter, E1000_REG_TDBAH, (ULONG)TxQueue->DescriptorsPa.HighPart);
    E1000_WRITE_REG(Adapter, E1000_REG_TDLEN, TxQueue->Count * sizeof(E1000_ADV_TRANSMIT_DESCRIPTOR));
    E1000_WRITE_REG(Adapter, E1000_REG_TDH, 0);
    E1000IgcEnableQueue(Adapter, E1000_REG_TXDCTL, E1000_IGC_TXDCTL_THRESHOLDS);

    if (Adapter->IgcMsix)
    {
        E1000_WRITE_REG(Adapter, E1000_REG_IGC_GPIE, E1000_IGC_GPIE_MSIX_MODE | E1000_IGC_GPIE_EIAME |
                                                     E1000_IGC_GPIE_PBA | E1000_IGC_GPIE_NSICR);
        E1000_WRITE_REG(Adapter, E1000_REG_IGC_IVAR0, E1000_IGC_IVAR_VALID | (E1000_IGC_IVAR_VALID << 8));
        E1000_WRITE_REG(Adapter, E1000_REG_IGC_IVAR_MISC, E1000_IGC_IVAR_VALID << 8);
    }
}

NDIS_STATUS
E1000IgcStartQueues(
    _Inout_ PE1000_ADAPTER Adapter)
{
    PE1000_RX_QUEUE RxQueue = &Adapter->RxQueues[0];
    PE1000_TX_QUEUE TxQueue = &Adapter->TxQueues[0];

    ASSERT(Adapter->IsIgc);
    ASSERT(E1000_READ_REG(Adapter, E1000_REG_RCTL) & E1000_RCTL_EN);
    ASSERT(E1000_READ_REG(Adapter, E1000_REG_TCTL) & E1000_TCTL_EN);

    if (!E1000IgcWaitForQueue(Adapter, E1000_REG_IGC_RXDCTL) || !E1000IgcWaitForQueue(Adapter, E1000_REG_TXDCTL))
    {
        E1000_WRITE_REG(Adapter, E1000_REG_RCTL, 0);
        E1000_WRITE_REG(Adapter, E1000_REG_TCTL, E1000_TCTL_PSP);
        return NDIS_STATUS_HARD_ERRORS;
    }

    NdisAcquireSpinLock(&RxQueue->Lock);
    ASSERT(RxQueue->Tail < RxQueue->Count);
    KeMemoryBarrier();
    E1000_WRITE_REG(Adapter, E1000_REG_RDT, RxQueue->Tail);
    RxQueue->CleanedCount = 0;
    NdisReleaseSpinLock(&RxQueue->Lock);

    NdisAcquireSpinLock(&TxQueue->Lock);
    ASSERT(TxQueue->Tail < TxQueue->Count);
    KeMemoryBarrier();
    E1000_WRITE_REG(Adapter, E1000_REG_TDT, TxQueue->Tail);
    NdisReleaseSpinLock(&TxQueue->Lock);

    E1000_WRITE_REG(Adapter, E1000_REG_CTRL_EXT,
                    E1000_READ_REG(Adapter, E1000_REG_CTRL_EXT) | E1000_IGC_CTRL_EXT_DRV_LOAD);
    return NDIS_STATUS_SUCCESS;
}

VOID
E1000IgcDetectMsix(
    _Inout_ PE1000_ADAPTER Adapter)
{
    UCHAR Capability[2];
    UCHAR Pointer = 0;
    USHORT Control = 0;
    ULONG Count;

    ASSERT(Adapter->IsIgc);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Adapter->IgcMsix = FALSE;
    if (!Adapter->BusInterfaceValid || Adapter->BusInterface.GetBusData == NULL)
        return;

    Adapter->BusInterface.GetBusData(Adapter->BusInterface.Context, PCI_WHICHSPACE_CONFIG, &Pointer,
                                     FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr), sizeof(Pointer));
    for (Count = 0; Pointer >= PCI_COMMON_HDR_LENGTH && Count < 48; Count++)
    {
        if (Adapter->BusInterface.GetBusData(Adapter->BusInterface.Context, PCI_WHICHSPACE_CONFIG, Capability,
                                             Pointer, sizeof(Capability)) != sizeof(Capability))
        {
            return;
        }
        if (Capability[0] == PCI_CAPABILITY_ID_MSIX)
        {
            Adapter->BusInterface.GetBusData(Adapter->BusInterface.Context, PCI_WHICHSPACE_CONFIG, &Control,
                                             Pointer + 2, sizeof(Control));
            Adapter->IgcMsix = (Control & E1000_IGC_PCI_MSIX_ENABLE) != 0;
            return;
        }
        Pointer = Capability[1];
    }
}

VOID
E1000IgcEnableInterrupts(
    _In_ PE1000_ADAPTER Adapter)
{
    ASSERT(Adapter->IsIgc);

    if (!Adapter->IgcMsix)
        return;

    E1000_WRITE_REG(Adapter, E1000_REG_IGC_EIAC, E1000_IGC_MSIX_VECTOR0);
    E1000_WRITE_REG(Adapter, E1000_REG_IGC_EIAM, E1000_IGC_MSIX_VECTOR0);
    E1000_WRITE_REG(Adapter, E1000_REG_IGC_EIMS, E1000_IGC_MSIX_VECTOR0);
}

VOID
E1000IgcDisableInterrupts(
    _In_ PE1000_ADAPTER Adapter)
{
    ASSERT(Adapter->IsIgc);

    E1000_WRITE_REG(Adapter, E1000_REG_IGC_EIMC, 0xFFFFFFFF);
    E1000_WRITE_REG(Adapter, E1000_REG_IGC_EIAC, 0);
}

ULONG
E1000IgcAcknowledgeInterrupt(
    _In_ PE1000_ADAPTER Adapter)
{
    ULONG Cause;

    ASSERT(Adapter->IsIgc);
    ASSERT(Adapter->IgcMsix);

    E1000_WRITE_REG(Adapter, E1000_REG_IGC_EIMC, 0xFFFFFFFF);
    E1000_WRITE_REG(Adapter, E1000_REG_IMC, 0xFFFFFFFF);
    Cause = E1000_READ_REG(Adapter, E1000_REG_ICR);
    if (Cause == 0xFFFFFFFF)
        Cause = 0;
    return Cause | E1000_IMS_TXDW | E1000_IMS_RXT0;
}

VOID
E1000IgcHalt(
    _Inout_ PE1000_ADAPTER Adapter)
{
    ASSERT(Adapter->IsIgc);

    if (Adapter->IoBase == NULL)
        return;

    E1000_WRITE_REG(Adapter, E1000_REG_RCTL, 0);
    E1000_WRITE_REG(Adapter, E1000_REG_TCTL, E1000_TCTL_PSP);
    E1000_WRITE_REG(Adapter, E1000_REG_IMC, 0xFFFFFFFF);
    E1000_WRITE_REG(Adapter, E1000_REG_IGC_EIMC, 0xFFFFFFFF);
    E1000_WRITE_REG(Adapter, E1000_REG_CTRL_EXT,
                    E1000_READ_REG(Adapter, E1000_REG_CTRL_EXT) & ~E1000_IGC_CTRL_EXT_DRV_LOAD);
}
