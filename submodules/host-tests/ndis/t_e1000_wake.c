/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An e1000e adapter has its descriptor rings again after a wake and after a reset
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/network/dd/e1000e/e1000.h"

static ULONG ReadRegister(volatile ULONG *Register);
static VOID WriteRegister(volatile ULONG *Register, ULONG Value);

#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG
#define READ_REGISTER_ULONG ReadRegister
#define WRITE_REGISTER_ULONG WriteRegister
#include "drivers/network/dd/e1000e/hardware.c"
#include "drivers/network/dd/e1000e/igc.c"
#include "drivers/network/dd/e1000e/power_ndis6.c"
#include "drivers/network/dd/e1000e/control_ndis6.c"
#include <hostrt.h>

#define RING 64
#define RX_RING_ADDRESS 0x112340000ULL
#define TX_RING_ADDRESS 0x156780000ULL

static E1000_ADAPTER Adapter;
static UCHAR Registers[0x20000];
static E1000_RECEIVE_DESCRIPTOR RxRing[RING];
static E1000_TRANSMIT_DESCRIPTOR TxRing[RING];
static E1000_RX_BUFFER RxBuffers[RING];
static E1000_TX_BUFFER TxBuffers[RING];
static BOOLEAN Igc, Igb;
static ULONG Resets, Enables, SendsFailed;
static BOOLEAN Listening;

static PULONG At(ULONG Register)
{
    return (PULONG)(Registers + Register);
}

static BOOLEAN RingIs(ULONG Low, ULONG High, ULONG Length, ULONGLONG Address)
{
    return *At(Low) == (ULONG)Address && *At(High) == (ULONG)(Address >> 32) && *At(Length) == RING * 16;
}

/* The device reads a descriptor from the moment an engine is enabled */
static VOID CheckReceive(VOID)
{
    PE1000_RX_QUEUE Queue = &Adapter.RxQueues[0];
    ULONG Index;

    HOST_CHECK_MSG(RingIs(E1000_REG_RDBAL, E1000_REG_RDBAH, E1000_REG_RDLEN, RX_RING_ADDRESS), "the receive ring is at 0x%x%08x, %u bytes",
                   *At(E1000_REG_RDBAH), *At(E1000_REG_RDBAL), *At(E1000_REG_RDLEN));
    HOST_CHECK_MSG(*At(E1000_REG_RDH) == Queue->Head && *At(E1000_REG_RDT) == Queue->Tail, "the device has %u to %u, the driver %u to %u",
                   *At(E1000_REG_RDH), *At(E1000_REG_RDT), (unsigned)Queue->Head, (unsigned)Queue->Tail);
    HOST_CHECK(Queue->CleanedCount == 0);
    for (Index = *At(E1000_REG_RDH); Index != *At(E1000_REG_RDT) && Index < RING; Index = (Index + 1) % RING)
    {
        const E1000_ADV_RECEIVE_DESCRIPTOR *Advanced = (const VOID *)&RxRing[Index];

        HOST_CHECK_MSG(RxRing[Index].Address == 0x9000ULL + Index && RxRing[Index].Length == 0, "descriptor %u is not ready", (unsigned)Index);
        if (Adapter.IsIgc)
            HOST_CHECK_MSG(Advanced->StatusError == 0 && Advanced->Length == 0, "descriptor %u still has a frame", (unsigned)Index);
        else
            HOST_CHECK_MSG(RxRing[Index].Status == 0 && RxRing[Index].Errors == 0, "descriptor %u still has a frame", (unsigned)Index);
    }
}

