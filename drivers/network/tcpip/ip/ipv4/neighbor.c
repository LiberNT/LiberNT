/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Per-link neighbor resolution, transmit queues and cache aging
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <icmp.h>

#define IP4_NEIGHBOR_BINS 64
#define IP4_QUEUE_LIMIT 256
#define IP4_PROBES 3

typedef struct _IP4_NEIGHBORS
{
    LIST_ENTRY Head;
    KSPIN_LOCK Lock;
} IP4_NEIGHBORS, *PIP4_NEIGHBORS;

typedef struct _IP4_WAITING
{
    LIST_ENTRY Link;
    PNDIS_PACKET Frame;
    PIRP Irp;
    PVOID SavedContext;
    PNEIGHBOR_CACHE_ENTRY Owner;
    BOOLEAN Detached;
} IP4_WAITING, *PIP4_WAITING;

static IP4_NEIGHBORS Cache[IP4_NEIGHBOR_BINS];

static PIP4_NEIGHBORS
GetBin(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    ULONG Key = Address->Address.IPv4Address;

    Key ^= Key >> 16;
    Key ^= Key >> 8;
    return &Cache[(Key ^ Interface->Index) % IP4_NEIGHBOR_BINS];
}

static PNEIGHBOR_CACHE_ENTRY
FindLocked(PIP4_NEIGHBORS Bin, PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    PLIST_ENTRY Link;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    for (Link = Bin->Head.Flink; Link != &Bin->Head; Link = Link->Flink)
    {
        PNEIGHBOR_CACHE_ENTRY Entry = CONTAINING_RECORD(Link, NEIGHBOR_CACHE_ENTRY, Link);

        ASSERT(!Entry->Removed);
        if (Entry->Interface == Interface && AddrIsEqual(&Entry->Address, Address))
            return Entry;
    }
    return NULL;
}

VOID NBReferenceNeighbor(PNEIGHBOR_CACHE_ENTRY Entry)
{
    LONG Count = InterlockedIncrement(&Entry->RefCount);
    ASSERT(Count > 1);
}

VOID NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY Entry)
{
    LONG Count = InterlockedDecrement(&Entry->RefCount);

    ASSERT(Count >= 0);
    if (!Count)
    {
        ASSERT(Entry->Removed);
        ASSERT(IsListEmpty(&Entry->Queue));
        ASSERT(!Entry->Pending);
        IPDereferenceInterface(Entry->Interface);
        ExFreePoolWithTag(Entry, NCE_TAG);
    }
}

PNEIGHBOR_CACHE_ENTRY
NBLocateNeighbor(PIP_ADDRESS Address, PIP_INTERFACE Interface)
{
    PIP4_NEIGHBORS Bin = GetBin(Interface, Address);
    PNEIGHBOR_CACHE_ENTRY Entry;
    KIRQL Irql;

    TcpipAcquireSpinLock(&Bin->Lock, &Irql);
    Entry = FindLocked(Bin, Interface, Address);
    if (Entry)
        NBReferenceNeighbor(Entry);
    TcpipReleaseSpinLock(&Bin->Lock, Irql);
    return Entry;
}

PNEIGHBOR_CACHE_ENTRY
NBAddNeighbor(PIP_INTERFACE Interface, PIP_ADDRESS Address, PVOID Mac, UINT Size, UCHAR State)
{
    PIP4_NEIGHBORS Bin = GetBin(Interface, Address);
    PNEIGHBOR_CACHE_ENTRY Entry = NULL, Fresh;
    KIRQL Irql;

    if (Size != Interface->AddressLength || Size > sizeof(Fresh->LinkAddress) ||
        Address->Type != IP_ADDRESS_V4 || !IPReferenceInterface(Interface))
        return NULL;
    Fresh = ExAllocatePoolZero(NonPagedPool, sizeof(*Fresh), NCE_TAG);
    if (!Fresh)
    {
        IPDereferenceInterface(Interface);
        return NULL;
    }
    Fresh->Interface = Interface;
    Fresh->Address = *Address;
    Fresh->LinkAddressLength = Size;
    Fresh->RefCount = 1;
    Fresh->State = State;
    Fresh->Deadline = KeQueryInterruptTime() + (ULONGLONG)Interface->ReachableTime * 10000;
    InitializeListHead(&Fresh->Queue);
    if (Mac)
        RtlCopyMemory(Fresh->LinkAddress, Mac, Size);
    else
        RtlFillMemory(Fresh->LinkAddress, Size, 0xff);
    TcpipAcquireSpinLock(&Bin->Lock, &Irql);
    if (ReadBooleanAcquire(&Interface->Registered))
    {
        Entry = FindLocked(Bin, Interface, Address);
        if (!Entry)
        {
            Entry = Fresh;
            InsertTailList(&Bin->Head, &Entry->Link);
            Fresh = NULL;
        }
        NBReferenceNeighbor(Entry);
    }
    TcpipReleaseSpinLock(&Bin->Lock, Irql);
    if (Fresh)
    {
        Fresh->Removed = TRUE;
        NBDereferenceNeighbor(Fresh);
    }
    return Entry;
}

