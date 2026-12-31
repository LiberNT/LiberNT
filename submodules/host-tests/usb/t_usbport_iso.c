/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Isochronous requests: the frames of their packets, what the controller gets, and what the client learns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_requests.h"

#define ASAP      USBD_START_ISO_TRANSFER_ASAP
#define USB3      USB_MINIPORT_FLAGS_USB3
#define SKIPPED   ((USBD_STATUS)0xC0020000)
#define LATE_SENT ((USBD_STATUS)0xC0040000) /* the frame began before the controller got the transfer */
#define LATE      ((USBD_STATUS)0xC0050000) /* and even before usbport got it */
#define NO_LENGTH 0xEEEEEEEE

/* The controller */
static PUSBPORT_TRANSFER Taken[RTL_NUMBER_OF(Clients)];
static ULONG TakenCount, Submits, Aborts, FlushedLength, Microframes;
static MPSTATUS TakeStatus;

static MPSTATUS NTAPI TakeIso(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PUSBPORT_TRANSFER_PARAMETERS Parameters, PVOID MiniPortTransfer,
                              PUSBPORT_ISO_BLOCK Block)
{
    PUSBPORT_TRANSFER Transfer = CONTAINING_RECORD(Parameters, USBPORT_TRANSFER, TransferParameters);
    ULONG i, Covered = 0;

    CHECK_LOCKED("SubmitIsoTransfer");
    HOST_CHECK(MiniPortEndpoint == Transfer->Endpoint + 1 && MiniPortTransfer == Transfer->MiniportTransfer);
    HOST_CHECK_MSG(Block == Transfer->IsoBlockPtr && Block->SgList == &Transfer->SgList, "the block has no list of its buffer");
    for (i = 0; i < Transfer->SgList.SgElementCount; i++)
        Covered += Transfer->SgList.SgElement[i].SgTransferLength;
    HOST_CHECK_MSG(Covered == Parameters->TransferBufferLength, "0x%x of 0x%x bytes are mapped", (unsigned)Covered,
                   (unsigned)Parameters->TransferBufferLength);
    if (!(Interface.Packet.MiniPortFlags & USB3) && !(Block->TransferFlags & ASAP))
    {
        i = Block->StartFrame + Block->NumberOfPackets * Microframes / 8 - Frame;
        HOST_CHECK_MSG(i <= 1024 || (LONG)(Block->StartFrame - Frame) <= 5, "a packet %u frames ahead goes to the start of the frame list", (unsigned)i - 1);
    }
    HOST_CHECK_MSG(Block->NumberOfPackets && !Block->ErrorCount, "%u packets, %u errors", (unsigned)Block->NumberOfPackets, (unsigned)Block->ErrorCount);
    Submits++;
    if (TakeStatus != MP_STATUS_SUCCESS)
        return TakeStatus;
    if (TakenCount == RTL_NUMBER_OF(Taken))
        HostFail("too many transfers");

    /* So does the miniport for UHCI */
    if ((Block->TransferFlags & ASAP) && !(Interface.Packet.MiniPortFlags & USB3))
        Block->StartFrame = Frame + 2;
    Taken[TakenCount++] = Transfer;
    return MP_STATUS_SUCCESS;
}

static VOID Forget(PUSBPORT_TRANSFER Transfer)
{
    ULONG i;

    for (i = 0; i < TakenCount && Taken[i] != Transfer; i++)
        ;
    if (i == TakenCount)
        HostFail("the controller does not have this transfer");
    memmove(&Taken[i], &Taken[i + 1], (--TakenCount - i) * sizeof(Taken[0]));
}

static VOID NTAPI AbortIso(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PVOID MiniPortTransfer, PULONG CompletedLength)
{
    CHECK_LOCKED("AbortTransfer");
    Forget(USBPORT_GetMiniportTransferHeader(MiniPortTransfer)->Transfer);
    Aborts++;
}

static BOOLEAN NTAPI NoteFlush(PDMA_ADAPTER DmaAdapter, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, ULONG Length, BOOLEAN WriteToDevice)
{
    FlushedLength = Length;
    return TRUE;
}

/* The controller is through with a transfer, the block has its results */
static VOID Finish(PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_ISO_BLOCK Block = Transfer->IsoBlockPtr;
    ULONG i, Sum = 0;
    KIRQL OldIrql;

    Forget(Transfer);
    for (i = 0; i < Block->NumberOfPackets; i++)
        Sum += Block->Packets[i].ActualLength;
    KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
    HOST_CHECK(USBPORT_CompleteIsoTransfer(Controller.Miniport, Transfer->Endpoint + 1, &Transfer->TransferParameters, Sum) == Sum);
    KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
    Serve();
}

/* The device has sent or taken all that there was room for */
static VOID FillAll(PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_ISO_BLOCK Block = Transfer->IsoBlockPtr;
    ULONG i;

    for (i = 0; i < Block->NumberOfPackets; i++)
    {
        Block->Packets[i].ActualLength = Block->Packets[i].Length;
        Block->Packets[i].Status = USBD_STATUS_SUCCESS;
    }
}

static PUSBPORT_PIPE_HANDLE IsoPipe;

/* No request may be under way when its memory goes */
static VOID EndAll(VOID)
{
    if (IsoPipe)
    {
        TakeStatus = MP_STATUS_SUCCESS;
        Work(IsoPipe->Endpoint);
        while (TakenCount)
        {
            FillAll(Taken[0]);
            Finish(Taken[0]);
        }
        Serve();
        IsoPipe = NULL;
    }
    End();
}

static PUSBPORT_PIPE_HANDLE OpenIso(ULONG MiniportFlags, ULONG Speed, UCHAR Address, USHORT MaxPacketSize, UCHAR Interval)
{
    PIPE Pipe = {USB_ENDPOINT_TYPE_ISOCHRONOUS, Address, MaxPacketSize, Interval};

    EndAll();
    StartWith(MiniportFlags, Speed);
    TakenCount = Submits = Aborts = 0;
    Microframes = Speed == UsbFullSpeed ? 8 : 1 << (Interval - 1);
    FlushedLength = MAXULONG;
    TakeStatus = MP_STATUS_SUCCESS;
    Interface.Packet.SubmitIsoTransfer = TakeIso;
    Interface.Packet.AbortTransfer = AbortIso;
    AdapterOperations.FlushAdapterBuffers = NoteFlush;
    IsoPipe = &AddInterface(Device, 0, 0, &Pipe, 1)->PipeHandle[0];
    return IsoPipe;
}

/* Nothing that the client leaves in the results matters */
static struct _URB_ISOCH_TRANSFER *MakeIso(CLIENT *Client, PUSBPORT_PIPE_HANDLE Pipe, ULONG Packets, ULONG PacketBytes, ULONG Flags, ULONG StartFrame)
{
    struct _URB_ISOCH_TRANSFER *Urb = &Make(Client, URB_FUNCTION_ISOCH_TRANSFER, (USHORT)GET_ISO_URB_SIZE(Packets), 0)->UrbIsochronousTransfer;
    ULONG i;

    Urb->PipeHandle = Pipe;
    Urb->TransferFlags = Flags;
    Urb->TransferBuffer = Memory;
    Urb->TransferBufferLength = Packets * PacketBytes;
    Urb->NumberOfPackets = Packets;
    Urb->StartFrame = StartFrame;
    Urb->ErrorCount = 0x77777777;
    for (i = 0; i < Packets; i++)
    {
        Urb->IsoPacket[i].Offset = i * PacketBytes;
        Urb->IsoPacket[i].Length = NO_LENGTH;
        Urb->IsoPacket[i].Status = 0x55555555;
    }
    Urb->IsoPacket[Packets].Status = 0x55555555; /* the macro has room for one more */
    return Urb;
}

/* Goes to the controller at once, or as far as it lets the request come */
static VOID Go(CLIENT *Client, const char *Name)
{
    NTSTATUS Status = Submit(Client);

    HOST_CHECK_MSG(Status == STATUS_PENDING, "%s: 0x%x", Name, (unsigned)Status);
}

