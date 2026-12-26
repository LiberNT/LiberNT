/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 multicast group membership and IGMPv3 host reports
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <igmp.h>

#define IGMP_TAG 'pmgI'

#define IGMP_TYPE_QUERY              0x11
#define IGMP_TYPE_V3_REPORT          0x22
#define IGMP_RECORD_MODE_IS_EXCLUDE  2
#define IGMP_RECORD_TO_INCLUDE       3
#define IGMP_RECORD_TO_EXCLUDE       4
#define IGMP_ROBUSTNESS              2
#define IGMP_MAX_RECORDS             32

#pragma pack(push, 1)
typedef struct _IGMP_V3_RECORD
{
    UCHAR Type;
    UCHAR AuxLength;
    USHORT Sources;
    IPv4_RAW_ADDRESS Group;
} IGMP_V3_RECORD;

typedef struct _IGMP_V3_REPORT
{
    UCHAR Type;
    UCHAR Reserved;
    USHORT Checksum;
    USHORT Reserved2;
    USHORT Records;
} IGMP_V3_REPORT;

typedef struct _IGMP_QUERY
{
    UCHAR Type;
    UCHAR MaxResponse;
    USHORT Checksum;
    IPv4_RAW_ADDRESS Group;
} IGMP_QUERY;
#pragma pack(pop)

typedef struct _IGMP_GROUP
{
    LIST_ENTRY ListEntry;
    PIP_INTERFACE Interface;
    IPv4_RAW_ADDRESS Group;
    ULONG References;
    BOOLEAN Reported;
    BOOLEAN Filtered;
    BOOLEAN FilterPending;
    BOOLEAN RetryFilter;
    BOOLEAN ReportDue;
    BOOLEAN Sending;
    UCHAR PendingType;
    UCHAR PendingReports;
    BOOLEAN QueryPending;
} IGMP_GROUP, *PIGMP_GROUP;

typedef struct _IGMP_MEMBERSHIP
{
    LIST_ENTRY ListEntry;
    PVOID Owner;
    PIGMP_GROUP Entry;
    BOOLEAN Default;
} IGMP_MEMBERSHIP, *PIGMP_MEMBERSHIP;

typedef struct _IGMP_SEND
{
    PIP_INTERFACE Interface;
    ULONG FilterCount;
    ULONG FilterAdds;
    IPv4_RAW_ADDRESS Filters[IGMP_MAX_RECORDS];
    ULONG Count;
    IGMP_V3_RECORD Records[IGMP_MAX_RECORDS];
} IGMP_SEND, *PIGMP_SEND;

static LIST_ENTRY IGMPGroups;
static LIST_ENTRY IGMPMemberships;
static KSPIN_LOCK IGMPLock;
static BOOLEAN Reporting;

static VOID IGMPMulticastMac(IPv4_RAW_ADDRESS Group, PUCHAR Mac)
{
    ULONG Address = DN2H(Group);

    Mac[0] = 0x01;
    Mac[1] = 0x00;
    Mac[2] = 0x5e;
    Mac[3] = (UCHAR)((Address >> 16) & 0x7f);
    Mac[4] = (UCHAR)(Address >> 8);
    Mac[5] = (UCHAR)Address;
}

static PIGMP_GROUP FindGroupLocked(ULONG InterfaceIndex, IPv4_RAW_ADDRESS Group)
{
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&IGMPLock));
    for (Entry = IGMPGroups.Flink; Entry != &IGMPGroups; Entry = Entry->Flink)
    {
        PIGMP_GROUP Current = CONTAINING_RECORD(Entry, IGMP_GROUP, ListEntry);

        if (Current->Interface->Index == InterfaceIndex && Current->Group == Group)
            return Current;
    }
    return NULL;
}

