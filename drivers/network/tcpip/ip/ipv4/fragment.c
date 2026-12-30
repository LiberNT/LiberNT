/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 reassembly with per-interface keys and bounded fragment storage
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define IP4_FRAGMENT_BUCKETS 64
#define IP4_PENDING_LIMIT 32
#define IP4_FRAGMENT_TTL (IP4_REASSEMBLY_SECONDS * 10000000ULL)

typedef struct _IP4_PIECE
{
    LIST_ENTRY Link;
    UINT Start;
    UINT End;
    UCHAR Bytes[ANYSIZE_ARRAY];
} IP4_PIECE, *PIP4_PIECE;

typedef struct _IP4_ASSEMBLY
{
    LIST_ENTRY Link;
    LIST_ENTRY Pieces;
    PLIST_ENTRY Contiguous;
    PIP_INTERFACE Interface;
    ULONG Source;
    ULONG Destination;
    UCHAR Protocol;
    USHORT Id;
    UINT Pending;
    UINT Prefix;
    UINT End;
    UINT Largest;
    UINT HeaderSize;
    ULONGLONG Deadline;
    ULONG Header[IPv4_MAX_HEADER_SIZE / sizeof(ULONG)];
} IP4_ASSEMBLY, *PIP4_ASSEMBLY;

typedef struct _IP4_BIN
{
    LIST_ENTRY Head;
    KSPIN_LOCK Lock;
} IP4_BIN;

static IP4_BIN Bins[IP4_FRAGMENT_BUCKETS];
static volatile LONG64 Used;
static LONG64 Budget;

static PVOID
Reserve(UINT Size)
{
    LONG64 Old, New;
    PVOID Buffer;

    Old = InterlockedCompareExchange64(&Used, 0, 0);
    do
    {
        ASSERT(Old >= 0);
        if (Size > Budget - Old)
            return NULL;
        New = Old + Size;
        Old = InterlockedCompareExchange64(&Used, New, Old);
    } while (Old != New - Size);
    Buffer = ExAllocatePoolWithTag(NonPagedPool, Size, DATAGRAM_REASSEMBLY_TAG);
    if (!Buffer)
    {
        Old = InterlockedExchangeAdd64(&Used, -(LONG64)Size);
        ASSERT(Old >= Size);
    }
    return Buffer;
}

static VOID
Release(PVOID Buffer, UINT Size)
{
    LONG64 Old;

    ExFreePoolWithTag(Buffer, DATAGRAM_REASSEMBLY_TAG);
    Old = InterlockedExchangeAdd64(&Used, -(LONG64)Size);
    ASSERT(Old >= Size);
}

static VOID
Destroy(PIP4_ASSEMBLY Entry)
{
    while (!IsListEmpty(&Entry->Pieces))
    {
        PIP4_PIECE Piece = CONTAINING_RECORD(Entry->Pieces.Flink, IP4_PIECE, Link);

        RemoveEntryList(&Piece->Link);
        Release(Piece, sizeof(*Piece) + Piece->End - Piece->Start);
    }
    Release(Entry, sizeof(*Entry));
}

VOID
Ip4StartReassembly(ULONGLONG Limit)
{
    UINT i;

    ASSERT(Used == 0);
    Budget = (LONG64)Limit;
    for (i = 0; i < IP4_FRAGMENT_BUCKETS; i++)
    {
        InitializeListHead(&Bins[i].Head);
        KeInitializeSpinLock(&Bins[i].Lock);
    }
}

static VOID
Sweep(PIP_INTERFACE Interface, BOOLEAN Age)
{
    ULONGLONG Now = KeQueryInterruptTime();
    UINT i;

    for (i = 0; i < IP4_FRAGMENT_BUCKETS; i++)
    {
        IP4_BIN *Bin = &Bins[i];
        PLIST_ENTRY Link, Next;
        LIST_ENTRY Retired;
        KIRQL Irql;

        InitializeListHead(&Retired);
        TcpipAcquireSpinLock(&Bin->Lock, &Irql);
        for (Link = Bin->Head.Flink; Link != &Bin->Head; Link = Next)
        {
            PIP4_ASSEMBLY Entry = CONTAINING_RECORD(Link, IP4_ASSEMBLY, Link);

            Next = Link->Flink;
            if ((Interface && Entry->Interface != Interface) || (Age && Entry->Deadline > Now))
                continue;
            if (Age)
                TCPIP_STATS_INC(IPSnmpStats.ipsi_reasmfails);
            RemoveEntryList(Link);
            InsertTailList(&Retired, Link);
        }
        TcpipReleaseSpinLock(&Bin->Lock, Irql);
        while (!IsListEmpty(&Retired))
        {
            Link = Retired.Flink;
            RemoveEntryList(Link);
            Destroy(CONTAINING_RECORD(Link, IP4_ASSEMBLY, Link));
        }
    }
}

