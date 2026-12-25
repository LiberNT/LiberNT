/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise IGMP ownership and reports during route changes and close
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "precomp.h"
#include <nldef.h>

static VOID ReleaseMembershipLock(PKSPIN_LOCK Lock, KIRQL Irql);
static PVOID AllocateMembership(POOL_TYPE Pool, SIZE_T Bytes, ULONG Tag);

#undef TcpipReleaseSpinLock
#define TcpipReleaseSpinLock ReleaseMembershipLock
#define ExAllocatePoolWithTag AllocateMembership
#include "../../../../drivers/network/tcpip/ip/network/igmp.c"
#undef ExAllocatePoolWithTag
#undef TcpipReleaseSpinLock

static PVOID CloseOwner;
static UINT FailAllocation;
static BOOLEAN PublishedWithoutGroup, SawClose;
static PIP_INTERFACE Renumber;
static UCHAR Frame[512];
static ULONG Reports, SplitSource, Filters;
static UCHAR LastRecord;

static PVOID
AllocateMembership(POOL_TYPE Pool, SIZE_T Bytes, ULONG Tag)
{
    if (FailAllocation)
    {
        --FailAllocation;
        if (!FailAllocation)
            return NULL;
    }
    return ExAllocatePoolWithTag(Pool, Bytes, Tag);
}

static VOID
ReleaseMembershipLock(PKSPIN_LOCK Lock, KIRQL Irql)
{
    PVOID Owner = NULL;

    if (Lock == &IGMPLock && !IsListEmpty(&IGMPMemberships))
    {
        PIGMP_MEMBERSHIP Member = CONTAINING_RECORD(IGMPMemberships.Flink, IGMP_MEMBERSHIP, ListEntry);
        PIGMP_GROUP Group = FindGroupLocked(Member->Entry->Interface->Index, Member->Entry->Group);

        if (!Group || !Group->References)
            PublishedWithoutGroup = TRUE;
        if (CloseOwner == Member->Owner)
        {
            Owner = CloseOwner;
            CloseOwner = NULL;
        }
    }
    KeReleaseSpinLock(Lock, Irql);
    if (Owner)
    {
        SawClose = TRUE;
        IGMPLeaveAllGroups(Owner);
    }
}

VOID IPRegisterProtocol(UINT Protocol, IP_PROTOCOL_HANDLER Handler)
{
    ASSERT(Protocol == IPPROTO_IGMP);
}

BOOLEAN RawIpReceive(PIP_INTERFACE Interface, PIP_PACKET Packet) { return FALSE; }
BOOLEAN ChewCreate(VOID (*Run)(PVOID), PVOID Context) { return FALSE; }
ULONG ChecksumCompute(PVOID Data, UINT Count, ULONG Seed) { return 0; }
ULONG ChecksumFold(ULONG Sum) { return Sum; }

NDIS_STATUS LANUpdateMulticastList(PVOID Context, const UCHAR *Address, BOOLEAN Add)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Add)
        ++Filters;
    else if (Filters)
        --Filters;
    return NDIS_STATUS_SUCCESS;
}

UINT Random(VOID)
{
    if (Renumber)
    {
        KIRQL Irql;

        KeAcquireSpinLock(&NetTableListLock, &Irql);
        Renumber->Unicast.Address.IPv4Address = DH2N(0xc000027a);
        Renumber = NULL;
        KeReleaseSpinLock(&NetTableListLock, Irql);
    }
    return 17;
}

PIP_PACKET IPInitializePacket(PIP_PACKET Packet, ULONG Type)
{
    RtlZeroMemory(Packet, sizeof(*Packet));
    return Packet;
}

NDIS_STATUS AllocatePacketWithBuffer(PNDIS_PACKET *Packet, PCHAR Data, UINT Size)
{
    if (Size > sizeof(Frame))
        return NDIS_STATUS_RESOURCES;
    *Packet = (PNDIS_PACKET)Frame;
    return NDIS_STATUS_SUCCESS;
}

VOID GetDataPtr(PNDIS_PACKET Packet, UINT Offset, PCHAR *Data, PUINT Length)
{
    ASSERT((PUCHAR)Packet == Frame);
    ASSERT(Offset == 0);
    *Data = (PCHAR)Frame;
    *Length = sizeof(Frame);
}

