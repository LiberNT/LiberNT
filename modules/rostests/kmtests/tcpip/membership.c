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

static PVOID CloseOwner, CloseDuringRequest;
static BOOLEAN AcceptWork;
static VOID (*Deferred)(PVOID);
static UINT FailAllocation;
static BOOLEAN PublishedWithoutGroup, SawClose;
static PIP_INTERFACE Renumber;
static UCHAR Frame[512];
static ULONG Reports, SplitSource, Filters[2];
static UCHAR LastRecord;
static LAN_ADAPTER Adapters[2];
static BOOLEAN RejectFilter;
static UINT FilterRequests, FailFrames, FailSends;
static BOOLEAN TruncateFrame, ReleasedShortFrame;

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
BOOLEAN ChewCreate(VOID (*Run)(PVOID), PVOID Context)
{
    ASSERT(Context == NULL);
    ASSERT(Deferred == NULL);
    if (!AcceptWork)
        return FALSE;
    Deferred = Run;
    return TRUE;
}
ULONG ChecksumCompute(PVOID Data, UINT Count, ULONG Seed) { return 0; }
ULONG ChecksumFold(ULONG Sum) { return Sum; }

NDIS_STATUS NDISCall(PLAN_ADAPTER Adapter, NDIS_REQUEST_TYPE Type, NDIS_OID Oid, PVOID Data, UINT Length)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KeTestSpinLock(&Adapter->Lock));
    ASSERT(Type == NdisRequestSetInformation);
    ASSERT(Oid == OID_802_3_MULTICAST_LIST);
    ASSERT(Length % IEEE_802_ADDR_LENGTH == 0);
    ASSERT(Length <= sizeof(Adapter->MulticastList));
    ++FilterRequests;
    if (CloseDuringRequest)
    {
        PVOID Owner = CloseDuringRequest;

        CloseDuringRequest = NULL;
        IGMPLeaveAllGroups(Owner);
    }
    if (RejectFilter)
    {
        RejectFilter = FALSE;
        return NDIS_STATUS_RESOURCES;
    }
    ASSERT(Adapter == &Adapters[0] || Adapter == &Adapters[1]);
    Filters[Adapter - Adapters] = Length / IEEE_802_ADDR_LENGTH;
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
    if (FailFrames)
    {
        --FailFrames;
        return NDIS_STATUS_RESOURCES;
    }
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
    *Length = TruncateFrame ? 1 : sizeof(Frame);
    TruncateFrame = FALSE;
}

VOID FreeNdisPacket(PNDIS_PACKET Packet)
{
    ASSERT((PUCHAR)Packet == Frame);
    ReleasedShortFrame = TRUE;
}