static VOID CheckEnded(CLIENT *Client, USBD_STATUS Status, ULONG ErrorCount, ULONG Length, const char *Name)
{
    struct _URB_ISOCH_TRANSFER *Urb = &Client->Urb->UrbIsochronousTransfer;

    HOST_CHECK_MSG(Client->Ended == 1, "%s: ended %u times", Name, (unsigned)Client->Ended);
    HOST_CHECK_MSG(Client->UrbStatus == Status && Client->Irp.IoStatus.Status == NtStatusOf(Status), "%s: USBD status 0x%x, status 0x%x", Name,
                   (unsigned)Client->UrbStatus, (unsigned)Client->Irp.IoStatus.Status);
    HOST_CHECK_MSG(Urb->ErrorCount == ErrorCount, "%s: %u errors, not %u", Name, (unsigned)Urb->ErrorCount, (unsigned)ErrorCount);
    HOST_CHECK_MSG(Urb->TransferBufferLength == Length, "%s: 0x%x bytes, not 0x%x", Name, (unsigned)Urb->TransferBufferLength, (unsigned)Length);
    HOST_CHECK_MSG(Urb->IsoPacket[Urb->NumberOfPackets].Status == 0x55555555, "%s: a packet that is not there has a status", Name);
}

static VOID CheckStatuses(CLIENT *Client, ULONG First, ULONG Count, USBD_STATUS Status, const char *Name)
{
    struct _URB_ISOCH_TRANSFER *Urb = &Client->Urb->UrbIsochronousTransfer;
    ULONG i;

    for (i = First; i < First + Count; i++)
        HOST_CHECK_MSG(Urb->IsoPacket[i].Status == Status, "%s: packet %u has 0x%x, not 0x%x", Name, (unsigned)i,
                       (unsigned)Urb->IsoPacket[i].Status, (unsigned)Status);
}

/* The controller has a transfer for these frames */
static BOOLEAN CheckTaken(ULONG Index, ULONG Count, ULONG StartFrame, ULONG Packets, const char *Name)
{
    PUSBPORT_ISO_BLOCK Block;

    HOST_CHECK_MSG(TakenCount == Count, "%s: the controller has %u transfers, not %u", Name, (unsigned)TakenCount, (unsigned)Count);
    if (Index >= TakenCount)
        return FALSE;
    Block = Taken[Index]->IsoBlockPtr;
    HOST_CHECK_MSG(Block->StartFrame == StartFrame && Block->NumberOfPackets == Packets, "%s: %u packets from frame %u, not %u from %u", Name,
                   (unsigned)Block->NumberOfPackets, (unsigned)Block->StartFrame, (unsigned)Packets, (unsigned)StartFrame);
    return Block->NumberOfPackets == Packets;
}

/* The transfer may lie too far ahead for the controller */
static VOID Wait(ULONG Count)
{
    ULONG i;

    for (i = 0; i < 20 && TakenCount < Count; i++)
        Serve();
}

typedef struct _SPEED
{
    const char *Name;
    ULONG Flags, Speed;
    USHORT MaxPacketSize; /* as the descriptor has it */
    UCHAR Interval;
    ULONG PacketBytes, Microframes;
} SPEED;

static const SPEED Speeds[] =
{
    {"full speed", 0, UsbFullSpeed, 100, 1, 100, 8},
    {"full speed on USB 3", USB3, UsbFullSpeed, 100, 1, 100, 8},
    {"every microframe", USB_MINIPORT_FLAGS_USB2, UsbHighSpeed, 512, 1, 512, 1},
    {"three packets in a microframe", USB_MINIPORT_FLAGS_USB2, UsbHighSpeed, 0x1000 | 200, 1, 600, 1},
    {"every second microframe", USB_MINIPORT_FLAGS_USB2, UsbHighSpeed, 512, 2, 512, 2},
    {"every fourth microframe", USB_MINIPORT_FLAGS_USB2, UsbHighSpeed, 512, 3, 512, 4},
    {"every frame", USB_MINIPORT_FLAGS_USB2, UsbHighSpeed, 512, 4, 512, 8},
    {"every second frame", USB_MINIPORT_FLAGS_USB2, UsbHighSpeed, 512, 5, 512, 16},
    {"every 32nd frame", USB_MINIPORT_FLAGS_USB2, UsbHighSpeed, 512, 9, 512, 256},
    {"high speed on USB 3", USB3, UsbHighSpeed, 512, 1, 512, 1},
    {"SuperSpeed", USB3, UsbSuperSpeed, 1024, 1, 1024, 1},
};

/* What the controller gets, and what the client gets back when everything went well */
static VOID TestPackets(VOID)
{
    struct _URB_ISOCH_TRANSFER *Urb;
    PUSBPORT_ISO_BLOCK_PACKET Packet;
    PUSBPORT_PIPE_HANDLE Pipe;
    PUSBPORT_ISO_BLOCK Block;
    ULONG s, In, i, Packets, Bytes, Now, Length;
    char Name[80];

    for (s = 0; s < RTL_NUMBER_OF(Speeds); s++)
    for (In = 0; In < 2; In++)
    for (Packets = 8; Packets <= 32; Packets += 24)
    {
        Bytes = Speeds[s].PacketBytes;
        snprintf(Name, sizeof(Name), "%s, %s, %u packets", Speeds[s].Name, In ? "in" : "out", (unsigned)Packets);
        Pipe = OpenIso(Speeds[s].Flags, Speeds[s].Speed, In ? 0x81 : 0x01, Speeds[s].MaxPacketSize, Speeds[s].Interval);
        Now = Frame;
        /* The direction of the client does not count */
        Urb = MakeIso(&Clients[0], Pipe, Packets, Bytes, ASAP | !In, 0x12345);
        Go(&Clients[0], Name);
        HOST_CHECK_MSG(Urb->StartFrame == Now + 5, "%s: frame %u in the request at frame %u", Name, (unsigned)Urb->StartFrame, (unsigned)Now);
        if (!CheckTaken(0, 1, Now + 5, Packets, Name))
            continue;
        Block = Taken[0]->IsoBlockPtr;
        HOST_CHECK_MSG(!!(Block->TransferFlags & ASAP) == !!(Speeds[s].Flags & USB3), "%s: flags 0x%x", Name, (unsigned)Block->TransferFlags);
        HOST_CHECK_MSG((Block->TransferFlags & 1) == In && (Taken[0]->TransferParameters.TransferFlags & 1) == In, "%s: the other direction", Name);
        for (i = 0; i < Packets; i++)
        {
            Packet = &Block->Packets[i];
            HOST_CHECK_MSG(Packet->Offset == i * Bytes && Packet->Length == Bytes && !Packet->ActualLength && Packet->Status == SKIPPED,
                           "%s: packet %u: 0x%x bytes at 0x%x, 0x%x sent, status 0x%x", Name, (unsigned)i, (unsigned)Packet->Length,
                           (unsigned)Packet->Offset, (unsigned)Packet->ActualLength, (unsigned)Packet->Status);
        }
        HOST_CHECK(!Clients[0].Ended);
        FillAll(Taken[0]);
        Finish(Taken[0]);
        CheckEnded(&Clients[0], USBD_STATUS_SUCCESS, 0, Packets * Bytes, Name);
        CheckStatuses(&Clients[0], 0, Packets, USBD_STATUS_SUCCESS, Name);
        HOST_CHECK_MSG(Urb->StartFrame == Now + 5, "%s: the frame has changed to %u", Name, (unsigned)Urb->StartFrame);
        for (i = 0; i < Packets; i++)
            HOST_CHECK_MSG(Urb->IsoPacket[i].Length == (In ? Bytes : NO_LENGTH) && Urb->IsoPacket[i].Offset == i * Bytes,
                           "%s: packet %u: 0x%x bytes at 0x%x", Name, (unsigned)i, (unsigned)Urb->IsoPacket[i].Length, (unsigned)Urb->IsoPacket[i].Offset);
    }

    /* Packets of any length: gaps are cut off, two can have one offset, the last one reaches to the end */
    for (s = 0; s < RTL_NUMBER_OF(Speeds); s++)
    {
        static const ULONG Offsets[8] = {7, 7, 60, 60, 1000, 1001, 7000, 7050};

        Pipe = OpenIso(Speeds[s].Flags, Speeds[s].Speed, 0x01, Speeds[s].MaxPacketSize, Speeds[s].Interval);
        Urb = MakeIso(&Clients[0], Pipe, 8, 0, ASAP, 0);
        for (i = 0; i < 8; i++)
            Urb->IsoPacket[i].Offset = Offsets[i];
        Urb->TransferBufferLength = 7090;
        Go(&Clients[0], Speeds[s].Name);
        if (!CheckTaken(0, 1, Frame + 5, 8, Speeds[s].Name))
            continue;
        for (i = 0; i < 8; i++)
        {
            Length = (i == 7 ? 7090 : Offsets[i + 1]) - Offsets[i];
            if (Speeds[s].Speed != UsbSuperSpeed)
                Length = min(Length, Speeds[s].PacketBytes);
            Packet = &Taken[0]->IsoBlockPtr->Packets[i];
            HOST_CHECK_MSG(Packet->Offset == Offsets[i] && Packet->Length == Length, "%s: packet %u: %u bytes at %u, not %u", Speeds[s].Name, (unsigned)i,
                           (unsigned)Packet->Length, (unsigned)Packet->Offset, (unsigned)Length);
        }
        FillAll(Taken[0]);
        Finish(Taken[0]);
        HOST_CHECK(Clients[0].Ended == 1);
    }
}

