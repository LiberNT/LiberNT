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
static ULONG Resets, Enables, SendsFailed;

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
        HOST_CHECK_MSG(RxRing[Index].Status == 0 && RxRing[Index].Address == 0x9000ULL + Index, "descriptor %u is not ready", (unsigned)Index);
}

static VOID CheckTransmit(VOID)
{
    PE1000_TX_QUEUE Queue = &Adapter.TxQueues[0];

    HOST_CHECK_MSG(RingIs(E1000_REG_TDBAL, E1000_REG_TDBAH, E1000_REG_TDLEN, TX_RING_ADDRESS), "the transmit ring is at 0x%x%08x, %u bytes",
                   *At(E1000_REG_TDBAH), *At(E1000_REG_TDBAL), *At(E1000_REG_TDLEN));
    HOST_CHECK_MSG(*At(E1000_REG_TDH) == Queue->Head && *At(E1000_REG_TDT) == Queue->Tail, "the device has %u to %u, the driver %u to %u",
                   *At(E1000_REG_TDH), *At(E1000_REG_TDT), (unsigned)Queue->Head, (unsigned)Queue->Tail);
}

static ULONG ReadRegister(volatile ULONG *Register)
{
    return *Register;
}

static VOID WriteRegister(volatile ULONG *Register, ULONG Value)
{
    ULONG Offset = (ULONG)((PUCHAR)Register - Registers);

    if (Offset == E1000_REG_CTRL && (Value & E1000_CTRL_RST))
    {
        RtlZeroMemory(Registers, sizeof(Registers));
        Resets++;
        return;
    }
    if (Offset == E1000_REG_RCTL && (Value & E1000_RCTL_EN) && !(*Register & E1000_RCTL_EN))
    {
        Enables++;
        CheckReceive();
    }
    if (Offset == E1000_REG_TCTL && (Value & E1000_TCTL_EN) && !(*Register & E1000_TCTL_EN))
    {
        Enables++;
        CheckTransmit();
    }
    *Register = Value;
}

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
    Adapter.IoBase = (PVOID)Registers;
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
        RxBuffers[Index].PhysicalAddress.QuadPart = 0x9000ULL + Index;
        RxRing[Index].Address = 0x9000ULL + Index;
        RxRing[Index].Status = E1000_RXDESC_STAT_DD;
    }
    Resets = Enables = SendsFailed = 0;
}

static VOID Wake(ULONG RxHead, ULONG RxTail, ULONG TxHead, ULONG TxTail)
{
    Start(RxHead, RxTail, TxHead, TxTail);
    HOST_CHECK(E1000SetPower(&Adapter, NdisDeviceStateD3) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Adapter.NdisPowerState == NdisDeviceStateD3 && Enables == 0);
    RtlZeroMemory(Registers, sizeof(Registers));
    HOST_CHECK(E1000SetPower(&Adapter, NdisDeviceStateD0) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Adapter.NdisPowerState == NdisDeviceStateD0 && E1000IsAdapterStarted(&Adapter));
    HOST_CHECK_MSG(Resets == 1 && Enables == 2, "%lu resets, %lu engines enabled", (unsigned long)Resets, (unsigned long)Enables);
    HOST_CHECK(Adapter.RxQueues[0].Head == RxHead && Adapter.RxQueues[0].Tail == RxTail);
    HOST_CHECK(Adapter.TxQueues[0].Head == TxHead && Adapter.TxQueues[0].Tail == TxTail);
}

int main(void)
{
    static NET_BUFFER_LIST List;
    BOOLEAN AddressingReset = TRUE;

    Wake(0, RING - 1, 0, 0);
    Wake(20, 19, 7, 7);
    Wake(60, 59, 62, 3);
    Wake(10, 40, 5, 9);

    Start(20, 19, 5, 6);
    TxBuffers[5].NetBufferList = &List;
    HOST_CHECK(E1000MiniportResetEx(&Adapter, &AddressingReset) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Resets == 1 && Enables == 2 && SendsFailed == 1 && !AddressingReset);
    HOST_CHECK(Adapter.RxQueues[0].Head == 20 && Adapter.RxQueues[0].Tail == 19);
    HOST_CHECK(Adapter.TxQueues[0].Head == 0 && Adapter.TxQueues[0].Tail == 0 && Adapter.TxQueues[0].Available == RING);
    CheckReceive();
    CheckTransmit();
    return HOST_CHECK_DONE();
}
