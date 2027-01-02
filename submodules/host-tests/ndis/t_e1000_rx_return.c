/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The e1000e driver gives each receive buffer back to the hardware once, and only when it is free
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/dd/e1000e/e1000.h"
#include <hostrace.h>

static VOID WriteRegister(volatile ULONG *Register, ULONG Value);

#undef WRITE_REGISTER_ULONG
#define WRITE_REGISTER_ULONG WriteRegister
#include "drivers/network/dd/e1000e/receive_ndis6.c"
#include <hostrt.h>

#define RING 256

static E1000_ADAPTER Adapter;
static E1000_RECEIVE_DESCRIPTOR Descriptors[RING];
static E1000_RX_BUFFER Buffers[RING];
static NET_BUFFER_LIST Lists[RING], *Indicated[RING];
static MDL Mdls[RING];
static BOOLEAN ListUsed[RING], NoLists, OtherProcessorReturns;
static ULONG DeviceHead, Rdt;
static int IndicatedCount, FreedLists, MovedBack, OtherWrites, HeldGiven;
static int LateFrames, LateWork, Overlapped;
static BOOLEAN Indicating;
static int Store(int Count, UCHAR Errors, USHORT Length);

/* The other processor returns its buffers while this write is on its way to the device */
static VOID WriteRegister(volatile ULONG *Register, ULONG Value)
{
    ULONG Index;

    if ((PUCHAR)Register != (PUCHAR)Adapter.IoBase + E1000RegisterOffset(FALSE, E1000_REG_RDT))
    {
        OtherWrites++;
        return;
    }
    if (OtherProcessorReturns)
    {
        OtherProcessorReturns = FALSE;
        HostRacePoint();
    }
    MovedBack += (Value + RING - DeviceHead) % RING < (Rdt + RING - DeviceHead) % RING;
    for (Index = DeviceHead; Index != Value; Index = (Index + 1) % RING)
        HeldGiven += (Buffers[Index].Flags & E1000_RX_BUFFER_IN_USE) != 0;
    Rdt = Value;
}

PNET_BUFFER_LIST NTAPI NdisAllocateNetBufferAndNetBufferList(NDIS_HANDLE PoolHandle, USHORT ContextSize,
                                                             USHORT ContextBackFill, PMDL MdlChain, ULONG DataOffset,
                                                             SIZE_T DataLength)
{
    ULONG Index = (ULONG)(MdlChain - Mdls);

    if (NoLists)
        return NULL;
    HOST_CHECK_MSG(!ListUsed[Index], "buffer %u was filled while a protocol driver held it", (unsigned)Index);
    ListUsed[Index] = TRUE;
    RtlZeroMemory(&Lists[Index], sizeof(Lists[Index]));
    return &Lists[Index];
}

VOID NTAPI NdisFreeNetBufferList(PNET_BUFFER_LIST NetBufferList)
{
    HOST_CHECK_MSG(ListUsed[NetBufferList - Lists], "a list was freed twice");
    ListUsed[NetBufferList - Lists] = FALSE;
    FreedLists++;
}

VOID NTAPI NdisMIndicateReceiveNetBufferLists(NDIS_HANDLE MiniportAdapterHandle, PNET_BUFFER_LIST NetBufferLists,
                                              NDIS_PORT_NUMBER PortNumber, ULONG NumberOfNetBufferLists,
                                              ULONG ReceiveFlags)
{
    PNET_BUFFER_LIST List;
    int Count;

    Overlapped += Indicating;
    Indicating = TRUE;
    /* The other processor takes an interrupt before this list reaches the protocol drivers */
    if (LateFrames)
    {
        Count = LateFrames;
        LateFrames = 0;
        Store(Count, 0, 60);
        LateWork = (int)E1000IndicateReceive(&Adapter.RxQueues[0], E1000_RX_DEFAULT_BUDGET);
    }
    for (List = NetBufferLists; List; List = NET_BUFFER_LIST_NEXT_NBL(List))
        Indicated[IndicatedCount++] = List;
    Indicating = FALSE;
}

/* The device stores frames until it reaches the tail */
static int Store(int Count, UCHAR Errors, USHORT Length)
{
    int Stored;

    for (Stored = 0; Stored < Count && DeviceHead != Rdt; Stored++)
    {
        Descriptors[DeviceHead].Length = Length;
        Descriptors[DeviceHead].Errors = Errors;
        Descriptors[DeviceHead].Status = E1000_RXDESC_STAT_DD | E1000_RXDESC_STAT_EOP;
        DeviceHead = (DeviceHead + 1) % RING;
    }
    return Stored;
}