PNEIGHBOR_CACHE_ENTRY
NBFindOrCreateNeighbor(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    PNEIGHBOR_CACHE_ENTRY Entry = NBLocateNeighbor(Address, Interface);

    if (Entry)
        return Entry;
    return NBAddNeighbor(Interface, Address, NULL, Interface->AddressLength, NUD_INCOMPLETE);
}

static VOID NTAPI
CancelResolution(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIP4_WAITING Item = Irp->Tail.Overlay.DriverContext[0];
    PNEIGHBOR_CACHE_ENTRY Entry = Item->Owner;
    PIP4_NEIGHBORS Bin;
    KIRQL Irql;

    UNREFERENCED_PARAMETER(Device);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Item->Irp == Irp);
    Irp->Tail.Overlay.DriverContext[0] = Item->SavedContext;
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    Bin = GetBin(Entry->Interface, &Entry->Address);
    KeAcquireSpinLock(&Bin->Lock, &Irql);
    if (!Item->Detached)
    {
        ASSERT(Entry->Pending > 0);
        RemoveEntryList(&Item->Link);
        --Entry->Pending;
    }
    ASSERT((Entry->Pending == 0) == IsListEmpty(&Entry->Queue));
    KeReleaseSpinLock(&Bin->Lock, Irql);
    ExFreePoolWithTag(Item, NEIGHBOR_PACKET_TAG);
    NBDereferenceNeighbor(Entry);
    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static VOID
DetachLocked(PNEIGHBOR_CACHE_ENTRY Entry, PLIST_ENTRY Queue)
{
    PLIST_ENTRY Head = &Entry->Queue;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT((Entry->Pending == 0) == IsListEmpty(Head));
    while (!IsListEmpty(Head))
    {
        PLIST_ENTRY Link = RemoveHeadList(Head);
        PIP4_WAITING Item = CONTAINING_RECORD(Link, IP4_WAITING, Link);

        ASSERT(Entry->Pending > 0);
        --Entry->Pending;
        if (!Item->Frame)
        {
            PDRIVER_CANCEL Routine;
            KIRQL Irql;

            ASSERT(Item->Owner == Entry);
            Item->Detached = TRUE;
            IoAcquireCancelSpinLock(&Irql);
            Routine = IoSetCancelRoutine(Item->Irp, NULL);
            if (Routine)
            {
                ASSERT(Routine == CancelResolution);
                Item->Irp->Tail.Overlay.DriverContext[0] = Item->SavedContext;
            }
            IoReleaseCancelSpinLock(Irql);
            if (!Routine)
                continue;
        }
        InsertTailList(Queue, Link);
    }
    ASSERT(!Entry->Pending);
}

static VOID
CompleteResolution(PIP4_WAITING Item, PIP_INTERFACE Interface, PUCHAR Mac)
{
    PIRP Irp = Item->Irp;

    ASSERT(Item->Detached);
    ASSERT(!Irp->CancelRoutine);
    NBDereferenceNeighbor(Item->Owner);
    Irp->IoStatus.Information = 0;
    Irp->IoStatus.Status = STATUS_HOST_UNREACHABLE;
    if (Interface)
    {
        ASSERT(Mac);
        ASSERT(Interface->AddressLength <= IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength);
        RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, Mac, Interface->AddressLength);
        Irp->IoStatus.Information = Interface->AddressLength;
        Irp->IoStatus.Status = STATUS_SUCCESS;
    }
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

