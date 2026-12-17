/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that no finished packet of an isochronous stream is lost on its way through the event ring
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbxhci/usbxhci.c"
#include <hostrt.h>

#define PACKETS 32
#define TRANSFERS 256
#define SLOT 1
#define ENDPOINT 2
#define PACKET_TRB(p) (0x200000000ULL + (p) * sizeof(XHCI_TRB))

static XHCI_EXTENSION Extension;
static XHCI_ENDPOINT Endpoint;
static XHCI_TRANSFER Transfers[TRANSFERS];
static PUSBPORT_ISO_BLOCK Blocks[TRANSFERS];
static XHCI_RUNTIME_REGISTERS *Registers;
static XHCI_TRB Ring[XHCI_EVENT_RING_TRBS];
static XHCI_ERST_ENTRY Erst[XHCI_ERST_MAX_ENTRIES];
static volatile LONG Tickets[2];
static ULONG Cpu, Completed, Wrong;
static struct { ULONG Enqueue, Cycle, Next, Total, Lost; } Controller;
static VOID (*Unlocked)(VOID);

ULONG NTAPI KeGetCurrentProcessorNumberEx(PPROCESSOR_NUMBER Number)
{
    return Cpu;
}

VOID KefReleaseSpinLockFromDpcLevel(PKSPIN_LOCK SpinLock)
{
    VOID (*Hook)(VOID) = Unlocked;

    HOST_CHECK(*SpinLock != 0);
    *SpinLock = 0;
    if (SpinLock == &Extension.EventRingLock && Hook)
        Hook();
}

/* xHCI 4.9.4: the ring is full when one more event would move the enqueue pointer onto the dequeue pointer */
static VOID ReportPacket(VOID)
{
    PXHCI_INTERRUPTER_REGISTER_SET Interrupter = &Registers->Interrupter[0];
    ULONGLONG Dequeue = ((ULONGLONG)Interrupter->ErdpHigh << 32) | (Interrupter->ErdpLow & ~0xFUL);
    ULONG Next = (Controller.Enqueue + 1) % Extension.EventRingTrbCount;
    PXHCI_TRB Trb = &Ring[Controller.Enqueue];

    if (Controller.Next == Controller.Total)
        return;
    if (Next == (Dequeue - Extension.EventRingPhysical.QuadPart) / sizeof(XHCI_TRB))
    {
        Controller.Lost++;
        Controller.Next++;
        return;
    }
    Trb->Parameter1 = (ULONG)PACKET_TRB(Controller.Next);
    Trb->Parameter2 = (ULONG)(PACKET_TRB(Controller.Next) >> 32);
    Trb->Status = XHCI_COMPLETION_SUCCESS << 24;
    Trb->Control = (SLOT << 24) | (ENDPOINT << 16) | (XHCI_TRB_TYPE_TRANSFER_EVENT << XHCI_TRB_TYPE_SHIFT) | Controller.Cycle;
    Controller.Next++;
    Controller.Enqueue = Next;
    if (Next == 0)
        Controller.Cycle ^= 1;
}

static ULONG NTAPI CompleteIsoTransfer(PVOID Miniport, PVOID EndpointHandle, PVOID Parameters, ULONG Length)
{
    if (Length != PACKETS * 192)
        Wrong++;
    Completed++;
    return 0;
}