static int Receive(int Count, UCHAR Errors, USHORT Length)
{
    int Stored = Store(Count, Errors, Length);

    IndicatedCount = 0;
    while (E1000IndicateReceive(&Adapter.RxQueues[0], E1000_RX_DEFAULT_BUDGET))
        ;
    return Stored;
}

static VOID Return(int First, int Count)
{
    int Index;

    for (Index = First; Index < First + Count; Index++)
        NET_BUFFER_LIST_NEXT_NBL(Indicated[Index]) = Index + 1 < First + Count ? Indicated[Index + 1] : NULL;
    E1000ReturnNetBufferLists(&Adapter, Indicated[First], 0);
}

static VOID OtherProcessor(VOID)
{
    Return(E1000_RX_BUFFER_WRITE, E1000_RX_BUFFER_WRITE);
    Return(2 * E1000_RX_BUFFER_WRITE, 4);
}

static VOID TestDropped(PCSTR Name, UCHAR Errors, USHORT Length)
{
    int Round, Stored = 0;

    for (Round = 0; Round < 100; Round++)
        Stored += Receive(10, Errors, Length);
    HOST_CHECK_MSG(Stored == 1000, "%s: the device stored %d of 1000 frames", Name, Stored);
    HOST_CHECK_MSG(!IndicatedCount, "%s: %d frames were indicated", Name, IndicatedCount);
}

static VOID ResetRing(PE1000_RX_QUEUE Queue)
{
    ULONG Index;

    for (Index = 0; Index < RING; Index++)
    {
        RtlZeroMemory(&Descriptors[Index], sizeof(Descriptors[Index]));
        RtlZeroMemory(&Buffers[Index], sizeof(Buffers[Index]));
        Buffers[Index].Mdl = &Mdls[Index];
        ListUsed[Index] = FALSE;
    }
    Queue->Head = Queue->CleanedCount = DeviceHead = 0;
    Queue->Tail = Rdt = RING - 1;
}

static VOID TestSecondProcessor(PE1000_RX_QUEUE Queue)
{
    int Index, Stored;

    ResetRing(Queue);
    LateFrames = 6;
    Stored = Receive(8, 0, 60);
    HOST_CHECK_MSG(Stored == 8 && !LateFrames, "%d frames were stored before the second processor", Stored);
    HOST_CHECK_MSG(!Overlapped, "%d lists were indicated while another processor was indicating", Overlapped);
    HOST_CHECK_MSG(!LateWork, "the second processor took %d frames", LateWork);
    HOST_CHECK_MSG(IndicatedCount == 14, "%d of 14 frames were indicated", IndicatedCount);
    for (Index = 0; Index < IndicatedCount; Index++)
        HOST_CHECK_MSG(Indicated[Index] == &Lists[Index], "frame %d was indicated at position %d",
                       (int)(Indicated[Index] - Lists), Index);
    Return(0, IndicatedCount);
    Stored = Receive(4, 0, 60);
    HOST_CHECK_MSG(IndicatedCount == Stored, "%d of %d later frames were indicated", IndicatedCount, Stored);
}

static VOID ReturnBuffers(ULONG First, int Count)
{
    int Index;

    for (Index = 0; Index < Count; Index++)
        Indicated[Index] = &Lists[(First + Index) % RING];
    Return(0, Count);
}

/* Protocol drivers hold every buffer, and then all but one, so fewer than a full batch become free */
static VOID TestEmptyRing(PE1000_RX_QUEUE Queue)
{
    int Stored, Round;

    ResetRing(Queue);
    Stored = Receive(RING, 0, 60);
    HOST_CHECK_MSG(Stored == RING - 1, "%d frames were stored in a new ring", Stored);
    Stored = Receive(RING, 0, 60);
    HOST_CHECK_MSG(Stored == 1, "%d frames were stored in the last buffer", Stored);
    HOST_CHECK_MSG(!Receive(1, 0, 60), "a frame was stored in a full ring");

    ReturnBuffers(2, RING - 3);
    HOST_CHECK_MSG(!Receive(1, 0, 60), "a frame was stored in a held buffer");
    ReturnBuffers(0, 1);
    HOST_CHECK_MSG(Rdt == 1 && !Queue->CleanedCount, "one free buffer left RDT at %u, %u counted", (unsigned)Rdt,
                   (unsigned)Queue->CleanedCount);
    Stored = Receive(2, 0, 60);
    HOST_CHECK_MSG(Stored == 1, "%d frames were stored in one free buffer", Stored);
    ReturnBuffers(0, 1);
    HOST_CHECK_MSG(!Receive(1, 0, 60), "a frame was stored after the held buffer");

    ReturnBuffers(1, 1);
    ReturnBuffers(RING - 1, 1);
    for (Round = Stored = 0; Round < 100; Round++)
    {
        Stored += Receive(10, 0, 60);
        if (IndicatedCount)
            Return(0, IndicatedCount);
    }
    HOST_CHECK_MSG(Stored == 1000, "%d of 1000 frames were stored after the held buffer came back", Stored);
}