static VOID CheckTransmit(VOID)
{
    PE1000_TX_QUEUE Queue = &Adapter.TxQueues[0];

    HOST_CHECK_MSG(RingIs(E1000_REG_TDBAL, E1000_REG_TDBAH, E1000_REG_TDLEN, TX_RING_ADDRESS), "the transmit ring is at 0x%x%08x, %u bytes",
                   *At(E1000_REG_TDBAH), *At(E1000_REG_TDBAL), *At(E1000_REG_TDLEN));
    HOST_CHECK_MSG(*At(E1000_REG_TDH) == Queue->Head && *At(E1000_REG_TDT) == Queue->Tail, "the device has %u to %u, the driver %u to %u",
                   *At(E1000_REG_TDH), *At(E1000_REG_TDT), (unsigned)Queue->Head, (unsigned)Queue->Tail);
}

/* 82576 manual, 8.10.10 and 8.12.13: the enable bit remains zero while the receiver or the transmitter is off */
static BOOLEAN QueueRuns(ULONG Queue, ULONG Engine, ULONG EngineOn)
{
    return (*At(Queue) & E1000_IGC_DCTL_ENABLE) && (*At(Engine) & EngineOn);
}

static BOOLEAN ReceiveRuns(VOID)
{
    return QueueRuns(E1000_REG_IGC_RXDCTL, E1000_REG_RCTL, E1000_RCTL_EN);
}

static BOOLEAN TransmitRuns(VOID)
{
    return QueueRuns(E1000_REG_TXDCTL, E1000_REG_TCTL, E1000_TCTL_EN);
}

static ULONG ReadRegister(volatile ULONG *Register)
{
    ULONG Offset = (ULONG)((PUCHAR)Register - Registers);

    if (Adapter.IsIgb && ((Offset == E1000_REG_IGC_RXDCTL && !ReceiveRuns()) || (Offset == E1000_REG_TXDCTL && !TransmitRuns())))
        return *Register & ~E1000_IGC_DCTL_ENABLE;
    return *Register;
}

/* What a queue of these devices may own when it starts: nothing yet, or what the driver gave it */
static VOID CheckQueueStart(BOOLEAN Ring, ULONG Head, ULONG Tail, ULONG DriverHead, ULONG DriverTail)
{
    HOST_CHECK(Ring);
    HOST_CHECK_MSG(Head == Tail || (Head == DriverHead && Tail == DriverTail), "the queue starts with %u to %u, the driver has %u to %u",
                   (unsigned)Head, (unsigned)Tail, (unsigned)DriverHead, (unsigned)DriverTail);
}

static VOID CheckReceiveStart(VOID)
{
    CheckQueueStart(RingIs(E1000_REG_RDBAL, E1000_REG_RDBAH, E1000_REG_RDLEN, RX_RING_ADDRESS), *At(E1000_REG_RDH), *At(E1000_REG_RDT),
                    Adapter.RxQueues[0].Head, Adapter.RxQueues[0].Tail);
}

static VOID CheckTransmitStart(VOID)
{
    CheckQueueStart(RingIs(E1000_REG_TDBAL, E1000_REG_TDBAH, E1000_REG_TDLEN, TX_RING_ADDRESS), *At(E1000_REG_TDH), *At(E1000_REG_TDT),
                    Adapter.TxQueues[0].Head, Adapter.TxQueues[0].Tail);
}