static BOOLEAN IGMPTransmitReport(PIGMP_SEND Send)
{
    IP_PACKET Packet;
    IP_ADDRESS Destination;
    PNEIGHBOR_CACHE_ENTRY NCE;
    PIP_INTERFACE Interface;
    PIPv4_HEADER Header;
    IGMP_V3_REPORT *Report;
    UINT DataSize = sizeof(IGMP_V3_REPORT) + Send->Count * sizeof(IGMP_V3_RECORD);
    UINT HeaderSize = sizeof(IPv4_HEADER) + 4;
    PUCHAR Options;
    UINT Contiguous;
    KIRQL Irql;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Send->Count > 0);
    ASSERT(Send->Count <= IGMP_MAX_RECORDS);
    Interface = Send->Interface;
    ASSERT(Interface != NULL);
    AddrInitIPv4(&Destination, DH2N(0xe0000016));
    NCE = RouteGetMulticastRouteOnInterface(&Destination, Interface);
    if (!NCE)
        return FALSE;

    IPInitializePacket(&Packet, IP_ADDRESS_V4);
    Packet.TotalSize = HeaderSize + DataSize;
    if (!NT_SUCCESS(AllocatePacketWithBuffer(&Packet.NdisPacket, NULL, Packet.TotalSize)))
    {
        NBDereferenceNeighbor(NCE);
        return FALSE;
    }

    GetDataPtr(Packet.NdisPacket, 0, (PCHAR *)&Packet.Header, &Contiguous);
    if (!Packet.Header || Contiguous < Packet.TotalSize)
    {
        FreeNdisPacket(Packet.NdisPacket);
        NBDereferenceNeighbor(NCE);
        return FALSE;
    }
    Packet.MappedHeader = TRUE;
    Packet.HeaderSize = HeaderSize;
    Packet.Data = (PCHAR)Packet.Header + HeaderSize;
    Packet.Flags |= IP_PACKET_FLAG_RAW;
    Packet.DstAddr = Destination;
    KeAcquireSpinLock(&NetTableListLock, &Irql);
    Packet.SrcAddr = Interface->Unicast;
    KeReleaseSpinLock(&NetTableListLock, Irql);

    Header = Packet.Header;
    Header->VerIHL = 0x40 | (HeaderSize / 4);
    Header->Tos = 0;
    Header->TotalLength = WH2N((USHORT)Packet.TotalSize);
    Header->Id = (USHORT)Random();
    Header->FlagsFragOfs = 0;
    Header->Ttl = 1;
    Header->Protocol = IPPROTO_IGMP;
    Header->Checksum = 0;
    Header->SrcAddr = Packet.SrcAddr.Address.IPv4Address;
    Header->DstAddr = Destination.Address.IPv4Address;
    Options = (PUCHAR)(Header + 1);
    Options[0] = 0x94;
    Options[1] = 0x04;
    Options[2] = 0;
    Options[3] = 0;

    Report = Packet.Data;
    Report->Type = IGMP_TYPE_V3_REPORT;
    Report->Reserved = 0;
    Report->Checksum = 0;
    Report->Reserved2 = 0;
    Report->Records = WH2N((USHORT)Send->Count);
    RtlCopyMemory(Report + 1, Send->Records, Send->Count * sizeof(IGMP_V3_RECORD));
    Report->Checksum = (USHORT)IPv4Checksum(Report, DataSize, 0);

    Status = IPSendDatagram(&Packet, NCE);
    NBDereferenceNeighbor(NCE);
    return NT_SUCCESS(Status);
}