/* Transfers that shall begin as soon as possible follow each other without a gap, and no two of them share a frame */
static VOID TestAsap(VOID)
{
    static const ULONG FirstFrames[] = {100, 0xFFFFFFF0, 0x7FFFFFF0, 0xFFFFFFFB};
    PUSBPORT_PIPE_HANDLE Pipe;
    ULONG s, f, i, Next, Packets;

    for (s = 0; s < RTL_NUMBER_OF(Speeds); s++)
    for (f = 0; f < RTL_NUMBER_OF(FirstFrames); f++)
    {
        Pipe = OpenIso(Speeds[s].Flags, Speeds[s].Speed, 0x81, Speeds[s].MaxPacketSize, Speeds[s].Interval);
        Frame = FirstFrames[f];
        Next = Frame + 5;
        for (i = 0; i < 4; i++)
        {
            Packets = (i + 1) * (Speeds[s].Microframes < 8 ? 8 : 1);
            MakeIso(&Clients[i], Pipe, Packets, 16, ASAP, 0);
            Go(&Clients[i], Speeds[s].Name);
            CheckTaken(i, i + 1, Next, Packets, Speeds[s].Name);
            HOST_CHECK_MSG(Clients[i].Urb->UrbIsochronousTransfer.StartFrame == Next, "%s: transfer %u: frame %u, not %u", Speeds[s].Name, (unsigned)i,
                           (unsigned)Clients[i].Urb->UrbIsochronousTransfer.StartFrame, (unsigned)Next);
            Next += Packets * Speeds[s].Microframes / 8;
        }
        while (TakenCount)
        {
            FillAll(Taken[0]);
            Finish(Taken[0]);
        }

        /* The pipe is empty, but it still knows its next frame */
        MakeIso(&Clients[4], Pipe, 8, 16, ASAP, 0);
        Go(&Clients[4], Speeds[s].Name);
        CheckTaken(0, 1, Next, 8, Speeds[s].Name);
        for (i = 0; i < 4; i++)
            HOST_CHECK(Clients[i].Ended == 1 && Clients[i].UrbStatus == USBD_STATUS_SUCCESS);
    }

    /* The frame list has no place for more than 1024 frames. The fourth transfer has to wait for one of them */
    Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
    Next = Frame + 5;
    for (i = 0; i < 5; i++)
    {
        MakeIso(&Clients[i], Pipe, i == 4 ? 1 : 255, 64, ASAP, 0);
        if (i == 4)
        {
            CheckEnds(&Clients[4], USBD_STATUS_BAD_START_FRAME, "the end of a long queue");
            CheckStatuses(&Clients[4], 0, 1, LATE, "the end of a long queue");
            break;
        }
        Go(&Clients[i], "a long queue");
        CheckTaken(i, min(i + 1, 3), Next + i * 255, 255, "a long queue");
    }
    Serve();
    CheckTaken(3, 4, Next + 3 * 255, 255, "a long queue");
    HOST_CHECK(!Clients[3].Ended);

    /* The device is gone: nothing asks for one more frame while the transfer waits for its end */
    Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
    for (i = 0; i < 4; i++)
    {
        MakeIso(&Clients[i], Pipe, 255, 64, ASAP, 0);
        Go(&Clients[i], "a device that goes");
    }
    HOST_CHECK(TakenCount == 3);
    Pipe->Endpoint->Flags |= ENDPOINT_FLAG_NUKE;
    Serve();
    HOST_CHECK(TakenCount == 3 && !Clients[3].Ended && IsListEmpty(&Extension->EpStateChangeList));
    Pipe->Endpoint->Flags &= ~ENDPOINT_FLAG_NUKE;

    /* USB 3 has no frame list */
    Pipe = OpenIso(USB3, UsbHighSpeed, 0x81, 64, 4);
    Next = Frame + 5;
    for (i = 0; i < 2; i++)
    {
        MakeIso(&Clients[i], Pipe, 1000, 16, ASAP, 0);
        Go(&Clients[i], "a long queue on USB 3");
        CheckTaken(i, i + 1, Next + i * 1000, 1000, "a long queue on USB 3");
    }
}

/* The client was too slow. It learns of each packet that it has missed, unless that was long ago */
static VOID TestPause(VOID)
{
    static const ULONG Delays[] = {0, 1, 4, 7, 8, 100, 254, 255, 256, 257, 1000, 1023, 1024, 1025, 5000, 0x7FFFFF00};
    ULONG d, h, Next, Missed, Limit;
    PUSBPORT_PIPE_HANDLE Pipe;
    char Name[80];

    for (h = 0; h < 3; h++)
    for (d = 0; d < RTL_NUMBER_OF(Delays); d++)
    {
        Pipe = h ? OpenIso(h == 1 ? USB_MINIPORT_FLAGS_USB2 : USB3, UsbHighSpeed, 0x81, 64, 4) : OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
        snprintf(Name, sizeof(Name), "%s, %u frames too late", h == 2 ? "USB 3" : h ? "high speed" : "full speed", (unsigned)Delays[d]);
        MakeIso(&Clients[0], Pipe, 8, 64, ASAP, 0);
        Go(&Clients[0], Name);
        Next = Frame + 5 + 8;
        if (!CheckTaken(0, 1, Frame + 5, 8, Name))
            continue;
        FillAll(Taken[0]);
        Finish(Taken[0]);
        Frame = Next + Delays[d];
        Limit = h == 2 ? 0 : h ? 1025 : 256;
        MakeIso(&Clients[1], Pipe, 8, 64, ASAP, 0);
        Go(&Clients[1], Name);
        if (Delays[d] >= Limit)
        {
            CheckTaken(0, 1, Frame + 5, 8, Name);
            CheckStatuses(&Clients[1], 0, 8, SKIPPED, Name);
            continue;
        }

        HOST_CHECK_MSG(Clients[1].Urb->UrbIsochronousTransfer.StartFrame == Next, "%s: frame %u, not %u", Name,
                       (unsigned)Clients[1].Urb->UrbIsochronousTransfer.StartFrame, (unsigned)Next);
        Missed = min(Delays[d] + 1, 8);
        if (Missed < 8)
        {
            CheckTaken(0, 1, Next + Missed, 8 - Missed, Name);
            CheckStatuses(&Clients[1], 0, Missed, LATE, Name);
            CheckStatuses(&Clients[1], Missed, 8 - Missed, SKIPPED, Name);
            if (TakenCount)
            {
                HOST_CHECK(Taken[0]->IsoBlockPtr->Packets[0].Offset == Missed * 64);
                FillAll(Taken[0]);
                Finish(Taken[0]);
            }
            CheckEnded(&Clients[1], USBD_STATUS_SUCCESS, Missed, (8 - Missed) * 64, Name);
        }
        else
        {
            HOST_CHECK_MSG(!TakenCount && Submits == 1, "%s: the controller got it", Name);
            Serve();
            CheckEnded(&Clients[1], USBD_STATUS_ISOCH_REQUEST_FAILED, 8, 0, Name);
            CheckStatuses(&Clients[1], 0, 8, LATE, Name);
        }

        /* The next one comes behind these frames */
        MakeIso(&Clients[2], Pipe, 8, 64, ASAP, 0);
        Go(&Clients[2], Name);
        HOST_CHECK_MSG(Clients[2].Urb->UrbIsochronousTransfer.StartFrame == Next + 8, "%s: then frame %u, not %u", Name,
                       (unsigned)Clients[2].Urb->UrbIsochronousTransfer.StartFrame, (unsigned)Next + 8);
    }
}