static VOID WriteRegister(volatile ULONG *Register, ULONG Value)
{
    ULONG Offset = (ULONG)((PUCHAR)Register - Registers);

    if (Offset == E1000_REG_CTRL && (Value & (E1000_CTRL_RST | (Adapter.IsIgc ? E1000_IGC_CTRL_DEV_RST : 0))))
    {
        HOST_CHECK(Adapter.IsIgc && !Adapter.IsIgb ? !(Value & E1000_CTRL_RST) : !!(Value & E1000_CTRL_RST));
        RtlZeroMemory(Registers, sizeof(Registers));
        *At(E1000_REG_EECD) = E1000_IGC_EECD_AUTO_RD;
        if (Adapter.IsIgb)
            *At(E1000_REG_IGC_RXDCTL) = *At(E1000_REG_TXDCTL) = E1000_IGC_DCTL_ENABLE;
        Resets++;
        return;
    }
    if (Offset == E1000_REG_MDIC && Adapter.IsIgb)
        Value |= E1000_MDIC_R;
    /* These devices take a queue over when it is enabled, and the ring may not move after that */
    if (Offset == E1000_REG_IGC_RXDCTL && Adapter.IsIgc && (Value & E1000_IGC_DCTL_ENABLE))
        HOST_CHECK(RingIs(E1000_REG_RDBAL, E1000_REG_RDBAH, E1000_REG_RDLEN, RX_RING_ADDRESS) && !(*At(E1000_REG_RCTL) & E1000_RCTL_EN));
    if (Offset == E1000_REG_TXDCTL && Adapter.IsIgc && (Value & E1000_IGC_DCTL_ENABLE))
        HOST_CHECK(RingIs(E1000_REG_TDBAL, E1000_REG_TDBAH, E1000_REG_TDLEN, TX_RING_ADDRESS) && !(*At(E1000_REG_TCTL) & E1000_TCTL_EN));
    if (Adapter.IsIgc && (Offset == E1000_REG_RDBAL || Offset == E1000_REG_RDLEN || Offset == E1000_REG_RDH))
        HOST_CHECK(Adapter.IsIgb ? !ReceiveRuns() : !(*At(E1000_REG_IGC_RXDCTL) & E1000_IGC_DCTL_ENABLE));
    /* 82576 manual, 4.5.9, 4.5.10 and 8.10.9: no tail moves before its queue runs, and RDT ignores the write */
    if (Offset == E1000_REG_TDT && Adapter.IsIgb)
        HOST_CHECK_MSG(TransmitRuns(), "the transmit tail moved to %u before the queue ran", (unsigned)Value);
    if (Offset == E1000_REG_RDT && Adapter.IsIgb)
    {
        HOST_CHECK_MSG(ReceiveRuns(), "the receive tail moved to %u before the queue ran", (unsigned)Value);
        if (!ReceiveRuns())
            return;
    }
    if (Offset == E1000_REG_RCTL && (Value & E1000_RCTL_EN) && !(*Register & E1000_RCTL_EN))
    {
        Enables++;
        if (Listening)
            HOST_CHECK_MSG(*At(E1000_REG_RDH) == *At(E1000_REG_RDT) || (Adapter.IsIgc && !(*At(E1000_REG_IGC_RXDCTL) & E1000_IGC_DCTL_ENABLE)),
                           "the sleeping device could write to the descriptors %u to %u", *At(E1000_REG_RDH), *At(E1000_REG_RDT));
        else if (Adapter.IsIgc)
            CheckReceiveStart();
        else
            CheckReceive();
    }
    if (Offset == E1000_REG_TCTL && (Value & E1000_TCTL_EN) && !(*Register & E1000_TCTL_EN))
    {
        Enables++;
        if (Adapter.IsIgc)
            CheckTransmitStart();
        else
            CheckTransmit();
    }
    *Register = Value;
}

VOID NTAPI NdisMSleep(ULONG Microseconds) { HOST_CHECK(Microseconds <= 10000); }
VOID E1000EnableInterrupts(PE1000_ADAPTER Unused) { (void)Unused; }
VOID E1000DisableInterrupts(PE1000_ADAPTER Unused) { (void)Unused; }
VOID E1000RestoreInterruptConfiguration(PE1000_ADAPTER Unused) { (void)Unused; }

VOID NTAPI NdisMSendNetBufferListsComplete(NDIS_HANDLE Handle, PNET_BUFFER_LIST Lists, ULONG Flags)
{
    (void)Handle; (void)Lists; (void)Flags;
    SendsFailed++;
}