static BOOLEAN
PrepareReportLocked(PIGMP_SEND Send)
{
    PLIST_ENTRY Link, Next;

    C_ASSERT(IGMP_MAX_RECORDS <= sizeof(Send->FilterAdds) * 8);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&IGMPLock));
    ASSERT(Reporting);
    Send->Interface = NULL;
    Send->FilterCount = Send->FilterAdds = Send->Count = 0;
    for (Link = IGMPGroups.Flink; Link != &IGMPGroups; Link = Next)
    {
        PIGMP_GROUP Entry = CONTAINING_RECORD(Link, IGMP_GROUP, ListEntry);
        BOOLEAN Joined = Entry->References != 0;
        BOOLEAN Change = Joined != Entry->Reported;
        BOOLEAN Filter = Joined != Entry->Filtered && !Entry->RetryFilter;
        BOOLEAN Report = Change || (Entry->ReportDue && (Joined || Entry->PendingReports));
        IGMP_V3_RECORD *Record;

        Next = Link->Flink;
        ASSERT(!Entry->FilterPending);
        ASSERT(!Entry->Sending);
        if (!Filter && !Report)
        {
            if (!Joined && !Entry->Filtered && !Entry->PendingReports)
            {
                RemoveEntryList(Link);
                ExFreePoolWithTag(Entry, IGMP_TAG);
            }
            continue;
        }
        if (Send->Interface && Entry->Interface != Send->Interface)
            continue;
        if (!Send->Interface)
        {
            if (!ReadBooleanAcquire(&Entry->Interface->Registered) || !IPReferenceInterface(Entry->Interface))
                continue;
            Send->Interface = Entry->Interface;
        }
        if (Filter)
        {
            Entry->FilterPending = TRUE;
            if (Joined)
                Send->FilterAdds |= 1UL << Send->FilterCount;
            Send->Filters[Send->FilterCount++] = Entry->Group;
        }
        if (!Report)
        {
            if (Send->FilterCount == IGMP_MAX_RECORDS)
                break;
            continue;
        }
        Record = &Send->Records[Send->Count];
        if (Change)
        {
            Entry->Reported = Joined;
            Entry->PendingType = Joined ? IGMP_RECORD_TO_EXCLUDE : IGMP_RECORD_TO_INCLUDE;
            Entry->PendingReports = IGMP_ROBUSTNESS;
            Record->Type = Entry->PendingType;
        }
        else if (Entry->PendingReports)
        {
            Record->Type = Entry->PendingType;
        }
        else
        {
            ASSERT(Joined);
            ASSERT(Entry->QueryPending);
            Record->Type = IGMP_RECORD_MODE_IS_EXCLUDE;
        }
        Entry->Sending = TRUE;
        Entry->ReportDue = FALSE;
        Entry->QueryPending = FALSE;
        Record->AuxLength = 0;
        Record->Sources = 0;
        Record->Group = Entry->Group;
        ++Send->Count;
        if (Send->Count == IGMP_MAX_RECORDS || Send->FilterCount == IGMP_MAX_RECORDS)
            break;
    }
    ASSERT((Send->Interface == NULL) == (Send->Count == 0 && Send->FilterCount == 0));
    return Send->Interface != NULL;
}

static VOID
ProcessReports(PVOID Context)
{
    IGMP_SEND Send;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    TcpipAcquireSpinLock(&IGMPLock, &Irql);
    while (PrepareReportLocked(&Send))
    {
        PIP_INTERFACE Interface = Send.Interface;
        TcpipReleaseSpinLock(&IGMPLock, Irql);
        for (UINT i = 0; i < Send.FilterCount; ++i)
        {
            BOOLEAN Add = (Send.FilterAdds & (1UL << i)) != 0;
            NDIS_STATUS Status = NDIS_STATUS_SUCCESS;
            PIGMP_GROUP Entry;
            UCHAR Mac[6];

            if (Interface->Context && Interface->AddressLength == sizeof(Mac))
            {
                IGMPMulticastMac(Send.Filters[i], Mac);
                Status = LANUpdateMulticastList(Interface->Context, Mac, Add);
            }
            TcpipAcquireSpinLock(&IGMPLock, &Irql);
            Entry = FindGroupLocked(Interface->Index, Send.Filters[i]);
            if (Entry && Entry->Interface == Interface)
            {
                ASSERT(Entry->FilterPending);
                ASSERT(Entry->Filtered != Add);
                Entry->FilterPending = FALSE;
                Entry->RetryFilter = Status != NDIS_STATUS_SUCCESS;
                if (!Entry->RetryFilter)
                    Entry->Filtered = Add;
            }
            TcpipReleaseSpinLock(&IGMPLock, Irql);
        }
        if (Send.Count)
        {
            BOOLEAN Submitted = IGMPTransmitReport(&Send);

            TcpipAcquireSpinLock(&IGMPLock, &Irql);
            for (UINT i = 0; i < Send.Count; ++i)
            {
                const IGMP_V3_RECORD *Record = &Send.Records[i];
                PIGMP_GROUP Entry = FindGroupLocked(Interface->Index, Record->Group);

                if (!Entry || Entry->Interface != Interface)
                    continue;
                ASSERT(Entry->Sending);
                Entry->Sending = FALSE;
                if (Record->Type == IGMP_RECORD_MODE_IS_EXCLUDE)
                {
                    if (!Submitted && Entry->References)
                        Entry->QueryPending = TRUE;
                }
                else
                {
                    ASSERT(Entry->PendingType == Record->Type);
                    ASSERT(Entry->PendingReports);
                    if (Submitted)
                        --Entry->PendingReports;
                }
            }
            TcpipReleaseSpinLock(&IGMPLock, Irql);
        }
        IPDereferenceInterface(Interface);
        TcpipAcquireSpinLock(&IGMPLock, &Irql);
    }
    Reporting = FALSE;
    TcpipReleaseSpinLock(&IGMPLock, Irql);
}

