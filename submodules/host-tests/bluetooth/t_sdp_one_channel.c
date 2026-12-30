/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Query a peer that serves only a limited number of service discovery channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bluetooth/bthmini/l2cap.c"
#include "drivers/bluetooth/bthmini/sdp.c"
#include <hostrt.h>

#define MAX_PACKETS 64

typedef struct _PEER_CHANNEL
{
    BOOLEAN Used;
    USHORT HostCid;
    USHORT PeerCid;
} PEER_CHANNEL;

typedef struct _LOOKUP
{
    ULONG Done;
    NTSTATUS Status;
    ULONG Uuid;
    USHORT Next;
    struct _LOOKUP *NextLookup;
} LOOKUP;

static BTHMINI_DEVICE Dev;
static BTHMINI_REMOTE Remote;
static UCHAR Packets[MAX_PACKETS][256];
static ULONG PacketLength[MAX_PACKETS], First, Last, Slots, Refusals, MostOpen;
static PEER_CHANNEL Peer[4];

PBTHMINI_REMOTE BthRadioFindHandle(PBTHMINI_DEVICE Device, USHORT Handle)
{
    return Handle == Remote.Handle ? &Remote : NULL;
}

PBTHMINI_REMOTE BthLeFindHandle(PBTHMINI_DEVICE Device, USHORT Handle)
{
    return NULL;
}

VOID BthLeFrame(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE From, USHORT Cid, const UCHAR *Data, ULONG Length)
{
    HostFail("unexpected LE frame");
}

NTSTATUS BthConnEnsureLink(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE To, BOOLEAN Secure)
{
    return To->Flags & BDIF_CONNECTED ? STATUS_SUCCESS : STATUS_DEVICE_NOT_CONNECTED;
}

const BTHMINI_CHANNEL_CALLBACKS *BthRfcommServerCallbacks(VOID)
{
    return NULL;
}

const BTHMINI_CHANNEL_CALLBACKS *BthBrbServer(PBTHMINI_DEVICE Device, USHORT Psm)
{
    return NULL;
}

VOID BthBrbRemoteConnect(PBTHMINI_DEVICE Device, PBTHMINI_CHANNEL Channel)
{
    HostFail("unexpected incoming channel");
}

NTSTATUS BthMiniSendPacket(PBTHMINI_DEVICE Device, UCHAR Type, const UCHAR *Data, ULONG Length)
{
    if (Last - First >= MAX_PACKETS || Length > sizeof(Packets[0]))
        HostFail("too many packets");
    RtlCopyMemory(Packets[Last % MAX_PACKETS], Data, Length);
    PacketLength[Last++ % MAX_PACKETS] = Length;
    return STATUS_SUCCESS;
}

static VOID Send(USHORT Cid, const UCHAR *Data, ULONG Length)
{
    UCHAR Packet[256];

    BthPut16(Packet, (USHORT)(Remote.Handle | (ACL_PB_START << 12)));
    BthPut16(Packet + 2, (USHORT)(4 + Length));
    BthPut16(Packet + 4, (USHORT)Length);
    BthPut16(Packet + 6, Cid);
    RtlCopyMemory(Packet + 8, Data, Length);
    BthAclReceive(&Dev, Packet, 8 + Length);
}

static VOID Signal(UCHAR Code, UCHAR Identifier, USHORT First16, USHORT Second16, USHORT Third16, USHORT Fourth16,
                   USHORT Length)
{
    UCHAR Command[12] = { Code, Identifier };

    BthPut16(Command + 2, Length);
    BthPut16(Command + 4, First16);
    BthPut16(Command + 6, Second16);
    BthPut16(Command + 8, Third16);
    BthPut16(Command + 10, Fourth16);
    Send(L2CAP_SIGNALING_CID, Command, 4 + Length);
}

static PEER_CHANNEL *PeerFind(USHORT PeerCid)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Peer); Index++)
    {
        if (Peer[Index].Used && Peer[Index].PeerCid == PeerCid)
            return &Peer[Index];
    }
    return NULL;
}