VOID Ip4FlushReassembly(PIP_INTERFACE Interface)
{
    Sweep(Interface, FALSE);
}

VOID IPDatagramReassemblyTimeout(VOID)
{
    Sweep(NULL, TRUE);
}

static BOOLEAN
Assemble(PIP4_ASSEMBLY Entry, PIP_PACKET Packet)
{
    UINT Size = Entry->HeaderSize + Entry->End;
    PUCHAR Buffer;
    PIPv4_HEADER Header;
    PLIST_ENTRY Link;

    ASSERT(Entry->HeaderSize >= sizeof(IPv4_HEADER));
    ASSERT(Size <= 65535);
    ASSERT(Entry->Prefix == Entry->End);
    ASSERT(Entry->Pending == 0);
    Buffer = ExAllocatePoolWithTag(NonPagedPool, Size, PACKET_BUFFER_TAG);
    if (!Buffer)
        return FALSE;
    RtlCopyMemory(Buffer, Entry->Header, Entry->HeaderSize);
    for (Link = Entry->Pieces.Flink; Link != &Entry->Pieces; Link = Link->Flink)
    {
        PIP4_PIECE Piece = CONTAINING_RECORD(Link, IP4_PIECE, Link);

        ASSERT(Piece->End <= Entry->End);
        RtlCopyMemory(Buffer + Entry->HeaderSize + Piece->Start, Piece->Bytes, Piece->End - Piece->Start);
    }
    Header = (PIPv4_HEADER)Buffer;
    Header->FlagsFragOfs = 0;
    Header->TotalLength = WH2N((USHORT)Size);
    Header->Checksum = 0;
    Header->Checksum = (USHORT)IPv4Checksum(Buffer, Entry->HeaderSize, 0);
    if (!Packet->MappedHeader)
        ExFreePoolWithTag(Packet->Header, PACKET_BUFFER_TAG);
    Packet->Header = Buffer;
    Packet->MappedHeader = FALSE;
    Packet->HeaderSize = Entry->HeaderSize;
    Packet->Data = Buffer + Entry->HeaderSize;
    Packet->Position = Entry->HeaderSize;
    Packet->TotalSize = Size;
    Packet->LargestFragment = Entry->Largest;
    return TRUE;
}

static BOOLEAN
InsertPiece(PIP4_ASSEMBLY Entry, PIP_PACKET Packet, UINT Start, UINT End, BOOLEAN More)
{
    PLIST_ENTRY Head = &Entry->Pieces, Link = Entry->Contiguous->Flink;
    UINT Length = End - Start;
    PIP4_PIECE Piece;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Entry->Pending <= IP4_PENDING_LIMIT);
    if (Entry->End && (End > Entry->End || (!More && Entry->End != End)))
        return FALSE;
    if (!More && !IsListEmpty(Head) && CONTAINING_RECORD(Head->Blink, IP4_PIECE, Link)->End >= End)
        return Entry->End == End && Start >= CONTAINING_RECORD(Head->Blink, IP4_PIECE, Link)->Start;
    if (End <= Entry->Prefix)
        return More;
    if (Start < Entry->Prefix)
        return FALSE;
    while (Link != Head)
    {
        PIP4_PIECE Next = CONTAINING_RECORD(Link, IP4_PIECE, Link);

        if (End <= Next->Start)
            break;
        if (Start < Next->End)
            return Start >= Next->Start && End <= Next->End && More;
        Link = Link->Flink;
    }
    if (Start != Entry->Prefix && Entry->Pending == IP4_PENDING_LIMIT)
        return FALSE;
    if (!Start)
    {
        Entry->HeaderSize = Packet->HeaderSize;
        RtlCopyMemory(Entry->Header, Packet->Header, Entry->HeaderSize);
    }
    if (!More)
        Entry->End = End;
    if (Entry->HeaderSize + max(End, Entry->End) > 65535)
        return FALSE;
    Piece = Reserve(sizeof(*Piece) + Length);
    if (!Piece)
        return FALSE;
    Piece->Start = Start;
    Piece->End = End;
    RtlCopyMemory(Piece->Bytes, Packet->Data, Length);
    InsertTailList(Link, &Piece->Link);
    Entry->Largest = max(Entry->Largest, Packet->TotalSize);
    Entry->Pending++;
    while (Entry->Contiguous->Flink != Head)
    {
        Piece = CONTAINING_RECORD(Entry->Contiguous->Flink, IP4_PIECE, Link);
        if (Piece->Start != Entry->Prefix)
            break;
        Entry->Prefix = Piece->End;
        Entry->Contiguous = &Piece->Link;
        ASSERT(Entry->Pending);
        Entry->Pending--;
    }
    return TRUE;
}