static VOID
ScheduleReports(VOID)
{
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    TcpipAcquireSpinLock(&IGMPLock, &Irql);
    if (Reporting || IsListEmpty(&IGMPGroups))
    {
        TcpipReleaseSpinLock(&IGMPLock, Irql);
        return;
    }
    Reporting = TRUE;
    TcpipReleaseSpinLock(&IGMPLock, Irql);
    if (Irql == PASSIVE_LEVEL)
        ProcessReports(NULL);
    else if (!ChewCreate(ProcessReports, NULL))
    {
        TcpipAcquireSpinLock(&IGMPLock, &Irql);
        ASSERT(Reporting);
        Reporting = FALSE;
        TcpipReleaseSpinLock(&IGMPLock, Irql);
    }
}

static PIGMP_MEMBERSHIP
FindMemberLocked(PVOID Owner, ULONG Index, IPv4_RAW_ADDRESS Group, BOOLEAN Default)
{
    PIGMP_MEMBERSHIP Match = NULL;
    PLIST_ENTRY Link;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&IGMPLock));
    for (Link = IGMPMemberships.Flink; Link != &IGMPMemberships; Link = Link->Flink)
    {
        PIGMP_MEMBERSHIP Member = CONTAINING_RECORD(Link, IGMP_MEMBERSHIP, ListEntry);

        ASSERT(Member->Entry->References);
        if (Member->Owner != Owner || Member->Entry->Group != Group)
            continue;
        if (Default && Member->Default)
            return Member;
        if (Member->Entry->Interface->Index == Index)
            Match = Member;
    }
    return Match;
}

NTSTATUS
IGMPJoinGroup(PVOID Owner, PIP_INTERFACE Interface, IPv4_RAW_ADDRESS Group, BOOLEAN Default)
{
    PIGMP_MEMBERSHIP Member;
    PIGMP_GROUP Entry;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL Irql;

    ASSERT(Owner != NULL);
    ASSERT(Interface != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if ((DN2H(Group) & 0xf0000000) != 0xe0000000)
        return STATUS_INVALID_PARAMETER;
    Member = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Member), IGMP_TAG);
    if (!Member)
        return STATUS_INSUFFICIENT_RESOURCES;
    Member->Owner = Owner;
    Member->Default = Default;

    TcpipAcquireSpinLock(&IGMPLock, &Irql);
    if (!ReadBooleanAcquire(&Interface->Registered))
        Status = STATUS_INVALID_ADDRESS;
    else if (FindMemberLocked(Owner, Interface->Index, Group, Default))
        Status = STATUS_ADDRESS_ALREADY_EXISTS;
    else
    {
        Entry = FindGroupLocked(Interface->Index, Group);
        if (!Entry)
        {
            Entry = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Entry), IGMP_TAG);
            if (Entry)
            {
                RtlZeroMemory(Entry, sizeof(*Entry));
                Entry->Interface = Interface;
                Entry->Group = Group;
                InsertTailList(&IGMPGroups, &Entry->ListEntry);
            }
        }
        if (!Entry || Entry->References == MAXULONG)
            Status = STATUS_INSUFFICIENT_RESOURCES;
        else
        {
            ASSERT(Entry->Interface == Interface);
            Member->Entry = Entry;
            ++Entry->References;
            InsertTailList(&IGMPMemberships, &Member->ListEntry);
        }
    }
    TcpipReleaseSpinLock(&IGMPLock, Irql);
    if (!NT_SUCCESS(Status))
        ExFreePoolWithTag(Member, IGMP_TAG);
    else
        ScheduleReports();
    return Status;
}