static VOID PeerSignal(const UCHAR *Command)
{
    PEER_CHANNEL *Channel;
    ULONG Index, Open = 0;

    switch (Command[0])
    {
        case L2CAP_CONNECTION_REQUEST:
            for (Index = 0; Index < RTL_NUMBER_OF(Peer); Index++)
                Open += Peer[Index].Used;
            if (Open >= Slots)
            {
                Refusals++;
                Signal(L2CAP_CONNECTION_RESPONSE, Command[1], 0, BthGet16(Command + 6), L2CAP_RESULT_NO_RESOURCES, 0, 8);
                break;
            }
            for (Index = 0; Peer[Index].Used; Index++)
                ;
            Peer[Index].Used = TRUE;
            Peer[Index].HostCid = BthGet16(Command + 6);
            Peer[Index].PeerCid = (USHORT)(0x80 + Index);
            MostOpen = max(MostOpen, Open + 1);
            Signal(L2CAP_CONNECTION_RESPONSE, Command[1], Peer[Index].PeerCid, Peer[Index].HostCid,
                   L2CAP_RESULT_SUCCESS, 0, 8);
            Signal(L2CAP_CONFIGURATION_REQUEST, 0x70, Peer[Index].HostCid, 0, 0, 0, 4);
            break;

        case L2CAP_CONFIGURATION_REQUEST:
            Channel = PeerFind(BthGet16(Command + 4));
            HOST_CHECK(Channel != NULL);
            Signal(L2CAP_CONFIGURATION_RESPONSE, Command[1], Channel->HostCid, 0, 0, 0, 6);
            break;

        case L2CAP_DISCONNECTION_REQUEST:
            Channel = PeerFind(BthGet16(Command + 4));
            HOST_CHECK(Channel != NULL);
            Channel->Used = FALSE;
            Signal(L2CAP_DISCONNECTION_RESPONSE, Command[1], Channel->PeerCid, Channel->HostCid, 0, 0, 4);
            break;

        default:
            break;
    }
}

static VOID PeerQuery(PEER_CHANNEL *Channel, const UCHAR *Query)
{
    UCHAR Response[] = { 7, Query[1], Query[2], 0, 13, 0, 10, 0x35, 8, 0x35, 6, 0x09, 0, 0, 0x09, Query[8], Query[9], 0 };

    Send(Channel->HostCid, Response, sizeof(Response));
}

static VOID Pump(VOID)
{
    while (First != Last)
    {
        const UCHAR *Packet = Packets[First++ % MAX_PACKETS];
        USHORT Cid = BthGet16(Packet + 6);

        Dev.AclCredits++;
        if (Cid == L2CAP_SIGNALING_CID)
            PeerSignal(Packet + 8);
        else if (PeerFind(Cid))
            PeerQuery(PeerFind(Cid), Packet + 8);
    }
}

static VOID Records(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE From, PVOID Context, NTSTATUS Status, const UCHAR *Data,
                    ULONG Length)
{
    LOOKUP *Lookup = Context;
    const UCHAR *Record, *Value;
    ULONG Offset = 0, RecordLength, ValueLength;

    Lookup->Done++;
    Lookup->Status = Status;
    if (NT_SUCCESS(Status) && BthSdpNextRecord(Data, Length, &Offset, &Record, &RecordLength) &&
        BthSdpFindAttribute(Record, RecordLength, 0, &Value, &ValueLength))
        BthSdpGetUint(Value, ValueLength, &Lookup->Uuid);
    if (Lookup->NextLookup)
        HOST_CHECK(BthSdpQueryRecords(Device, From, Lookup->Next, Records, Lookup->NextLookup) == STATUS_PENDING);
}

static VOID SerialPort(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE From, PVOID Context, NTSTATUS Status, UCHAR Channel)
{
    LOOKUP *Lookup = Context;

    Lookup->Done++;
    Lookup->Status = Status;
}

static VOID Reset(ULONG PeerSlots)
{
    HOST_CHECK(IsListEmpty(&Dev.Channels));
    RtlZeroMemory(Peer, sizeof(Peer));
    First = Last = Refusals = MostOpen = 0;
    Slots = PeerSlots;
    Remote.Flags = BDIF_CONNECTED | BDIF_PAIRED;
}

static ULONG Waiting(VOID)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = Dev.Channels.Flink; Entry != &Dev.Channels; Entry = Entry->Flink)
        Count++;
    return Count;
}