/* A pipe that is reset begins anew */
static VOID TestReset(VOID)
{
    PUSBPORT_PIPE_HANDLE Pipe;
    PURB Urb;

    Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
    MakeIso(&Clients[0], Pipe, 200, 64, ASAP, 0);
    Go(&Clients[0], "before the reset");
    if (!CheckTaken(0, 1, Frame + 5, 200, "before the reset"))
        return;
    FillAll(Taken[0]);
    Finish(Taken[0]);
    Urb = Make(&Clients[1], URB_FUNCTION_SYNC_RESET_PIPE, sizeof(struct _URB_PIPE_REQUEST), 0);
    Urb->UrbPipeRequest.PipeHandle = Pipe;
    HOST_CHECK(Submit(&Clients[1]) == STATUS_SUCCESS);
    MakeIso(&Clients[2], Pipe, 8, 64, ASAP, 0);
    Go(&Clients[2], "after the reset");
    CheckTaken(0, 1, Frame + 5, 8, "after the reset");
}

/* The client chooses the frame */
static VOID TestStartFrame(VOID)
{
    static const LONG Distances[] = {-0x40000000, -1025, -1024, -100, -10, -9, -3, -1, 0, 1, 2, 5, 500, 1024, 1025, 0x40000000};
    ULONG d, s, Missed, Now;
    PUSBPORT_PIPE_HANDLE Pipe;
    char Name[80];

    for (s = 0; s < 2; s++)
    for (d = 0; d < RTL_NUMBER_OF(Distances); d++)
    {
        /* 10 packets, two in a frame at high speed */
        Pipe = s ? OpenIso(USB_MINIPORT_FLAGS_USB2, UsbHighSpeed, 0x81, 64, 3) : OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
        snprintf(Name, sizeof(Name), "%s, frame %+d", s ? "high speed" : "full speed", (int)Distances[d]);
        Now = Frame;
        MakeIso(&Clients[0], Pipe, 10, 64, 0, Now + Distances[d]);
        if (Distances[d] < -1024 || Distances[d] > 1024)
        {
            CheckEnds(&Clients[0], USBD_STATUS_BAD_START_FRAME, Name);
            CheckStatuses(&Clients[0], 0, 10, LATE, Name);
            HOST_CHECK(!Submits);
        }
        else
        {
            Go(&Clients[0], Name);
            Missed = Distances[d] > 0 ? 0 : min((ULONG)(1 - Distances[d]) << s, 10);
            CheckStatuses(&Clients[0], 0, Missed, LATE, Name);
            CheckStatuses(&Clients[0], Missed, 10 - Missed, SKIPPED, Name);
            if (Missed == 10)
            {
                HOST_CHECK_MSG(!Submits, "%s: the controller got it", Name);
                Serve();
                CheckEnded(&Clients[0], USBD_STATUS_ISOCH_REQUEST_FAILED, 10, 0, Name);
            }
            else if (Wait(1), CheckTaken(0, 1, Now + Distances[d] + (Missed >> s), 10 - Missed, Name))
            {
                HOST_CHECK(!(Taken[0]->IsoBlockPtr->TransferFlags & ASAP));
                FillAll(Taken[0]);
                Finish(Taken[0]);
                CheckEnded(&Clients[0], USBD_STATUS_SUCCESS, Missed, (10 - Missed) * 64, Name);
            }
        }
        HOST_CHECK_MSG(Clients[0].Urb->UrbIsochronousTransfer.StartFrame == Now + Distances[d], "%s: frame %u in the request", Name,
                       (unsigned)Clients[0].Urb->UrbIsochronousTransfer.StartFrame);

        /* The next one follows without a choice */
        if (Distances[d] >= 1 && Distances[d] <= 500)
        {
            MakeIso(&Clients[1], Pipe, 2, 64, ASAP, 0);
            Go(&Clients[1], Name);
            CheckTaken(0, 1, Now + Distances[d] + (s ? 5 : 10), 2, Name);
        }
    }
}

/* The controller has no room for a while, and the frames of the transfer begin without it */
static VOID TestLateHandOver(VOID)
{
    static const ULONG Steps[][3] = {{1, 1, 1}, {3, 0, 0}, {5, 0, 0}, {5, 1, 0}, {5, 2, 3}, {8, 0, 9}, {13, 0, 0}, {14, 0, 0}, {15, 0, 0}, {30, 0, 0},
                                     {2, 1, 40}};
    ULONG s, k, m, Now, Passed, Missed;
    PUSBPORT_PIPE_HANDLE Pipe;
    PUSBPORT_TRANSFER Transfer;
    char Name[80];

    for (m = 0; m < 3; m++)
    for (s = 0; s < RTL_NUMBER_OF(Steps); s++)
    {
        /* 10 packets in 10 frames, on the second controller 20 packets */
        Pipe = m == 1 ? OpenIso(USB_MINIPORT_FLAGS_USB2, UsbHighSpeed, 0x81, 64, 3) : OpenIso(m ? USB3 : 0, UsbFullSpeed, 0x81, 64, 1);
        snprintf(Name, sizeof(Name), "controller %u, %u, %u and %u frames", (unsigned)m, (unsigned)Steps[s][0], (unsigned)Steps[s][1],
                 (unsigned)Steps[s][2]);
        Now = Frame;
        MakeIso(&Clients[0], Pipe, m == 1 ? 20 : 10, 64, ASAP, 0);
        TakeStatus = MP_STATUS_BUSY;
        Go(&Clients[0], Name);
        for (k = 0; k < 3; k++)
        {
            Frame += Steps[s][k];
            if (k == 2)
                TakeStatus = MP_STATUS_SUCCESS;
            Work(Pipe->Endpoint);
        }
        Passed = Frame - Now;
        Missed = m == 2 || Passed < 5 ? 0 : min(Passed - 4, 10);
        if (Missed == 10)
        {
            HOST_CHECK_MSG(!TakenCount, "%s: the controller got it", Name);
            Serve();
            CheckEnded(&Clients[0], USBD_STATUS_ISOCH_REQUEST_FAILED, m == 1 ? 20 : 10, 0, Name);
            CheckStatuses(&Clients[0], 0, m == 1 ? 20 : 10, LATE_SENT, Name);
            continue;
        }
        if (!CheckTaken(0, 1, Now + 5 + Missed, (10 - Missed) << (m == 1), Name))
            continue;
        Transfer = Taken[0];
        for (k = 0; k < (10 - Missed) << (m == 1); k++)
            HOST_CHECK_MSG(Transfer->IsoBlockPtr->Packets[k].Offset == ((Missed << (m == 1)) + k) * 64, "%s: packet %u is another one", Name, (unsigned)k);

        /* The last packet stays unsent, the first ones have become late */
        FillAll(Transfer);
        k = Transfer->IsoBlockPtr->NumberOfPackets;
        Transfer->IsoBlockPtr->Packets[k - 1].Status = SKIPPED;
        Transfer->IsoBlockPtr->Packets[k - 1].ActualLength = 0;
        Finish(Transfer);
        CheckEnded(&Clients[0], k > 1 ? USBD_STATUS_SUCCESS : USBD_STATUS_ISOCH_REQUEST_FAILED, (Missed << (m == 1)) + 1, (k - 1) * 64, Name);
        CheckStatuses(&Clients[0], 0, Missed << (m == 1), LATE_SENT, Name);
        CheckStatuses(&Clients[0], Missed << (m == 1), k - 1, USBD_STATUS_SUCCESS, Name);
        CheckStatuses(&Clients[0], (Missed << (m == 1)) + k - 1, 1, SKIPPED, Name);
        for (k = 0; k < Missed << (m == 1); k++)
            HOST_CHECK_MSG(!Clients[0].Urb->UrbIsochronousTransfer.IsoPacket[k].Length, "%s: late packet %u has a length", Name, (unsigned)k);
    }

    /* Some were late when the request came, more are when the controller takes it */
    Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
    MakeIso(&Clients[0], Pipe, 10, 64, 0, Frame - 2);
    TakeStatus = MP_STATUS_BUSY;
    Go(&Clients[0], "late twice");
    Frame += 2;
    TakeStatus = MP_STATUS_SUCCESS;
    Work(Pipe->Endpoint);
    if (CheckTaken(0, 1, Frame + 1, 5, "late twice"))
    {
        FillAll(Taken[0]);
        Finish(Taken[0]);
    }
    CheckEnded(&Clients[0], USBD_STATUS_SUCCESS, 5, 5 * 64, "late twice");
    CheckStatuses(&Clients[0], 0, 3, LATE, "late twice");
    CheckStatuses(&Clients[0], 3, 2, LATE_SENT, "late twice");
}