static VOID Start(ULONG Segments, ULONG Count)
{
    ULONG Index, Packet;

    RtlZeroMemory(&Extension, sizeof(Extension));
    RtlZeroMemory(&Endpoint, sizeof(Endpoint));
    RtlZeroMemory(Transfers, sizeof(Transfers));
    RtlZeroMemory(Ring, sizeof(Ring));
    RtlZeroMemory(&Controller, sizeof(Controller));
    RtlZeroMemory((PVOID)Tickets, sizeof(Tickets));
    RtlZeroMemory(Registers, sizeof(*Registers) + sizeof(XHCI_INTERRUPTER_REGISTER_SET));
    Completed = Wrong = Cpu = 0;

    Extension.RuntimeRegisters = Registers;
    Extension.MaxSlots = SLOT;
    Extension.ErstTable = Erst;
    Extension.ErstEntryCount = Segments;
    Extension.EventRing = Ring;
    Extension.EventRingPhysical.QuadPart = 0x1fffff000ULL;
    XHCI_BuildErstTable(&Extension);
    for (Index = 0; Index < Segments; Index++)
        Extension.EventRingTrbCount += Erst[Index].RingSegmentSize;
    Extension.EventRingCycleState = 1;
    Extension.EventTicketOnCpu = Tickets;
    Extension.EventTicketCpuCount = RTL_NUMBER_OF(Tickets);
    InitializeListHead(&Extension.DeferredTransferList);
    Registers->Interrupter[0].ErdpLow = (ULONG)Extension.EventRingPhysical.QuadPart;
    Registers->Interrupter[0].ErdpHigh = (ULONG)(Extension.EventRingPhysical.QuadPart >> 32);
    Extension.DeviceSlots[SLOT].InUse = TRUE;
    Extension.DeviceSlots[SLOT].EndpointTable[ENDPOINT] = &Endpoint;
    Endpoint.Slot = &Extension.DeviceSlots[SLOT];
    InitializeListHead(&Endpoint.ActiveTransferList);
    XhciRegPacket.UsbPortCompleteIsoTransfer = (PVOID)CompleteIsoTransfer;
    Controller.Cycle = 1;
    Controller.Total = Count * PACKETS;

    for (Index = 0; Index < Count; Index++)
    {
        PXHCI_TRANSFER Transfer = &Transfers[Index];

        if (!Blocks[Index])
            Blocks[Index] = malloc(USBPORT_ISO_BLOCK_SIZE(PACKETS));
        RtlZeroMemory(Blocks[Index], USBPORT_ISO_BLOCK_SIZE(PACKETS));
        Blocks[Index]->NumberOfPackets = PACKETS;
        Transfer->IsIsochronous = TRUE;
        Transfer->IsoBlock = Blocks[Index];
        Transfer->IsoPacketCount = PACKETS;
        Transfer->IsoPacketContext = ExAllocatePoolZero(NonPagedPool, PACKETS * sizeof(XHCI_ISO_PACKET_CONTEXT), XHCI_TAG);
        for (Packet = 0; Packet < PACKETS; Packet++)
        {
            Blocks[Index]->Packets[Packet].Length = 192;
            Transfer->IsoPacketContext[Packet].Length = 192;
            Transfer->IsoPacketContext[Packet].FirstTrbPointer = PACKET_TRB(Index * PACKETS + Packet);
            Transfer->IsoPacketContext[Packet].LastTrbPointer = PACKET_TRB(Index * PACKETS + Packet);
        }
        InsertTailList(&Endpoint.ActiveTransferList, &Transfer->EndpointListEntry);
    }
}

static VOID Finish(PCSTR What, ULONG Segments)
{
    while (XHCI_EventRingHasPendingTrb(&Extension))
        XHCI_ServiceEventRing(&Extension, TRUE, TRUE);
    Unlocked = NULL;
    HOST_CHECK_MSG(Controller.Lost == 0, "%s, %u segments: %u of %u events found the ring full", What, Segments,
                   Controller.Lost, Controller.Total);
    HOST_CHECK_MSG(Completed == Controller.Total / PACKETS && Wrong == 0, "%s, %u segments: %u of %u transfers completed, %u with a wrong length",
                   What, Segments, Completed, Controller.Total / PACKETS, Wrong);
    HOST_CHECK(IsListEmpty(&Endpoint.ActiveTransferList));
    HOST_CHECK((Registers->Interrupter[0].ErdpLow & 7) == Extension.EventRingDequeueIndex / XHCI_EVENT_RING_SEGMENT_TRBS);
    HOST_CHECK(Registers->Interrupter[0].ErdpLow & XHCI_ERDP_BUSY);
}

/* Another processor handles the next event and hands both slots back; the controller fills the ring again */
static VOID OtherProcessor(VOID)
{
    ULONG Index;

    Unlocked = NULL;
    Cpu = 1;
    XHCI_ServiceEventRing(&Extension, FALSE, TRUE);
    Cpu = 0;
    for (Index = 0; Index < Extension.EventRingTrbCount - 1; Index++)
        ReportPacket();
}

int main(void)
{
    /* usbaudio keeps 12 playback and 8 recording requests of 32 packets queued */
    static const ULONG Queued = 12 + 8;
    ULONG Segments, Index;

    Registers = calloc(1, sizeof(*Registers) + sizeof(XHCI_INTERRUPTER_REGISTER_SET));

    for (Segments = 1; Segments <= XHCI_ERST_MAX_ENTRIES; Segments *= 2)
    {
        Start(Segments, Queued);
        for (Index = 0; Index < Queued * PACKETS; Index++)
            ReportPacket();
        Finish("everything audio keeps queued finishes before the interrupt", Segments);

        Start(Segments, 4 * Extension.EventRingTrbCount / PACKETS <= TRANSFERS ? Segments * 4 * XHCI_EVENT_RING_SEGMENT_TRBS / PACKETS : TRANSFERS);
        for (Index = 0; Index < Extension.EventRingTrbCount / 4; Index++)
            ReportPacket();
        Unlocked = ReportPacket;
        Finish("a packet finishes for every event handled", Segments);

        Start(Segments, Segments * XHCI_EVENT_RING_SEGMENT_TRBS / PACKETS + 1);
        ReportPacket();
        ReportPacket();
        Unlocked = OtherProcessor;
        XHCI_ServiceEventRing(&Extension, TRUE, TRUE);
        for (Index = Controller.Next; Index < Controller.Total; Index++)
            ReportPacket();
        Finish("the slot of a claimed event is used again", Segments);
    }
    return HOST_CHECK_DONE();
}
