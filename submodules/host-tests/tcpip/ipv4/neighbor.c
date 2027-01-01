/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise ARP probes, replies, cache replacement and cancellation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/precomp.h"
#include "../ndis-packets.h"

#define Allocations (HostPoolAllocations - HostPoolFrees)

static IP_INTERFACE Link;
static UINT Completed, Failed, Unreachable, Arp, Data, Conflicts, References;
static PIRP Query, Cancel;
static BOOLEAN QueryDone, CancelDone;
static UCHAR Local[6] = {2, 1, 2, 3, 4, 5};
static UCHAR Remote[6] = {2, 6, 7, 8, 9, 10};
static UCHAR Wire[28];
static BOOLEAN Reenter;

VOID NTAPI IofCompleteRequest(PIRP Irp, CCHAR Boost)
{
    KIRQL Irql;

    IoAcquireCancelSpinLock(&Irql);
    HOST_CHECK(!Irp->CancelRoutine);
    IoReleaseCancelSpinLock(Irql);
    HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->Control & SL_PENDING_RETURNED);
    HOST_CHECK(Boost == (Irp->Cancel ? IO_NO_INCREMENT : IO_NETWORK_INCREMENT));
    HOST_CHECK(!*(Irp == Cancel ? &CancelDone : &QueryDone));
    *(Irp == Cancel ? &CancelDone : &QueryDone) = TRUE;
}

BOOLEAN IPReferenceInterface(PIP_INTERFACE If) { References++; return TRUE; }
VOID IPDereferenceInterface(PIP_INTERFACE If) { HOST_CHECK(References > 0); References--; }
BOOLEAN AddrIsEqual(PIP_ADDRESS A, PIP_ADDRESS B) { return A->Address.IPv4Address == B->Address.IPv4Address; }
BOOLEAN AddrIsUnspecified(PIP_ADDRESS A) { return !A->Address.IPv4Address; }
BOOLEAN IsInterfaceAddress(PIP_INTERFACE If, PIP_ADDRESS A) { return AddrIsEqual(A, &If->Unicast); }
BOOLEAN IsInterfaceBroadcast(PIP_INTERFACE If, PIP_ADDRESS A) { return A->Address.IPv4Address == MAXULONG; }
BOOLEAN GetInterfaceSourceAddress(PIP_INTERFACE If, PIP_ADDRESS A, PIP_ADDRESS Hop, PIP_ADDRESS Source)
{
    *Source = If->Unicast;
    return TRUE;
}

VOID PathConfirm(PIP_INTERFACE Interface, ULONG Destination) { }
VOID PathUnreachable(PIP_INTERFACE If, ULONG Address) { Unreachable++; }
VOID NteDadConflict(PIP_INTERFACE If, ULONG Source, ULONG Target, PVOID Mac) { Conflicts++; }
static PIRP NewQuery(PVOID Buffer, ULONG Length)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);

    IoSetNextIrpStackLocation(Irp);
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength = Length;
    Irp->Tail.Overlay.DriverContext[0] = &Link;
    return Irp;
}

static VOID Complete(PVOID Context, PNDIS_PACKET Frame, NDIS_STATUS Status)
{
    HOST_CHECK(Context == &Link);
    if (Status) Failed++;
    Completed++;
    FreeNdisPacket(Frame);
    if (Reenter)
    {
        Reenter = FALSE;
        NBInvalidateNeighborsForInterface(&Link);
    }
}

static VOID Send(PVOID Context, PNDIS_PACKET Frame, UINT Offset, PVOID Address, USHORT Type)
{
    HOST_CHECK(!Offset);
    if (Type == LAN_PROTO_ARP)
    {
        HOST_CHECK(FrameSize(Frame) == 28);
        memcpy(Wire, FrameData(Frame), sizeof(Wire));
        Arp++;
    }
    else
    {
        HOST_CHECK(Type == LAN_PROTO_IPv4 && Address && !memcmp(Address, Remote, 6));
        Data++;
    }
    PC(Frame)->DLComplete(PC(Frame)->Context, Frame, 0);
}

static VOID Release(PVOID Context)
{
    PIP_PACKET Packet = Context;
    FreeNdisPacket(Packet->NdisPacket);
    Packet->Free = NULL;
}

static VOID Receive(ULONG Sender, UINT Length)
{
    IP_PACKET Packet = {0};

    Wire[4] = Length;
    memcpy(Wire + 8, Remote, 6);
    memcpy(Wire + 14, &Sender, 4);
    memcpy(Wire + 24, &Link.Unicast.Address.IPv4Address, 4);
    Packet.TotalSize = sizeof(Wire);
    Packet.Free = Release;
    HOST_CHECK(!AllocatePacketWithBuffer(&Packet.NdisPacket, (PCHAR)Wire, sizeof(Wire)));
    ARPReceive(&Link, &Packet);
    HOST_CHECK(!Packet.Free);
}

