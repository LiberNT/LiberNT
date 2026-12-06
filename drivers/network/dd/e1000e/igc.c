/*
 * PROJECT:     LiberNT Intel Gigabit Ethernet Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Intel I225 and I226 2.5 Gigabit Ethernet controllers: reset, queue start and link
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "e1000.h"

#define E1000_IGC_RESET_POLL_COUNT      100
#define E1000_IGC_AUTO_READ_POLL_COUNT  100
#define E1000_IGC_QUEUE_POLL_COUNT      1000
#define E1000_IGC_PCI_MSIX_ENABLE       0x8000

static const USHORT E1000IgcDevices[] =
{
    0x0D9F, 0x125B, 0x125C, 0x125D, 0x125E, 0x15F2, 0x15F3, 0x15F7,
    0x15F8, 0x3100, 0x3101, 0x3102, 0x5502, 0x5503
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
BOOLEAN
E1000IgcEnableQueue(
    _In_ PE1000_ADAPTER Adapter,
    _In_ ULONG Register,
    _In_ ULONG Thresholds)
{
    ULONG Control;
    ULONG Poll;

    Control = E1000_READ_REG(Adapter, Register);
    ASSERT(!(Control & E1000_IGC_DCTL_ENABLE));
    Control = (Control & ~E1000_IGC_DCTL_THRESHOLD_MASK) | Thresholds | E1000_IGC_DCTL_ENABLE;
    E1000_WRITE_REG(Adapter, Register, Control);
    for (Poll = 0; Poll < E1000_IGC_QUEUE_POLL_COUNT; Poll++)
    {
        if (E1000_READ_REG(Adapter, Register) & E1000_IGC_DCTL_ENABLE)
            return TRUE;
        NdisStallExecution(10);
    }

    DPRINT1("E1000: I225/I226 queue control 0x%x did not enable\n", Register);
    return FALSE;
}

BOOLEAN
E1000IgcRecognize(
    _Inout_ PE1000_ADAPTER Adapter)
{
    ULONG Index;

    Adapter->IsIgc = FALSE;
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
    E1000_WRITE_REG(Adapter, E1000_REG_CTRL, Value | E1000_IGC_CTRL_DEV_RST);
    E1000IgcDelay(5000);
    for (Poll = 0; Poll < E1000_IGC_RESET_POLL_COUNT; Poll++)
    {
        if (!(E1000_READ_REG(Adapter, E1000_REG_CTRL) & E1000_IGC_CTRL_DEV_RST))
            break;
        E1000IgcDelay(1000);
    }
    if (Poll == E1000_IGC_RESET_POLL_COUNT)
    {
        DPRINT1("E1000: I225/I226 device reset did not complete\n");
        return NDIS_STATUS_HARD_ERRORS;
    }

    for (Poll = 0; Poll < E1000_IGC_AUTO_READ_POLL_COUNT; Poll++)
    {
        if (E1000_READ_REG(Adapter, E1000_REG_EECD) & E1000_IGC_EECD_AUTO_RD)
            break;
        E1000IgcDelay(1000);
    }
    if (Poll == E1000_IGC_AUTO_READ_POLL_COUNT)
        DPRINT1("E1000: I225/I226 NVM auto-read did not complete\n");

    E1000_WRITE_REG(Adapter, E1000_REG_IGC_EIMC, 0xFFFFFFFF);
    E1000_WRITE_REG(Adapter, E1000_REG_IMC, 0xFFFFFFFF);
    E1000_READ_REG(Adapter, E1000_REG_ICR);

    Value = E1000_READ_REG(Adapter, E1000_REG_CTRL);
    Value &= ~(E1000_CTRL_LRST | E1000_CTRL_VME | E1000_CTRL_FRCSPD | E1000_CTRL_FRCDPLX);
    Value |= E1000_CTRL_ASDE | E1000_CTRL_SLU;
    E1000_WRITE_REG(Adapter, E1000_REG_CTRL, Value);
    E1000_WRITE_REG(Adapter, E1000_REG_IGC_PHPM,
                    E1000_READ_REG(Adapter, E1000_REG_IGC_PHPM) & ~E1000_IGC_PHPM_GO_LINKD);

    Adapter->CurrentPowerState = E1000PowerStateD0;
    Adapter->NdisPowerState = NdisDeviceStateD0;
    return NDIS_STATUS_SUCCESS;
}

NDIS_STATUS
E1000IgcStartQueues(
    _Inout_ PE1000_ADAPTER Adapter)
{
    PE1000_RX_QUEUE RxQueue = &Adapter->RxQueues[0];
    PE1000_TX_QUEUE TxQueue = &Adapter->TxQueues[0];
    volatile E1000_ADV_RECEIVE_DESCRIPTOR *RxDesc;
    ULONG Index;
    ULONG Value;

    ASSERT(Adapter->IsIgc);
    ASSERT(Adapter->RxQueueCount == 1);
    ASSERT(Adapter->TxQueueCount == 1);
    ASSERT(RxQueue->Descriptors != NULL);
    ASSERT(TxQueue->Descriptors != NULL);
    ASSERT(RxQueue->Head < RxQueue->Count);
    ASSERT(RxQueue->Tail < RxQueue->Count);
    ASSERT(TxQueue->Head < TxQueue->Count);
    ASSERT(TxQueue->Tail < TxQueue->Count);

    NdisAcquireSpinLock(&RxQueue->Lock);
    for (Index = RxQueue->Head; Index != RxQueue->Tail; Index = (Index + 1) % RxQueue->Count)
    {
        RxDesc = (volatile E1000_ADV_RECEIVE_DESCRIPTOR *)&RxQueue->Descriptors[Index];
        RxDesc->Address = RxQueue->Buffers[Index].PhysicalAddress.QuadPart;
        RxDesc->StatusError = 0;
        RxDesc->Length = 0;
        RxDesc->Vlan = 0;
    }
    NdisReleaseSpinLock(&RxQueue->Lock);
    KeMemoryBarrier();

    E1000_WRITE_REG(Adapter, E1000_REG_RDBAL, RxQueue->DescriptorsPa.LowPart);
    E1000_WRITE_REG(Adapter, E1000_REG_RDBAH, (ULONG)RxQueue->DescriptorsPa.HighPart);
    E1000_WRITE_REG(Adapter, E1000_REG_RDLEN, RxQueue->Count * sizeof(E1000_ADV_RECEIVE_DESCRIPTOR));
    E1000_WRITE_REG(Adapter, E1000_REG_RDH, RxQueue->Head);
    Value = E1000_READ_REG(Adapter, E1000_REG_IGC_SRRCTL);
    Value &= ~(E1000_IGC_SRRCTL_BSIZEPKT_MASK | E1000_IGC_SRRCTL_DESCTYPE_MASK);
    Value |= E1000_IGC_SRRCTL_BSIZEPKT_2K | E1000_IGC_SRRCTL_DESCTYPE_ADV1;
    E1000_WRITE_REG(Adapter, E1000_REG_IGC_SRRCTL, Value);
    if (!E1000IgcEnableQueue(Adapter, E1000_REG_IGC_RXDCTL, E1000_IGC_RXDCTL_THRESHOLDS))
        return NDIS_STATUS_HARD_ERRORS;
    E1000_WRITE_REG(Adapter, E1000_REG_RDT, RxQueue->Tail);

    E1000_WRITE_REG(Adapter, E1000_REG_TDBAL, TxQueue->DescriptorsPa.LowPart);
    E1000_WRITE_REG(Adapter, E1000_REG_TDBAH, (ULONG)TxQueue->DescriptorsPa.HighPart);
    E1000_WRITE_REG(Adapter, E1000_REG_TDLEN, TxQueue->Count * sizeof(E1000_ADV_TRANSMIT_DESCRIPTOR));
    E1000_WRITE_REG(Adapter, E1000_REG_TDH, TxQueue->Head);
    E1000_WRITE_REG(Adapter, E1000_REG_TDT, TxQueue->Tail);
    if (!E1000IgcEnableQueue(Adapter, E1000_REG_TXDCTL, E1000_IGC_TXDCTL_THRESHOLDS))
        return NDIS_STATUS_HARD_ERRORS;

    if (Adapter->IgcMsix)
    {
        E1000_WRITE_REG(Adapter, E1000_REG_IGC_GPIE, E1000_IGC_GPIE_MSIX_MODE | E1000_IGC_GPIE_EIAME |
                                                     E1000_IGC_GPIE_PBA | E1000_IGC_GPIE_NSICR);
        E1000_WRITE_REG(Adapter, E1000_REG_IGC_IVAR0, E1000_IGC_IVAR_VALID | (E1000_IGC_IVAR_VALID << 8));
        E1000_WRITE_REG(Adapter, E1000_REG_IGC_IVAR_MISC, E1000_IGC_IVAR_VALID << 8);
    }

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