/* Packets came in and went out before: neither ring starts at its first descriptor */
static VOID Start(ULONG RxHead, ULONG RxTail, ULONG TxHead, ULONG TxTail)
{
    PE1000_RX_QUEUE Rx = &Adapter.RxQueues[0];
    PE1000_TX_QUEUE Tx = &Adapter.TxQueues[0];
    ULONG Index;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Registers, sizeof(Registers));
    RtlZeroMemory(TxBuffers, sizeof(TxBuffers));
    RtlZeroMemory(RxBuffers, sizeof(RxBuffers));
    Adapter.IoBase = (PVOID)Registers;
    Adapter.IsIgc = Igc;
    Adapter.IsIgb = Igb;
    Adapter.NdisPowerState = NdisDeviceStateD0;
    Adapter.RxQueueCount = Adapter.TxQueueCount = 1;
    Adapter.PacketFilter = NDIS_PACKET_TYPE_DIRECTED;
    Rx->Adapter = Tx->Adapter = &Adapter;
    Rx->Count = Tx->Count = RING;
    Rx->Descriptors = RxRing;
    Tx->Descriptors = TxRing;
    Rx->Buffers = RxBuffers;
    Tx->Buffers = TxBuffers;
    Rx->DescriptorsPa.QuadPart = RX_RING_ADDRESS;
    Tx->DescriptorsPa.QuadPart = TX_RING_ADDRESS;
    Rx->Head = RxHead;
    Rx->Tail = RxTail;
    Rx->CleanedCount = 3;
    Tx->Head = TxHead;
    Tx->Tail = TxTail;
    NdisAllocateSpinLock(&Rx->Lock);
    NdisAllocateSpinLock(&Tx->Lock);
    for (Index = 0; Index < RING; Index++)
    {
        TxBuffers[Index].Length = Index;
        TxRing[Index].Address = 0x5000ULL + Index;
        RxBuffers[Index].PhysicalAddress.QuadPart = 0x9000ULL + Index;
        RxRing[Index].Address = 0x9000ULL + Index;
        RxRing[Index].Status = E1000_RXDESC_STAT_DD;
        RxRing[Index].Errors = 1;
        RxRing[Index].Length = 1514;
        if (Igc)
        {
            ((E1000_ADV_RECEIVE_DESCRIPTOR *)&RxRing[Index])->StatusError = E1000_RXDESC_STAT_DD;
            ((E1000_ADV_RECEIVE_DESCRIPTOR *)&RxRing[Index])->Length = 1514;
        }
    }
    /* The tail stops before the head, or at a buffer that a protocol driver still holds */
    if ((RxTail + 1) % RING != RxHead)
        RxBuffers[RxTail].Flags = E1000_RX_BUFFER_IN_USE;
    Resets = Enables = SendsFailed = 0;
}

static VOID CheckSends(ULONG First, ULONG Count)
{
    ULONG Index, Entry;

    for (Index = 0; Index < Count; Index++)
    {
        Entry = (Adapter.TxQueues[0].Head + Index) % RING;
        HOST_CHECK_MSG(TxBuffers[Entry].Length == (First + Index) % RING && TxRing[Entry].Address == 0x5000ULL + (First + Index) % RING,
                       "send %u of %u is not in its place", (unsigned)Index, (unsigned)Count);
    }
}

static VOID CheckReceiveOwners(VOID)
{
    ULONG Index;

    for (Index = *At(E1000_REG_RDH); Index != *At(E1000_REG_RDT) && Index < RING; Index = (Index + 1) % RING)
        HOST_CHECK_MSG(!(RxBuffers[Index].Flags & E1000_RX_BUFFER_IN_USE), "the device has buffer %u of a protocol driver", (unsigned)Index);
}

