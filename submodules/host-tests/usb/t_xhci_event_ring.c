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
static struct { ULONG Enqueue, Cycle, Next, Total, Lost, SegmentLimit; } Controller;
static USHORT HciVersion = 0x100;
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
    if (Controller.SegmentLimit && Controller.Enqueue % Erst[0].RingSegmentSize >= Controller.SegmentLimit)
    {
        Controller.Lost++;
        Controller.Next++;
        return;
    }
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
    Extension.HciVersion = HciVersion;
    XHCI_ChooseEventRingSize(&Extension, (Segments - 1) << 4);
    HOST_CHECK(Extension.ErstEntryCount == Segments);
    Extension.EventRing = Ring;
    Extension.EventRingPhysical.QuadPart = 0x1fffff000ULL;
    XHCI_BuildErstTable(&Extension);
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
    HOST_CHECK((Registers->Interrupter[0].ErdpLow & 7) == Extension.EventRingDequeueIndex / Extension.EventRingSegmentTrbs);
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

/* xHCI 1.2, table 6-1: a ring segment starts at a multiple of 64 bytes and lies within 64 KB */
static VOID CheckSegment(PCSTR What, ULONGLONG Buffer, ULONGLONG Start, SIZE_T Size)
{
    HOST_CHECK_MSG((Start & 63) == 0 && Start >> 16 == (Start + Size - 1) >> 16, "buffer %llx: %s runs from %llx to %llx",
                   Buffer, What, Start, Start + Size - 1);
}

static VOID CheckLayout(ULONG Page, ULONG Slots, ULONG Scratchpads, ULONG Segments, ULONG ContextSize)
{
    SIZE_T Reserved = XHCI_GetMaximumCommonBufferSize();
    static PUCHAR Memory;
    static XHCI_ERST_ENTRY *Table;
    USBPORT_RESOURCES Resources;
    ULONGLONG Base = 0x1ffff0000ULL + (ULONGLONG)Page * PAGE_SIZE;
    ULONGLONG End;
    ULONG Index;

    if (!Memory)
        Memory = aligned_alloc(0x10000, (Reserved + 0xffff) & ~(SIZE_T)0xffff);
    RtlZeroMemory(&Extension, sizeof(Extension));
    RtlZeroMemory(&Resources, sizeof(Resources));
    XhciRegPacket.MiniPortResourcesSize = (ULONG)Reserved;
    Extension.MaxSlots = Slots;
    Extension.ScratchpadCount = Scratchpads;
    Extension.CommandRingTrbCount = XHCI_COMMAND_RING_TRBS;
    Extension.ErstEntryCount = Segments;
    Extension.EventRingSegmentTrbs = XHCI_EVENT_RING_SEGMENT_TRBS;
    Extension.EventRingTrbCount = Segments * XHCI_EVENT_RING_SEGMENT_TRBS;
    Extension.ContextSize = ContextSize;
    Resources.StartVA = (ULONG_PTR)Memory;
    Resources.StartPA = Base;
    HOST_CHECK(XHCI_BuildCommonBufferLayout(&Extension, &Resources) == MP_STATUS_SUCCESS);
    XHCI_BuildErstTable(&Extension);

    Table = Extension.ErstTable;
    for (Index = 0; Index < Segments; Index++)
        CheckSegment("an event ring segment", Base, Table[Index].RingSegmentBaseAddress,
                     Table[Index].RingSegmentSize * sizeof(XHCI_TRB));
    CheckSegment("the command ring", Base, Extension.CommandRingPhysical.QuadPart,
                 XHCI_COMMAND_RING_TRBS * sizeof(XHCI_TRB));
    for (Index = 0; Index <= Slots; Index++)
        CheckSegment("a control endpoint ring", Base,
                     Extension.Ep0RingArrayPhysical.QuadPart + Index * XHCI_STATIC_EP_RING_TRBS * sizeof(XHCI_TRB),
                     XHCI_STATIC_EP_RING_TRBS * sizeof(XHCI_TRB));

    End = Extension.EventRingPhysical.QuadPart + Extension.EventRingTrbCount * sizeof(XHCI_TRB);
    HOST_CHECK(Extension.CommandRingPhysical.QuadPart + XHCI_COMMAND_RING_TRBS * sizeof(XHCI_TRB) <=
               (ULONGLONG)Extension.EventRingPhysical.QuadPart);
    HOST_CHECK(End <= (ULONGLONG)Extension.ErstTablePhysical.QuadPart);
    HOST_CHECK(Extension.ErstTablePhysical.QuadPart + Segments * sizeof(XHCI_ERST_ENTRY) <=
               (ULONGLONG)Extension.DeviceContextsPhysical.QuadPart);
    HOST_CHECK(Extension.Ep0RingArrayPhysical.QuadPart + (Slots + 1) * XHCI_STATIC_EP_RING_TRBS * sizeof(XHCI_TRB) <=
               Base + Reserved);
    HOST_CHECK(Extension.CommonBufferSize <= Reserved);
    HOST_CHECK((PUCHAR)Extension.EventRing - Memory == (LONGLONG)(Extension.EventRingPhysical.QuadPart - Base));
    HOST_CHECK((PUCHAR)Extension.Ep0TransferRings - Memory == (LONGLONG)(Extension.Ep0RingArrayPhysical.QuadPart - Base));
}

static VOID CheckLayouts(VOID)
{
    static const ULONG Slots[] = { 1, 64, XHCI_COMMON_BUFFER_RESERVE_SLOTS };
    static const ULONG Scratchpads[] = { 0, 1, 31, XHCI_COMMON_BUFFER_RESERVE_SCRATCHPADS };
    ULONG Page, Slot, Scratchpad, Segments;

    for (Page = 0; Page < 16; Page++)
        for (Slot = 0; Slot < RTL_NUMBER_OF(Slots); Slot++)
            for (Scratchpad = 0; Scratchpad < RTL_NUMBER_OF(Scratchpads); Scratchpad++)
                for (Segments = 1; Segments <= XHCI_ERST_MAX_ENTRIES; Segments++)
                {
                    CheckLayout(Page, Slots[Slot], Scratchpads[Scratchpad], Segments, 32);
                    CheckLayout(Page, Slots[Slot], Scratchpads[Scratchpad], Segments, 64);
                }
}

/* An xHCI 0.96 controller was seen to write 512 events into a segment of 1024 and then stop. Linux gives every controller segments of 256 */
static VOID CheckEarlyController(VOID)
{
    ULONG Segments, Index;

    HciVersion = 0x96;
    for (Segments = 1; Segments <= XHCI_ERST_MAX_ENTRIES; Segments *= 2)
    {
        Start(Segments, TRANSFERS);
        Controller.SegmentLimit = 512;
        HOST_CHECK_MSG(Erst[0].RingSegmentSize == 256, "%u segments of %u events", Segments, Erst[0].RingSegmentSize);
        for (Index = 0; Index < TRANSFERS * PACKETS; Index++)
        {
            ReportPacket();
            XHCI_ServiceEventRing(&Extension, TRUE, TRUE);
        }
        Finish("one event at a time on an early controller", Segments);
    }
    HciVersion = 0x100;
}

int main(void)
{
    /* usbaudio keeps 12 playback and 8 recording requests of 32 packets queued */
    static const ULONG Queued = 12 + 8;
    ULONG Segments, Index;

    Registers = calloc(1, sizeof(*Registers) + sizeof(XHCI_INTERRUPTER_REGISTER_SET));
    CheckLayouts();
    CheckEarlyController();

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