int main(void)
{
    static UCHAR Registers[0x20000];
    PE1000_RX_QUEUE Queue = &Adapter.RxQueues[0];
    ULONG Index, Tail;
    int Stored, Count;

    Adapter.IoBase = (PVOID)Registers;
    Adapter.Flags = E1000_FLAG_ADAPTER_STARTED;
    Queue->Adapter = &Adapter;
    Queue->Descriptors = Descriptors;
    Queue->Buffers = Buffers;
    Queue->Count = RING;
    ResetRing(Queue);
    NdisAllocateSpinLock(&Queue->Lock);

    HOST_CHECK_MSG(Receive(E1000_RX_BUFFER_WRITE, 0, 60) == IndicatedCount, "%d frames were indicated", IndicatedCount);
    Tail = Rdt;
    Return(0, E1000_RX_BUFFER_WRITE - 2);
    HOST_CHECK_MSG(Rdt == Tail && Queue->CleanedCount == E1000_RX_BUFFER_WRITE - 1,
                   "a short batch: RDT %u, %u counted", (unsigned)Rdt, (unsigned)Queue->CleanedCount);
    Return(E1000_RX_BUFFER_WRITE - 2, 1);
    HOST_CHECK_MSG(Rdt == (Tail + E1000_RX_BUFFER_WRITE) % RING && !Queue->CleanedCount, "a full batch left RDT at %u",
                   (unsigned)Rdt);
    Return(E1000_RX_BUFFER_WRITE - 1, 1);

    Receive(3 * E1000_RX_BUFFER_WRITE, 0, 60);
    HostRaceLock = &Queue->Lock.SpinLock;
    HostRaceRoutine = OtherProcessor;
    OtherProcessorReturns = TRUE;
    Return(0, E1000_RX_BUFFER_WRITE);
    HOST_CHECK_MSG(!OtherProcessorReturns && FreedLists == 3 * E1000_RX_BUFFER_WRITE + 4,
                   "%d buffers were returned", FreedLists);
    HOST_CHECK_MSG(!MovedBack, "RDT moved back to %u", (unsigned)Rdt);
    HOST_CHECK_MSG(Queue->Tail - Rdt == Queue->CleanedCount, "%u buffers are not given to the hardware, %u are counted",
                   (unsigned)(Queue->Tail - Rdt), (unsigned)Queue->CleanedCount);
    Return(2 * E1000_RX_BUFFER_WRITE + 4, E1000_RX_BUFFER_WRITE - 4);

    Receive(100, 0, 60);
    Tail = Queue->Tail;
    Return(1, 99);
    HOST_CHECK_MSG(Queue->Tail == Tail, "the tail passed a held buffer, %u to %u", (unsigned)Tail,
                   (unsigned)Queue->Tail);
    Return(0, 1);
    HOST_CHECK_MSG((Queue->Tail + 1) % RING == Queue->Head, "all buffers are free, the tail is %u and the head %u",
                   (unsigned)Queue->Tail, (unsigned)Queue->Head);

    TestDropped("a bad frame", E1000_RXDESC_ERR_CE, 60);
    TestDropped("a short frame", 0, E1000_MIN_FRAME_SIZE - 1);
    NoLists = TRUE;
    TestDropped("no memory", 0, 60);
    NoLists = FALSE;

    for (Stored = 0; (Count = Receive(RING, 0, 60)) != 0; Stored += Count)
        HOST_CHECK_MSG(IndicatedCount == Count, "%d of %d frames were indicated", IndicatedCount, Count);
    HOST_CHECK_MSG(Stored == RING, "%d frames were stored in an empty ring", Stored);
    for (Index = 0; Index < RING; Index++)
        HOST_CHECK_MSG(!Buffers[Index].NetBufferList == !ListUsed[Index], "buffer %u has a list that was freed",
                       (unsigned)Index);
    TestEmptyRing(Queue);
    TestSecondProcessor(Queue);
    HOST_CHECK_MSG(!HeldGiven, "%d held buffers were given to the hardware", HeldGiven);
    HOST_CHECK_MSG(!OtherWrites, "%d other registers were written", OtherWrites);
    return HOST_CHECK_DONE();
}