static VOID
Finish(PLIST_ENTRY Queue, PIP_INTERFACE Interface, PUCHAR Mac)
{
    while (!IsListEmpty(Queue))
    {
        PIP4_WAITING Item = CONTAINING_RECORD(Queue->Flink, IP4_WAITING, Link);
        PNDIS_PACKET Frame = Item->Frame;

        RemoveEntryList(&Item->Link);
        if (!Frame)
        {
            CompleteResolution(Item, Interface, Mac);
            ExFreePoolWithTag(Item, NEIGHBOR_PACKET_TAG);
            continue;
        }
        ExFreePoolWithTag(Item, NEIGHBOR_PACKET_TAG);
        if (Interface)
            Interface->Transmit(Interface->Context, Frame, 0, Mac, LAN_PROTO_IPv4);
        else
            PC(Frame)->DLComplete(PC(Frame)->Context, Frame, NDIS_STATUS_HOST_UNREACHABLE);
    }
}

BOOLEAN
NBCopyLinkAddress(PNEIGHBOR_CACHE_ENTRY Entry, PUCHAR Mac)
{
    PIP4_NEIGHBORS Bin = GetBin(Entry->Interface, &Entry->Address);
    KIRQL Irql;
    BOOLEAN Ready;

    TcpipAcquireSpinLock(&Bin->Lock, &Irql);
    Ready = !Entry->Removed && Entry->State != NUD_INCOMPLETE;
    if (Ready)
        RtlCopyMemory(Mac, Entry->LinkAddress, Entry->LinkAddressLength);
    TcpipReleaseSpinLock(&Bin->Lock, Irql);
    return Ready;
}

static BOOLEAN
UpdateNeighbor(PNEIGHBOR_CACHE_ENTRY Entry, PVOID Mac, UCHAR State, BOOLEAN Configure)
{
    PIP_INTERFACE Interface = Entry->Interface;
    PIP4_NEIGHBORS Bin = GetBin(Interface, &Entry->Address);
    KIRQL Irql;
    LIST_ENTRY Queue;
    UCHAR Target[8];
    BOOLEAN Update;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Entry->LinkAddressLength <= sizeof(Target));
    InitializeListHead(&Queue);
    TcpipAcquireSpinLock(&Bin->Lock, &Irql);
    Update = !Entry->Removed && (Configure || Entry->State != NUD_PERMANENT);
    if (Update)
    {
        Entry->State = State;
        Entry->Attempts = 0;
        Entry->Deadline = KeQueryInterruptTime() + (ULONGLONG)Interface->ReachableTime * 10000;
        if (State != NUD_INCOMPLETE)
        {
            ASSERT(Mac);
            RtlCopyMemory(Entry->LinkAddress, Mac, Entry->LinkAddressLength);
            RtlCopyMemory(Target, Mac, Entry->LinkAddressLength);
            DetachLocked(Entry, &Queue);
        }
    }
    TcpipReleaseSpinLock(&Bin->Lock, Irql);
    Finish(&Queue, Interface, Target);
    return Update;
}

VOID
NBUpdateNeighbor(PNEIGHBOR_CACHE_ENTRY Entry, PVOID Mac, UCHAR State)
{
    UpdateNeighbor(Entry, Mac, State, FALSE);
}

BOOLEAN
NBConfigureNeighbor(PNEIGHBOR_CACHE_ENTRY Entry, PVOID Mac, UCHAR State)
{
    ASSERT(Mac != NULL);
    ASSERT(!State || State == NUD_PERMANENT);
    return UpdateNeighbor(Entry, Mac, State, TRUE);
}

static VOID
ProbeLocked(PNEIGHBOR_CACHE_ENTRY Entry, ULONGLONG Now)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Entry->Attempts < IP4_PROBES);
    Entry->Attempts++;
    Entry->Deadline = Now + (ULONGLONG)max(Entry->Interface->RetransmitTime, 1) * 10000;
}