NTSTATUS IPSendDatagram(PIP_PACKET Packet, PNEIGHBOR_CACHE_ENTRY Neighbor)
{
    PIPv4_HEADER Header = Packet->Header;
    IGMP_V3_REPORT *Report = Packet->Data;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Report->Records != 0);
    ++Reports;
    LastRecord = ((IGMP_V3_RECORD *)(Report + 1))->Type;
    if (Header->SrcAddr != Packet->SrcAddr.Address.IPv4Address)
        ++SplitSource;
    return STATUS_SUCCESS;
}

static NTSTATUS
Membership(PADDRESS_FILE File, ULONG Option, ULONG Group, ULONG Selector)
{
    TDIObjectID Id = {0};
    ULONG Pair[2] = {Group, Selector};

    Id.toi_id = Option;
    return SetAddressFileInfo(&Id, File, Pair, sizeof(Pair));
}

static VOID
CheckDeferredMembership(PADDRESS_FILE File, PIP_INTERFACE Links, ULONG Group)
{
    PIP_INTERFACE Old = &Links[0], New = &Links[1];
    ULONG Index = Old->Index;
    ULONG SavedIndex = New->Index;
    ULONG Selector = DH2N(Index);
    NTSTATUS Join, Leave;
    KIRQL Irql;

    KeRaiseIrql(APC_LEVEL, &Irql);
    Join = Membership(File, AO_OPTION_ADD_MCAST, Group, Selector);
    Leave = Membership(File, AO_OPTION_DEL_MCAST, Group, Selector);
    KeLowerIrql(Irql);
    ok(NT_SUCCESS(Join) && NT_SUCCESS(Leave) && !Reporting, "Failed dispatch left a worker running\n");
    IGMPTimeout();
    ok(IsListEmpty(&IGMPGroups), "Cancelled join leaked after failed worker allocation\n");
    Join = Membership(File, AO_OPTION_ADD_MCAST, Group, Selector);
    ok(NT_SUCCESS(Join) && IGMPIsMember(File, Index, Group), "Add old interface %08lx\n", Join);
    if (!IPReferenceInterface(Old))
    {
        ok(FALSE, "Could not hold old interface\n");
        IGMPLeaveAllGroups(File);
        return;
    }
    KeAcquireSpinLock(&InterfaceListLock, &Irql);
    WriteBooleanRelease(&Old->Registered, FALSE);
    IGMPRemoveInterface(Old);
    New->Index = Index;
    KeReleaseSpinLock(&InterfaceListLock, Irql);
    ok(!IGMPIsJoined(Index, Group) && !IGMPIsMember(File, Index, Group), "Recycled index retained membership\n");
    Join = Membership(File, AO_OPTION_ADD_MCAST, Group, Selector);
    ok(NT_SUCCESS(Join) && IGMPIsMember(File, Index, Group), "Add new interface %08lx\n", Join);
    Leave = IGMPLeaveGroup(File, Old, Group, FALSE);
    ok(!NT_SUCCESS(Leave) && IGMPIsMember(File, Index, Group), "Stale leave removed a new owner\n");
    IPDereferenceInterface(Old);
    IGMPLeaveAllGroups(File);
    IGMPTimeout();
    New->Index = SavedIndex;
    WriteBooleanRelease(&Old->Registered, TRUE);
}

