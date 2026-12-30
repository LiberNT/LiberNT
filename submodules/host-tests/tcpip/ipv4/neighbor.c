/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise ARP probes, replies, cache replacement and cancellation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static IP_INTERFACE Link;
static UINT Completed, Failed, Unreachable, Arp, Data, Conflicts;
static UCHAR Local[6] = {2, 1, 2, 3, 4, 5};
static UCHAR Remote[6] = {2, 6, 7, 8, 9, 10};
static UCHAR Wire[28];
static BOOLEAN Reenter;
ULONG Allocations;
BOOLEAN Fail;
ULONGLONG TestClock;

static KSPIN_LOCK CancelLock;

VOID KeAcquireSpinLock(PKSPIN_LOCK Lock, KIRQL *Irql)
{
    TcpipAcquireSpinLock(Lock, Irql);
}

VOID KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL Irql)
{
    TcpipReleaseSpinLock(Lock, Irql);
}

VOID IoAcquireCancelSpinLock(KIRQL *Irql)
{
    KeAcquireSpinLock(&CancelLock, Irql);
}

VOID IoReleaseCancelSpinLock(KIRQL Irql)
{
    KeReleaseSpinLock(&CancelLock, Irql);
}

PDRIVER_CANCEL IoSetCancelRoutine(PIRP Irp, PDRIVER_CANCEL Routine)
{
    PDRIVER_CANCEL Old = Irp->CancelRoutine;

    ASSERT(CancelLock);
    Irp->CancelRoutine = Routine;
    return Old;
}

VOID IoCompleteRequest(PIRP Irp, int Boost)
{
    ASSERT(Irp->Pending && !Irp->Completed);
    ASSERT(!CancelLock && !Irp->CancelRoutine);
    ASSERT(Boost == (Irp->Cancel ? IO_NO_INCREMENT : IO_NETWORK_INCREMENT));
    Irp->Completed = TRUE;
}

PVOID TestAllocate(UINT Size)
{
    if (Fail) return NULL;
    Allocations++;
    return calloc(1, Size);
}

VOID TestFree(PVOID Pointer)
{
    ASSERT(Allocations && Pointer);
    Allocations--;
    free(Pointer);
}

BOOLEAN IPReferenceInterface(PIP_INTERFACE If) { If->Rundown++; return TRUE; }
VOID IPDereferenceInterface(PIP_INTERFACE If) { ASSERT(If->Rundown > 0); If->Rundown--; }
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
VOID FreeNdisPacket(PNDIS_PACKET Packet) { TestFree(Packet); }

NDIS_STATUS AllocatePacketWithBuffer(PNDIS_PACKET *Packet, PCHAR Source, UINT Size)
{
    *Packet = TestAllocate(sizeof(**Packet) + Size);
    if (!*Packet) return STATUS_INSUFFICIENT_RESOURCES;
    (*Packet)->Size = Size;
    if (Source) memcpy((*Packet)->Data, Source, Size);
    return 0;
}

UINT CopyPacketToBuffer(PCHAR Buffer, PNDIS_PACKET Packet, UINT Offset, UINT Length)
{
    ASSERT(Packet->Size >= Offset + Length);
    memcpy(Buffer, Packet->Data + Offset, Length);
    return Length;
}