NTSTATUS
NBResolveAddress(PNEIGHBOR_CACHE_ENTRY Entry, PIRP Irp)
{
    PIP_INTERFACE Interface = Entry->Interface;
    PIP4_NEIGHBORS Bin = GetBin(Interface, &Entry->Address);
    PIP4_WAITING Item;
    KIRQL Irql, CancelIrql;
    NTSTATUS Status = STATUS_INSUFFICIENT_RESOURCES;
    BOOLEAN Probe = FALSE;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Irp->AssociatedIrp.SystemBuffer || IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength < Entry->LinkAddressLength)
        return STATUS_BUFFER_TOO_SMALL;
    KeAcquireSpinLock(&Bin->Lock, &Irql);
    if (Entry->Removed || !ReadBooleanAcquire(&Interface->Registered))
        Status = STATUS_HOST_UNREACHABLE;
    else if (Entry->State != NUD_INCOMPLETE)
    {
        RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, Entry->LinkAddress, Entry->LinkAddressLength);
        Irp->IoStatus.Information = Entry->LinkAddressLength;
        Status = STATUS_SUCCESS;
    }
    else if (Entry->Pending < IP4_QUEUE_LIMIT)
    {
        Item = ExAllocatePoolZero(NonPagedPool, sizeof(*Item), NEIGHBOR_PACKET_TAG);
        if (Item)
        {
            IoAcquireCancelSpinLock(&CancelIrql);
            if (Irp->Cancel)
                Status = STATUS_CANCELLED;
            else
            {
                ASSERT(!Irp->CancelRoutine);
                NBReferenceNeighbor(Entry);
                Item->Owner = Entry;
                Item->Irp = Irp;
                Item->SavedContext = Irp->Tail.Overlay.DriverContext[0];
                Irp->Tail.Overlay.DriverContext[0] = Item;
                IoMarkIrpPending(Irp);
                IoSetCancelRoutine(Irp, CancelResolution);
                Status = STATUS_PENDING;
            }
            IoReleaseCancelSpinLock(CancelIrql);
            if (Status == STATUS_PENDING)
            {
                InsertTailList(&Entry->Queue, &Item->Link);
                ++Entry->Pending;
                if (!Entry->Attempts)
                {
                    ProbeLocked(Entry, KeQueryInterruptTime());
                    Probe = TRUE;
                }
            }
            else
                ExFreePoolWithTag(Item, NEIGHBOR_PACKET_TAG);
        }
    }
    KeReleaseSpinLock(&Bin->Lock, Irql);
    if (Probe)
        ARPTransmit(&Entry->Address, NULL, Interface);
    return Status;
}

BOOLEAN
NBQueuePacket(PNEIGHBOR_CACHE_ENTRY Entry, PNDIS_PACKET Frame, PNEIGHBOR_PACKET_COMPLETE Complete, PVOID Context)
{
    PIP_INTERFACE Interface = Entry->Interface;
    PIP4_NEIGHBORS Bin = GetBin(Interface, &Entry->Address);
    PIP4_WAITING Item;
    KIRQL Irql;
    BOOLEAN Probe = FALSE;
    UCHAR Mac[8];

    ASSERT(Complete);
    PC(Frame)->DLComplete = Complete;
    PC(Frame)->Context = Context;
    TcpipAcquireSpinLock(&Bin->Lock, &Irql);
    if (Entry->Removed || !ReadBooleanAcquire(&Interface->Registered))
    {
        TcpipReleaseSpinLock(&Bin->Lock, Irql);
        return FALSE;
    }
    if (Entry->State != NUD_INCOMPLETE)
    {
        RtlCopyMemory(Mac, Entry->LinkAddress, Entry->LinkAddressLength);
        TcpipReleaseSpinLock(&Bin->Lock, Irql);
        Interface->Transmit(Interface->Context, Frame, 0, Entry->LinkAddressLength ? Mac : NULL, LAN_PROTO_IPv4);
        return TRUE;
    }
    Item = Entry->Pending < IP4_QUEUE_LIMIT ? ExAllocatePoolWithTag(NonPagedPool, sizeof(*Item), NEIGHBOR_PACKET_TAG) : NULL;
    if (Item)
    {
        Item->Frame = Frame;
        InsertTailList(&Entry->Queue, &Item->Link);
        Entry->Pending++;
        if (!Entry->Attempts)
        {
            ProbeLocked(Entry, KeQueryInterruptTime());
            Probe = TRUE;
        }
    }
    TcpipReleaseSpinLock(&Bin->Lock, Irql);
    if (Probe)
        ARPTransmit(&Entry->Address, NULL, Interface);
    return Item != NULL;
}