VOID
CheckMembership(PIP_INTERFACE Links, PIP_NTE Addresses)
{
    ADDRESS_FILE One = {0}, Two = {0};
    NTSTATUS Status;
    ULONG Group = DH2N(0xef010203);
    ULONG Index = Links[1].Index;
    ULONG Selector = DH2N(Index);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    One.Family = Two.Family = TDI_ADDRESS_TYPE_IP;
    Links[0].Context = &Links[0];
    Links[1].Context = &Links[1];
    Reports = SplitSource = Filters = 0;
    PublishedWithoutGroup = SawClose = FALSE;
    IGMPStartup();
    FailAllocation = 1;
    Status = Membership(&One, AO_OPTION_ADD_MCAST, Group, Selector);
    ok(Status == STATUS_INSUFFICIENT_RESOURCES && !IGMPIsJoined(Index, Group), "Owner allocation returned %08lx\n", Status);
    FailAllocation = 2;
    Status = Membership(&One, AO_OPTION_ADD_MCAST, Group, Selector);
    ok(!FailAllocation, "Group allocation fault not reached\n");
    FailAllocation = 0;
    ok(Status == STATUS_INSUFFICIENT_RESOURCES, "Group allocation returned %08lx\n", Status);
    ok(!PublishedWithoutGroup, "A failed join published a transient membership\n");
    ok(!IGMPIsMember(&One, Index, Group) && !IGMPIsJoined(Index, Group) && !Reports && !Filters,
       "Failed join retained state\n");
    Renumber = &Links[1];
    Status = Membership(&One, AO_OPTION_ADD_MCAST, Group, 0);
    ok(NT_SUCCESS(Status) && IGMPIsMember(&One, Index, Group), "Default join returned %08lx\n", Status);
    ok(Reports == 1 && Filters == 1 && !Renumber && !SplitSource, "Inconsistent IGMP report during renumbering\n");
    Links[1].Unicast = Addresses[1].Unicast;
    Renumber = NULL;
    Status = Membership(&One, AO_OPTION_ADD_MCAST, Group, Selector);
    ok(Status == STATUS_ADDRESS_ALREADY_EXISTS && Reports == 1, "Duplicate join returned %08lx\n", Status);
    Status = Membership(&Two, AO_OPTION_ADD_MCAST, Group, Selector);
    ok(NT_SUCCESS(Status) && Reports == 1 && Filters == 1, "Second owner returned %08lx\n", Status);
    Addresses[0].DadState = IpDadStatePreferred;
    Status = Membership(&One, AO_OPTION_DEL_MCAST, Group, 0);
    ok(NT_SUCCESS(Status) && !IGMPIsMember(&One, Index, Group), "Drop after metric change returned %08lx\n", Status);
    ok(IGMPIsMember(&Two, Index, Group) && IGMPIsJoined(Index, Group) && Filters == 1, "Peer membership lost\n");
    IGMPLeaveAllGroups(&One);
    IGMPLeaveAllGroups(&Two);
    ok(!IGMPIsJoined(Index, Group) && !Filters, "Leave report still counts as a membership\n");
    IGMPTimeout();
    ok(!IGMPIsJoined(Index, Group), "Final report retained a listener\n");
    PublishedWithoutGroup = FALSE;
    CloseOwner = &One;
    Status = Membership(&One, AO_OPTION_ADD_MCAST, Group, Selector);
    CloseOwner = NULL;
    ok(NT_SUCCESS(Status) && SawClose && !PublishedWithoutGroup, "Owner and group published separately\n");
    IGMPTimeout();
    ok(!IGMPIsMember(&One, Index, Group) && !IGMPIsJoined(Index, Group), "Close during join left an orphan group\n");
    ok(!Filters && LastRecord != IGMP_RECORD_TO_EXCLUDE, "Close left a multicast filter or stale join report\n");
    CheckDeferredMembership(&Two, Links, Group);
    Status = Membership(&Two, AO_OPTION_ADD_MCAST, DH2N(0xef010204), Selector);
    ok(NT_SUCCESS(Status), "Shutdown fixture join %08lx\n", Status);
    IGMPLeaveAllGroups(&Two);
    IGMPTimeout();
    Reports = 0;
    for (UINT i = 0; i < 33; ++i)
    {
        Status = Membership(&Two, AO_OPTION_ADD_MCAST, DH2N(0xef010210 + i), Selector);
        if (!NT_SUCCESS(Status))
            break;
    }
    ok(Reports == 33, "Missing first reports %lu\n", Reports);
    Reports = 0;
    IGMPTimeout();
    ok(Reports == 2, "Expected two packets for 33 repeat records, got %lu\n", Reports);
    IGMPLeaveAllGroups(&Two);
    IGMPShutdown();
    ok(IsListEmpty(&IGMPMemberships) && IsListEmpty(&IGMPGroups), "Pending records retained at shutdown\n");
    for (UINT i = 0; i < 2; ++i)
    {
        NBDestroyNeighborsForInterface(&Links[i]);
        Links[i].Context = NULL;
    }
}