/* What the controller tells of each packet comes to the client */
static VOID TestResults(VOID)
{
    static const struct
    {
        const char *Name;
        USBD_STATUS Packets[4], Results[4], Status;
        ULONG Lengths[4], Errors;
    } Cases[] =
    {
        {"all well", {0}, {0}, 0, {64, 64, 64, 64}, 0},
        {"nothing sent", {0}, {0}, 0, {0}, 0},
        {"short packets", {USBD_STATUS_DATA_UNDERRUN, 0, USBD_STATUS_DATA_UNDERRUN, 0}, {0}, 0, {1, 64, 0, 63}, 0},
        {"one error", {0, USBD_STATUS_CRC, 0, 0}, {0, USBD_STATUS_CRC, 0, 0}, 0, {64, 10, 64, 64}, 1},
        {"one good packet", {USBD_STATUS_CRC, SKIPPED, USBD_STATUS_DATA_UNDERRUN, USBD_STATUS_BABBLE_DETECTED},
         {USBD_STATUS_CRC, SKIPPED, 0, USBD_STATUS_BABBLE_DETECTED}, 0, {0, 0, 20, 0}, 3},
        {"all failed", {USBD_STATUS_CRC, SKIPPED, USBD_STATUS_CRC, USBD_STATUS_BTSTUFF},
         {USBD_STATUS_CRC, SKIPPED, USBD_STATUS_CRC, USBD_STATUS_BTSTUFF}, USBD_STATUS_ISOCH_REQUEST_FAILED, {0}, 4},
    };
    struct _URB_ISOCH_TRANSFER *Urb;
    PUSBPORT_PIPE_HANDLE Pipe;
    ULONG c, i, In, Sum;
    char Name[80];

    for (In = 0; In < 2; In++)
    for (c = 0; c < RTL_NUMBER_OF(Cases); c++)
    {
        snprintf(Name, sizeof(Name), "%s, %s", Cases[c].Name, In ? "in" : "out");
        Pipe = OpenIso(0, UsbFullSpeed, In ? 0x81 : 0x01, 64, 1);
        Urb = MakeIso(&Clients[0], Pipe, 4, 64, ASAP, 0);
        Go(&Clients[0], Name);
        if (!CheckTaken(0, 1, Frame + 5, 4, Name))
            continue;
        for (i = Sum = 0; i < 4; i++)
        {
            Taken[0]->IsoBlockPtr->Packets[i].Status = Cases[c].Packets[i];
            Taken[0]->IsoBlockPtr->Packets[i].ActualLength = Cases[c].Lengths[i];
            Sum += Cases[c].Lengths[i];
        }
        Finish(Taken[0]);
        CheckEnded(&Clients[0], Cases[c].Status, Cases[c].Errors, Sum, Name);
        for (i = 0; i < 4; i++)
        {
            CheckStatuses(&Clients[0], i, 1, Cases[c].Results[i], Name);
            HOST_CHECK_MSG(Urb->IsoPacket[i].Length == (In ? Cases[c].Lengths[i] : NO_LENGTH), "%s: packet %u has 0x%x bytes", Name, (unsigned)i,
                           (unsigned)Urb->IsoPacket[i].Length);
        }

        /* There are gaps between the packets of a read, and a cache or a copy must not keep any of them back */
        HOST_CHECK_MSG(FlushedLength == 256, "%s: 0x%x of 256 bytes are flushed", Name, (unsigned)FlushedLength);
    }
}