static VOID Wake(ULONG RxHead, ULONG RxTail, ULONG TxHead, ULONG TxTail)
{
    const ULONG Sends = (TxTail + RING - TxHead) % RING;

    Start(RxHead, RxTail, TxHead, TxTail);
    HOST_CHECK(E1000SetPower(&Adapter, NdisDeviceStateD3) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Adapter.NdisPowerState == NdisDeviceStateD3 && Enables == 0);
    RtlZeroMemory(Registers, sizeof(Registers));
    HOST_CHECK(E1000SetPower(&Adapter, NdisDeviceStateD0) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Adapter.NdisPowerState == NdisDeviceStateD0 && E1000IsAdapterStarted(&Adapter));
    HOST_CHECK_MSG(Resets == 1 && Enables == 2, "%lu resets, %lu engines enabled", (unsigned long)Resets, (unsigned long)Enables);
    if (Igc)
        HOST_CHECK(RxBuffers[Adapter.RxQueues[0].Tail].Flags || (Adapter.RxQueues[0].Tail + 1) % RING == Adapter.RxQueues[0].Head);
    else
        HOST_CHECK(Adapter.RxQueues[0].Head == RxHead && Adapter.RxQueues[0].Tail == RxTail);
    HOST_CHECK((Adapter.TxQueues[0].Tail + RING - Adapter.TxQueues[0].Head) % RING == Sends);
    CheckReceive();
    CheckTransmit();
    CheckReceiveOwners();
    CheckSends(TxHead, Sends);
    HOST_CHECK(!Igb || (ReceiveRuns() && TransmitRuns()));
}

/* Intel's Software Developer's Manual: the filters are in WUFC, WUC holds PME_En, and the receiver and the link stay on */
static VOID WakeOnLan(BOOLEAN Magic, BOOLEAN Link, ULONG Filters)
{
    static const UCHAR Mac[] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };

    Start(20, 19, 7, 7);
    RtlCopyMemory(Adapter.CurrentMacAddress, Mac, sizeof(Mac));
    Adapter.WakeOnMagicPacket = Magic;
    Adapter.WakeOnLinkChange = Link;
    *At(E1000_REG_CTRL) = E1000_CTRL_SLU;
    *At(E1000_REG_RDH) = 20;
    *At(E1000_REG_RDT) = 19;
    *At(E1000_REG_RCTL) = E1000_RCTL_EN;
    *At(E1000_REG_TCTL) = E1000_TCTL_EN;
    if (Igc)
        *At(E1000_REG_IGC_RXDCTL) = *At(E1000_REG_TXDCTL) = E1000_IGC_DCTL_ENABLE;
    Listening = TRUE;
    HOST_CHECK(E1000SetPower(&Adapter, NdisDeviceStateD3) == NDIS_STATUS_SUCCESS);
    Listening = FALSE;
    HOST_CHECK_MSG(*At(E1000_REG_WUFC) == Filters, "wakes from 0x%x, not 0x%x", *At(E1000_REG_WUFC), Filters);
    HOST_CHECK_MSG(*At(E1000_REG_WUC) == (Filters ? 1u << 1 : 0), "wake control 0x%x", *At(E1000_REG_WUC));
    HOST_CHECK_MSG(!!(*At(E1000_REG_RCTL) & E1000_RCTL_EN) == (Filters != 0), "receive control 0x%x", *At(E1000_REG_RCTL));
    HOST_CHECK_MSG(!!(*At(E1000_REG_CTRL) & E1000_CTRL_SLU) == (Filters != 0), "device control 0x%x", *At(E1000_REG_CTRL));
    HOST_CHECK(*At(E1000_REG_TCTL) == 0);
    if (Magic)
        HOST_CHECK(*At(E1000_REG_RAL0) == 0x12005452 && *At(E1000_REG_RAH0) == (0x5634 | E1000_RAH_AV));

    HOST_CHECK(E1000SetPower(&Adapter, NdisDeviceStateD0) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(*At(E1000_REG_WUFC) == 0 && *At(E1000_REG_WUC) == 0 && *At(E1000_REG_WUS) == 0xFFFFFFFF);
}

static UCHAR Config[256];

static ULONG NTAPI GetConfig(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Context == &Adapter && DataType == PCI_WHICHSPACE_CONFIG && Offset + Length <= sizeof(Config));
    RtlCopyMemory(Buffer, Config + Offset, Length);
    return Length;
}