static VOID
RemoveMemberLocked(PIGMP_MEMBERSHIP Member)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&IGMPLock));
    ASSERT(Member->Entry->References);
    --Member->Entry->References;
    RemoveEntryList(&Member->ListEntry);
    ExFreePoolWithTag(Member, IGMP_TAG);
}

NTSTATUS
IGMPLeaveGroup(PVOID Owner, PIP_INTERFACE Interface, IPv4_RAW_ADDRESS Group, BOOLEAN Default)
{
    PIGMP_MEMBERSHIP Member;
    KIRQL Irql;

    TcpipAcquireSpinLock(&IGMPLock, &Irql);
    Member = FindMemberLocked(Owner, Interface ? Interface->Index : 0, Group, Default);
    if (!Member || (Member->Entry->Interface != Interface && !(Default && Member->Default)))
    {
        TcpipReleaseSpinLock(&IGMPLock, Irql);
        return STATUS_INVALID_ADDRESS;
    }
    RemoveMemberLocked(Member);
    TcpipReleaseSpinLock(&IGMPLock, Irql);
    ScheduleReports();
    return STATUS_SUCCESS;
}

VOID
IGMPLeaveAllGroups(PVOID Owner)
{
    PLIST_ENTRY Link, Next;
    KIRQL Irql;
    BOOLEAN Removed = FALSE;

    ASSERT(Owner != NULL);
    TcpipAcquireSpinLock(&IGMPLock, &Irql);
    for (Link = IGMPMemberships.Flink; Link != &IGMPMemberships; Link = Next)
    {
        PIGMP_MEMBERSHIP Member = CONTAINING_RECORD(Link, IGMP_MEMBERSHIP, ListEntry);

        Next = Link->Flink;
        if (Member->Owner == Owner)
        {
            RemoveMemberLocked(Member);
            Removed = TRUE;
        }
    }
    TcpipReleaseSpinLock(&IGMPLock, Irql);
    if (Removed)
        ScheduleReports();
}

static VOID
PurgeLocked(PIP_INTERFACE Interface)
{
    PLIST_ENTRY Link, Next;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&IGMPLock));
    for (Link = IGMPMemberships.Flink; Link != &IGMPMemberships; Link = Next)
    {
        PIGMP_MEMBERSHIP Member = CONTAINING_RECORD(Link, IGMP_MEMBERSHIP, ListEntry);

        Next = Link->Flink;
        if (!Interface || Member->Entry->Interface == Interface)
            RemoveMemberLocked(Member);
    }
    for (Link = IGMPGroups.Flink; Link != &IGMPGroups; Link = Next)
    {
        PIGMP_GROUP Entry = CONTAINING_RECORD(Link, IGMP_GROUP, ListEntry);

        Next = Link->Flink;
        if (!Interface || Entry->Interface == Interface)
        {
            ASSERT(!Entry->References);
            RemoveEntryList(Link);
            ExFreePoolWithTag(Entry, IGMP_TAG);
        }
    }
}

VOID
IGMPRemoveInterface(PIP_INTERFACE Interface)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&InterfaceListLock));
    ASSERT(!ReadBooleanAcquire(&Interface->Registered));
    TcpipAcquireSpinLockAtDpcLevel(&IGMPLock);
    PurgeLocked(Interface);
    TcpipReleaseSpinLockFromDpcLevel(&IGMPLock);
}