static VOID
UnlinkLocked(PNEIGHBOR_CACHE_ENTRY Entry, PLIST_ENTRY Queue)
{
    ASSERT(!Entry->Removed);
    Entry->Removed = TRUE;
    RemoveEntryList(&Entry->Link);
    DetachLocked(Entry, Queue);
}

VOID NBRemoveNeighbor(PNEIGHBOR_CACHE_ENTRY Entry)
{
    PIP4_NEIGHBORS Bin = GetBin(Entry->Interface, &Entry->Address);
    KIRQL Irql;
    LIST_ENTRY Queue;
    BOOLEAN Release;

    InitializeListHead(&Queue);
    TcpipAcquireSpinLock(&Bin->Lock, &Irql);
    Release = !Entry->Removed;
    if (Release)
        UnlinkLocked(Entry, &Queue);
    TcpipReleaseSpinLock(&Bin->Lock, Irql);
    Finish(&Queue, NULL, NULL);
    if (Release)
        NBDereferenceNeighbor(Entry);
}

static VOID
Flush(PIP_INTERFACE Interface, BOOLEAN Remove)
{
    UINT i;

    for (i = 0; i < IP4_NEIGHBOR_BINS; i++)
    {
        PIP4_NEIGHBORS Bin = &Cache[i];
        LIST_ENTRY Queue, Retired;
        PLIST_ENTRY Link, Next;
        KIRQL Irql;

        InitializeListHead(&Queue);
        InitializeListHead(&Retired);
        TcpipAcquireSpinLock(&Bin->Lock, &Irql);
        for (Link = Bin->Head.Flink; Link != &Bin->Head; Link = Next)
        {
            PNEIGHBOR_CACHE_ENTRY Entry = CONTAINING_RECORD(Link, NEIGHBOR_CACHE_ENTRY, Link);

            Next = Link->Flink;
            if (Interface && Entry->Interface != Interface)
                continue;
            if (Remove)
            {
                UnlinkLocked(Entry, &Queue);
                InsertTailList(&Retired, Link);
            }
            else if (Entry->State != NUD_PERMANENT)
            {
                Entry->State = NUD_INCOMPLETE;
                Entry->Attempts = 0;
                DetachLocked(Entry, &Queue);
            }
        }
        TcpipReleaseSpinLock(&Bin->Lock, Irql);
        Finish(&Queue, NULL, NULL);
        while (!IsListEmpty(&Retired))
        {
            Link = Retired.Flink;
            RemoveEntryList(Link);
            NBDereferenceNeighbor(CONTAINING_RECORD(Link, NEIGHBOR_CACHE_ENTRY, Link));
        }
    }
}

VOID NBInvalidateNeighborsForInterface(PIP_INTERFACE Interface)
{
    Flush(Interface, FALSE);
}

VOID NBDestroyNeighborsForInterface(PIP_INTERFACE Interface)
{
    Flush(Interface, TRUE);
}

VOID NBResetNeighborTimeout(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    PIP4_NEIGHBORS Bin = GetBin(Interface, Address);
    PNEIGHBOR_CACHE_ENTRY Entry;
    KIRQL Irql;

    TcpipAcquireSpinLock(&Bin->Lock, &Irql);
    Entry = FindLocked(Bin, Interface, Address);
    if (Entry && (Entry->State == NUD_STALE || !Entry->State))
    {
        Entry->State = 0;
        Entry->Attempts = 0;
        Entry->Deadline = KeQueryInterruptTime() + (ULONGLONG)Interface->ReachableTime * 10000;
    }
    TcpipReleaseSpinLock(&Bin->Lock, Irql);
    PathConfirm(Interface, Address->Address.IPv4Address);
}