BOOLEAN
Ip4Reassemble(PIP_INTERFACE Interface, PIP_PACKET Packet)
{
    PIPv4_HEADER Header = Packet->Header;
    USHORT Flags = WN2H(Header->FlagsFragOfs);
    UINT Start = (Flags & IPv4_FRAGOFS_MASK) * 8;
    UINT Length = Packet->TotalSize - Packet->HeaderSize;
    BOOLEAN More = !!(Flags & IPv4_MF_MASK);
    BOOLEAN Complete = FALSE;
    ULONG Hash = Header->SrcAddr ^ Header->DstAddr ^ Header->Id ^ Interface->Index;
    IP4_BIN *Bin = &Bins[(Hash ^ (Hash >> 8) ^ (Hash >> 16) ^ (Hash >> 24)) % IP4_FRAGMENT_BUCKETS];
    PIP4_ASSEMBLY Entry = NULL;
    PLIST_ENTRY Link;
    KIRQL Irql;

    if (!Length || (More && (Length & 7)) || Start + Length > 65535 - sizeof(IPv4_HEADER))
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_reasmfails);
        return FALSE;
    }
    TcpipAcquireSpinLock(&Bin->Lock, &Irql);
    if (!ReadBooleanAcquire(&Interface->Registered))
        goto Done;
    for (Link = Bin->Head.Flink; Link != &Bin->Head; Link = Link->Flink)
    {
        PIP4_ASSEMBLY Current = CONTAINING_RECORD(Link, IP4_ASSEMBLY, Link);

        if (Current->Interface == Interface && Current->Source == Header->SrcAddr &&
            Current->Destination == Header->DstAddr && Current->Id == Header->Id &&
            Current->Protocol == Header->Protocol)
        {
            Entry = Current;
            break;
        }
    }
    if (!Entry)
    {
        Entry = Reserve(sizeof(*Entry));
        if (!Entry)
            goto Done;
        RtlZeroMemory(Entry, sizeof(*Entry));
        Entry->Source = Header->SrcAddr;
        Entry->Destination = Header->DstAddr;
        Entry->Protocol = Header->Protocol;
        Entry->Interface = Interface;
        Entry->Id = Header->Id;
        Entry->Deadline = KeQueryInterruptTime() + IP4_FRAGMENT_TTL;
        InitializeListHead(&Entry->Pieces);
        Entry->Contiguous = &Entry->Pieces;
        InsertTailList(&Bin->Head, &Entry->Link);
    }
    if (InsertPiece(Entry, Packet, Start, Start + Length, More))
    {
        if (!Entry->End || Entry->End != Entry->Prefix)
        {
            Entry = NULL;
            goto Done;
        }
        Complete = TRUE;
    }
    RemoveEntryList(&Entry->Link);
Done:
    TcpipReleaseSpinLock(&Bin->Lock, Irql);
    if (Entry)
    {
        if (Complete)
            Complete = Assemble(Entry, Packet);
        Destroy(Entry);
    }
    if (Complete)
        TCPIP_STATS_INC(IPSnmpStats.ipsi_reasmoks);
    return Complete;
}