BOOLEAN
IGMPIsMember(PVOID Owner, ULONG InterfaceIndex, IPv4_RAW_ADDRESS Group)
{
    BOOLEAN Member;
    KIRQL Irql;

    TcpipAcquireSpinLock(&IGMPLock, &Irql);
    Member = FindMemberLocked(Owner, InterfaceIndex, Group, FALSE) != NULL;
    TcpipReleaseSpinLock(&IGMPLock, Irql);
    return Member;
}

BOOLEAN
IGMPIsJoined(ULONG InterfaceIndex, IPv4_RAW_ADDRESS Group)
{
    PIGMP_GROUP Entry;
    BOOLEAN Joined;
    KIRQL Irql;

    TcpipAcquireSpinLock(&IGMPLock, &Irql);
    Entry = FindGroupLocked(InterfaceIndex, Group);
    Joined = Entry && Entry->References;
    TcpipReleaseSpinLock(&IGMPLock, Irql);
    return Joined;
}

VOID
IGMPTimeout(VOID)
{
    PLIST_ENTRY Link, Next;
    BOOLEAN Pending = FALSE;
    KIRQL Irql;

    TcpipAcquireSpinLock(&IGMPLock, &Irql);
    for (Link = IGMPGroups.Flink; Link != &IGMPGroups; Link = Next)
    {
        PIGMP_GROUP Entry = CONTAINING_RECORD(Link, IGMP_GROUP, ListEntry);

        Next = Link->Flink;
        if (Entry->Sending)
            continue;
        if (!Entry->References && !Entry->Reported && !Entry->Filtered && !Entry->FilterPending && !Entry->PendingReports)
        {
            RemoveEntryList(Link);
            ExFreePoolWithTag(Entry, IGMP_TAG);
            continue;
        }
        if (Entry->PendingReports || (Entry->QueryPending && Entry->References))
            Entry->ReportDue = TRUE;
        Entry->RetryFilter = FALSE;
        if (Entry->ReportDue || Entry->Filtered != (Entry->References != 0) || Entry->Reported != (Entry->References != 0))
            Pending = TRUE;
    }
    TcpipReleaseSpinLock(&IGMPLock, Irql);
    if (Pending)
        ScheduleReports();
}

static VOID IGMPReceive(PIP_INTERFACE Interface, PIP_PACKET IPPacket)
{
    IGMP_QUERY *Query = IPPacket->Data;
    UINT DataSize = IPPacket->TotalSize - IPPacket->HeaderSize;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (DataSize < sizeof(IGMP_QUERY) || !IPv4CorrectChecksum(IPPacket->Data, DataSize))
        return;

    RawIpReceive(Interface, IPPacket);

    if (Query->Type != IGMP_TYPE_QUERY)
        return;

    TcpipAcquireSpinLock(&IGMPLock, &OldIrql);
    for (Entry = IGMPGroups.Flink; Entry != &IGMPGroups; Entry = Entry->Flink)
    {
        PIGMP_GROUP Group = CONTAINING_RECORD(Entry, IGMP_GROUP, ListEntry);

        if (Group->Interface == Interface && Group->References &&
            (!Query->Group || Query->Group == Group->Group))
        {
            Group->QueryPending = TRUE;
        }
    }
    TcpipReleaseSpinLock(&IGMPLock, OldIrql);
}

NTSTATUS IGMPStartup(VOID)
{
    Reporting = FALSE;
    InitializeListHead(&IGMPGroups);
    InitializeListHead(&IGMPMemberships);
    KeInitializeSpinLock(&IGMPLock);
    IPRegisterProtocol(IPPROTO_IGMP, IGMPReceive);
    return STATUS_SUCCESS;
}

NTSTATUS IGMPShutdown(VOID)
{
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    IPRegisterProtocol(IPPROTO_IGMP, NULL);
    TcpipAcquireSpinLock(&IGMPLock, &Irql);
    ASSERT(!Reporting);
    PurgeLocked(NULL);
    TcpipReleaseSpinLock(&IGMPLock, Irql);
    return STATUS_SUCCESS;
}