static VOID
Probe(PIP_INTERFACE Interface)
{
    ULONGLONG Now = KeQueryInterruptTime();
    UINT i;

    for (i = 0; i < IP4_NEIGHBOR_BINS; i++)
    {
        PIP4_NEIGHBORS Bin = &Cache[i];
        PLIST_ENTRY Link;
        KIRQL Irql;

        for (;;)
        {
            PNEIGHBOR_CACHE_ENTRY Work = NULL;
            LIST_ENTRY Queue;
            BOOLEAN Expire = FALSE;

            InitializeListHead(&Queue);
            TcpipAcquireSpinLock(&Bin->Lock, &Irql);
            for (Link = Bin->Head.Flink; Link != &Bin->Head; Link = Link->Flink)
            {
                PNEIGHBOR_CACHE_ENTRY Entry = CONTAINING_RECORD(Link, NEIGHBOR_CACHE_ENTRY, Link);

                if (Entry->State == NUD_PERMANENT || Entry->Deadline > Now ||
                    (Interface && (Entry->Interface != Interface || Entry->State != NUD_INCOMPLETE)))
                    continue;
                Work = Entry;
                Expire = Entry->Attempts >= IP4_PROBES || (Entry->State == NUD_INCOMPLETE && !Entry->Pending);
                if (Expire)
                    UnlinkLocked(Entry, &Queue);
                else
                {
                    if (!Entry->State)
                        Entry->State = NUD_STALE;
                    ProbeLocked(Entry, Now);
                    NBReferenceNeighbor(Entry);
                }
                break;
            }
            TcpipReleaseSpinLock(&Bin->Lock, Irql);
            if (!Work)
                break;
            if (Expire)
            {
                if (Work->Attempts >= IP4_PROBES && (Work->State != NUD_INCOMPLETE || !IsListEmpty(&Queue)))
                    PathUnreachable(Work->Interface, Work->Address.Address.IPv4Address);
                Finish(&Queue, NULL, NULL);
            }
            else
                ARPTransmit(&Work->Address, NULL, Work->Interface);
            NBDereferenceNeighbor(Work);
        }
    }
}

VOID NBFastTimeout(VOID)
{
    Probe(NULL);
}

VOID NBSolicitIncomplete(PIP_INTERFACE Interface)
{
    Probe(Interface);
}

ULONG
NBCopyNeighbors(PIP_INTERFACE Interface, PIPARP_ENTRY Table, ULONG Capacity)
{
    UINT i;
    ULONG Count = 0;

    for (i = 0; i < IP4_NEIGHBOR_BINS; i++)
    {
        PIP4_NEIGHBORS Bin = &Cache[i];
        PLIST_ENTRY Link;
        KIRQL Irql;

        TcpipAcquireSpinLock(&Bin->Lock, &Irql);
        for (Link = Bin->Head.Flink; Link != &Bin->Head; Link = Link->Flink)
        {
            PNEIGHBOR_CACHE_ENTRY Entry = CONTAINING_RECORD(Link, NEIGHBOR_CACHE_ENTRY, Link);
            PIPARP_ENTRY Row;

            if (Entry->Interface != Interface || IsInterfaceAddress(Interface, &Entry->Address))
                continue;
            Count++;
            if (Count > Capacity || !Table)
                continue;
            Row = &Table[Count - 1];
            RtlZeroMemory(Row, sizeof(*Row));
            Row->Index = Interface->Index;
            Row->LogAddr = Entry->Address.Address.IPv4Address;
            Row->AddrSize = Entry->LinkAddressLength;
            Row->Type = Entry->State == NUD_PERMANENT ? ARP_ENTRY_STATIC :
                        Entry->State == NUD_INCOMPLETE ? ARP_ENTRY_INVALID : ARP_ENTRY_DYNAMIC;
            RtlCopyMemory(Row->PhysAddr, Entry->LinkAddress, Row->AddrSize);
        }
        TcpipReleaseSpinLock(&Bin->Lock, Irql);
    }
    return Count;
}

VOID NBStartup(VOID)
{
    UINT i;

    for (i = 0; i < IP4_NEIGHBOR_BINS; i++)
    {
        KeInitializeSpinLock(&Cache[i].Lock);
        InitializeListHead(&Cache[i].Head);
    }
}

VOID NBShutdown(VOID)
{
    Flush(NULL, TRUE);
}