int main(void)
{
    PNDIS_PACKET Frame;
    PNEIGHBOR_CACHE_ENTRY Entry, Other;
    IP_ADDRESS Address = {0};
    IPARP_ENTRY Row;
    UCHAR Mac[8];
    NTSTATUS Status;

    Link.Registered = TRUE;
    Link.Address = Local;
    Link.AddressLength = 6;
    Link.Index = 3;
    Link.Transmit = Send;
    Link.RetransmitTime = 1000;
    Link.ReachableTime = 30000;
    AddrInitIPv4(&Link.Unicast, DH2N(0xc0000201));
    AddrInitIPv4(&Address, DH2N(0xc0000202));
    NBStartup();
    HOST_CHECK(ARPTransmitDad(&Link, Address.Address.IPv4Address, FALSE));
    HOST_CHECK(!memcmp(Wire + 14, "\0\0\0\0", 4));
    HOST_CHECK(!memcmp(Wire + 24, &Address.Address.IPv4Address, 4));
    Entry = NBFindOrCreateNeighbor(&Link, &Address);
    Other = NBFindOrCreateNeighbor(&Link, &Address);
    HOST_CHECK(Entry && Entry == Other && References == 1);
    NBDereferenceNeighbor(Other);
    HOST_CHECK(!AllocatePacketWithBuffer(&Frame, NULL, 64));
    HostPoolFailAfter = 0;
    HOST_CHECK(!NBQueuePacket(Entry, Frame, Complete, &Link));
    HostPoolFailAfter = -1;
    HOST_CHECK(NBQueuePacket(Entry, Frame, Complete, &Link));
    HOST_CHECK(!Completed && Arp == 2 && Entry->Pending == 1);
    Query = NewQuery(Mac, sizeof(Mac));
    Cancel = NewQuery(Mac, sizeof(Mac));
    Status = NBResolveAddress(Entry, Query);
    HOST_CHECK(Status == STATUS_PENDING && Entry->Pending == 2);
    HOST_CHECK(IoGetCurrentIrpStackLocation(Query)->Control & SL_PENDING_RETURNED);
    Status = NBResolveAddress(Entry, Cancel);
    HOST_CHECK(Status == STATUS_PENDING && Entry->Pending == 3);
    HOST_CHECK(IoCancelIrp(Cancel));
    HOST_CHECK(CancelDone && Cancel->IoStatus.Status == STATUS_CANCELLED);
    HOST_CHECK(Cancel->Tail.Overlay.DriverContext[0] == &Link);
    HOST_CHECK(!QueryDone && Entry->Pending == 2);
    Receive(Address.Address.IPv4Address, 5);
    HOST_CHECK(!Conflicts && !Completed);
    Receive(Address.Address.IPv4Address, 6);
    HOST_CHECK(Conflicts == 1 && Completed == 1 && Data == 1 && Arp == 3 && Wire[7] == 2);
    HOST_CHECK(QueryDone && Query->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Query->IoStatus.Information == 6 && !memcmp(Mac, Remote, 6));
    HOST_CHECK(Query->Tail.Overlay.DriverContext[0] == &Link);
    HOST_CHECK(NBCopyLinkAddress(Entry, Mac) && !memcmp(Mac, Remote, 6));
    HOST_CHECK(NBCopyNeighbors(&Link, &Row, 1) == 1 && Row.Type == ARP_ENTRY_DYNAMIC);
    HOST_CHECK(!AllocatePacketWithBuffer(&Frame, NULL, 64));
    HOST_CHECK(NBQueuePacket(Entry, Frame, Complete, &Link));
    HOST_CHECK(Completed == 2 && Data == 2);
    NBInvalidateNeighborsForInterface(&Link);
    HOST_CHECK(!NBCopyLinkAddress(Entry, Mac));
    HOST_CHECK(!AllocatePacketWithBuffer(&Frame, NULL, 64));
    HOST_CHECK(NBQueuePacket(Entry, Frame, Complete, &Link));
    Reenter = TRUE;
    for (UINT i = 0; i < 3; i++)
    {
        HostSetInterruptTime(HostGetInterruptTime() + 10000000);
        NBFastTimeout();
    }
    HOST_CHECK(!Reenter && Unreachable == 1 && Completed == 3 && Failed == 1);
    HOST_CHECK(!NBLocateNeighbor(&Address, &Link));
    NBRemoveNeighbor(Entry);
    NBDereferenceNeighbor(Entry);
    Entry = NBAddNeighbor(&Link, &Address, Local, 6, NUD_PERMANENT);
    NBUpdateNeighbor(Entry, Remote, 0);
    HOST_CHECK(NBCopyLinkAddress(Entry, Mac) && !memcmp(Mac, Local, 6));
    Link.Registered = FALSE;
    NBDestroyNeighborsForInterface(&Link);
    HOST_CHECK(!NBFindOrCreateNeighbor(&Link, &Address));
    HOST_CHECK(!NBCopyLinkAddress(Entry, Mac));
    NBDereferenceNeighbor(Entry);
    NBShutdown();
    IoFreeIrp(Query);
    IoFreeIrp(Cancel);
    HOST_CHECK(!References && !Allocations);
    return HOST_CHECK_DONE();
}