static VOID Complete(PVOID Context, PNDIS_PACKET Frame, NDIS_STATUS Status)
{
    ASSERT(Context == &Link);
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
    ASSERT(!Offset);
    if (Type == LAN_PROTO_ARP)
    {
        ASSERT(Frame->Size == 28);
        memcpy(Wire, Frame->Data, sizeof(Wire));
        Arp++;
    }
    else
    {
        ASSERT(Type == LAN_PROTO_IPv4 && Address && !memcmp(Address, Remote, 6));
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
    ASSERT(!AllocatePacketWithBuffer(&Packet.NdisPacket, (PCHAR)Wire, sizeof(Wire)));
    ARPReceive(&Link, &Packet);
    ASSERT(!Packet.Free);
}

int main(void)
{
    PNDIS_PACKET Frame;
    PNEIGHBOR_CACHE_ENTRY Entry, Other;
    IP_ADDRESS Address = {0};
    IPARP_ENTRY Row;
    UCHAR Mac[8];
    IRP Query = {0}, Cancel = {0};
    PDRIVER_CANCEL Routine;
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
    ASSERT(ARPTransmitDad(&Link, Address.Address.IPv4Address, FALSE));
    ASSERT(!memcmp(Wire + 14, "\0\0\0\0", 4));
    ASSERT(!memcmp(Wire + 24, &Address.Address.IPv4Address, 4));
    Entry = NBFindOrCreateNeighbor(&Link, &Address);
    Other = NBFindOrCreateNeighbor(&Link, &Address);
    ASSERT(Entry && Entry == Other && Link.Rundown == 1);
    NBDereferenceNeighbor(Other);
    ASSERT(!AllocatePacketWithBuffer(&Frame, NULL, 64));
    Fail = TRUE;
    ASSERT(!NBQueuePacket(Entry, Frame, Complete, &Link));
    Fail = FALSE;
    ASSERT(NBQueuePacket(Entry, Frame, Complete, &Link));
    ASSERT(!Completed && Arp == 2 && Entry->Pending == 1);
    Query.AssociatedIrp.SystemBuffer = Mac;
    Query.Parameters.DeviceIoControl.OutputBufferLength = sizeof(Mac);
    Query.Tail.Overlay.DriverContext[0] = &Link;
    Cancel = Query;
    Status = NBResolveAddress(Entry, &Query);
    ASSERT(Status == STATUS_PENDING && Query.Pending && Entry->Pending == 2);
    Status = NBResolveAddress(Entry, &Cancel);
    ASSERT(Status == STATUS_PENDING && Cancel.Pending && Entry->Pending == 3);
    IoAcquireCancelSpinLock(&Cancel.CancelIrql);
    Cancel.Cancel = TRUE;
    Routine = IoSetCancelRoutine(&Cancel, NULL);
    ASSERT(Routine);
    Routine(NULL, &Cancel);
    ASSERT(Cancel.Completed && Cancel.IoStatus.Status == STATUS_CANCELLED);
    ASSERT(Cancel.Tail.Overlay.DriverContext[0] == &Link);
    ASSERT(!Query.Completed && Entry->Pending == 2);
    Receive(Address.Address.IPv4Address, 5);
    ASSERT(!Conflicts && !Completed);
    Receive(Address.Address.IPv4Address, 6);
    ASSERT(Conflicts == 1 && Completed == 1 && Data == 1 && Arp == 3 && Wire[7] == 2);
    ASSERT(Query.Completed && Query.IoStatus.Status == STATUS_SUCCESS);
    ASSERT(Query.IoStatus.Information == 6 && !memcmp(Mac, Remote, 6));
    ASSERT(Query.Tail.Overlay.DriverContext[0] == &Link);
    ASSERT(NBCopyLinkAddress(Entry, Mac) && !memcmp(Mac, Remote, 6));
    ASSERT(NBCopyNeighbors(&Link, &Row, 1) == 1 && Row.Type == ARP_ENTRY_DYNAMIC);
    ASSERT(!AllocatePacketWithBuffer(&Frame, NULL, 64));
    ASSERT(NBQueuePacket(Entry, Frame, Complete, &Link));
    ASSERT(Completed == 2 && Data == 2);
    NBInvalidateNeighborsForInterface(&Link);
    ASSERT(!NBCopyLinkAddress(Entry, Mac));
    ASSERT(!AllocatePacketWithBuffer(&Frame, NULL, 64));
    ASSERT(NBQueuePacket(Entry, Frame, Complete, &Link));
    Reenter = TRUE;
    for (UINT i = 0; i < 3; i++)
    {
        TestClock += 10000000;
        NBFastTimeout();
    }
    ASSERT(!Reenter && Unreachable == 1 && Completed == 3 && Failed == 1);
    ASSERT(!NBLocateNeighbor(&Address, &Link));
    NBRemoveNeighbor(Entry);
    NBDereferenceNeighbor(Entry);
    Entry = NBAddNeighbor(&Link, &Address, Local, 6, NUD_PERMANENT);
    NBUpdateNeighbor(Entry, Remote, 0);
    ASSERT(NBCopyLinkAddress(Entry, Mac) && !memcmp(Mac, Local, 6));
    Link.Registered = FALSE;
    NBDestroyNeighborsForInterface(&Link);
    ASSERT(!NBFindOrCreateNeighbor(&Link, &Address));
    ASSERT(!NBCopyLinkAddress(Entry, Mac));
    NBDereferenceNeighbor(Entry);
    NBShutdown();
    ASSERT(!Link.Rundown && !Allocations);
    puts("ARP, neighbor expiry, reentrant completions and teardown passed");
    return 0;
}