int main(void)
{
    LOOKUP Hid, Pnp, Serial;

    InitializeListHead(&Dev.Channels);
    InitializeListHead(&Dev.AclQueue);
    InitializeListHead(&Dev.LeAclQueue);
    InitializeListHead(&Dev.Remotes);
    InsertTailList(&Dev.Remotes, &Remote.Link);
    Dev.AclMtu = 200;
    Dev.AclPackets = Dev.AclCredits = MAX_PACKETS;
    Remote.Handle = 0x2a;

    RtlZeroMemory(&Hid, sizeof(Hid));
    RtlZeroMemory(&Pnp, sizeof(Pnp));
    RtlZeroMemory(&Serial, sizeof(Serial));
    Hid.Next = 0x1200;
    Hid.NextLookup = &Pnp;
    Reset(1);
    HOST_CHECK(BthSdpQueryRecords(&Dev, &Remote, 0x1124, Records, &Hid) == STATUS_PENDING);
    HOST_CHECK(BthSdpQueryRfcommChannel(&Dev, &Remote, 0x1101, SerialPort, &Serial) == STATUS_PENDING);
    Pump();
    HOST_CHECK(Hid.Done == 1 && Hid.Status == STATUS_SUCCESS && Hid.Uuid == 0x1124);
    HOST_CHECK(Pnp.Done == 1 && Pnp.Status == STATUS_SUCCESS && Pnp.Uuid == 0x1200);
    HOST_CHECK(Serial.Done == 1 && Serial.Status == STATUS_NOT_FOUND);
    HOST_CHECK(Refusals != 0 && MostOpen == 1);
    HOST_CHECK(IsListEmpty(&Dev.Channels));
    BthL2capFlush(&Dev);

    RtlZeroMemory(&Hid, sizeof(Hid));
    RtlZeroMemory(&Pnp, sizeof(Pnp));
    Reset(2);
    HOST_CHECK(BthSdpQueryRecords(&Dev, &Remote, 0x1124, Records, &Hid) == STATUS_PENDING);
    HOST_CHECK(BthSdpQueryRecords(&Dev, &Remote, 0x1200, Records, &Pnp) == STATUS_PENDING);
    Pump();
    HOST_CHECK(Hid.Uuid == 0x1124 && Pnp.Uuid == 0x1200 && Refusals == 0 && MostOpen == 2);
    HOST_CHECK(IsListEmpty(&Dev.Channels));

    RtlZeroMemory(&Hid, sizeof(Hid));
    Reset(0);
    HOST_CHECK(BthSdpQueryRecords(&Dev, &Remote, 0x1124, Records, &Hid) == STATUS_PENDING);
    Pump();
    HOST_CHECK(Hid.Done == 1 && Hid.Status == STATUS_CONNECTION_REFUSED && Refusals == 1);
    HOST_CHECK(IsListEmpty(&Dev.Channels));

    RtlZeroMemory(&Hid, sizeof(Hid));
    RtlZeroMemory(&Pnp, sizeof(Pnp));
    Reset(1);
    Peer[0].Used = TRUE;
    Peer[0].PeerCid = 0x80;
    HOST_CHECK(BthL2capConnect(&Dev, &Remote, L2CAP_PSM_SDP, BthSdpServerCallbacks(), NULL, NULL) == STATUS_PENDING);
    CONTAINING_RECORD(Dev.Channels.Flink, BTHMINI_CHANNEL, Link)->State = BthChannelOpen;
    CONTAINING_RECORD(Dev.Channels.Flink, BTHMINI_CHANNEL, Link)->RemoteCid = 0x80;
    Peer[0].HostCid = CONTAINING_RECORD(Dev.Channels.Flink, BTHMINI_CHANNEL, Link)->LocalCid;
    First = Last;
    HOST_CHECK(BthSdpQueryRecords(&Dev, &Remote, 0x1124, Records, &Hid) == STATUS_PENDING);
    Pump();
    HOST_CHECK(Refusals == 1 && Hid.Done == 0 && Waiting() == 2);
    HostSetInterruptTime(L2CAP_SIGNAL_TIMEOUT_MS * 10000ULL - 1);
    BthL2capTick(&Dev);
    HOST_CHECK(Refusals == 1 && Hid.Done == 0 && First == Last);
    HostSetInterruptTime(L2CAP_SIGNAL_TIMEOUT_MS * 10000ULL);
    BthL2capTick(&Dev);
    HOST_CHECK(Hid.Done == 1 && Hid.Status == STATUS_IO_TIMEOUT && Waiting() == 1);

    HOST_CHECK(BthSdpQueryRecords(&Dev, &Remote, 0x1200, Records, &Pnp) == STATUS_PENDING);
    Pump();
    HOST_CHECK(Pnp.Done == 0 && Waiting() == 2);
    Remote.Flags &= ~BDIF_CONNECTED;
    BthL2capLinkChanged(&Dev, &Remote, STATUS_REMOTE_DISCONNECT);
    HOST_CHECK(Pnp.Done == 1 && Pnp.Status == STATUS_REMOTE_DISCONNECT);
    HOST_CHECK(IsListEmpty(&Dev.Channels) && First == Last);

    RtlZeroMemory(&Hid, sizeof(Hid));
    RtlZeroMemory(&Pnp, sizeof(Pnp));
    Reset(1);
    HOST_CHECK(BthSdpQueryRecords(&Dev, &Remote, 0x1124, Records, &Hid) == STATUS_PENDING);
    HOST_CHECK(BthSdpQueryRecords(&Dev, &Remote, 0x1200, Records, &Pnp) == STATUS_PENDING);
    BthL2capDisconnect(&Dev, CONTAINING_RECORD(Dev.Channels.Blink, BTHMINI_CHANNEL, Link));
    HOST_CHECK(Pnp.Done == 1 && Pnp.Status == STATUS_CANCELLED && Waiting() == 1);
    Pump();
    HOST_CHECK(Hid.Done == 1 && Hid.Uuid == 0x1124);
    BthL2capFlush(&Dev);
    HOST_CHECK(IsListEmpty(&Dev.Channels) && IsListEmpty(&Dev.AclQueue));
    return HOST_CHECK_DONE();
}