NTSTATUS IPSendDatagram(PIP_PACKET Packet, PNEIGHBOR_CACHE_ENTRY Neighbor)
{
    PIPv4_HEADER Header = Packet->Header;
    IGMP_V3_REPORT *Report = Packet->Data;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Report->Records != 0);
    if (FailSends)
    {
        --FailSends;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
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
CheckFilters(PADDRESS_FILE File, PLAN_ADAPTER Adapter, ULONG Index, ULONG Group)
{
    NTSTATUS Status;
    ULONG Selector = DH2N(Index);
    ULONG Alias = DH2N(DN2H(Group) ^ 0x00800000);

    RejectFilter = TRUE;
    FilterRequests = 0;
    Status = Membership(File, AO_OPTION_ADD_MCAST, Group, Selector);
    ok(NT_SUCCESS(Status) && IGMPIsMember(File, Index, Group), "Add with rejected OID returned %08lx\n", Status);
    ok(FilterRequests == 1 && !Filters[1] && !Adapter->MulticastCount, "Rejected add committed a MAC filter\n");
    IGMPTimeout();
    ok(FilterRequests == 2 && Filters[1] == 1 && Adapter->MulticastCount == 1 && Adapter->MulticastRefs[0] == 1,
       "Failed filter was not retried exactly once\n");
    Status = Membership(File, AO_OPTION_ADD_MCAST, Alias, Selector);
    ok(NT_SUCCESS(Status) && Adapter->MulticastCount == 1 && Adapter->MulticastRefs[0] == 2,
       "Two groups did not share the MAC filter\n");
    Status = Membership(File, AO_OPTION_DEL_MCAST, Group, Selector);
    ok(NT_SUCCESS(Status) && IGMPIsMember(File, Index, Alias) && Adapter->MulticastRefs[0] == 1,
       "Dropping one group affected its MAC alias\n");
    RejectFilter = TRUE;
    Status = Membership(File, AO_OPTION_DEL_MCAST, Alias, Selector);
    ok(NT_SUCCESS(Status) && !IGMPIsJoined(Index, Alias), "Drop with rejected OID returned %08lx\n", Status);
    ok(Adapter->MulticastCount == 1 && Adapter->MulticastRefs[0] == 1, "Rejected delete lost the filter reference\n");
    IGMPTimeout();
    ok(FilterRequests == 4 && !Filters[1] && !Adapter->MulticastCount, "Failed filter delete was not retried\n");
    IGMPTimeout();
    ok(IsListEmpty(&IGMPGroups), "Deferred filter retained a retired group\n");
    CloseDuringRequest = File;
    FilterRequests = 0;
    Status = Membership(File, AO_OPTION_ADD_MCAST, Group, Selector);
    ok(NT_SUCCESS(Status) && !CloseDuringRequest && !IGMPIsMember(File, Index, Group), "Close during filter install lost\n");
    ok(FilterRequests == 2 && !Filters[1] && !Adapter->MulticastCount, "Close left a stale hardware filter\n");
    CloseDuringRequest = NULL;
    IGMPTimeout();
}

static VOID
CheckReportRetry(PADDRESS_FILE File, ULONG Index, ULONG Group)
{
    NTSTATUS Status;

    Reports = 0;
    ReleasedShortFrame = FALSE;
    TruncateFrame = TRUE;
    Status = Membership(File, AO_OPTION_ADD_MCAST, Group, DH2N(Index));
    ok(NT_SUCCESS(Status) && !TruncateFrame && ReleasedShortFrame && !Reports, "Short frame was not released\n");
    TruncateFrame = FALSE;
    IGMPLeaveAllGroups(File);
    IGMPTimeout();
    Reports = 0;
    FailFrames = 2;
    Status = Membership(File, AO_OPTION_ADD_MCAST, Group, DH2N(Index));
    ok(NT_SUCCESS(Status) && FailFrames == 1 && !Reports, "Missing first allocation failure\n");
    IGMPTimeout();
    ok(!FailFrames && !Reports && IGMPIsMember(File, Index, Group), "Second failed allocation lost ownership\n");
    IGMPTimeout();
    IGMPTimeout();
    IGMPTimeout();
    ok(Reports == IGMP_ROBUSTNESS && LastRecord == IGMP_RECORD_TO_EXCLUDE, "Only %lu join reports reached IP\n", Reports);
    Reports = 0;
    FailSends = 1;
    IGMPLeaveAllGroups(File);
    ok(!FailSends && !Reports && !IGMPIsJoined(Index, Group), "Failed send changed membership\n");
    IGMPTimeout();
    IGMPTimeout();
    IGMPTimeout();
    ok(Reports == IGMP_ROBUSTNESS && LastRecord == IGMP_RECORD_TO_INCLUDE, "Only %lu leave reports reached IP\n", Reports);
    ok(IsListEmpty(&IGMPGroups) && !Filters[1], "Leave retries retained a group or filter\n");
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
    AcceptWork = TRUE;
    KeRaiseIrql(APC_LEVEL, &Irql);
    Join = Membership(File, AO_OPTION_ADD_MCAST, Group, Selector);
    KeLowerIrql(Irql);
    AcceptWork = FALSE;
    ok(NT_SUCCESS(Join) && Reporting && Deferred && !Filters[1], "Expected one queued report\n");
    IGMPLeaveAllGroups(File);
    if (Deferred)
    {
        VOID (*Run)(PVOID) = Deferred;

        Deferred = NULL;
        Run(NULL);
    }
    ok(!Reporting && !Filters[1] && IsListEmpty(&IGMPGroups), "Queued report resurrected a membership\n");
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
    ok(Filters[0] == 1 && Adapters[0].MulticastCount == 1 && Adapters[0].MulticastRefs[0] == 1,
       "Unexpected filter count on retired adapter\n");
    ok(Filters[1] == 1 && Adapters[1].MulticastCount == 1 && Adapters[1].MulticastRefs[0] == 1,
       "Replacement adapter lost its filter\n");
    IPDereferenceInterface(Old);
    NBDestroyNeighborsForInterface(Old);
    Old->Context = NULL;
    IGMPLeaveAllGroups(File);
    IGMPTimeout();
    ok(!Filters[1] && !Adapters[1].MulticastCount && !Old->Context,
       "Replacement adapter still has a filter after close\n");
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
    RtlZeroMemory(Adapters, sizeof(Adapters));
    for (UINT i = 0; i < RTL_NUMBER_OF(Adapters); ++i)
    {
        KeInitializeSpinLock(&Adapters[i].Lock);
        Adapters[i].Media = NdisMedium802_3;
        Links[i].Context = &Adapters[i];
    }
    Reports = SplitSource = Filters[0] = Filters[1] = 0;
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
    ok(!IGMPIsMember(&One, Index, Group) && !IGMPIsJoined(Index, Group) && !Reports && !Filters[1],
       "Failed join retained state\n");
    Renumber = &Links[1];
    Status = Membership(&One, AO_OPTION_ADD_MCAST, Group, 0);
    ok(NT_SUCCESS(Status) && IGMPIsMember(&One, Index, Group), "Default join returned %08lx\n", Status);
    ok(Reports == 1 && Filters[1] == 1 && !Renumber && !SplitSource, "Inconsistent IGMP report during renumbering\n");
    Links[1].Unicast = Addresses[1].Unicast;
    Renumber = NULL;
    Status = Membership(&One, AO_OPTION_ADD_MCAST, Group, Selector);
    ok(Status == STATUS_ADDRESS_ALREADY_EXISTS && Reports == 1, "Duplicate join returned %08lx\n", Status);
    Status = Membership(&Two, AO_OPTION_ADD_MCAST, Group, Selector);
    ok(NT_SUCCESS(Status) && Reports == 1 && Filters[1] == 1, "Second owner returned %08lx\n", Status);
    Addresses[0].DadState = IpDadStatePreferred;
    Status = Membership(&One, AO_OPTION_DEL_MCAST, Group, 0);
    ok(NT_SUCCESS(Status) && !IGMPIsMember(&One, Index, Group), "Drop after metric change returned %08lx\n", Status);
    ok(IGMPIsMember(&Two, Index, Group) && IGMPIsJoined(Index, Group) && Filters[1] == 1, "Peer membership lost\n");
    IGMPLeaveAllGroups(&One);
    IGMPLeaveAllGroups(&Two);
    ok(!IGMPIsJoined(Index, Group) && !Filters[1], "Leave report still counts as a membership\n");
    IGMPTimeout();
    ok(!IGMPIsJoined(Index, Group), "Final report retained a listener\n");
    PublishedWithoutGroup = FALSE;
    CloseOwner = &One;
    Status = Membership(&One, AO_OPTION_ADD_MCAST, Group, Selector);
    CloseOwner = NULL;
    ok(NT_SUCCESS(Status) && SawClose && !PublishedWithoutGroup, "Owner and group published separately\n");
    IGMPTimeout();
    ok(!IGMPIsMember(&One, Index, Group) && !IGMPIsJoined(Index, Group), "Close during join left an orphan group\n");
    ok(!Filters[1] && LastRecord != IGMP_RECORD_TO_EXCLUDE, "Close left a multicast filter or stale join report\n");
    CheckFilters(&Two, &Adapters[1], Index, Group);
    CheckReportRetry(&Two, Index, Group);
    CheckDeferredMembership(&Two, Links, Group);
    Status = Membership(&Two, AO_OPTION_ADD_MCAST, DH2N(0xef010204), Selector);
    ok(NT_SUCCESS(Status), "Shutdown fixture join %08lx\n", Status);
    IGMPLeaveAllGroups(&Two);
    IGMPTimeout();
    Reports = 0;
    for (UINT i = 0; i < 33; ++i)
    {
        Status = Membership(&Two, AO_OPTION_ADD_MCAST, DH2N(i == 32 ? 0xef810210 : 0xef010210 + i), Selector);
        if (!NT_SUCCESS(Status))
            break;
    }
    ok(Reports == 33, "Missing first reports %lu\n", Reports);
    ok(Adapters[1].MulticastCount == LAN_MAX_MULTICAST && Adapters[1].MulticastRefs[0] == 2,
       "Shared MAC address was charged twice at filter capacity\n");
    Reports = 0;
    IGMPTimeout();
    ok(Reports == 2, "Expected two packets for 33 repeat records, got %lu\n", Reports);
    IGMPLeaveAllGroups(&Two);
    ok(!Adapters[1].MulticastCount && !Filters[1], "Adapter still has filters after bulk leave\n");
    IGMPShutdown();
    ok(IsListEmpty(&IGMPMemberships) && IsListEmpty(&IGMPGroups), "Pending records retained at shutdown\n");
    for (UINT i = 0; i < 2; ++i)
    {
        NBDestroyNeighborsForInterface(&Links[i]);
        Links[i].Context = NULL;
    }
}