/* The controller ends the transfer as a whole */
static VOID TestFailedTransfer(VOID)
{
    static const struct
    {
        const char *Name;
        MPSTATUS MpStatus;
        USBD_STATUS Status;
    } Refusals[] =
    {
        {"no room at all", MP_STATUS_NO_RESOURCES, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {"a refusal", MP_STATUS_FAILURE, USBD_STATUS_REQUEST_FAILED},
        {"no bandwidth", MP_STATUS_NO_BANDWIDTH, USBD_STATUS_NO_BANDWIDTH},
        {"not supported", MP_STATUS_NOT_SUPPORTED, USBD_STATUS_NOT_SUPPORTED},
    };
    PUSBPORT_TRANSFER Transfer;
    PUSBPORT_PIPE_HANDLE Pipe;
    KIRQL OldIrql;
    ULONG i;

    Pipe = OpenIso(USB3, UsbHighSpeed, 0x81, 64, 1);
    MakeIso(&Clients[0], Pipe, 8, 64, ASAP, 0);
    Go(&Clients[0], "a stall");
    if (CheckTaken(0, 1, Frame + 5, 8, "a stall"))
    {
        Transfer = Taken[0];
        Forget(Transfer);
        Transfer->IsoBlockPtr->Packets[0].Status = USBD_STATUS_SUCCESS;
        Transfer->IsoBlockPtr->Packets[0].ActualLength = 33;
        KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
        USBPORT_MiniportCompleteTransfer(Controller.Miniport, Transfer->Endpoint + 1, &Transfer->TransferParameters, USBD_STATUS_STALL_PID, 33);
        KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
        Serve();
        CheckEnded(&Clients[0], USBD_STATUS_STALL_PID, 7, 33, "a stall");
        CheckStatuses(&Clients[0], 0, 1, USBD_STATUS_SUCCESS, "a stall");
        CheckStatuses(&Clients[0], 1, 7, SKIPPED, "a stall");
        HOST_CHECK(Clients[0].Urb->UrbIsochronousTransfer.IsoPacket[0].Length == 33);
    }

    for (i = 0; i < RTL_NUMBER_OF(Refusals); i++)
    {
        Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
        MakeIso(&Clients[0], Pipe, 8, 64, ASAP, 0);
        TakeStatus = Refusals[i].MpStatus;
        Go(&Clients[0], Refusals[i].Name);
        Serve();
        CheckEnded(&Clients[0], Refusals[i].Status, 8, 0, Refusals[i].Name);
        CheckStatuses(&Clients[0], 0, 8, SKIPPED, Refusals[i].Name);
        HOST_CHECK(Submits == 1 && !TakenCount);
    }

    /* While others are under way a transfer waits for room */
    Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
    MakeIso(&Clients[0], Pipe, 8, 64, ASAP, 0);
    Go(&Clients[0], "the first one");
    MakeIso(&Clients[1], Pipe, 8, 64, ASAP, 0);
    TakeStatus = MP_STATUS_NO_RESOURCES;
    Go(&Clients[1], "no room for a second one");
    CheckTaken(0, 1, Frame + 5, 8, "no room for a second one");
    HOST_CHECK_MSG(Submits >= 2 && !Clients[1].Ended, "%u submits, ended %u times", (unsigned)Submits, (unsigned)Clients[1].Ended);
    TakeStatus = MP_STATUS_SUCCESS;
    Work(Pipe->Endpoint);
    CheckTaken(1, 2, Frame + 13, 8, "no room for a second one");
}

/* The buffer of a cancelled transfer goes back when the controller has passed its frames */
static VOID TestCancel(VOID)
{
    ULONG m, i, Now, Waited;
    PUSBPORT_PIPE_HANDLE Pipe;
    const char *Name;

    for (m = 0; m < 3; m++)
    {
        Name = m == 0 ? "a cancelled transfer" : m == 1 ? "a cancelled transfer at high speed" : "a cancelled transfer on USB 3";
        Pipe = m == 1 ? OpenIso(USB_MINIPORT_FLAGS_USB2, UsbHighSpeed, 0x81, 64, 1)
                      : OpenIso(m ? USB3 : 0, UsbFullSpeed, 0x81, 64, 1);
        Now = Frame;
        MakeIso(&Clients[0], Pipe, 16, 64, ASAP, 0);
        MakeIso(&Clients[1], Pipe, 16, 64, ASAP, 0);
        Go(&Clients[0], Name);
        Go(&Clients[1], Name);
        CheckTaken(1, 2, Now + 5 + (m == 1 ? 2 : 16), 16, Name);
        MiniportState = USBPORT_ENDPOINT_ACTIVE;
        HOST_CHECK(IoCancelIrp(&Clients[0].Irp));
        for (Waited = 0; !Clients[0].Ended && Waited < 100; Waited++)
            Serve();
        CheckEnded(&Clients[0], USBD_STATUS_CANCELED, 16, 0, Name);
        CheckStatuses(&Clients[0], 0, 16, SKIPPED, Name);
        HOST_CHECK_MSG(Aborts == 1 && TakenCount == 1 && !Clients[1].Ended, "%s: %u aborts, %u transfers left", Name, (unsigned)Aborts, (unsigned)TakenCount);
        i = m == 1 ? 5 + 2 + 1 : 5 + 16 + 1;
        HOST_CHECK_MSG(m == 2 ? Frame - Now < 5 : Frame - Now >= i && Frame - Now <= i + 1, "%s: it came back after %u frames", Name, (unsigned)(Frame - Now));
        if (TakenCount == 1)
        {
            FillAll(Taken[0]);
            Finish(Taken[0]);
        }
        CheckEnded(&Clients[1], USBD_STATUS_SUCCESS, 0, 1024, Name);

        /* The controller never had this one */
        MakeIso(&Clients[2], Pipe, 16, 64, m == 2 ? ASAP : 0, Frame + 5);
        TakeStatus = MP_STATUS_BUSY;
        Go(&Clients[2], Name);
        HOST_CHECK(IoCancelIrp(&Clients[2].Irp));
        CheckEnded(&Clients[2], USBD_STATUS_CANCELED, 16, 0, Name);
        CheckStatuses(&Clients[2], 0, 16, SKIPPED, Name);
        HOST_CHECK(Aborts == 1);
    }
}

typedef struct _BAD_ISO
{
    const char *Name;
    ULONG Speed, Packets, Length;
    ULONG Buffer; /* 1: an address, 2: an MDL */
    ULONG Offsets[3];
    USBD_STATUS Status;
} BAD_ISO;

/* What a client can do wrong, and what only looks so. A length that is taken fails later, there is no memory */
static VOID TestChecks(VOID)
{
    static const BAD_ISO Cases[] =
    {
        {"no packet", UsbFullSpeed, 0, 300, 1, {0}, USBD_STATUS_INVALID_PARAMETER},
        {"255 packets", UsbFullSpeed, 255, 300, 1, {0}, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {"256 packets", UsbFullSpeed, 256, 300, 1, {0}, USBD_STATUS_INVALID_PARAMETER},
        {"a great many packets", UsbFullSpeed, 0xFFFFFFFF, 300, 1, {0}, USBD_STATUS_INVALID_PARAMETER},
        {"1024 packets", UsbHighSpeed, 1024, 300, 1, {0}, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {"1032 packets", UsbHighSpeed, 1032, 300, 1, {0}, USBD_STATUS_INVALID_PARAMETER},
        {"half a frame", UsbHighSpeed, 4, 300, 1, {0}, USBD_STATUS_INVALID_PARAMETER},
        {"a frame and a microframe", UsbHighSpeed, 9, 300, 1, {0}, USBD_STATUS_INVALID_PARAMETER},
        {"1024 packets at SuperSpeed", UsbSuperSpeed, 1024, 300, 1, {0}, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {"1032 packets at SuperSpeed", UsbSuperSpeed, 1032, 300, 1, {0}, USBD_STATUS_INVALID_PARAMETER},
        {"no buffer", UsbFullSpeed, 3, 300, 0, {0}, USBD_STATUS_INVALID_PARAMETER},
        {"no buffer and no length", UsbFullSpeed, 3, 0, 0, {0}, USBD_STATUS_INVALID_PARAMETER},
        {"a buffer without a length", UsbFullSpeed, 3, 0, 1, {0}, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {"an MDL without a length", UsbFullSpeed, 3, 0, 2, {0}, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {"an MDL", UsbFullSpeed, 3, 300, 2, {0, 100, 200}, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {"packets of any length", UsbFullSpeed, 3, 300, 1, {5, 5, 300}, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {"a packet behind the buffer", UsbFullSpeed, 3, 300, 1, {0, 100, 301}, USBD_STATUS_INVALID_PARAMETER},
        {"a packet far behind the buffer", UsbFullSpeed, 3, 300, 1, {0, 100, 0xFFFFFFFF}, USBD_STATUS_INVALID_PARAMETER},
        {"packets that go back", UsbFullSpeed, 3, 300, 1, {0, 100, 99}, USBD_STATUS_INVALID_PARAMETER},
        {"the first packet behind the others", UsbFullSpeed, 3, 300, 1, {101, 100, 200}, USBD_STATUS_INVALID_PARAMETER},
    };
    struct _URB_ISOCH_TRANSFER *Urb;
    PUSBPORT_PIPE_HANDLE Pipe;
    ULONG c, i;

    for (c = 0; c < RTL_NUMBER_OF(Cases); c++)
    {
        Pipe = OpenIso(Cases[c].Speed == UsbFullSpeed ? 0 : Cases[c].Speed == UsbHighSpeed ? USB_MINIPORT_FLAGS_USB2 : USB3, Cases[c].Speed, 0x81, 64, 1);
        Urb = MakeIso(&Clients[0], Pipe, Cases[c].Packets > 1032 ? 3 : Cases[c].Packets, 0, ASAP, 0);
        Urb->NumberOfPackets = Cases[c].Packets;
        Urb->TransferBufferLength = Cases[c].Length;
        Urb->TransferBuffer = Cases[c].Buffer & 1 ? Memory : NULL;
        Urb->TransferBufferMDL = Cases[c].Buffer & 2 ? DescribeMemory(0, 300) : NULL;
        for (i = 0; i < min(Cases[c].Packets, 3); i++)
            Urb->IsoPacket[i].Offset = Cases[c].Offsets[i];
        HostPoolFailAfter = Cases[c].Status == USBD_STATUS_INSUFFICIENT_RESOURCES ? 0 : -1;
        CheckEnds(&Clients[0], Cases[c].Status, Cases[c].Name);
        HostPoolFailAfter = -1;
        HOST_CHECK_MSG(!Submits && Urb->TransferBufferLength == Cases[c].Length, "%s: 0x%x bytes", Cases[c].Name, (unsigned)Urb->TransferBufferLength);
        HOST_CHECK_MSG(Urb->TransferBufferMDL == (Cases[c].Buffer & 2 ? &ClientMdl.Mdl : NULL), "%s: another MDL", Cases[c].Name);
    }

    /* Only control requests have a default pipe */
    Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
    MakeIso(&Clients[0], Pipe, 4, 64, ASAP | USBD_DEFAULT_PIPE_TRANSFER, 0);
    Go(&Clients[0], "the default pipe");
    CheckTaken(0, 1, Frame + 5, 4, "the default pipe");

    /* The MDL of the driver is there, the memory for the transfer is not */
    for (i = 0; i < 2; i++)
    {
        Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
        MakeIso(&Clients[0], Pipe, 4, 64, ASAP, 0);
        HostPoolFailAfter = i;
        CheckEnds(&Clients[0], USBD_STATUS_INSUFFICIENT_RESOURCES, "a transfer without memory");
        HostPoolFailAfter = -1;
    }

    /* The frame is refused when the pages are locked already */
    Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
    MakeIso(&Clients[0], Pipe, 4, 64, 0, Frame + 2000);
    CheckEnds(&Clients[0], USBD_STATUS_BAD_START_FRAME, "a frame that is far away");
    HOST_CHECK(Locks == 1);
}

/* Packets without data take their frames like all others */
static VOID TestEmptyPackets(VOID)
{
    PUSBPORT_PIPE_HANDLE Pipe;
    ULONG k;

    for (k = 0; k < 2; k++)
    {
        Pipe = OpenIso(0, UsbFullSpeed, 0x01, 64, 1);
        MakeIso(&Clients[0], Pipe, 4, 0, ASAP, 0);
        if (k)
        {
            Clients[0].Urb->UrbIsochronousTransfer.TransferBuffer = NULL;
            Clients[0].Urb->UrbIsochronousTransfer.TransferBufferMDL = DescribeMemory(0, 300);
        }
        Go(&Clients[0], "empty packets");
        if (CheckTaken(0, 1, Frame + 5, 4, "empty packets"))
        {
            FillAll(Taken[0]);
            Finish(Taken[0]);
        }
        CheckEnded(&Clients[0], USBD_STATUS_SUCCESS, 0, 0, "empty packets");
        CheckStatuses(&Clients[0], 0, 4, USBD_STATUS_SUCCESS, "empty packets");
    }
}

/* A sound driver for some seconds: it is late now and then, and it cancels. Each frame has one packet of the pipe at most */
static VOID TestStream(VOID)
{
    static UCHAR Used[20000];
    struct _URB_ISOCH_TRANSFER *Urb;
    ULONG Seed = 1, Round, i, k, Sent, Lost, Slot, Total = 0, Errors;
    PUSBPORT_PIPE_HANDLE Pipe;
    PUSBPORT_ISO_BLOCK Block;

    Pipe = OpenIso(0, UsbFullSpeed, 0x01, 64, 1);
    memset(Used, 0, sizeof(Used));
    for (i = 0; i < 4; i++)
        Clients[i].Ended = 1;
    MiniportState = USBPORT_ENDPOINT_ACTIVE;
    for (Round = 0; Round < 4000; Round++)
    {
        Seed = Seed * 1103515245 + 12345;
        i = (Seed >> 16) % 4;
        if (Clients[i].Ended && (Seed >> 20) % 3)
        {
            if (Clients[i].Urb && Clients[i].UrbStatus != USBD_STATUS_CANCELED)
            {
                Urb = &Clients[i].Urb->UrbIsochronousTransfer;
                for (k = Sent = Lost = 0; k < Urb->NumberOfPackets; k++)
                {
                    Sent += Urb->IsoPacket[k].Status == USBD_STATUS_SUCCESS;
                    Lost += Urb->IsoPacket[k].Status == LATE || Urb->IsoPacket[k].Status == LATE_SENT;
                }
                Errors = Urb->ErrorCount;
                HOST_CHECK_MSG(Sent + Lost == Urb->NumberOfPackets && Errors == Lost, "round %u: %u sent, %u late, %u errors", (unsigned)Round,
                               (unsigned)Sent, (unsigned)Lost, (unsigned)Errors);
                HOST_CHECK(Clients[i].UrbStatus == (Sent ? USBD_STATUS_SUCCESS : USBD_STATUS_ISOCH_REQUEST_FAILED));
                Total += Sent;
            }
            MakeIso(&Clients[i], Pipe, 1 + (Seed >> 24) % 10, 64, ASAP, 0);
            TakeStatus = (Seed >> 22) % 7 ? MP_STATUS_SUCCESS : MP_STATUS_BUSY;
            k = TakenCount;
            Go(&Clients[i], "a stream");
            HOST_CHECK(TakenCount <= k + 1 || TakeStatus == MP_STATUS_SUCCESS);
        }
        if ((Seed >> 25) % 50 == 0)
            IoCancelIrp(&Clients[(Seed >> 12) % 4].Irp);
        if ((Seed >> 18) % 40 == 0)
            Frame += (Seed >> 21) % 30;
        TakeStatus = MP_STATUS_SUCCESS;
        Work(Pipe->Endpoint);
        Serve();

        /* The controller ends what it has passed */
        for (k = 0; k < TakenCount;)
        {
            Block = Taken[k]->IsoBlockPtr;
            if ((LONG)(Frame - (Block->StartFrame + Block->NumberOfPackets)) < 0 || (Taken[k]->Flags & (TRANSFER_FLAG_CANCELED | TRANSFER_FLAG_ABORTED)))
            {
                k++;
                continue;
            }
            for (i = 0; i < Block->NumberOfPackets; i++)
            {
                Slot = Block->StartFrame + i;
                if (Slot < sizeof(Used))
                    HOST_CHECK_MSG(!Used[Slot]++, "round %u: two packets in frame %u", (unsigned)Round, (unsigned)Slot);
            }
            FillAll(Taken[k]);
            Finish(Taken[k]);
        }
    }
    HOST_CHECK_MSG(Total > 1000, "only %u packets were sent", (unsigned)Total);
}

/* A request that is refused takes no frames: the next one follows those that were accepted, however many were refused */
static VOID TestRefused(VOID)
{
    static const LONG Distances[] = {1025, 2000, 100000, 0x7FFFFFFF, -1025, -2000, -100000};
    PUSBPORT_PIPE_HANDLE Pipe;
    ULONG s, d, i, Next, Packets;
    char Name[80];

    for (s = 0; s < RTL_NUMBER_OF(Speeds); s++)
    for (d = 0; d < RTL_NUMBER_OF(Distances); d++)
    {
        snprintf(Name, sizeof(Name), "%s, refused for frame %d", Speeds[s].Name, (int)Distances[d]);
        Pipe = OpenIso(Speeds[s].Flags, Speeds[s].Speed, 0x81, Speeds[s].MaxPacketSize, Speeds[s].Interval);
        Packets = Speeds[s].Microframes < 8 ? 8 : 1;
        Next = Frame + 5;
        MakeIso(&Clients[0], Pipe, Packets, 16, ASAP, 0);
        Go(&Clients[0], Name);
        Next += Packets * Speeds[s].Microframes / 8;
        for (i = 0; i < 3; i++)
        {
            MakeIso(&Clients[1], Pipe, Packets, 16, 0, Frame + Distances[d]);
            CheckEnds(&Clients[1], USBD_STATUS_BAD_START_FRAME, Name);
        }
        MakeIso(&Clients[2], Pipe, Packets, 16, ASAP, 0);
        HOST_CHECK_MSG(Submit(&Clients[2]) == STATUS_PENDING, "%s: the next request ends with 0x%x", Name, (unsigned)Clients[2].UrbStatus);
        CheckTaken(1, 2, Next, Packets, Name);
    }

    /* A client that asks again and again while its queue is full */
    Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
    Next = Frame + 5;
    for (i = 0; i < 4; i++)
    {
        MakeIso(&Clients[i], Pipe, 255, 64, ASAP, 0);
        Go(&Clients[i], "a full queue");
        Next += 255;
    }
    for (i = 0; i < 1000; i++)
    {
        MakeIso(&Clients[4], Pipe, 8, 64, ASAP, 0);
        CheckEnds(&Clients[4], USBD_STATUS_BAD_START_FRAME, "a full queue");
    }
    Frame += 300;
    FillAll(Taken[0]);
    Finish(Taken[0]);
    Wait(3);
    MakeIso(&Clients[4], Pipe, 8, 64, ASAP, 0);
    HOST_CHECK_MSG(Submit(&Clients[4]) == STATUS_PENDING, "a queue that has room again: 0x%x", (unsigned)Clients[4].UrbStatus);
    CheckTaken(3, 4, Next, 8, "a queue that has room again");
}

/* The request ends whatever has become of it */
static VOID EndRequest(CLIENT *Client, PUSBPORT_PIPE_HANDLE Pipe)
{
    if (Client->Ended)
        return;
    USBPORT_FlushPendingTransfers(Pipe->Endpoint);
    if (!TakenCount)
        Frame = Client->Urb->UrbIsochronousTransfer.StartFrame;
    Wait(1);
    if (TakenCount)
    {
        FillAll(Taken[0]);
        Finish(Taken[0]);
    }
    Serve();
    if (!Client->Ended)
        HostFail("a request does not end");
}

/* The counter of a controller that was started anew begins anew, so do the pipes. After a reset of the port alone they go on */
static VOID TestRestart(VOID)
{
    static const ULONG Frames[][2] = {{100000, 0}, {100000, 200}, {3, 0}, {0x7FFFFFF0, 7}, {0xFFFFFFF0, 0}, {5000, 5008}};
    PUSBPORT_DEVICE_HANDLE NewDevice;
    PUSBPORT_PIPE_HANDLE Pipe;
    ULONG s, f, IsRestarted, Next;
    char Name[80];

    for (s = 0; s < RTL_NUMBER_OF(Speeds); s++)
    for (f = 0; f < RTL_NUMBER_OF(Frames); f++)
    for (IsRestarted = 0; IsRestarted < 2; IsRestarted++)
    {
        snprintf(Name, sizeof(Name), "%s, frame %u, then %s", Speeds[s].Name, (unsigned)Frames[f][0], IsRestarted ? "a new counter" : "a reset");
        Pipe = OpenIso(Speeds[s].Flags, Speeds[s].Speed, 0x81, Speeds[s].MaxPacketSize, Speeds[s].Interval);
        Frame = Frames[f][0];
        Next = Frame + 5 + 8 * Speeds[s].Microframes / 8;
        MakeIso(&Clients[0], Pipe, 8, 16, ASAP, 0);
        Go(&Clients[0], Name);
        if (!CheckTaken(0, 1, Frame + 5, 8, Name))
            continue;
        FillAll(Taken[0]);
        Finish(Taken[0]);

        if (IsRestarted)
        {
            USBPORT_NukeAllEndpoints(&Fdo);
            Frame = Frames[f][1];
        }
        NewDevice = Attach(Root, 1, Speeds[s].Speed);
        HOST_CHECK(USBPORT_RestoreDevice(&Fdo, Device, NewDevice) == STATUS_SUCCESS);
        Device = NewDevice;

        if (IsRestarted)
            Next = Frame + 5;
        MakeIso(&Clients[1], Pipe, 8, 16, ASAP, 0);
        HOST_CHECK_MSG(Submit(&Clients[1]) == STATUS_PENDING, "%s: 0x%x", Name, (unsigned)Clients[1].UrbStatus);
        HOST_CHECK_MSG(Clients[1].Urb->UrbIsochronousTransfer.StartFrame == Next, "%s: frame %u, not %u", Name,
                       (unsigned)Clients[1].Urb->UrbIsochronousTransfer.StartFrame, (unsigned)Next);
        Wait(1);
        HOST_CHECK_MSG(TakenCount == 1, "%s: the controller has %u transfers", Name, (unsigned)TakenCount);
        EndRequest(&Clients[1], Pipe);
    }
}

static ULONG AsleepCalls;

static ULONG NTAPI GetFrameAsleep(PVOID MiniPortExtension)
{
    AsleepCalls++;
    return 1;
}

/* The controller sleeps, or its driver starts it anew: there is no frame to begin with */
static VOID TestAsleep(VOID)
{
    static const ULONG Flags[] = {USBPORT_FLAG_HC_STARTED | USBPORT_FLAG_HC_SUSPEND, USBPORT_FLAG_HC_SUSPEND, 0};
    PUSBPORT_PIPE_HANDLE Pipe;
    ULONG f, IsAsap, Next;
    NTSTATUS Status;

    for (f = 0; f < RTL_NUMBER_OF(Flags); f++)
    for (IsAsap = 0; IsAsap < 2; IsAsap++)
    {
        Pipe = OpenIso(0, UsbFullSpeed, 0x81, 64, 1);
        Frame = 5000;
        Next = Frame + 5 + 8;
        MakeIso(&Clients[0], Pipe, 8, 64, ASAP, 0);
        Go(&Clients[0], "before the sleep");
        if (!CheckTaken(0, 1, Frame + 5, 8, "before the sleep"))
            continue;
        FillAll(Taken[0]);
        Finish(Taken[0]);

        AsleepCalls = 0;
        Interface.Packet.Get32BitFrameNumber = GetFrameAsleep;
        Extension->Flags = Flags[f];
        MakeIso(&Clients[1], Pipe, 8, 64, IsAsap ? ASAP : 0, 7);
        Status = Submit(&Clients[1]);
        HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_CONNECTED && Clients[1].Ended == 1 && Clients[1].Irp.IoStatus.Status == Status &&
                       Clients[1].UrbStatus == USBD_STATUS_DEVICE_GONE, "a sleeping controller: 0x%x, ended %u times, USBD status 0x%x",
                       (unsigned)Status, (unsigned)Clients[1].Ended, (unsigned)Clients[1].UrbStatus);
        HOST_CHECK(!TakenCount && !Device->DeviceHandleLock && !(Clients[1].Urb->UrbHeader.UsbdFlags & DRIVER_MDL));
        HOST_CHECK_MSG(!AsleepCalls, "a sleeping controller is asked for its frame");
        HOST_CHECK(Clients[1].Urb->UrbIsochronousTransfer.StartFrame == 7);
        CheckStatuses(&Clients[1], 0, 8, 0x55555555, "a sleeping controller");

        /* It has kept its state */
        Interface.Packet.Get32BitFrameNumber = GetFrame;
        Extension->Flags = USBPORT_FLAG_HC_STARTED;
        EndRequest(&Clients[1], Pipe);
        MakeIso(&Clients[1], Pipe, 8, 64, ASAP, 0);
        Go(&Clients[1], "after the sleep");
        CheckTaken(0, 1, Next, 8, "after the sleep");
    }
}

int main(int argc, char **argv)
{
    static VOID (*const Tests[])(VOID) =
    {
        TestPackets, TestAsap, TestPause, TestReset, TestStartFrame, TestLateHandOver, TestResults, TestFailedTransfer, TestCancel, TestChecks,
        TestEmptyPackets, TestStream, TestRefused, TestRestart, TestAsleep,
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    }
    EndAll();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