/* PCI Bus Power Management Interface Specification: bits 11 to 15 of PMC are the states the function signals PME# from */
static VOID Promise(const char *Name, UCHAR Id, UCHAR Next, USHORT Pmc, BOOLEAN PchLan, BOOLEAN Expected)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Config, sizeof(Config));
    Adapter.IsPchLan = PchLan;
    Adapter.BusInterface.Context = &Adapter;
    Adapter.BusInterface.GetBusData = GetConfig;
    Adapter.BusInterfaceValid = TRUE;
    Config[0x06] = 0x10;
    Config[0x34] = 0xC8;
    Config[0xC8] = Id;
    Config[0xC9] = Next;
    Config[0xCA] = (UCHAR)Pmc;
    Config[0xCB] = (UCHAR)(Pmc >> 8);
    Config[0xD0] = 0x01;
    Config[0xD2] = 0x22;
    Config[0xD3] = 0xC8;
    HOST_CHECK_MSG(E1000WakesFromD3(&Adapter) == Expected, "%s", Name);
    Config[0x06] = 0;
    HOST_CHECK_MSG(!E1000WakesFromD3(&Adapter), "%s, without a capability list", Name);
    Config[0x06] = 0x10;
    Adapter.BusInterfaceValid = FALSE;
    HOST_CHECK_MSG(!E1000WakesFromD3(&Adapter), "%s, unreadable", Name);
}

int main(void)
{
    static NET_BUFFER_LIST List;
    BOOLEAN AddressingReset;
    ULONG Kind, Head, Tail;

    Wake(0, RING - 1, 0, 0);
    Wake(20, 19, 7, 7);
    Wake(60, 59, 62, 3);
    Wake(10, 40, 5, 9);

    /* Every place of the rings, with frames that came in before the sleep in all descriptors */
    for (Kind = 0; Kind < 3; Kind++)
    {
        Igc = Kind != 0;
        Igb = Kind == 2;
        for (Head = 0; Head < RING; Head++)
            for (Tail = 0; Tail < RING; Tail++)
                Wake(Head, Tail, Tail, Head);
    }
    Igc = Igb = FALSE;

    Promise("no state", 0x01, 0, 0x0022, FALSE, FALSE);
    Promise("D0 only", 0x01, 0, 0x0822, FALSE, FALSE);
    Promise("D3hot", 0x01, 0, 0x4022, FALSE, TRUE);
    Promise("D3cold", 0x01, 0, 0x8022, FALSE, TRUE);
    Promise("the second capability", 0x05, 0xD0, 0, FALSE, TRUE);
    Promise("no power management", 0x05, 0, 0xFFFF, FALSE, FALSE);
    Promise("a list that runs in a circle", 0x05, 0xC8, 0xFFFF, FALSE, FALSE);
    Promise("a list that leads into the header", 0x05, 0x04, 0xFFFF, FALSE, FALSE);
    Promise("in the chipset", 0x01, 0, 0xC822, TRUE, FALSE);

    for (Kind = 0; Kind < 3; Kind++)
    {
        Igc = Kind != 0;
        Igb = Kind == 2;
        WakeOnLan(FALSE, FALSE, 0);
        WakeOnLan(TRUE, FALSE, 1 << 1);
        WakeOnLan(FALSE, TRUE, 1 << 0);
        WakeOnLan(TRUE, TRUE, (1 << 1) | (1 << 0));

        Start(20, 19, 5, 6);
        TxBuffers[5].NetBufferList = &List;
        AddressingReset = TRUE;
        HOST_CHECK(E1000MiniportResetEx(&Adapter, &AddressingReset) == NDIS_STATUS_SUCCESS);
        HOST_CHECK(Resets == 1 && Enables == 2 && SendsFailed == 1 && !AddressingReset);
        HOST_CHECK(Igc || (Adapter.RxQueues[0].Head == 20 && Adapter.RxQueues[0].Tail == 19));
        HOST_CHECK(Adapter.TxQueues[0].Head == 0 && Adapter.TxQueues[0].Tail == 0 && Adapter.TxQueues[0].Available == RING);
        CheckReceive();
        CheckTransmit();
    }
    return HOST_CHECK_DONE();
}
