/*
 * PROJECT:     LiberNT Linux Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Linux netlink sockets for routing, generic netlink and uevents
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lxcore.h"
#include <tdiinfo.h>
#include <tcpioctl.h>
#include <ipifcons.h>
#include <nldef.h>
#include <libernt/tcpip_undoc.h>

#define NDEBUG
#include <debug.h>

#define LX_NETLINK_ROUTE            0
#define LX_NETLINK_SOCK_DIAG        4
#define LX_NETLINK_KOBJECT_UEVENT   15
#define LX_NETLINK_GENERIC          16

#define LX_SOL_NETLINK              270
#define LX_SO_ATTACH_FILTER         26
#define LX_SO_DETACH_FILTER         27
#define LX_SO_LOCK_FILTER           44
#define LX_SO_ATTACH_BPF            50

#define LX_NETLINK_ADD_MEMBERSHIP   1
#define LX_NETLINK_DROP_MEMBERSHIP  2
#define LX_NETLINK_PKTINFO          3
#define LX_NETLINK_BROADCAST_ERROR  4
#define LX_NETLINK_NO_ENOBUFS       5
#define LX_NETLINK_LISTEN_ALL_NSID  8
#define LX_NETLINK_LIST_MEMBERSHIPS 9
#define LX_NETLINK_CAP_ACK          10
#define LX_NETLINK_EXT_ACK          11
#define LX_NETLINK_GET_STRICT_CHK   12

#define LX_NLM_F_REQUEST            0x01
#define LX_NLM_F_MULTI              0x02
#define LX_NLM_F_ACK                0x04
#define LX_NLM_F_DUMP               0x300
#define LX_NLM_F_EXCL               0x200
#define LX_NLM_F_CREATE             0x400

#define LX_NLMSG_ERROR              2
#define LX_NLMSG_DONE               3
#define LX_NLMSG_MIN_TYPE           0x10

#define LX_RTM_NEWLINK              16
#define LX_RTM_GETLINK              18
#define LX_RTM_SETLINK              19
#define LX_RTM_NEWADDR              20
#define LX_RTM_GETADDR              22
#define LX_RTM_NEWROUTE             24
#define LX_RTM_GETROUTE             26
#define LX_RTM_MAX                  123

#define LX_GENL_ID_CTRL             0x10
#define LX_GENL_ID_MPTCP            (LX_GENL_ID_CTRL + 3)
#define LX_MPTCP_PM_ADD_ADDR        1
#define LX_MPTCP_PM_DEL_ADDR        2
#define LX_MPTCP_PM_GET_ADDR        3
#define LX_MPTCP_PM_FLUSH_ADDRS     4
#define LX_MPTCP_PM_SET_FLAGS       7
#define LX_MPTCP_PM_ADDR            1
#define LX_MPTCP_PM_TOKEN           4
#define LX_MPTCP_PM_LOCAL_ID        5
#define LX_MPTCP_PM_REMOTE          6
#define LX_MPTCP_ADDR_FAMILY        1
#define LX_MPTCP_ADDR_ID            2
#define LX_MPTCP_ADDR_V4            3
#define LX_MPTCP_ADDR_V6            4
#define LX_MPTCP_ADDR_PORT          5
#define LX_MPTCP_ADDR_FLAGS         6
#define LX_MPTCP_ADDR_IFINDEX       7
#define LX_NLA_F_NESTED             0x8000
#define LX_CTRL_ATTR_MCAST_GROUPS   7
#define LX_CTRL_GRP_NAME            1
#define LX_CTRL_GRP_ID              2
#define LX_MPTCP_EVENT_GROUP        1
#define LX_MPTCP_EVENT_MASK         (1UL << (LX_MPTCP_EVENT_GROUP - 1))
#define LX_MPTCP_TOKEN              1
#define LX_MPTCP_FAMILY             2
#define LX_MPTCP_LOCAL_ID           3
#define LX_MPTCP_REMOTE_ID          4
#define LX_MPTCP_SOURCE4            5
#define LX_MPTCP_SOURCE6            6
#define LX_MPTCP_DEST4              7
#define LX_MPTCP_DEST6              8
#define LX_MPTCP_SPORT              9
#define LX_MPTCP_DPORT              10
#define LX_MPTCP_BACKUP             11
#define LX_MPTCP_IFINDEX            15
#define LX_MPTCP_SERVER             18
#define LX_MPTCP_PM_SET_LIMITS      5
#define LX_MPTCP_PM_GET_LIMITS      6
#define LX_MPTCP_PM_RCV_ADD_ADDRS   2
#define LX_MPTCP_PM_SUBFLOWS        3
#define LX_CTRL_CMD_NEWFAMILY       1
#define LX_CTRL_CMD_GETFAMILY       3
#define LX_CTRL_ATTR_FAMILY_ID      1
#define LX_CTRL_ATTR_FAMILY_NAME    2
#define LX_CTRL_ATTR_VERSION        3
#define LX_CTRL_ATTR_HDRSIZE        4
#define LX_CTRL_ATTR_MAXATTR        5

#define LX_IFLA_ADDRESS             1
#define LX_IFLA_BROADCAST           2
#define LX_IFLA_IFNAME              3
#define LX_IFLA_MTU                 4
#define LX_IFLA_QDISC               6
#define LX_IFLA_STATS               7
#define LX_IFLA_TXQLEN              13
#define LX_IFLA_OPERSTATE           16
#define LX_IFLA_LINKMODE            17
#define LX_IFLA_GROUP               27
#define LX_IFLA_PROMISCUITY         30
#define LX_IFLA_NUM_TX_QUEUES       31
#define LX_IFLA_NUM_RX_QUEUES       32
#define LX_IFLA_CARRIER             33
#define LX_IFLA_CARRIER_CHANGES     35
#define LX_IFLA_MIN_MTU             50
#define LX_IFLA_MAX_MTU             51

#define LX_IFA_ADDRESS              1
#define LX_IFA_LOCAL                2
#define LX_IFA_LABEL                3
#define LX_IFA_BROADCAST            4
#define LX_IFA_CACHEINFO            6
#define LX_IFA_FLAGS                8
#define LX_IFA_F_DADFAILED          0x08
#define LX_IFA_F_DEPRECATED         0x20
#define LX_IFA_F_TENTATIVE          0x40
#define LX_IFA_F_PERMANENT          0x80

#define LX_RTA_DST                  1
#define LX_RTA_OIF                  4
#define LX_RTA_GATEWAY              5
#define LX_RTA_PRIORITY             6
#define LX_RTA_PREFSRC              7
#define LX_RTA_TABLE                15

#define LX_IFF_UP                   0x1
#define LX_IFF_BROADCAST            0x2
#define LX_IFF_LOOPBACK             0x8
#define LX_IFF_RUNNING              0x40
#define LX_IFF_MULTICAST            0x1000
#define LX_IFF_LOWER_UP             0x10000
#define LX_IFF_CHANGEABLE           0xF3A5

#define LX_ARPHRD_ETHER             1
#define LX_ARPHRD_LOOPBACK          772

#define LX_IF_OPER_UNKNOWN          0
#define LX_IF_OPER_DOWN             2
#define LX_IF_OPER_UP               6

#define LX_RT_SCOPE_UNIVERSE        0
#define LX_RT_SCOPE_LINK            253
#define LX_RT_SCOPE_HOST            254
#define LX_RT_TABLE_MAIN            254
#define LX_RTN_UNICAST              1
#define LX_RTPROT_KERNEL            2
#define LX_RTPROT_BOOT              3

#define LX_NT_IF_TYPE_LOOPBACK      24
#define LX_NT_IF_OPER_OPERATIONAL   5

#define LX_NL_DATAGRAM              3776
#define LX_NL_HEADROOM              1024

#define LX_NL_ALIGN(Length)         (((Length) + 3) & ~3UL)

typedef struct _LX_NLMSGHDR
{
    ULONG Length;
    USHORT Type;
    USHORT Flags;
    ULONG Seq;
    ULONG Pid;
} LX_NLMSGHDR, *PLX_NLMSGHDR;

#define LX_TCPDIAG_GETSOCK          18
#define LX_DCCPDIAG_GETSOCK         19
#define LX_SOCK_DIAG_BY_FAMILY      20
#define LX_SOCK_DESTROY             21
#define LX_DIAG_NOCOOKIE            0xFFFFFFFF
#define LX_SK_MEMINFO_VARS          9

#define LX_UDIAG_SHOW_NAME          0x00000001
#define LX_UDIAG_SHOW_VFS           0x00000002
#define LX_UDIAG_SHOW_PEER          0x00000004
#define LX_UDIAG_SHOW_ICONS         0x00000008
#define LX_UDIAG_SHOW_RQLEN         0x00000010
#define LX_UDIAG_SHOW_MEMINFO       0x00000020
#define LX_UDIAG_SHOW_UID           0x00000040

#define LX_UNIX_DIAG_NAME           0
#define LX_UNIX_DIAG_VFS            1
#define LX_UNIX_DIAG_PEER           2
#define LX_UNIX_DIAG_ICONS          3
#define LX_UNIX_DIAG_RQLEN          4
#define LX_UNIX_DIAG_MEMINFO        5
#define LX_UNIX_DIAG_SHUTDOWN       6
#define LX_UNIX_DIAG_UID            7

#define LX_NDIAG_PROTO_ALL          0xFF
#define LX_NDIAG_SHOW_MEMINFO       0x00000001
#define LX_NDIAG_SHOW_GROUPS        0x00000002
#define LX_NDIAG_SHOW_FLAGS         0x00000008
#define LX_NETLINK_DIAG_MEMINFO     0
#define LX_NETLINK_DIAG_GROUPS      1
#define LX_NETLINK_DIAG_FLAGS       4
#define LX_NDIAG_FLAG_PKTINFO           0x00000002
#define LX_NDIAG_FLAG_BROADCAST_ERROR   0x00000004
#define LX_NDIAG_FLAG_NO_ENOBUFS        0x00000008
#define LX_NDIAG_FLAG_LISTEN_ALL_NSID   0x00000010
#define LX_NDIAG_FLAG_CAP_ACK           0x00000020
#define LX_NETLINK_UNCONNECTED      0
#define LX_TCP_LISTEN               10
#define LX_NETLINK_CONNECTED        1

typedef struct _LX_UNIX_DIAG_REQ
{
    UCHAR Family;
    UCHAR Protocol;
    USHORT Pad;
    ULONG States;
    ULONG Ino;
    ULONG Show;
    ULONG Cookie[2];
} LX_UNIX_DIAG_REQ, *PLX_UNIX_DIAG_REQ;

typedef struct _LX_UNIX_DIAG_MSG
{
    UCHAR Family;
    UCHAR Type;
    UCHAR State;
    UCHAR Pad;
    ULONG Ino;
    ULONG Cookie[2];
} LX_UNIX_DIAG_MSG, *PLX_UNIX_DIAG_MSG;

typedef struct _LX_NETLINK_DIAG_REQ
{
    UCHAR Family;
    UCHAR Protocol;
    USHORT Pad;
    ULONG Ino;
    ULONG Show;
    ULONG Cookie[2];
} LX_NETLINK_DIAG_REQ, *PLX_NETLINK_DIAG_REQ;

typedef struct _LX_NETLINK_DIAG_MSG
{
    UCHAR Family;
    UCHAR Type;
    UCHAR Protocol;
    UCHAR State;
    ULONG PortId;
    ULONG DstPortId;
    ULONG DstGroup;
    ULONG Ino;
    ULONG Cookie[2];
} LX_NETLINK_DIAG_MSG, *PLX_NETLINK_DIAG_MSG;

typedef struct _LX_SOCKADDR_NL
{
    USHORT Family;
    USHORT Pad;
    ULONG Pid;
    ULONG Groups;
} LX_SOCKADDR_NL, *PLX_SOCKADDR_NL;

typedef struct _LX_IFINFOMSG
{
    UCHAR Family;
    UCHAR Pad;
    USHORT Type;
    LONG Index;
    ULONG Flags;
    ULONG Change;
} LX_IFINFOMSG, *PLX_IFINFOMSG;

typedef struct _LX_IFADDRMSG
{
    UCHAR Family;
    UCHAR PrefixLength;
    UCHAR Flags;
    UCHAR Scope;
    ULONG Index;
} LX_IFADDRMSG, *PLX_IFADDRMSG;

typedef struct _LX_RTMSG
{
    UCHAR Family;
    UCHAR DstLength;
    UCHAR SrcLength;
    UCHAR Tos;
    UCHAR Table;
    UCHAR Protocol;
    UCHAR Scope;
    UCHAR Type;
    ULONG Flags;
} LX_RTMSG, *PLX_RTMSG;

typedef struct _LX_GENLMSGHDR
{
    UCHAR Command;
    UCHAR Version;
    USHORT Reserved;
} LX_GENLMSGHDR, *PLX_GENLMSGHDR;

typedef struct _LX_NL_CACHEINFO
{
    ULONG Preferred;
    ULONG Valid;
    ULONG Created;
    ULONG Updated;
} LX_NL_CACHEINFO, *PLX_NL_CACHEINFO;

typedef struct _LX_NT_ROUTE
{
    ULONG Dest;
    ULONG Index;
    ULONG Metric1;
    ULONG Metric2;
    ULONG Metric3;
    ULONG Metric4;
    ULONG Gateway;
    ULONG Type;
    ULONG Proto;
    ULONG Age;
    ULONG Mask;
    ULONG Metric5;
    ULONG Info;
} LX_NT_ROUTE, *PLX_NT_ROUTE;

typedef struct _LX_NL_LINK
{
    ULONG Index;
    ULONG NtIndex;
    CHAR Name[16];
    BOOLEAN Loopback;
    BOOLEAN Running;
    BOOLEAN Up;
    ULONG Mtu;
    ULONG MacLength;
    UCHAR Mac[8];
    ULONG RxPackets;
    ULONG TxPackets;
    ULONG RxBytes;
    ULONG TxBytes;
} LX_NL_LINK, *PLX_NL_LINK;

typedef struct _LX_NL_ADDRESS
{
    ULONG Index;
    ULONG Address;
    ULONG Mask;
} LX_NL_ADDRESS, *PLX_NL_ADDRESS;

typedef struct _LX_NL_ROUTE
{
    ULONG Index;
    ULONG Dest;
    ULONG Mask;
    ULONG Gateway;
    ULONG Metric;
    ULONG Source;
} LX_NL_ROUTE, *PLX_NL_ROUTE;

typedef struct _LX_NL_STATE
{
    ULONG LinkCount;
    ULONG AddressCount;
    ULONG RouteCount;
    ULONG AddressCapacity;
    ULONG RouteCapacity;
    PLX_NL_LINK Links;
    PLX_NL_ADDRESS Addresses;
    PLX_NL_ROUTE Routes;
} LX_NL_STATE, *PLX_NL_STATE;

typedef struct _LX_NL_MSG
{
    LIST_ENTRY Link;
    ULONG Length;
    ULONG Groups;
    UCHAR Data[1];
} LX_NL_MSG, *PLX_NL_MSG;

typedef struct _LX_NL_EVENTS
{
    ULONG Head;
    ULONG Count;
    BOOLEAN Overrun;
    BOOLEAN Reported;
    MP_EVENT Items[64];
} LX_NL_EVENTS, *PLX_NL_EVENTS;

typedef struct _LX_NL_SOCKET
{
    LIST_ENTRY GlobalLink;
    PLX_INSTANCE Instance;
    PLX_NS NetNs;
    ULONG Protocol;
    ULONG Type;
    ULONG PortId;
    ULONG Groups;
    ULONG DstPortId;
    ULONG DstGroup;
    BOOLEAN Connected;
    BOOLEAN Bound;
    BOOLEAN PassCred;
    BOOLEAN PktInfo;
    BOOLEAN ExtAck;
    BOOLEAN StrictCheck;
    BOOLEAN NoEnobufs;
    volatile BOOLEAN EventReady;
    MP_OBSERVER Observer;
    PLX_NL_EVENTS Events;
    BOOLEAN CapAck;
    BOOLEAN BroadcastError;
    BOOLEAN ListenAllNsid;
    KEVENT Lock;
    LIST_ENTRY Queue;
    ULONG QueueBytes;
    LX_POLL_HEAD Poll;
    LONG64 RecvTimeout;
    LONG RecvBuffer;
    LONG SendBuffer;
    ULONG64 Ino;
} LX_NL_SOCKET, *PLX_NL_SOCKET;

typedef struct _LX_NL_BUILDER
{
    PLX_NL_SOCKET Socket;
    PUCHAR Buffer;
    ULONG Used;
    ULONG Start;
} LX_NL_BUILDER, *PLX_NL_BUILDER;

static LIST_ENTRY LxNlSockets = { &LxNlSockets, &LxNlSockets };
static KSPIN_LOCK LxNlSocketsLock;
static ULONG LxNlRover = 0xFFFFEFFF;
static volatile LONG64 LxNlInode = 0x500000;

static LONG64 LxNlRead(_In_ PLX_FILE File, _In_ ULONG64 Buffer, _In_ ULONG64 Length, _Inout_opt_ PLONG64 Offset);
static LONG64 LxNlWrite(_In_ PLX_FILE File, _In_ ULONG64 Buffer, _In_ ULONG64 Length, _Inout_opt_ PLONG64 Offset);
static ULONG LxNlPoll(_In_ PLX_FILE File, _In_opt_ PLX_POLL_ENTRY Entry);
static LONG LxNlStat(_In_ PLX_FILE File, _Out_ PLX_STAT Stat);
static VOID LxNlRelease(_In_ PLX_FILE File);

static const LX_FILE_OPS LxNlOps =
{
    LxNlRead, LxNlWrite, NULL, LxNlPoll, LxNlStat, NULL, NULL, NULL, LxNlRelease
};

BOOLEAN
LxNetlinkIsFile(
    _In_ PLX_FILE File)
{
    return File->Ops == &LxNlOps;
}

static
NTSTATUS
LxNlTdiQuery(
    _In_ HANDLE Tcp,
    _In_ ULONG Entity,
    _In_ ULONG Instance,
    _In_ ULONG Class,
    _In_ ULONG Id,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Returned)
{
    TCP_REQUEST_QUERY_INFORMATION_EX Request;
    IO_STATUS_BLOCK Iosb = {0};
    NTSTATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.ID.toi_entity.tei_entity = Entity;
    Request.ID.toi_entity.tei_instance = Instance;
    Request.ID.toi_class = Class;
    Request.ID.toi_type = INFO_TYPE_PROVIDER;
    Request.ID.toi_id = Id;
    Status = ZwDeviceIoControlFile(Tcp, NULL, NULL, NULL, &Iosb, IOCTL_TCP_QUERY_INFORMATION_EX,
                                   &Request, sizeof(Request), Buffer, Length);
    *Returned = NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW || Status == STATUS_BUFFER_TOO_SMALL ?
                (ULONG)Iosb.Information : 0;
    return Status;
}

static
NTSTATUS
LxNlReadTable(HANDLE Tcp, ULONG Instance, ULONG Id, PUCHAR *Buffer, PULONG Capacity, PULONG Returned)
{
    NTSTATUS Status;
    PUCHAR Larger;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(*Buffer != NULL);
    for (;;)
    {
        Status = LxNlTdiQuery(Tcp, CL_NL_ENTITY, Instance, INFO_CLASS_PROTOCOL, Id, *Buffer, *Capacity, Returned);
        if (Status != STATUS_BUFFER_OVERFLOW && Status != STATUS_BUFFER_TOO_SMALL)
            return Status;
        if (*Returned <= *Capacity || *Returned > MAXLONG)
            return STATUS_INSUFFICIENT_RESOURCES;
        Larger = LxAllocPaged(*Returned);
        if (!Larger)
            return STATUS_INSUFFICIENT_RESOURCES;
        LxFreePaged(*Buffer);
        *Buffer = Larger;
        *Capacity = *Returned;
    }
}

static
PLX_NL_LINK
LxNlLinkByNtIndex(
    _In_ PLX_NL_STATE State,
    _In_ ULONG NtIndex)
{
    ULONG Index;

    for (Index = 0; Index < State->LinkCount; Index++)
    {
        if (State->Links[Index].NtIndex == NtIndex)
            return &State->Links[Index];
    }
    return NULL;
}

static
ULONG
LxNlPrefixLength(
    _In_ ULONG Mask)
{
    ULONG Host = RtlUlongByteSwap(Mask), Length = 0;

    while ((Length < 32) && (Host & (0x80000000UL >> Length)))
        Length++;
    return Length;
}

static
BOOLEAN
LxNlIsLocalAddress(
    _In_ PLX_NL_STATE State,
    _In_ ULONG Address)
{
    ULONG Index;

    for (Index = 0; Index < State->AddressCount; Index++)
    {
        if (State->Addresses[Index].Address == Address)
            return TRUE;
    }
    return FALSE;
}

static
ULONG
LxNlFirstAddress(
    _In_ PLX_NL_STATE State,
    _In_ ULONG LinkIndex)
{
    ULONG Index;

    for (Index = 0; Index < State->AddressCount; Index++)
    {
        if (State->Addresses[Index].Index == LinkIndex)
            return State->Addresses[Index].Address;
    }
    return 0;
}

static
BOOLEAN
LxNlIsRootNs(
    _In_opt_ PLX_NS NetNs)
{
    return (NetNs == NULL) || (NetNs->Instance == NULL) || (NetNs == NetNs->Instance->RootNs[LxNsNet]);
}

static
BOOLEAN
LxNlLoopbackUp(
    _In_ PLX_NL_STATE State)
{
    ULONG Index;

    for (Index = 0; Index < State->LinkCount; Index++)
    {
        if (State->Links[Index].Loopback)
            return State->Links[Index].Up;
    }
    return FALSE;
}

static
VOID
LxNlFreeState(PLX_NL_STATE State)
{
    LxFreePaged(State->Links);
    LxFreePaged(State->Addresses);
    LxFreePaged(State->Routes);
    LxFreePaged(State);
}

static
BOOLEAN
LxNlReserve(PVOID *Array, PULONG Capacity, ULONG Count, ULONG Extra, ULONG Size)
{
    ULONG NewCount;
    PVOID Data;

    ASSERT(Count <= *Capacity);
    ASSERT(Size);
    if (Extra <= *Capacity - Count)
        return TRUE;
    if (Extra > MAXULONG / Size - Count)
        return FALSE;
    NewCount = max(Count + Extra, min(*Capacity, MAXULONG / Size / 2) * 2);
    Data = LxAllocPaged((SIZE_T)NewCount * Size);
    if (!Data)
        return FALSE;
    if (Count)
        RtlCopyMemory(Data, *Array, (SIZE_T)Count * Size);
    LxFreePaged(*Array);
    *Array = Data;
    *Capacity = NewCount;
    return TRUE;
}

static
PLX_NL_STATE
LxNlSnapshot(_In_opt_ PLX_NS NetNs)
{
    PLX_NL_STATE State = LxAllocPaged(sizeof(*State));
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Tcp");
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK Iosb;
    TDIEntityID *Entities = NULL;
    PUCHAR Buffer = NULL;
    ULONG Capacity = LX_IO_CHUNK;
    ULONG EntityCount = 0, Returned, Index, Item, LoopbackIndex = 0;
    BOOLEAN HaveLoopback = FALSE;
    HANDLE Tcp = NULL;
    NTSTATUS Status;

    if (!State)
        return NULL;
    RtlZeroMemory(State, sizeof(*State));
    if (!LxNlReserve((PVOID *)&State->Addresses, &State->AddressCapacity, 0, 1, sizeof(LX_NL_ADDRESS)))
        goto failed;
    if (!LxNlIsRootNs(NetNs))
    {
        PLX_NL_LINK Link;

        State->Links = LxAllocPaged(sizeof(*Link));
        if (!State->Links)
            goto failed;
        Link = &State->Links[State->LinkCount++];
        RtlZeroMemory(Link, sizeof(*Link));
        Link->Index = 1;
        Link->NtIndex = MAXULONG;
        Link->Loopback = TRUE;
        Link->Up = NetNs->Net.LoopbackUp;
        Link->Running = Link->Up;
        Link->Mtu = 65536;
        RtlStringCbCopyA(Link->Name, sizeof(Link->Name), "lo");
        if (Link->Up || NetNs->Net.LoopbackAddressed)
        {
            State->Addresses[State->AddressCount].Index = 1;
            State->Addresses[State->AddressCount].Address = 0x0100007F;
            State->Addresses[State->AddressCount].Mask = 0x000000FF;
            State->AddressCount++;
        }
        return State;
    }
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&Tcp, GENERIC_READ | SYNCHRONIZE, &ObjectAttributes, &Iosb, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (NT_SUCCESS(Status))
    {
        Entities = LxAllocPaged(MAX_TDI_ENTITIES * sizeof(TDIEntityID));
        Buffer = LxAllocPaged(Capacity);
    }
    if ((Entities != NULL) && (Buffer != NULL) &&
        NT_SUCCESS(LxNlTdiQuery(Tcp, GENERIC_ENTITY, 0, INFO_CLASS_GENERIC, ENTITY_LIST_ID, Entities,
                                MAX_TDI_ENTITIES * sizeof(TDIEntityID), &Returned)))
    {
        EntityCount = Returned / sizeof(TDIEntityID);
    }
    if (Tcp && (!Entities || !Buffer))
        goto failed;
    ASSERT(EntityCount <= MAX_TDI_ENTITIES);
    State->Links = LxAllocPaged((EntityCount + 1) * sizeof(LX_NL_LINK));
    if (!State->Links)
        goto failed;
    RtlZeroMemory(State->Links, (EntityCount + 1) * sizeof(LX_NL_LINK));

    for (Index = 0; Index < EntityCount; Index++)
    {
        IFEntry *Entry = (IFEntry *)Buffer;
        PLX_NL_LINK Link;

        if (Entities[Index].tei_entity != IF_ENTITY)
            continue;
        if (!NT_SUCCESS(LxNlTdiQuery(Tcp, IF_ENTITY, Entities[Index].tei_instance, INFO_CLASS_PROTOCOL,
                                     IF_MIB_STATS_ID, Buffer, LX_IO_CHUNK, &Returned)) ||
            (Returned < FIELD_OFFSET(IFEntry, if_descr)))
        {
            continue;
        }
        if (LxNlLinkByNtIndex(State, Entry->if_index) != NULL)
            continue;

        Link = &State->Links[State->LinkCount++];
        Link->NtIndex = Entry->if_index;
        Link->Loopback = (Entry->if_type == LX_NT_IF_TYPE_LOOPBACK);
        Link->Up = Entry->if_adminstatus == MIB_IF_ADMIN_STATUS_UP;
        if (Link->Loopback && !LoopbackIndex)
            LoopbackIndex = Link->NtIndex;
        Link->Running = Link->Loopback || (Entry->if_operstatus == LX_NT_IF_OPER_OPERATIONAL);
        Link->Mtu = Link->Loopback ? 65536 : Entry->if_mtu;
        Link->MacLength = min(Entry->if_physaddrlen, sizeof(Link->Mac));
        RtlCopyMemory(Link->Mac, Entry->if_physaddr, Link->MacLength);
        Link->RxPackets = Entry->if_inucastpkts + Entry->if_innucastpkts;
        Link->TxPackets = Entry->if_outucastpkts + Entry->if_outnucastpkts;
        Link->RxBytes = Entry->if_inoctets;
        Link->TxBytes = Entry->if_outoctets;
    }

    for (Index = 0; Index < State->LinkCount; Index++)
    {
        for (Item = Index + 1; Item < State->LinkCount; Item++)
        {
            if (State->Links[Item].NtIndex < State->Links[Index].NtIndex)
            {
                LX_NL_LINK Swap = State->Links[Index];

                State->Links[Index] = State->Links[Item];
                State->Links[Item] = Swap;
            }
        }
    }

    for (Index = 0; Index < State->LinkCount; Index++)
    {
        PLX_NL_LINK Link = &State->Links[Index];

        if (Link->Loopback && !HaveLoopback)
        {
            Link->Index = 1;
            RtlStringCbCopyA(Link->Name, sizeof(Link->Name), "lo");
            HaveLoopback = TRUE;
        }
        else
        {
            Link->Loopback = FALSE;
            Link->Index = !LoopbackIndex ? Link->NtIndex + 1 : (Link->NtIndex == 1 ? LoopbackIndex : Link->NtIndex);
            ASSERT(Link->Index > 1);
            RtlStringCbPrintfA(Link->Name, sizeof(Link->Name), "eth%lu", Link->Index - 2);
        }
    }
    {
        if (!HaveLoopback)
        {
            PLX_NL_LINK Link = &State->Links[State->LinkCount++];

            Link->Index = 1;
            Link->NtIndex = MAXULONG;
            Link->Loopback = TRUE;
            Link->Up = TRUE;
            Link->Running = TRUE;
            Link->Mtu = 65536;
            RtlStringCbCopyA(Link->Name, sizeof(Link->Name), "lo");
            State->Addresses[State->AddressCount].Index = 1;
            State->Addresses[State->AddressCount].Address = 0x0100007F;
            State->Addresses[State->AddressCount].Mask = 0x000000FF;
            State->AddressCount++;
        }
    }

    for (Index = 0; Index < EntityCount; Index++)
    {
        IPAddrEntry *Address;
        ULONG Count;

        if (Entities[Index].tei_entity != CL_NL_ENTITY)
            continue;
        Status = LxNlReadTable(Tcp, Entities[Index].tei_instance, IP_MIB_ADDRTABLE_ENTRY_ID, &Buffer, &Capacity, &Returned);
        if (Status == STATUS_INSUFFICIENT_RESOURCES)
            goto failed;
        if (!NT_SUCCESS(Status))
            continue;
        ASSERT(Returned <= Capacity);
        Address = (IPAddrEntry *)Buffer;
        Count = Returned / sizeof(IPAddrEntry);
        if (!LxNlReserve((PVOID *)&State->Addresses, &State->AddressCapacity, State->AddressCount, Count, sizeof(LX_NL_ADDRESS)))
            goto failed;
        for (Item = 0; Item < Count; Item++)
        {
            PLX_NL_LINK Link = LxNlLinkByNtIndex(State, Address[Item].iae_index);

            if ((Address[Item].iae_addr == 0) || (Link == NULL) || LxNlIsLocalAddress(State, Address[Item].iae_addr))
                continue;
            State->Addresses[State->AddressCount].Index = Link->Index;
            State->Addresses[State->AddressCount].Address = Address[Item].iae_addr;
            State->Addresses[State->AddressCount].Mask = Address[Item].iae_mask;
            State->AddressCount++;
        }

        Status = LxNlReadTable(Tcp, Entities[Index].tei_instance, IP_MIB_ARPTABLE_ENTRY_ID, &Buffer, &Capacity, &Returned);
        if (Status == STATUS_INSUFFICIENT_RESOURCES)
            goto failed;
        if (!NT_SUCCESS(Status))
            continue;
        ASSERT(Returned <= Capacity);
        Count = Returned / sizeof(LX_NT_ROUTE);
        if (!LxNlReserve((PVOID *)&State->Routes, &State->RouteCapacity, State->RouteCount, Count, sizeof(LX_NL_ROUTE)))
            goto failed;
        for (Item = 0; Item < Count; Item++)
        {
            PLX_NT_ROUTE Route = &((PLX_NT_ROUTE)Buffer)[Item];
            PLX_NL_LINK Link = LxNlLinkByNtIndex(State, Route->Index);
            PLX_NL_ROUTE Out;
            ULONG Dest = Route->Dest & Route->Mask;

            if ((Link == NULL) || Link->Loopback)
                continue;
            if (((Dest & 0xFF) == 127) || ((Dest & 0xF0) == 0xE0) || (Dest == 0xFFFFFFFF))
                continue;
            if ((Route->Mask == 0xFFFFFFFF) && LxNlIsLocalAddress(State, Route->Dest))
                continue;
            if ((Route->Mask == 0xFFFFFFFF) && ((Route->Dest & 0xFF000000) == 0xFF000000))
                continue;

            Out = &State->Routes[State->RouteCount++];
            Out->Index = Link->Index;
            Out->Dest = Dest;
            Out->Mask = Route->Mask;
            Out->Gateway = ((Route->Gateway == 0) || LxNlIsLocalAddress(State, Route->Gateway)) ? 0 : Route->Gateway;
            Out->Metric = Route->Metric1;
            Out->Source = LxNlFirstAddress(State, Link->Index);
        }
    }

    goto done;

failed:
    LxNlFreeState(State);
    State = NULL;
done:
    LxFreePaged(Entities);
    LxFreePaged(Buffer);
    if (Tcp != NULL)
        ZwClose(Tcp);
    return State;
}

static
VOID
LxNlQueue(
    _In_ PLX_NL_SOCKET Socket,
    _In_reads_bytes_(Length) PUCHAR Data,
    _In_ ULONG Length)
{
    PLX_NL_MSG Message = LxAlloc(FIELD_OFFSET(LX_NL_MSG, Data) + Length);

    if (Message == NULL)
        return;
    Message->Length = Length;
    RtlCopyMemory(Message->Data, Data, Length);
    KeWaitForSingleObject(&Socket->Lock, Executive, KernelMode, FALSE, NULL);
    InsertTailList(&Socket->Queue, &Message->Link);
    WriteULongRelease(&Socket->QueueBytes, Socket->QueueBytes + Length);
    KeSetEvent(&Socket->Lock, IO_NO_INCREMENT, FALSE);
    LxPollWake(&Socket->Poll, LX_POLLIN | LX_POLLRDNORM);
}

LONG
LxNetlinkDeliver(
    _In_ PLX_FILE File,
    _In_reads_bytes_(Length) PVOID Data,
    _In_ ULONG Length)
{
    if (File->Ops != &LxNlOps)
        return -LX_ENOTSOCK;
    LxNlQueue(File->Object, Data, Length);
    return 0;
}

static
VOID
LxNlFlush(
    _Inout_ PLX_NL_BUILDER Builder)
{
    if (Builder->Used != 0)
        LxNlQueue(Builder->Socket, Builder->Buffer, Builder->Used);
    Builder->Used = 0;
}

static
PVOID
LxNlBegin(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _In_ USHORT Type,
    _In_ USHORT Flags,
    _In_ ULONG PayloadLength)
{
    PLX_NLMSGHDR Header;

    if ((Builder->Used != 0) && (Builder->Used + LX_NL_HEADROOM > LX_NL_DATAGRAM))
        LxNlFlush(Builder);
    Builder->Start = Builder->Used;
    Header = (PLX_NLMSGHDR)(Builder->Buffer + Builder->Used);
    RtlZeroMemory(Header, sizeof(*Header) + LX_NL_ALIGN(PayloadLength));
    Header->Type = Type;
    Header->Flags = Flags;
    Header->Seq = Request->Seq;
    Header->Pid = Builder->Socket->PortId;
    Builder->Used += sizeof(*Header) + LX_NL_ALIGN(PayloadLength);
    return Header + 1;
}

static
VOID
LxNlAttr(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ USHORT Type,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    PUSHORT Attribute = (PUSHORT)(Builder->Buffer + Builder->Used);

    if (Builder->Used + 4 + LX_NL_ALIGN(Length) > 2 * LX_NL_DATAGRAM)
        return;
    Attribute[0] = (USHORT)(4 + Length);
    Attribute[1] = Type;
    RtlZeroMemory((PUCHAR)(Attribute + 2), LX_NL_ALIGN(Length));
    RtlCopyMemory((PUCHAR)(Attribute + 2), Data, Length);
    Builder->Used += 4 + LX_NL_ALIGN(Length);
}

static
VOID
LxNlAttrU32(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ USHORT Type,
    _In_ ULONG Value)
{
    LxNlAttr(Builder, Type, &Value, sizeof(Value));
}

static
VOID
LxNlAttrU8(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ USHORT Type,
    _In_ UCHAR Value)
{
    LxNlAttr(Builder, Type, &Value, sizeof(Value));
}

static
VOID
LxNlAttrString(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ USHORT Type,
    _In_ PCSTR Value)
{
    LxNlAttr(Builder, Type, Value, (ULONG)strlen(Value) + 1);
}

static
VOID
LxNlEnd(
    _Inout_ PLX_NL_BUILDER Builder)
{
    ((PLX_NLMSGHDR)(Builder->Buffer + Builder->Start))->Length = Builder->Used - Builder->Start;
}

static
VOID
LxNlDone(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request)
{
    PLONG Error = LxNlBegin(Builder, Request, LX_NLMSG_DONE, LX_NLM_F_MULTI, sizeof(LONG));

    *Error = 0;
    LxNlEnd(Builder);
}

static
VOID
LxNlError(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _In_ LONG Error)
{
    PLONG Payload = LxNlBegin(Builder, Request, LX_NLMSG_ERROR, 0x100, sizeof(LONG) + sizeof(LX_NLMSGHDR));

    Payload[0] = Error;
    RtlCopyMemory(Payload + 1, Request, sizeof(LX_NLMSGHDR));
    LxNlEnd(Builder);
}

static
VOID
LxNlEmitLink(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _In_ PLX_NL_LINK Link,
    _In_ USHORT Flags)
{
    static const UCHAR Broadcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    static const UCHAR Zero[6] = { 0 };
    PLX_IFINFOMSG Info = LxNlBegin(Builder, Request, LX_RTM_NEWLINK, Flags, sizeof(LX_IFINFOMSG));
    ULONG Stats[24];

    Info->Family = LX_AF_UNSPEC;
    Info->Type = Link->Loopback ? LX_ARPHRD_LOOPBACK : LX_ARPHRD_ETHER;
    Info->Index = (LONG)Link->Index;
    Info->Flags = (Link->Up ? LX_IFF_UP : 0) | (Link->Loopback ? LX_IFF_LOOPBACK : (LX_IFF_BROADCAST | LX_IFF_MULTICAST)) |
                  (Link->Running ? (LX_IFF_RUNNING | LX_IFF_LOWER_UP) : 0);

    LxNlAttrString(Builder, LX_IFLA_IFNAME, Link->Name);
    LxNlAttrU32(Builder, LX_IFLA_TXQLEN, Link->Loopback ? 1000 : 1000);
    LxNlAttrU8(Builder, LX_IFLA_OPERSTATE, !Link->Up ? LX_IF_OPER_DOWN : (Link->Loopback ? LX_IF_OPER_UNKNOWN :
               (Link->Running ? LX_IF_OPER_UP : LX_IF_OPER_DOWN)));
    LxNlAttrU8(Builder, LX_IFLA_LINKMODE, 0);
    LxNlAttrU32(Builder, LX_IFLA_MTU, Link->Mtu);
    LxNlAttrU32(Builder, LX_IFLA_MIN_MTU, Link->Loopback ? 0 : 68);
    LxNlAttrU32(Builder, LX_IFLA_MAX_MTU, Link->Loopback ? 0 : 65535);
    LxNlAttrU32(Builder, LX_IFLA_GROUP, 0);
    LxNlAttrU32(Builder, LX_IFLA_PROMISCUITY, 0);
    LxNlAttrU32(Builder, LX_IFLA_NUM_TX_QUEUES, 1);
    LxNlAttrU32(Builder, LX_IFLA_NUM_RX_QUEUES, 1);
    LxNlAttrU8(Builder, LX_IFLA_CARRIER, Link->Running ? 1 : 0);
    LxNlAttrString(Builder, LX_IFLA_QDISC, !Link->Up ? "noop" : (Link->Loopback ? "noqueue" : "fq_codel"));
    LxNlAttrU32(Builder, LX_IFLA_CARRIER_CHANGES, 0);
    LxNlAttr(Builder, LX_IFLA_ADDRESS, Link->Loopback ? Zero : Link->Mac, 6);
    LxNlAttr(Builder, LX_IFLA_BROADCAST, Link->Loopback ? Zero : Broadcast, 6);
    RtlZeroMemory(Stats, sizeof(Stats));
    Stats[0] = Link->RxPackets;
    Stats[1] = Link->TxPackets;
    Stats[2] = Link->RxBytes;
    Stats[3] = Link->TxBytes;
    LxNlAttr(Builder, LX_IFLA_STATS, Stats, sizeof(Stats));
    LxNlEnd(Builder);
}

static
VOID
LxNlEmitAddress(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _In_ PLX_NL_STATE State,
    _In_ PLX_NL_ADDRESS Address)
{
    PLX_IFADDRMSG Info = LxNlBegin(Builder, Request, LX_RTM_NEWADDR, LX_NLM_F_MULTI, sizeof(LX_IFADDRMSG));
    LX_NL_CACHEINFO Cache;
    PCSTR Label = "lo";
    ULONG Index, Broadcast;

    for (Index = 0; Index < State->LinkCount; Index++)
    {
        if (State->Links[Index].Index == Address->Index)
            Label = State->Links[Index].Name;
    }

    Info->Family = LX_AF_INET;
    Info->PrefixLength = (UCHAR)LxNlPrefixLength(Address->Mask);
    Info->Flags = LX_IFA_F_PERMANENT;
    Info->Scope = ((Address->Address & 0xFF) == 127) ? LX_RT_SCOPE_HOST : LX_RT_SCOPE_UNIVERSE;
    Info->Index = Address->Index;

    LxNlAttr(Builder, LX_IFA_ADDRESS, &Address->Address, sizeof(ULONG));
    LxNlAttr(Builder, LX_IFA_LOCAL, &Address->Address, sizeof(ULONG));
    if (((Address->Address & 0xFF) != 127) && (Address->Mask != 0xFFFFFFFF))
    {
        Broadcast = Address->Address | ~Address->Mask;
        LxNlAttr(Builder, LX_IFA_BROADCAST, &Broadcast, sizeof(ULONG));
    }
    LxNlAttrString(Builder, LX_IFA_LABEL, Label);
    LxNlAttrU32(Builder, LX_IFA_FLAGS, LX_IFA_F_PERMANENT);
    Cache.Preferred = MAXULONG;
    Cache.Valid = MAXULONG;
    Cache.Created = 0;
    Cache.Updated = 0;
    LxNlAttr(Builder, LX_IFA_CACHEINFO, &Cache, sizeof(Cache));
    LxNlEnd(Builder);
}

static
VOID
LxNlEmitAddress6(PLX_NL_BUILDER Builder, PLX_NLMSGHDR Request, ULONG Index, const IP6_ADDRESS_ROW *Row)
{
    PLX_IFADDRMSG Info = LxNlBegin(Builder, Request, LX_RTM_NEWADDR, LX_NLM_F_MULTI, sizeof(LX_IFADDRMSG));
    LX_NL_CACHEINFO Cache = {0};

    ASSERT(Row->PrefixLength <= 128);
    Info->Family = LX_AF_INET6;
    Info->PrefixLength = (UCHAR)Row->PrefixLength;
    Info->Flags = Row->ValidLifetime == MAXULONG ? LX_IFA_F_PERMANENT : 0;
    if (Row->DadState == IpDadStateTentative)
        Info->Flags |= LX_IFA_F_TENTATIVE;
    if (Row->DadState == IpDadStateDuplicate)
        Info->Flags |= LX_IFA_F_DADFAILED;
    if (Row->DadState == IpDadStateDeprecated)
        Info->Flags |= LX_IFA_F_DEPRECATED;
    Info->Scope = Index == 1 ? LX_RT_SCOPE_HOST :
                  (Row->Address[0] == 0xfe && (Row->Address[1] & 0xc0) == 0x80 ? LX_RT_SCOPE_LINK : LX_RT_SCOPE_UNIVERSE);
    Info->Index = Index;
    LxNlAttr(Builder, LX_IFA_ADDRESS, Row->Address, sizeof(Row->Address));
    LxNlAttrU32(Builder, LX_IFA_FLAGS, Info->Flags);
    Cache.Preferred = Row->PreferredLifetime;
    Cache.Valid = Row->ValidLifetime;
    LxNlAttr(Builder, LX_IFA_CACHEINFO, &Cache, sizeof(Cache));
    LxNlEnd(Builder);
}

static
LONG
LxNlAddresses6(PLX_NL_BUILDER Builder, PLX_NLMSGHDR Request, PLX_NL_STATE State)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Ip6");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    HANDLE Device;
    PIP6_TABLE_HEADER Table = NULL;
    ULONG Length = sizeof(*Table) + State->LinkCount * sizeof(IP6_ADDRESS_ROW);
    ULONG Selector = Ip6TableAddresses;
    BOOLEAN HaveLoopback = FALSE;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (LxNlIsRootNs(Builder->Socket->NetNs) &&
        NT_SUCCESS(ZwCreateFile(&Device, GENERIC_READ | SYNCHRONIZE, &Attributes, &Iosb, NULL, FILE_ATTRIBUTE_NORMAL,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0)))
    {
        for (;;)
        {
            Table = LxAllocPaged(Length);
            if (!Table)
                break;
            Status = ZwDeviceIoControlFile(Device, NULL, NULL, NULL, &Iosb, IOCTL_IP6_QUERY_TABLE,
                                           &Selector, sizeof(Selector), Table, Length);
            if (Status != STATUS_BUFFER_OVERFLOW || Iosb.Information < sizeof(*Table) || Table->Needed <= Length)
                break;
            Length = Table->Needed;
            LxFreePaged(Table);
        }
        ZwClose(Device);
        if (!Table)
            return -LX_ENOMEM;
        if (!NT_SUCCESS(Status) || Iosb.Information < sizeof(*Table) || Iosb.Information > Length ||
            Table->Count > (Iosb.Information - sizeof(*Table)) / sizeof(IP6_ADDRESS_ROW))
        {
            LxFreePaged(Table);
            return -LX_EIO;
        }
        for (ULONG i = 0; i < Table->Count; ++i)
        {
            const IP6_ADDRESS_ROW *Row = (PIP6_ADDRESS_ROW)(Table + 1) + i;
            PLX_NL_LINK Link = LxNlLinkByNtIndex(State, Row->Index);

            if (!Link || Row->PrefixLength > 128)
                continue;
            LxNlEmitAddress6(Builder, Request, Link->Index, Row);
            HaveLoopback |= Link->Loopback;
        }
        LxFreePaged(Table);
    }
    if (!HaveLoopback && LxNlLoopbackUp(State))
    {
        IP6_ADDRESS_ROW Row = {0};

        Row.Address[15] = 1;
        Row.PrefixLength = 128;
        Row.PreferredLifetime = Row.ValidLifetime = MAXULONG;
        LxNlEmitAddress6(Builder, Request, 1, &Row);
    }
    return 0;
}

static
VOID
LxNlEmitRoute(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _In_ PLX_NL_ROUTE Route)
{
    PLX_RTMSG Info = LxNlBegin(Builder, Request, LX_RTM_NEWROUTE, LX_NLM_F_MULTI, sizeof(LX_RTMSG));

    Info->Family = LX_AF_INET;
    Info->DstLength = (UCHAR)LxNlPrefixLength(Route->Mask);
    Info->Table = LX_RT_TABLE_MAIN;
    Info->Protocol = (Route->Gateway != 0) ? LX_RTPROT_BOOT : LX_RTPROT_KERNEL;
    Info->Scope = (Route->Gateway != 0) ? LX_RT_SCOPE_UNIVERSE : LX_RT_SCOPE_LINK;
    Info->Type = LX_RTN_UNICAST;

    LxNlAttrU32(Builder, LX_RTA_TABLE, LX_RT_TABLE_MAIN);
    if (Info->DstLength != 0)
        LxNlAttr(Builder, LX_RTA_DST, &Route->Dest, sizeof(ULONG));
    if (Route->Gateway != 0)
        LxNlAttr(Builder, LX_RTA_GATEWAY, &Route->Gateway, sizeof(ULONG));
    else if (Route->Source != 0)
        LxNlAttr(Builder, LX_RTA_PREFSRC, &Route->Source, sizeof(ULONG));
    if (Route->Metric != 0)
        LxNlAttrU32(Builder, LX_RTA_PRIORITY, Route->Metric);
    LxNlAttrU32(Builder, LX_RTA_OIF, Route->Index);
    LxNlEnd(Builder);
}

static
PCSTR
LxNlFindAttribute(
    _In_reads_bytes_(Length) PUCHAR Attributes,
    _In_ ULONG Length,
    _In_ USHORT Type,
    _Out_ PULONG DataLength)
{
    ULONG Offset = 0;

    while (Offset + 4 <= Length)
    {
        USHORT AttributeLength = *(PUSHORT)(Attributes + Offset);
        USHORT AttributeType = *(PUSHORT)(Attributes + Offset + 2) & 0x3FFF;

        if ((AttributeLength < 4) || (Offset + AttributeLength > Length))
            break;
        if (AttributeType == Type)
        {
            *DataLength = AttributeLength - 4;
            return (PCSTR)(Attributes + Offset + 4);
        }
        Offset += LX_NL_ALIGN(AttributeLength);
    }
    *DataLength = 0;
    return NULL;
}

static
ULONG
LxNlStringLength(
    _In_reads_bytes_(Length) PCSTR String,
    _In_ ULONG Length)
{
    ULONG Index = 0;

    while ((Index < Length) && (String[Index] != '\0'))
        Index++;
    return Index;
}

static
LONG
LxNlChangeFlags(
    _In_opt_ PLX_NS NetNs,
    _In_ PLX_NL_LINK Link,
    _In_ ULONG Flags,
    _In_ ULONG Change)
{
    ULONG Current = (Link->Up ? LX_IFF_UP : 0) | (Link->Loopback ? 0 : LX_IFF_MULTICAST);
    ULONG Wanted = ((Flags & Change) | (Current & ~Change)) & LX_IFF_CHANGEABLE;

    if ((Wanted & ~LX_IFF_UP) != (Current & ~LX_IFF_UP))
        return -LX_EOPNOTSUPP;
    if ((Wanted ^ Current) & LX_IFF_UP)
    {
        if (LxNlIsRootNs(NetNs) || !Link->Loopback)
            return -LX_EOPNOTSUPP;
        NetNs->Net.LoopbackUp = (Wanted & LX_IFF_UP) != 0;
    }
    return 0;
}

static
LONG
LxNlSetLink(
    _In_ PLX_NL_SOCKET Socket,
    _In_ PLX_NLMSGHDR Request)
{
    ULONG Payload = Request->Length - sizeof(LX_NLMSGHDR);
    PLX_IFINFOMSG Info = (PLX_IFINFOMSG)(Request + 1);
    PUCHAR Attributes = (PUCHAR)(Info + 1);
    ULONG Length, Offset = 0, NameLength = 0, Index;
    PLX_NS NetNs = Socket->NetNs;
    PCSTR Name = NULL;
    PLX_NL_STATE State;
    PLX_NL_LINK Link = NULL;
    LONG Result = 0;

    if (Payload < sizeof(LX_IFINFOMSG))
        return -LX_EINVAL;
    Length = Payload - sizeof(LX_IFINFOMSG);
    while (Offset + 4 <= Length)
    {
        USHORT AttributeLength = *(PUSHORT)(Attributes + Offset);
        USHORT AttributeType = *(PUSHORT)(Attributes + Offset + 2) & 0x3FFF;

        if ((AttributeLength < 4) || (Offset + AttributeLength > Length))
            return -LX_EINVAL;
        if (AttributeType == LX_IFLA_IFNAME)
        {
            Name = (PCSTR)(Attributes + Offset + 4);
            NameLength = LxNlStringLength(Name, AttributeLength - 4);
        }
        else
        {
            return -LX_EOPNOTSUPP;
        }
        Offset += LX_NL_ALIGN(AttributeLength);
    }

    State = LxNlSnapshot(NetNs);
    if (State == NULL)
        return -LX_ENOMEM;
    for (Index = 0; Index < State->LinkCount; Index++)
    {
        PLX_NL_LINK Candidate = &State->Links[Index];

        if (((Info->Index != 0) && ((ULONG)Info->Index == Candidate->Index)) ||
            ((Info->Index == 0) && (Name != NULL) && (NameLength == strlen(Candidate->Name)) &&
             (strncmp(Name, Candidate->Name, NameLength) == 0)))
        {
            Link = Candidate;
            break;
        }
    }

    if (Link == NULL)
    {
        Result = ((Request->Type == LX_RTM_NEWLINK) && (Request->Flags & LX_NLM_F_CREATE)) ? -LX_EOPNOTSUPP : -LX_ENODEV;
    }
    else if ((Request->Type == LX_RTM_NEWLINK) && (Request->Flags & LX_NLM_F_EXCL))
    {
        Result = -LX_EEXIST;
    }
    else if ((Name != NULL) && ((NameLength != strlen(Link->Name)) || (strncmp(Name, Link->Name, NameLength) != 0)))
    {
        Result = -LX_EOPNOTSUPP;
    }
    else
    {
        Result = LxNlChangeFlags(NetNs, Link, Info->Flags, (Info->Change != 0) ? Info->Change : MAXULONG);
    }

    LxNlFreeState(State);
    return Result;
}

static
LONG
LxNlNewAddress(
    _In_ PLX_NL_SOCKET Socket,
    _In_ PLX_NLMSGHDR Request)
{
    ULONG Payload = Request->Length - sizeof(LX_NLMSGHDR);
    PLX_IFADDRMSG Info = (PLX_IFADDRMSG)(Request + 1);
    PUCHAR Attributes = (PUCHAR)(Info + 1);
    ULONG Length, Offset = 0, Local = 0, Address = 0;
    PLX_NS NetNs = Socket->NetNs;

    if (Payload < sizeof(LX_IFADDRMSG))
        return -LX_EINVAL;
    Length = Payload - sizeof(LX_IFADDRMSG);
    while (Offset + 4 <= Length)
    {
        USHORT AttributeLength = *(PUSHORT)(Attributes + Offset);
        USHORT AttributeType = *(PUSHORT)(Attributes + Offset + 2) & 0x3FFF;

        if ((AttributeLength < 4) || (Offset + AttributeLength > Length))
            return -LX_EINVAL;
        if ((AttributeType == LX_IFA_LOCAL) && (AttributeLength == 8))
            Local = *(PULONG)(Attributes + Offset + 4);
        else if ((AttributeType == LX_IFA_ADDRESS) && (AttributeLength == 8))
            Address = *(PULONG)(Attributes + Offset + 4);
        Offset += LX_NL_ALIGN(AttributeLength);
    }
    if (Local == 0)
        Local = Address;
    if (LxNlIsRootNs(NetNs) || (Info->Family != LX_AF_INET) || (Info->Index != 1) || (Info->PrefixLength != 8) ||
        (Local != 0x0100007F) || ((Address != 0) && (Address != Local)))
    {
        return -LX_EOPNOTSUPP;
    }
    if (NetNs->Net.LoopbackUp || NetNs->Net.LoopbackAddressed)
        return (Request->Flags & LX_NLM_F_EXCL) ? -LX_EEXIST : 0;
    NetNs->Net.LoopbackAddressed = TRUE;
    return 0;
}

static
LONG
LxNlRoute(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _Out_ PBOOLEAN Replied)
{
    ULONG Payload = Request->Length - sizeof(LX_NLMSGHDR);
    PUCHAR Body = (PUCHAR)(Request + 1);
    UCHAR Family = (Payload >= 1) ? Body[0] : LX_AF_UNSPEC;
    BOOLEAN Dump = (Request->Flags & LX_NLM_F_DUMP) == LX_NLM_F_DUMP;
    PLX_NL_STATE State;
    ULONG Index;

    *Replied = FALSE;
    if ((Request->Type < LX_RTM_NEWLINK) || (Request->Type > LX_RTM_MAX))
        return -LX_EOPNOTSUPP;
    if ((Request->Type == LX_RTM_NEWLINK) || (Request->Type == LX_RTM_SETLINK))
        return LxNlSetLink(Builder->Socket, Request);
    if (Request->Type == LX_RTM_NEWADDR)
        return LxNlNewAddress(Builder->Socket, Request);
    if ((Request->Type & 3) != 2)
        return -LX_EOPNOTSUPP;
    if ((Request->Type != LX_RTM_GETLINK) && (Request->Type != LX_RTM_GETADDR) && (Request->Type != LX_RTM_GETROUTE))
    {
        if (!Dump)
            return -LX_EOPNOTSUPP;
        LxNlDone(Builder, Request);
        *Replied = TRUE;
        return 0;
    }

    State = LxNlSnapshot(Builder->Socket->NetNs);
    if (State == NULL)
        return -LX_ENOMEM;

    if (Request->Type == LX_RTM_GETLINK)
    {
        if (Dump)
        {
            for (Index = 0; Index < State->LinkCount; Index++)
                LxNlEmitLink(Builder, Request, &State->Links[Index], LX_NLM_F_MULTI);
            LxNlDone(Builder, Request);
            *Replied = TRUE;
        }
        else
        {
            PLX_IFINFOMSG Info = (PLX_IFINFOMSG)Body;
            PCSTR Name = NULL;
            ULONG NameLength = 0;

            if (Payload >= sizeof(LX_IFINFOMSG))
                Name = LxNlFindAttribute(Body + sizeof(LX_IFINFOMSG), Payload - sizeof(LX_IFINFOMSG), LX_IFLA_IFNAME, &NameLength);
            for (Index = 0; Index < State->LinkCount; Index++)
            {
                PLX_NL_LINK Link = &State->Links[Index];

                if (((Payload >= sizeof(LX_IFINFOMSG)) && (Info->Index != 0) && ((ULONG)Info->Index == Link->Index)) ||
                    ((Name != NULL) && (LxNlStringLength(Name, NameLength) == strlen(Link->Name)) &&
                     (strncmp(Name, Link->Name, strlen(Link->Name)) == 0)))
                {
                    LxNlEmitLink(Builder, Request, Link, 0);
                    *Replied = TRUE;
                    break;
                }
            }
            if (!*Replied)
            {
                LxNlFreeState(State);
                return -LX_ENODEV;
            }
        }
    }
    else if (Request->Type == LX_RTM_GETADDR)
    {
        if (!Dump)
        {
            LxNlFreeState(State);
            return -LX_EOPNOTSUPP;
        }
        if ((Family == LX_AF_UNSPEC) || (Family == LX_AF_INET))
        {
            for (Index = 0; Index < State->AddressCount; Index++)
                LxNlEmitAddress(Builder, Request, State, &State->Addresses[Index]);
        }
        if (Family == LX_AF_UNSPEC || Family == LX_AF_INET6)
        {
            LONG Error = LxNlAddresses6(Builder, Request, State);

            if (Error)
            {
                LxNlFreeState(State);
                return Error;
            }
        }
        LxNlDone(Builder, Request);
        *Replied = TRUE;
    }
    else
    {
        if (!Dump)
        {
            LxNlFreeState(State);
            return -LX_EOPNOTSUPP;
        }
        if ((Family == LX_AF_UNSPEC) || (Family == LX_AF_INET))
        {
            for (Index = 0; Index < State->RouteCount; Index++)
                LxNlEmitRoute(Builder, Request, &State->Routes[Index]);
        }
        /* Linux sends the route dump terminator in a separate datagram. */
        LxNlFlush(Builder);
        LxNlDone(Builder, Request);
        LxNlFlush(Builder);
        *Replied = TRUE;
    }

    LxNlFreeState(State);
    return 0;
}

static
ULONG
LxNlNest(PLX_NL_BUILDER Builder, USHORT Type)
{
    ULONG Start = Builder->Used;
    PUSHORT Attribute = (PUSHORT)(Builder->Buffer + Start);

    ASSERT(Start + 4 <= 2 * LX_NL_DATAGRAM);
    Attribute[0] = 4;
    Attribute[1] = Type | LX_NLA_F_NESTED;
    Builder->Used += 4;
    return Start;
}

static
VOID
LxNlNestEnd(PLX_NL_BUILDER Builder, ULONG Start)
{
    ASSERT(Start + 4 <= Builder->Used);
    ASSERT(Builder->Used - Start <= MAXUSHORT);
    *(PUSHORT)(Builder->Buffer + Start) = (USHORT)(Builder->Used - Start);
}

static
LONG
LxNlParseEndpoint(PUCHAR Data, ULONG Length, MP_ENDPOINT *Endpoint, ULONG Attribute)
{
    USHORT Family = 0;
    ULONG Seen = 0, AddressSize = 0;

    if (Length < 4 || *(PUSHORT)Data < 4 || LX_NL_ALIGN(*(PUSHORT)Data) != Length ||
        (*(PUSHORT)(Data + 2) & 0x3fff) != Attribute)
        return -LX_EINVAL;
    Length = *(PUSHORT)Data - 4;
    Data += 4;
    while (Length)
    {
        USHORT Size, Type;
        PUCHAR Value;

        if (Length < 4)
            return -LX_EINVAL;
        Size = *(PUSHORT)Data;
        Type = *(PUSHORT)(Data + 2) & 0x3fff;
        if (Size < 4 || LX_NL_ALIGN(Size) > Length || !Type || Type > LX_MPTCP_ADDR_IFINDEX || (Seen & (1UL << Type)))
            return -LX_EINVAL;
        Seen |= 1UL << Type;
        Value = Data + 4;
        Data += LX_NL_ALIGN(Size);
        Length -= LX_NL_ALIGN(Size);
        Size -= 4;
        switch (Type)
        {
            case LX_MPTCP_ADDR_FAMILY:
                if (Size != sizeof(Family))
                    return -LX_EINVAL;
                RtlCopyMemory(&Family, Value, Size);
                break;
            case LX_MPTCP_ADDR_ID:
                if (Size != 1)
                    return -LX_EINVAL;
                Endpoint->Id = *Value;
                break;
            case LX_MPTCP_ADDR_V4:
            case LX_MPTCP_ADDR_V6:
                if (AddressSize || Size != (Type == LX_MPTCP_ADDR_V4 ? 4 : 16))
                    return -LX_EINVAL;
                AddressSize = Size;
                RtlCopyMemory(Endpoint->Address, Value, Size);
                break;
            case LX_MPTCP_ADDR_PORT:
                if (Size != sizeof(Endpoint->Port))
                    return -LX_EINVAL;
                RtlCopyMemory(&Endpoint->Port, Value, Size);
                break;
            case LX_MPTCP_ADDR_FLAGS:
                if (Size != sizeof(Endpoint->Flags))
                    return -LX_EINVAL;
                RtlCopyMemory(&Endpoint->Flags, Value, Size);
                break;
            case LX_MPTCP_ADDR_IFINDEX:
                if (Size != sizeof(Endpoint->Interface))
                    return -LX_EINVAL;
                RtlCopyMemory(&Endpoint->Interface, Value, Size);
                break;
            default:
                return -LX_EINVAL;
        }
    }
    if (Family && Family != LX_AF_INET && Family != LX_AF_INET6)
        return -LX_EAFNOSUPPORT;
    Endpoint->Ipv6 = Family == LX_AF_INET6;
    if (Family ? AddressSize != (Endpoint->Ipv6 ? 16 : 4) : AddressSize != 0)
        return -LX_EINVAL;
    return Family;
}

static
VOID
LxNlEmitEndpoint(PLX_NL_BUILDER Builder, PLX_NLMSGHDR Request, MP_ENDPOINT *Endpoint, BOOLEAN Dump)
{
    PLX_GENLMSGHDR Header = LxNlBegin(Builder, Request, LX_GENL_ID_MPTCP, Dump ? LX_NLM_F_MULTI : 0, sizeof(*Header));
    USHORT Family = Endpoint->Ipv6 ? LX_AF_INET6 : LX_AF_INET;
    ULONG Start;

    Header->Command = LX_MPTCP_PM_GET_ADDR;
    Header->Version = 1;
    Start = LxNlNest(Builder, LX_MPTCP_PM_ADDR);
    LxNlAttr(Builder, LX_MPTCP_ADDR_FAMILY, &Family, sizeof(Family));
    LxNlAttrU8(Builder, LX_MPTCP_ADDR_ID, Endpoint->Id);
    LxNlAttr(Builder, Endpoint->Ipv6 ? LX_MPTCP_ADDR_V6 : LX_MPTCP_ADDR_V4, Endpoint->Address, Endpoint->Ipv6 ? 16 : 4);
    if (Endpoint->Port)
        LxNlAttr(Builder, LX_MPTCP_ADDR_PORT, &Endpoint->Port, sizeof(Endpoint->Port));
    LxNlAttrU32(Builder, LX_MPTCP_ADDR_FLAGS, Endpoint->Flags);
    if (Endpoint->Interface)
        LxNlAttrU32(Builder, LX_MPTCP_ADDR_IFINDEX, Endpoint->Interface);
    LxNlNestEnd(Builder, Start);
    LxNlEnd(Builder);
}

static
LONG
LxNlResolveInterface(PLX_NS Ns, MP_ENDPOINT *Endpoint)
{
    PLX_NL_STATE State = LxNlSnapshot(Ns);

    if (!State)
        return -LX_ENOMEM;
    for (ULONG i = 0; i < State->LinkCount; ++i)
        if (State->Links[i].Index == Endpoint->Interface)
            Endpoint->NtIndex = State->Links[i].NtIndex;
    LxNlFreeState(State);
    return Endpoint->NtIndex ? 0 : -LX_ENODEV;
}

static
LONG
LxNlEndpoints(PLX_NL_BUILDER Builder, PLX_NLMSGHDR Request, PBOOLEAN Replied)
{
    PLX_NS Ns = Builder->Socket->NetNs;
    MP_POLICY *Policy = Ns->Net.MptcpPolicy;
    PLX_GENLMSGHDR Header = (PLX_GENLMSGHDR)(Request + 1);
    BOOLEAN Dump = (Request->Flags & LX_NLM_F_DUMP) == LX_NLM_F_DUMP;
    ULONG Length = Request->Length - sizeof(*Request) - sizeof(*Header);
    UCHAR Command = Header->Command;
    MP_ENDPOINTS Table;
    MP_ENDPOINT Endpoint = {0};
    PLX_FILE Retired[MP_MAX_ENDPOINTS];
    ULONG RetiredCount = 0;
    LONG Family = 0, Error = 0;
    ULONG i, Match = MP_MAX_ENDPOINTS;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Command != LX_MPTCP_PM_GET_ADDR)
    {
        PLX_THREAD Thread = LxCurrentThread();

        if (!Thread || !LxNsCapable(Thread->Process, LxNsOwner(Ns), LX_CAP_NET_ADMIN))
            return -LX_EPERM;
        if (Dump)
            return -LX_EINVAL;
    }
    if (!Dump && Command != LX_MPTCP_PM_FLUSH_ADDRS)
    {
        Family = LxNlParseEndpoint((PUCHAR)(Header + 1), Length, &Endpoint, LX_MPTCP_PM_ADDR);
        if (Family < 0)
            return Family;
    }
    if (Command == LX_MPTCP_PM_GET_ADDR)
    {
        MpReadEndpoints(Policy, &Table);
        for (i = 0; i < Table.Count; ++i)
        {
            if (!Dump && Table.Items[i].Id != Endpoint.Id)
                continue;
            LxNlEmitEndpoint(Builder, Request, &Table.Items[i], Dump);
            if (!Dump)
                break;
        }
        if (Dump)
            LxNlDone(Builder, Request);
        else if (i == Table.Count)
            return -LX_EINVAL;
        *Replied = TRUE;
        return 0;
    }
    if (Command == LX_MPTCP_PM_ADD_ADDR)
    {
        if (!Family || Endpoint.Flags & ~(MP_ENDPOINT_SIGNAL | MP_ENDPOINT_SUBFLOW | MP_ENDPOINT_BACKUP | MP_ENDPOINT_FULLMESH) ||
            ((Endpoint.Flags & MP_ENDPOINT_SIGNAL) && (Endpoint.Flags & MP_ENDPOINT_FULLMESH)) ||
            (Endpoint.Port && !(Endpoint.Flags & MP_ENDPOINT_SIGNAL)))
            return -LX_EINVAL;
        if (Endpoint.Interface)
        {
            Error = LxNlResolveInterface(Ns, &Endpoint);
            if (Error)
                return Error;
        }
    }
    KeWaitForSingleObject(&Ns->Net.EndpointLock, Executive, KernelMode, FALSE, NULL);
    MpReadEndpoints(Policy, &Table);
    for (i = 0; i < Table.Count; ++i)
    {
        MP_ENDPOINT *Item = &Table.Items[i];
        BOOLEAN Same = Family && Endpoint.Ipv6 == Item->Ipv6 &&
                       RtlEqualMemory(Endpoint.Address, Item->Address, Endpoint.Ipv6 ? 16 : 4);

        if (Command == LX_MPTCP_PM_ADD_ADDR)
        {
            if (Same && Endpoint.Port == Item->Port)
                Error = -LX_EEXIST;
            else if (Endpoint.Id == Item->Id)
                Error = -LX_EBUSY;
            if (Error)
                break;
        }
        else if (Endpoint.Id ? Endpoint.Id == Item->Id : Same)
        {
            Match = i;
            break;
        }
    }
    if (Command == LX_MPTCP_PM_FLUSH_ADDRS)
    {
        for (i = 0; i < Table.Count; ++i)
        {
            if (Ns->Net.Listeners[i])
                Retired[RetiredCount++] = Ns->Net.Listeners[i];
            Ns->Net.Listeners[i] = NULL;
        }
        Table.Count = 0;
    }
    else if (Command == LX_MPTCP_PM_ADD_ADDR && !Error)
    {
        if (Table.Count == MP_MAX_ENDPOINTS)
            Error = -LX_ENOSPC;
        else
        {
            if (!Endpoint.Id)
            {
                for (Endpoint.Id = 1; Endpoint.Id <= MP_MAX_ENDPOINTS + 1; ++Endpoint.Id)
                {
                    for (i = 0; i < Table.Count && Table.Items[i].Id != Endpoint.Id; ++i)
                        ;
                    if (i == Table.Count)
                        break;
                }
            }
            ASSERT(Endpoint.Id);
            ASSERT(!Ns->Net.Listeners[Table.Count]);
            if (Endpoint.Port)
                Error = LxInetEndpointListener(Policy, &Endpoint, &Ns->Net.Listeners[Table.Count]);
            if (!Error)
                Table.Items[Table.Count++] = Endpoint;
        }
    }
    else if (!Error)
    {
        if (Match == MP_MAX_ENDPOINTS)
            Error = -LX_EINVAL;
        else if (Command == LX_MPTCP_PM_DEL_ADDR)
        {
            if (Ns->Net.Listeners[Match])
                Retired[RetiredCount++] = Ns->Net.Listeners[Match];
            --Table.Count;
            for (i = Match; i < Table.Count; ++i)
                Ns->Net.Listeners[i] = Ns->Net.Listeners[i + 1];
            Ns->Net.Listeners[Table.Count] = NULL;
            RtlMoveMemory(&Table.Items[Match], &Table.Items[Match + 1], (Table.Count - Match) * sizeof(Endpoint));
        }
        else
        {
            ULONG Mutable = MP_ENDPOINT_BACKUP | MP_ENDPOINT_FULLMESH;
            MP_ENDPOINT *Item = &Table.Items[Match];

            ASSERT(Command == LX_MPTCP_PM_SET_FLAGS);
            if ((Endpoint.Flags & MP_ENDPOINT_FULLMESH) && (Item->Flags & MP_ENDPOINT_SIGNAL))
                Error = -LX_EINVAL;
            else
                Item->Flags = (Item->Flags & ~Mutable) | (Endpoint.Flags & Mutable);
        }
    }
    if (!Error)
    {
        KeAcquireSpinLock(&Policy->Lock, &Irql);
        Policy->Endpoints = Table;
        KeReleaseSpinLock(&Policy->Lock, Irql);

        /* Readers must see the new table before a listener can wake a monitor. */
        ASSERT(RetiredCount <= RTL_NUMBER_OF(Retired));
        for (i = 0; i < RetiredCount; ++i)
            LxFileDereference(Retired[i]);
        if (Command == LX_MPTCP_PM_ADD_ADDR && Endpoint.Port)
        {
            MP_EVENT Event = {0};

            Event.Kind = MpEventListenerCreated;
            Event.Ipv6 = Endpoint.Ipv6;
            Event.LocalPort = RtlUshortByteSwap(Endpoint.Port);
            RtlCopyMemory(Event.Local, Endpoint.Address, sizeof(Event.Local));
            MpPublish(Policy, &Event);
        }
    }
    KeSetEvent(&Ns->Net.EndpointLock, IO_NO_INCREMENT, FALSE);
    return Error;
}

static
VOID
LxNlEmitControlFamily(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _In_ USHORT Flags,
    _In_ USHORT Id)
{
    PLX_GENLMSGHDR Header = LxNlBegin(Builder, Request, LX_GENL_ID_CTRL, Flags, sizeof(LX_GENLMSGHDR));
    BOOLEAN Mptcp = Id == LX_GENL_ID_MPTCP;

    Header->Command = LX_CTRL_CMD_NEWFAMILY;
    Header->Version = 2;
    LxNlAttrString(Builder, LX_CTRL_ATTR_FAMILY_NAME, Mptcp ? "mptcp_pm" : "nlctrl");
    LxNlAttr(Builder, LX_CTRL_ATTR_FAMILY_ID, &Id, sizeof(Id));
    LxNlAttrU32(Builder, LX_CTRL_ATTR_VERSION, Mptcp ? 1 : 2);
    LxNlAttrU32(Builder, LX_CTRL_ATTR_HDRSIZE, 0);
    LxNlAttrU32(Builder, LX_CTRL_ATTR_MAXATTR, Mptcp ? 6 : 10);
    if (Mptcp)
    {
        ULONG Groups = LxNlNest(Builder, LX_CTRL_ATTR_MCAST_GROUPS);
        ULONG Group = LxNlNest(Builder, 1);

        LxNlAttrString(Builder, LX_CTRL_GRP_NAME, "mptcp_pm_events");
        LxNlAttrU32(Builder, LX_CTRL_GRP_ID, LX_MPTCP_EVENT_GROUP);
        LxNlNestEnd(Builder, Group);
        LxNlNestEnd(Builder, Groups);
    }
    LxNlEnd(Builder);
}

static
LONG
LxNlManagePath(PLX_NS Ns, UCHAR Command, PUCHAR Data, ULONG Length)
{
    PLX_THREAD Thread = LxCurrentThread();
    MP_COMMAND Request = {0};
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Tcp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    HANDLE Tcp;
    NTSTATUS Status;
    LONG Local = 0, Remote = 0;
    ULONG Seen = 0;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Thread || !LxNsCapable(Thread->Process, LxNsOwner(Ns), LX_CAP_NET_ADMIN))
        return -LX_EPERM;
    Request.Policy = Ns->Net.MptcpPolicy;
    Request.Command = Command;
    while (Length)
    {
        ULONG Size, Type;

        if (Length < 4)
            return -LX_EINVAL;
        Size = *(PUSHORT)Data;
        Type = *(PUSHORT)(Data + 2) & 0x3fff;
        if (Size < 4 || LX_NL_ALIGN(Size) > Length || Type > LX_MPTCP_PM_REMOTE || (Seen & (1UL << Type)))
            return -LX_EINVAL;
        Seen |= 1UL << Type;
        if (Type == LX_MPTCP_PM_TOKEN && Size == 8)
            RtlCopyMemory(&Request.Token, Data + 4, sizeof(Request.Token));
        else if (Command == MpPmRemove)
        {
            if (Type != LX_MPTCP_PM_LOCAL_ID || Size != 5)
                return -LX_EINVAL;
            Request.Local.Id = Data[4];
        }
        else if (Type == LX_MPTCP_PM_ADDR)
        {
            Local = LxNlParseEndpoint(Data, LX_NL_ALIGN(Size), &Request.Local, Type);
            if (Local < 0)
                return Local;
        }
        else if (Type == LX_MPTCP_PM_REMOTE && (Command == MpPmCreate || Command == MpPmDestroy))
        {
            Remote = LxNlParseEndpoint(Data, LX_NL_ALIGN(Size), &Request.Remote, Type);
            if (Remote < 0)
                return Remote;
        }
        else
            return -LX_EINVAL;
        Data += LX_NL_ALIGN(Size);
        Length -= LX_NL_ALIGN(Size);
    }
    if (!(Seen & (1UL << LX_MPTCP_PM_TOKEN)) || (Command == MpPmRemove ? !(Seen & (1UL << LX_MPTCP_PM_LOCAL_ID)) : !Local))
        return -LX_EINVAL;
    if ((Command == MpPmCreate || Command == MpPmDestroy) && (Remote != Local || !Request.Remote.Port))
        return -LX_EINVAL;
    if (Request.Local.Interface)
    {
        LONG Error = LxNlResolveInterface(Ns, &Request.Local);

        if (Error)
            return Error;
    }
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&Tcp, GENERIC_READ | SYNCHRONIZE, &Attributes, &Iosb, NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (!NT_SUCCESS(Status))
        return -LX_ENODEV;
    Status = ZwDeviceIoControlFile(Tcp, NULL, NULL, NULL, &Iosb, IOCTL_LIBERNT_MPTCP_MANAGE, &Request, sizeof(Request), NULL, 0);
    ZwClose(Tcp);
    return NT_SUCCESS(Status) ? 0 : -LX_EINVAL;
}

static
LONG
LxNlMptcp(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _Out_ PBOOLEAN Replied)
{
    PLX_NS Ns = Builder->Socket->NetNs;
    PLX_GENLMSGHDR Header = (PLX_GENLMSGHDR)(Request + 1);
    ULONG Remaining = Request->Length - sizeof(*Request) - sizeof(*Header);
    PUCHAR Attribute = (PUCHAR)(Header + 1);
    PLX_THREAD Thread;
    ULONG Subflows = MAXULONG, Accepted = MAXULONG;
    MP_LIMITS Limits;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Ns != NULL);
    ASSERT(Ns->Kind == LxNsNet);
    if ((Header->Command >= LX_MPTCP_PM_ADD_ADDR && Header->Command <= LX_MPTCP_PM_FLUSH_ADDRS) ||
        Header->Command == LX_MPTCP_PM_SET_FLAGS)
        return LxNlEndpoints(Builder, Request, Replied);
    if ((Request->Flags & LX_NLM_F_DUMP) == LX_NLM_F_DUMP)
        return -LX_EOPNOTSUPP;
    if (Header->Command >= MpPmAnnounce && Header->Command <= MpPmDestroy)
        return LxNlManagePath(Ns, Header->Command, Attribute, Remaining);
    if (Header->Command == LX_MPTCP_PM_GET_LIMITS)
    {
        Limits = MpPolicyRead(Ns->Net.MptcpPolicy);
        Header = LxNlBegin(Builder, Request, LX_GENL_ID_MPTCP, 0, sizeof(*Header));
        Header->Command = LX_MPTCP_PM_GET_LIMITS;
        Header->Version = 1;
        LxNlAttrU32(Builder, LX_MPTCP_PM_RCV_ADD_ADDRS, Limits.Accepted);
        LxNlAttrU32(Builder, LX_MPTCP_PM_SUBFLOWS, Limits.Subflows);
        LxNlEnd(Builder);
        *Replied = TRUE;
        return 0;
    }
    if (Header->Command != LX_MPTCP_PM_SET_LIMITS)
        return -LX_EOPNOTSUPP;
    Thread = LxCurrentThread();
    if (!Thread || !LxNsCapable(Thread->Process, LxNsOwner(Ns), LX_CAP_NET_ADMIN))
        return -LX_EPERM;
    while (Remaining)
    {
        USHORT Type;
        ULONG Value;

        if (Remaining < 8 || *(PUSHORT)Attribute != 8)
            return -LX_EINVAL;
        Type = *(PUSHORT)(Attribute + 2);
        RtlCopyMemory(&Value, Attribute + 4, sizeof(Value));
        if (Value >= LIBERNT_MPTCP_PATHS)
            return -LX_EINVAL;
        if (Type == LX_MPTCP_PM_SUBFLOWS)
            Subflows = Value;
        else if (Type == LX_MPTCP_PM_RCV_ADD_ADDRS)
            Accepted = Value;
        else
            return -LX_EOPNOTSUPP;
        Remaining -= 8;
        Attribute += 8;
    }
    ExAcquireFastMutex(&Ns->Net.MptcpLock);
    Limits = MpPolicyRead(Ns->Net.MptcpPolicy);
    if (Subflows == MAXULONG)
        Subflows = Limits.Subflows;
    if (Accepted == MAXULONG)
        Accepted = Limits.Accepted;
    ASSERT(Subflows < LIBERNT_MPTCP_PATHS);
    ASSERT(Accepted < LIBERNT_MPTCP_PATHS);
    WriteULongRelease(&Ns->Net.MptcpPolicy->Value, Subflows | (Accepted << 8));
    ExReleaseFastMutex(&Ns->Net.MptcpLock);
    return 0;
}

static
LONG
LxNlGeneric(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _Out_ PBOOLEAN Replied)
{
    ULONG Payload = Request->Length - sizeof(LX_NLMSGHDR);
    PLX_GENLMSGHDR Header = (PLX_GENLMSGHDR)(Request + 1);
    PUCHAR Attributes = (PUCHAR)(Header + 1);
    PCSTR Name;
    PUSHORT Id;
    ULONG Length;

    *Replied = FALSE;
    if (Payload < sizeof(*Header))
        return -LX_EINVAL;
    if (Request->Type == LX_GENL_ID_MPTCP)
        return LxNlMptcp(Builder, Request, Replied);
    if (Request->Type != LX_GENL_ID_CTRL)
        return -LX_ENOENT;
    if (Header->Command != LX_CTRL_CMD_GETFAMILY)
        return -LX_EOPNOTSUPP;

    if ((Request->Flags & LX_NLM_F_DUMP) == LX_NLM_F_DUMP)
    {
        LxNlEmitControlFamily(Builder, Request, LX_NLM_F_MULTI, LX_GENL_ID_CTRL);
        LxNlEmitControlFamily(Builder, Request, LX_NLM_F_MULTI, LX_GENL_ID_MPTCP);
        LxNlDone(Builder, Request);
        *Replied = TRUE;
        return 0;
    }

    Name = LxNlFindAttribute(Attributes, Payload - sizeof(LX_GENLMSGHDR), LX_CTRL_ATTR_FAMILY_NAME, &Length);
    if (Name != NULL)
    {
        ULONG Size = LxNlStringLength(Name, Length);

        if (Size == 6 && RtlEqualMemory(Name, "nlctrl", 6))
            LxNlEmitControlFamily(Builder, Request, 0, LX_GENL_ID_CTRL);
        else if (Size == 8 && RtlEqualMemory(Name, "mptcp_pm", 8))
            LxNlEmitControlFamily(Builder, Request, 0, LX_GENL_ID_MPTCP);
        else
            return -LX_ENOENT;
        *Replied = TRUE;
        return 0;
    }
    Id = (PUSHORT)LxNlFindAttribute(Attributes, Payload - sizeof(LX_GENLMSGHDR), LX_CTRL_ATTR_FAMILY_ID, &Length);
    if ((Id != NULL) && (Length >= sizeof(USHORT)) && (*Id == LX_GENL_ID_CTRL || *Id == LX_GENL_ID_MPTCP))
    {
        LxNlEmitControlFamily(Builder, Request, 0, *Id);
        *Replied = TRUE;
        return 0;
    }
    return -LX_ENOENT;
}

static
VOID
LxNlEmitUnix(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _In_ PLX_UNIX_DIAG Item,
    _In_ ULONG Show,
    _In_ USHORT Flags)
{
    PLX_UNIX_DIAG_MSG Message = LxNlBegin(Builder, Request, LX_SOCK_DIAG_BY_FAMILY, Flags, sizeof(*Message));
    ULONG Pair[2], Memory[LX_SK_MEMINFO_VARS];

    Message->Family = LX_AF_UNIX;
    Message->Type = (UCHAR)Item->Type;
    Message->State = (UCHAR)Item->State;
    Message->Ino = (ULONG)Item->Ino;
    Message->Cookie[0] = (ULONG)Item->Ino;
    Message->Cookie[1] = (ULONG)(Item->Ino >> 32);
    if ((Show & LX_UDIAG_SHOW_NAME) && (Item->NameLength != 0))
        LxNlAttr(Builder, LX_UNIX_DIAG_NAME, Item->Name, Item->NameLength);
    if ((Show & LX_UDIAG_SHOW_VFS) && Item->HasVfs)
    {
        Pair[0] = Item->VfsIno;
        Pair[1] = Item->VfsDev;
        LxNlAttr(Builder, LX_UNIX_DIAG_VFS, Pair, sizeof(Pair));
    }
    if ((Show & LX_UDIAG_SHOW_PEER) && (Item->PeerIno != 0))
        LxNlAttrU32(Builder, LX_UNIX_DIAG_PEER, Item->PeerIno);
    if ((Show & LX_UDIAG_SHOW_ICONS) && (Item->State == LX_TCP_LISTEN))
        LxNlAttr(Builder, LX_UNIX_DIAG_ICONS, Item->Icons, min(Item->IconCount, LX_NL_HEADROOM / 8) * sizeof(ULONG));
    if (Show & LX_UDIAG_SHOW_RQLEN)
    {
        Pair[0] = Item->RecvQueue;
        Pair[1] = Item->SendQueue;
        LxNlAttr(Builder, LX_UNIX_DIAG_RQLEN, Pair, sizeof(Pair));
    }
    if (Show & LX_UDIAG_SHOW_MEMINFO)
    {
        RtlZeroMemory(Memory, sizeof(Memory));
        Memory[0] = Item->RecvBytes;
        Memory[1] = Item->RecvBuffer;
        Memory[2] = Item->SendQueue;
        Memory[3] = Item->SendBuffer;
        LxNlAttr(Builder, LX_UNIX_DIAG_MEMINFO, Memory, sizeof(Memory));
    }
    LxNlAttrU8(Builder, LX_UNIX_DIAG_SHUTDOWN, Item->Shutdown);
    if (Show & LX_UDIAG_SHOW_UID)
        LxNlAttrU32(Builder, LX_UNIX_DIAG_UID, Item->Uid);
    LxNlEnd(Builder);
}

static
LONG
LxNlUnixDiag(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _Out_ PBOOLEAN Replied)
{
    BOOLEAN Dump = (Request->Flags & LX_NLM_F_DUMP) == LX_NLM_F_DUMP;
    LX_UNIX_DIAG_REQ Query;
    PLX_UNIX_DIAG Entries;
    ULONG Count, Index;
    LONG Error;

    if (Request->Length - sizeof(LX_NLMSGHDR) < sizeof(Query))
        return -LX_EINVAL;
    RtlCopyMemory(&Query, Request + 1, sizeof(Query));
    if (!Dump && (Query.Ino == 0))
        return -LX_ENOENT;
    Error = LxUnixDiagCollect(Builder->Socket->NetNs, Dump ? 0 : Query.Ino, &Entries, &Count);
    if (Error != 0)
        return Error;
    if (Dump)
    {
        for (Index = 0; Index < Count; Index++)
        {
            if ((Entries[Index].State < 32) && (Query.States & (1UL << Entries[Index].State)))
                LxNlEmitUnix(Builder, Request, &Entries[Index], Query.Show, LX_NLM_F_MULTI);
        }
        LxNlDone(Builder, Request);
    }
    else if (Count == 0)
    {
        Error = -LX_ENOENT;
    }
    else if (((Query.Cookie[0] != LX_DIAG_NOCOOKIE) || (Query.Cookie[1] != LX_DIAG_NOCOOKIE)) &&
             ((Query.Cookie[0] != (ULONG)Entries[0].Ino) || (Query.Cookie[1] != (ULONG)(Entries[0].Ino >> 32))))
    {
        Error = -LX_ESTALE;
    }
    else
    {
        LxNlEmitUnix(Builder, Request, &Entries[0], Query.Show, 0);
    }
    LxUnixDiagFree(Entries, Count);
    *Replied = (Error == 0);
    return Error;
}

static
LONG
LxNlNetlinkDiag(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _Out_ PBOOLEAN Replied)
{
    LX_NETLINK_DIAG_REQ Query;
    PLX_NETLINK_DIAG_MSG Rows = NULL;
    PULONG Extra = NULL;
    PLIST_ENTRY Entry;
    ULONG Capacity = 16, Count = 0, Index, Memory[LX_SK_MEMINFO_VARS];
    KIRQL OldIrql;

    if (Request->Length - sizeof(LX_NLMSGHDR) < sizeof(Query))
        return -LX_EINVAL;
    if ((Request->Flags & LX_NLM_F_DUMP) != LX_NLM_F_DUMP)
        return -LX_EOPNOTSUPP;
    RtlCopyMemory(&Query, Request + 1, sizeof(Query));

    KeAcquireSpinLock(&LxNlSocketsLock, &OldIrql);
    for (Entry = LxNlSockets.Flink; Entry != &LxNlSockets; Entry = Entry->Flink)
        Capacity++;
    KeReleaseSpinLock(&LxNlSocketsLock, OldIrql);
    Rows = LxAlloc(Capacity * sizeof(*Rows));
    Extra = LxAlloc(Capacity * 6 * sizeof(ULONG));
    if ((Rows == NULL) || (Extra == NULL))
    {
        if (Rows != NULL)
            LxFree(Rows);
        if (Extra != NULL)
            LxFree(Extra);
        return -LX_ENOMEM;
    }

    KeAcquireSpinLock(&LxNlSocketsLock, &OldIrql);
    for (Entry = LxNlSockets.Flink; (Entry != &LxNlSockets) && (Count < Capacity); Entry = Entry->Flink)
    {
        PLX_NL_SOCKET Other = CONTAINING_RECORD(Entry, LX_NL_SOCKET, GlobalLink);
        PULONG Values = Extra + Count * 6;

        if ((Other->NetNs != Builder->Socket->NetNs) || (!Other->Bound && (Other->Groups == 0)))
            continue;
        if ((Query.Protocol != LX_NDIAG_PROTO_ALL) && (Other->Protocol != Query.Protocol))
            continue;
        RtlZeroMemory(&Rows[Count], sizeof(Rows[Count]));
        Rows[Count].Family = LX_AF_NETLINK;
        Rows[Count].Type = (UCHAR)Other->Type;
        Rows[Count].Protocol = (UCHAR)Other->Protocol;
        Rows[Count].State = Other->Connected ? LX_NETLINK_CONNECTED : LX_NETLINK_UNCONNECTED;
        Rows[Count].PortId = Other->PortId;
        Rows[Count].DstPortId = Other->DstPortId;
        Rows[Count].DstGroup = Other->DstGroup;
        Rows[Count].Ino = (ULONG)Other->Ino;
        Rows[Count].Cookie[0] = (ULONG)Other->Ino;
        Rows[Count].Cookie[1] = (ULONG)(Other->Ino >> 32);
        Values[0] = Other->Groups;
        Values[1] = ReadULongAcquire(&Other->QueueBytes);
        Values[2] = (ULONG)Other->RecvBuffer;
        Values[3] = (ULONG)Other->SendBuffer;
        Values[4] = (Other->PktInfo ? LX_NDIAG_FLAG_PKTINFO : 0) |
                    (Other->BroadcastError ? LX_NDIAG_FLAG_BROADCAST_ERROR : 0) |
                    (ReadBooleanAcquire(&Other->NoEnobufs) ? LX_NDIAG_FLAG_NO_ENOBUFS : 0) |
                    (Other->ListenAllNsid ? LX_NDIAG_FLAG_LISTEN_ALL_NSID : 0) |
                    (Other->CapAck ? LX_NDIAG_FLAG_CAP_ACK : 0);
        Count++;
    }
    KeReleaseSpinLock(&LxNlSocketsLock, OldIrql);

    for (Index = 0; Index < Count; Index++)
    {
        PULONG Values = Extra + Index * 6;
        PLX_NETLINK_DIAG_MSG Message = LxNlBegin(Builder, Request, LX_SOCK_DIAG_BY_FAMILY, LX_NLM_F_MULTI, sizeof(*Message));

        *Message = Rows[Index];
        if (Query.Show & LX_NDIAG_SHOW_GROUPS)
            LxNlAttrU32(Builder, LX_NETLINK_DIAG_GROUPS, Values[0]);
        if (Query.Show & LX_NDIAG_SHOW_MEMINFO)
        {
            RtlZeroMemory(Memory, sizeof(Memory));
            Memory[0] = Values[1];
            Memory[1] = Values[2];
            Memory[3] = Values[3];
            LxNlAttr(Builder, LX_NETLINK_DIAG_MEMINFO, Memory, sizeof(Memory));
        }
        if (Query.Show & LX_NDIAG_SHOW_FLAGS)
            LxNlAttrU32(Builder, LX_NETLINK_DIAG_FLAGS, Values[4]);
        LxNlEnd(Builder);
    }
    LxNlDone(Builder, Request);
    LxFree(Rows);
    LxFree(Extra);
    *Replied = TRUE;
    return 0;
}

static
LONG
LxNlSockDiag(
    _Inout_ PLX_NL_BUILDER Builder,
    _In_ PLX_NLMSGHDR Request,
    _Out_ PBOOLEAN Replied)
{
    PUCHAR Body = (PUCHAR)(Request + 1);

    *Replied = FALSE;
    if ((Request->Type == LX_TCPDIAG_GETSOCK) || (Request->Type == LX_DCCPDIAG_GETSOCK))
        return -LX_EOPNOTSUPP;
    if ((Request->Type != LX_SOCK_DIAG_BY_FAMILY) && (Request->Type != LX_SOCK_DESTROY))
        return -LX_EINVAL;
    if (Request->Length - sizeof(LX_NLMSGHDR) < 2)
        return -LX_EINVAL;
    if ((Body[0] != LX_AF_UNIX) && (Body[0] != LX_AF_NETLINK))
        return -LX_ENOENT;
    if (Request->Type == LX_SOCK_DESTROY)
        return -LX_EOPNOTSUPP;
    return (Body[0] == LX_AF_UNIX) ? LxNlUnixDiag(Builder, Request, Replied) : LxNlNetlinkDiag(Builder, Request, Replied);
}

static
VOID
LxNlAutobind(
    _In_ PLX_NL_SOCKET Socket)
{
    PLX_THREAD Thread = LxCurrentThread();
    ULONG Candidate = (Thread != NULL) ? LxPidNr(Thread->Process, Thread->Process) : 0;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    BOOLEAN Used;

    KeAcquireSpinLock(&LxNlSocketsLock, &OldIrql);
    if (Socket->Bound)
    {
        KeReleaseSpinLock(&LxNlSocketsLock, OldIrql);
        return;
    }
    for (;;)
    {
        Used = (Candidate == 0);
        for (Entry = LxNlSockets.Flink; !Used && (Entry != &LxNlSockets); Entry = Entry->Flink)
        {
            PLX_NL_SOCKET Other = CONTAINING_RECORD(Entry, LX_NL_SOCKET, GlobalLink);

            if ((Other != Socket) && Other->Bound && (Other->Protocol == Socket->Protocol) &&
                (Other->NetNs == Socket->NetNs) && (Other->PortId == Candidate))
            {
                Used = TRUE;
            }
        }
        if (!Used)
            break;
        Candidate = LxNlRover--;
        if (LxNlRover < 0x80000000)
            LxNlRover = 0xFFFFEFFF;
    }
    Socket->PortId = Candidate;
    Socket->Bound = TRUE;
    KeReleaseSpinLock(&LxNlSocketsLock, OldIrql);
}

static
LONG
LxNlBindPort(
    _In_ PLX_NL_SOCKET Socket,
    _In_ ULONG PortId)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    LONG Error = 0;

    KeAcquireSpinLock(&LxNlSocketsLock, &OldIrql);
    if (Socket->Bound)
    {
        Error = (Socket->PortId == PortId) ? 0 : -LX_EINVAL;
    }
    else
    {
        for (Entry = LxNlSockets.Flink; Entry != &LxNlSockets; Entry = Entry->Flink)
        {
            PLX_NL_SOCKET Other = CONTAINING_RECORD(Entry, LX_NL_SOCKET, GlobalLink);

            if ((Other != Socket) && Other->Bound && (Other->Protocol == Socket->Protocol) &&
                (Other->NetNs == Socket->NetNs) && (Other->PortId == PortId))
            {
                Error = -LX_EADDRINUSE;
                break;
            }
        }
        if (Error == 0)
        {
            Socket->PortId = PortId;
            Socket->Bound = TRUE;
        }
    }
    KeReleaseSpinLock(&LxNlSocketsLock, OldIrql);
    return Error;
}

ULONG
LxNetlinkAddressIndex(
    _In_ ULONG Address)
{
    PLX_NL_STATE State;
    ULONG Index, Result = 0;

    if ((Address & 0xFF) == 127)
        return 1;
    State = LxNlSnapshot(NULL);
    if (State == NULL)
        return 0;
    for (Index = 0; Index < State->AddressCount; Index++)
    {
        if (State->Addresses[Index].Address == Address)
        {
            Result = State->Addresses[Index].Index;
            break;
        }
    }
    LxNlFreeState(State);
    return Result;
}

/* The local address a datagram to Destination leaves from: its own for a local one, else the one sharing its subnet, else the first */
ULONG
LxNetlinkSourceAddress(
    _In_ ULONG Destination)
{
    PLX_NL_STATE State;
    ULONG Index, Result = 0;

    if ((Destination & 0xFF) == 127)
        return 0x0100007F;
    State = LxNlSnapshot(NULL);
    if (State == NULL)
        return 0;
    for (Index = 0; Index < State->AddressCount; Index++)
    {
        ULONG Address = State->Addresses[Index].Address, Mask = State->Addresses[Index].Mask;

        if ((Address & 0xFF) == 127)
            continue;
        if (Address == Destination)
        {
            Result = Address;
            break;
        }
        if ((Mask != 0) && ((Address & Mask) == (Destination & Mask)))
            Result = Address;
        else if (Result == 0)
            Result = Address;
    }
    LxNlFreeState(State);
    return Result;
}

LONG64
LxNetlinkSocket(
    _In_ PLX_PROCESS Process,
    _In_ ULONG Type,
    _In_ ULONG Protocol,
    _In_ ULONG Flags)
{
    PLX_NL_SOCKET Socket;
    PLX_FILE File;
    KIRQL OldIrql;
    LONG Fd;

    if ((Type != LX_SOCK_RAW) && (Type != LX_SOCK_DGRAM))
        return -LX_ESOCKTNOSUPPORT;
    if ((Protocol != LX_NETLINK_ROUTE) && (Protocol != LX_NETLINK_KOBJECT_UEVENT) && (Protocol != LX_NETLINK_GENERIC) &&
        (Protocol != LX_NETLINK_SOCK_DIAG))
    {
        return -LX_EPROTONOSUPPORT;
    }

    Socket = LxAlloc(sizeof(*Socket));
    if (Socket == NULL)
        return -LX_ENOMEM;
    LxInstanceReference(Process->Instance);
    Socket->Instance = Process->Instance;
    Socket->NetNs = LxProcessNs(Process, LxNsNet);
    LxNsReference(Socket->NetNs);
    Socket->Protocol = Protocol;
    Socket->Type = Type;
    Socket->RecvBuffer = 212992;
    Socket->SendBuffer = 212992;
    Socket->Ino = (ULONG64)InterlockedIncrement64(&LxNlInode);
    KeInitializeEvent(&Socket->Lock, SynchronizationEvent, TRUE);
    InitializeListHead(&Socket->Queue);
    LxPollHeadInit(&Socket->Poll);

    File = LxFileAlloc(&LxNlOps, LX_O_RDWR | (Flags & LX_O_NONBLOCK), LX_S_IFSOCK);
    if (File == NULL)
    {
        LxNsDereference(Socket->NetNs);
        LxInstanceDereference(Socket->Instance);
        LxFree(Socket);
        return -LX_ENOMEM;
    }
    File->Object = Socket;
    File->Ino = Socket->Ino;
    File->Path = LxStrPrintf("socket:[%llu]", Socket->Ino);

    KeAcquireSpinLock(&LxNlSocketsLock, &OldIrql);
    InsertTailList(&LxNlSockets, &Socket->GlobalLink);
    KeReleaseSpinLock(&LxNlSocketsLock, OldIrql);

    Fd = LxFdInstall(Process, File, 0, (Flags & LX_SOCK_CLOEXEC) != 0);
    LxFileDereference(File);
    return Fd;
}

static
VOID
LxNlNotify(MP_OBSERVER *Observer, const MP_EVENT *Event)
{
    PLX_NL_SOCKET Socket = CONTAINING_RECORD(Observer, LX_NL_SOCKET, Observer);
    PLX_NL_EVENTS Queue = Socket->Events;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Queue != NULL);
    ASSERT(Queue->Count <= RTL_NUMBER_OF(Queue->Items));
    if (Queue->Count == RTL_NUMBER_OF(Queue->Items))
        Queue->Overrun = !Queue->Reported;
    else
    {
        Queue->Items[(Queue->Head + Queue->Count) % RTL_NUMBER_OF(Queue->Items)] = *Event;
        ++Queue->Count;
    }
    WriteBooleanRelease(&Socket->EventReady, TRUE);
    LxPollWake(&Socket->Poll, LX_POLLIN | LX_POLLRDNORM);
}

static
LONG
LxNlGroups(PLX_NL_SOCKET Socket, ULONG Add, ULONG Remove, const LX_SOCKADDR_NL *Bind)
{
    MP_POLICY *Policy = Socket->NetNs->Net.MptcpPolicy;
    PLX_NL_EVENTS Events = NULL;
    KIRQL Irql;
    ULONG Groups;

    if (Socket->Protocol == LX_NETLINK_GENERIC && (Add & LX_MPTCP_EVENT_MASK))
    {
        PLX_THREAD Thread = LxCurrentThread();

        if (!Thread || !LxNsCapable(Thread->Process, LxNsOwner(Socket->NetNs), LX_CAP_NET_ADMIN))
            return -LX_EPERM;
        Events = LxAlloc(sizeof(*Events));
        if (!Events)
            return -LX_ENOMEM;
    }
    if (Bind)
    {
        if (Bind->Pid)
        {
            LONG Error = LxNlBindPort(Socket, Bind->Pid);

            if (Error)
            {
                LxFree(Events);
                return Error;
            }
        }
        else
            LxNlAutobind(Socket);
    }
    KeAcquireSpinLock(&LxNlSocketsLock, &Irql);
    Groups = (Socket->Groups & ~Remove) | Add;
    if (Socket->Protocol == LX_NETLINK_GENERIC && ((Groups ^ Socket->Groups) & LX_MPTCP_EVENT_MASK))
    {
        KeAcquireSpinLockAtDpcLevel(&Policy->Lock);
        if (Groups & LX_MPTCP_EVENT_MASK)
        {
            if (!Socket->Events)
            {
                ASSERT(Events != NULL);
                Socket->Events = Events;
                Events = NULL;
            }
            Socket->Observer.Notify = LxNlNotify;
            Socket->Observer.Next = Policy->Observers;
            Policy->Observers = &Socket->Observer;
        }
        else
        {
            MP_OBSERVER **Link = &Policy->Observers;

            while (*Link && *Link != &Socket->Observer)
                Link = &(*Link)->Next;
            ASSERT(*Link == &Socket->Observer);
            if (*Link)
                *Link = Socket->Observer.Next;
            Socket->Observer.Next = NULL;
        }
        KeReleaseSpinLockFromDpcLevel(&Policy->Lock);
    }
    WriteULongRelease(&Socket->Groups, Groups);
    KeReleaseSpinLock(&LxNlSocketsLock, Irql);
    LxFree(Events);
    return 0;
}

static
LONG
LxNlEventMessage(PLX_NL_SOCKET Socket)
{
    MP_POLICY *Policy = Socket->NetNs->Net.MptcpPolicy;
    PLX_NL_EVENTS Queue = Socket->Events;
    PLX_NL_MSG Message;
    LX_NLMSGHDR Request = {0};
    LX_NL_BUILDER Builder = {0};
    PLX_GENLMSGHDR Header;
    MP_EVENT Event;
    KIRQL Irql;
    USHORT Family;
    BOOLEAN Listener, Subflow;
    ULONG Size;

    ASSERT(Queue != NULL);
    ASSERT(IsListEmpty(&Socket->Queue));
    Message = LxAlloc(FIELD_OFFSET(LX_NL_MSG, Data) + LX_NL_HEADROOM);
    if (!Message)
        return -LX_ENOMEM;
    KeAcquireSpinLock(&Policy->Lock, &Irql);
    ASSERT(Queue->Count && Queue->Count <= RTL_NUMBER_OF(Queue->Items));
    if (Queue->Overrun)
    {
        Queue->Overrun = FALSE;
        Queue->Reported = TRUE;
        if (!ReadBooleanAcquire(&Socket->NoEnobufs))
        {
            KeReleaseSpinLock(&Policy->Lock, Irql);
            LxFree(Message);
            return -LX_ENOBUFS;
        }
    }
    Event = Queue->Items[Queue->Head];
    Queue->Head = (Queue->Head + 1) % RTL_NUMBER_OF(Queue->Items);
    --Queue->Count;
    Queue->Reported = FALSE;
    KeReleaseSpinLock(&Policy->Lock, Irql);

    Builder.Socket = Socket;
    Builder.Buffer = Message->Data;
    Header = LxNlBegin(&Builder, &Request, LX_GENL_ID_MPTCP, 0, sizeof(*Header));
    ((PLX_NLMSGHDR)Message->Data)->Pid = 0;
    Header->Command = Event.Kind;
    Header->Version = 1;
    Listener = Event.Kind == MpEventListenerCreated || Event.Kind == MpEventListenerClosed;
    Subflow = Event.Kind == MpEventSubEstablished || Event.Kind == MpEventSubClosed || Event.Kind == MpEventSubPriority;
    Family = Event.Ipv6 ? LX_AF_INET6 : LX_AF_INET;
    Size = Event.Ipv6 ? 16 : 4;
    if (!Listener)
        LxNlAttrU32(&Builder, LX_MPTCP_TOKEN, Event.Token);
    if (Subflow || Event.Kind == MpEventAnnounced || Event.Kind == MpEventRemoved)
        LxNlAttrU8(&Builder, LX_MPTCP_REMOTE_ID, Event.RemoteId);
    if (Event.Kind != MpEventClosed && Event.Kind != MpEventRemoved)
    {
        LxNlAttr(&Builder, LX_MPTCP_FAMILY, &Family, sizeof(Family));
        if (Event.Kind != MpEventAnnounced)
        {
            LxNlAttr(&Builder, Event.Ipv6 ? LX_MPTCP_SOURCE6 : LX_MPTCP_SOURCE4, Event.Local, Size);
            LxNlAttr(&Builder, LX_MPTCP_SPORT, &Event.LocalPort, sizeof(Event.LocalPort));
        }
        if (!Listener)
        {
            LxNlAttr(&Builder, Event.Ipv6 ? LX_MPTCP_DEST6 : LX_MPTCP_DEST4, Event.Remote, Size);
            if (Event.RemotePort)
                LxNlAttr(&Builder, LX_MPTCP_DPORT, &Event.RemotePort, sizeof(Event.RemotePort));
        }
    }
    if (Subflow)
    {
        LxNlAttrU8(&Builder, LX_MPTCP_LOCAL_ID, Event.LocalId);
        LxNlAttrU8(&Builder, LX_MPTCP_BACKUP, Event.Backup);
        LxNlAttrU32(&Builder, LX_MPTCP_IFINDEX, Event.Interface);
    }
    if (Event.Kind == MpEventCreated || Event.Kind == MpEventEstablished)
        LxNlAttrU8(&Builder, LX_MPTCP_SERVER, Event.Server);
    LxNlEnd(&Builder);
    ASSERT(Builder.Used <= LX_NL_HEADROOM);
    Message->Length = Builder.Used;
    Message->Groups = LX_MPTCP_EVENT_MASK;
    InsertTailList(&Socket->Queue, &Message->Link);
    WriteULongRelease(&Socket->QueueBytes, Socket->QueueBytes + Message->Length);
    KeAcquireSpinLock(&Policy->Lock, &Irql);
    WriteBooleanRelease(&Socket->EventReady, Queue->Count != 0);
    KeReleaseSpinLock(&Policy->Lock, Irql);
    return 0;
}

static
LONG64
LxNlBind(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File)
{
    PLX_NL_SOCKET Socket = File->Object;
    LX_SOCKADDR_NL Address;
    LONG64 Result;

    if (Call->Args[2] < sizeof(Address))
        return -LX_EINVAL;
    Result = LxCopyFromUser(&Address, Call->Args[1], sizeof(Address));
    if (Result != 0)
        return Result;
    if (Address.Family != LX_AF_NETLINK)
        return -LX_EINVAL;

    return LxNlGroups(Socket, Address.Groups, MAXULONG, &Address);
}

static
LONG64
LxNlConnect(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File)
{
    PLX_NL_SOCKET Socket = File->Object;
    LX_SOCKADDR_NL Address;
    LONG64 Result;

    if (Call->Args[2] < sizeof(USHORT))
        return -LX_EINVAL;
    RtlZeroMemory(&Address, sizeof(Address));
    Result = LxCopyFromUser(&Address, Call->Args[1], (SIZE_T)min(Call->Args[2], sizeof(Address)));
    if (Result != 0)
        return Result;
    if (Address.Family == LX_AF_UNSPEC)
    {
        Socket->Connected = FALSE;
        Socket->DstPortId = 0;
        Socket->DstGroup = 0;
        return 0;
    }
    if ((Address.Family != LX_AF_NETLINK) || (Call->Args[2] < sizeof(Address)))
        return -LX_EINVAL;
    LxNlAutobind(Socket);
    Socket->DstPortId = Address.Pid;
    Socket->DstGroup = 0;
    if (Address.Groups != 0)
    {
        ULONG Bit;

        for (Bit = 0; !(Address.Groups & (1UL << Bit)); Bit++)
            ;
        Socket->DstGroup = Bit + 1;
    }
    Socket->Connected = TRUE;
    return 0;
}

static
LONG64
LxNlUnsupported(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File)
{
    UNREFERENCED_PARAMETER(Call);
    UNREFERENCED_PARAMETER(File);
    return -LX_EOPNOTSUPP;
}

static
LONG64
LxNlAccept(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Call);
    UNREFERENCED_PARAMETER(File);
    UNREFERENCED_PARAMETER(Flags);
    return -LX_EOPNOTSUPP;
}

static
LONG64
LxNlName(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File,
    _In_ BOOLEAN Peer)
{
    PLX_NL_SOCKET Socket = File->Object;
    LX_SOCKADDR_NL Address;

    RtlZeroMemory(&Address, sizeof(Address));
    Address.Family = LX_AF_NETLINK;
    if (!Peer)
    {
        LxNlAutobind(Socket);
        Address.Pid = Socket->PortId;
        Address.Groups = ReadULongAcquire(&Socket->Groups);
    }
    else
    {
        Address.Pid = Socket->DstPortId;
        Address.Groups = (Socket->DstGroup != 0) ? (1UL << (Socket->DstGroup - 1)) : 0;
    }
    {
        LONG Available;
        LONG64 Result = LxCopyFromUser(&Available, Call->Args[2], sizeof(Available));

        if (Result != 0)
            return Result;
        if (Available < 0)
            return -LX_EINVAL;
        Result = LxCopyToUser(Call->Args[1], &Address, min((ULONG)Available, sizeof(Address)));
        if (Result == 0)
        {
            Available = sizeof(Address);
            Result = LxCopyToUser(Call->Args[2], &Available, sizeof(Available));
        }
        return Result;
    }
}

static
LONG64
LxNlSendmsg(
    _In_ PLX_FILE File,
    _In_ PLX_MSGHDR Header,
    _In_ BOOLEAN KernelIov,
    _In_ ULONG Flags)
{
    PLX_NL_SOCKET Socket = File->Object;
    LX_NL_BUILDER Builder;
    PLX_IOVEC Vectors;
    ULONG64 Total;
    PUCHAR Data;
    ULONG Offset = 0;
    LONG64 Result;

    UNREFERENCED_PARAMETER(Flags);

    if ((Header->Name != 0) && (Header->NameLength >= (LONG)sizeof(LX_SOCKADDR_NL)))
    {
        LX_SOCKADDR_NL Address;

        Result = LxCopyFromUser(&Address, Header->Name, sizeof(Address));
        if (Result != 0)
            return Result;
        if (Address.Family != LX_AF_NETLINK)
            return -LX_EINVAL;
        if (Address.Pid != 0)
            return -LX_ECONNREFUSED;
    }

    Result = LxSocketGatherIov(Header, KernelIov, &Vectors, &Total);
    if (Result != 0)
        return Result;
    if (Total > (ULONG64)Socket->SendBuffer)
    {
        LxFree(Vectors);
        return -LX_EMSGSIZE;
    }
    Data = LxAllocPaged((SIZE_T)max(Total, 1));
    Builder.Buffer = LxAllocPaged(2 * LX_NL_DATAGRAM + LX_NL_HEADROOM);
    if ((Data == NULL) || (Builder.Buffer == NULL))
    {
        LxFreePaged(Data);
        LxFreePaged(Builder.Buffer);
        LxFree(Vectors);
        return -LX_ENOMEM;
    }
    Result = LxSocketCopyIn(Vectors, Header->IovLength, 0, Data, (ULONG)Total);
    LxFree(Vectors);
    if (Result != 0)
    {
        LxFreePaged(Data);
        LxFreePaged(Builder.Buffer);
        return Result;
    }

    LxNlAutobind(Socket);
    Builder.Socket = Socket;
    Builder.Used = 0;
    Builder.Start = 0;

    while ((Socket->Protocol != LX_NETLINK_KOBJECT_UEVENT) && (Offset + sizeof(LX_NLMSGHDR) <= Total))
    {
        PLX_NLMSGHDR Request = (PLX_NLMSGHDR)(Data + Offset);
        BOOLEAN Replied = FALSE;
        LONG Error = 0;

        if ((Request->Length < sizeof(LX_NLMSGHDR)) || (Request->Length > Total - Offset))
            break;
        if ((Request->Flags & LX_NLM_F_REQUEST) && (Request->Type >= LX_NLMSG_MIN_TYPE))
        {
            if (Socket->Protocol == LX_NETLINK_ROUTE)
                Error = LxNlRoute(&Builder, Request, &Replied);
            else if (Socket->Protocol == LX_NETLINK_SOCK_DIAG)
                Error = LxNlSockDiag(&Builder, Request, &Replied);
            else
                Error = LxNlGeneric(&Builder, Request, &Replied);
            if ((Error != 0) || (Request->Flags & LX_NLM_F_ACK))
                LxNlError(&Builder, Request, Error);
        }
        Offset += LX_NL_ALIGN(Request->Length);
    }

    LxNlFlush(&Builder);
    LxFreePaged(Data);
    LxFreePaged(Builder.Buffer);
    return (LONG64)Total;
}

static
BOOLEAN
LxNlReady(
    _In_ PVOID Context)
{
    PLX_NL_SOCKET Socket = Context;

    return ReadBooleanAcquire(&Socket->EventReady) || ReadULongAcquire(&Socket->QueueBytes) != 0;
}

static
LONG64
LxNlRecvmsg(
    _In_ PLX_FILE File,
    _Inout_ PLX_MSGHDR Header,
    _In_ BOOLEAN KernelIov,
    _In_ ULONG Flags)
{
    PLX_NL_SOCKET Socket = File->Object;
    PLX_NL_MSG Message;
    PLX_IOVEC Vectors;
    ULONG64 Total;
    ULONG Copy, Length, Groups;
    LONG64 Result;

    Result = LxSocketGatherIov(Header, KernelIov, &Vectors, &Total);
    if (Result != 0)
        return Result;

    for (;;)
    {
        KeWaitForSingleObject(&Socket->Lock, Executive, KernelMode, FALSE, NULL);
        if (IsListEmpty(&Socket->Queue) && ReadBooleanAcquire(&Socket->EventReady))
        {
            Result = LxNlEventMessage(Socket);
            if (Result)
            {
                KeSetEvent(&Socket->Lock, IO_NO_INCREMENT, FALSE);
                LxFree(Vectors);
                return Result;
            }
        }
        if (!IsListEmpty(&Socket->Queue))
            break;
        KeSetEvent(&Socket->Lock, IO_NO_INCREMENT, FALSE);
        if ((File->Flags & LX_O_NONBLOCK) || (Flags & LX_MSG_DONTWAIT))
        {
            LxFree(Vectors);
            return -LX_EAGAIN;
        }
        if (Socket->RecvTimeout > 0)
        {
            LARGE_INTEGER Timeout;

            Timeout.QuadPart = -Socket->RecvTimeout;
            Result = LxWaitHead(&Socket->Poll, LxNlReady, Socket, &Timeout);
        }
        else
        {
            Result = LxWaitHead(&Socket->Poll, LxNlReady, Socket, NULL);
        }
        if (Result != 0)
        {
            LxFree(Vectors);
            return Result;
        }
    }

    Message = CONTAINING_RECORD(Socket->Queue.Flink, LX_NL_MSG, Link);
    Length = Message->Length;
    Groups = Message->Groups;
    Copy = (ULONG)min(Total, (ULONG64)Length);
    Result = LxSocketCopyOut(Vectors, Header->IovLength, 0, Message->Data, Copy);
    if (!(Flags & LX_MSG_PEEK))
    {
        RemoveEntryList(&Message->Link);
        WriteULongRelease(&Socket->QueueBytes, Socket->QueueBytes - Length);
        LxFree(Message);
    }
    KeSetEvent(&Socket->Lock, IO_NO_INCREMENT, FALSE);
    LxFree(Vectors);
    Header->Flags = (Length > Total) ? LX_MSG_TRUNC : 0;
    Header->ControlLength = 0;
    if ((Result == 0) && (Header->Name != 0) && (Header->NameLength > 0))
    {
        LX_SOCKADDR_NL Address;

        RtlZeroMemory(&Address, sizeof(Address));
        Address.Family = LX_AF_NETLINK;
        Address.Groups = Groups;
        Result = LxCopyToUser(Header->Name, &Address, min((ULONG)Header->NameLength, sizeof(Address)));
        Header->NameLength = sizeof(Address);
    }
    else
    {
        Header->NameLength = 0;
    }
    if (Result == 0)
        Result = (Flags & LX_MSG_TRUNC) ? (LONG64)Length : (LONG64)Copy;
    return Result;
}

static
LONG64
LxNlSetsockopt(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File)
{
    PLX_NL_SOCKET Socket = File->Object;
    ULONG Level = (ULONG)Call->Args[1], Name = (ULONG)Call->Args[2];
    LONG Value = 0;
    LONG64 Result;

    if (Level == LX_SOL_SOCKET)
    {
        switch (Name)
        {
            case LX_SO_ATTACH_FILTER:
            case LX_SO_DETACH_FILTER:
            case LX_SO_LOCK_FILTER:
            case LX_SO_ATTACH_BPF:
            case LX_SO_TIMESTAMP:
            case LX_SO_PRIORITY:
            case LX_SO_REUSEADDR:
            case LX_SO_REUSEPORT:
                return 0;
            case LX_SO_RCVTIMEO_OLD:
            case LX_SO_RCVTIMEO_NEW:
            {
                LX_TIMEVAL Timeval;

                if (Call->Args[4] < sizeof(Timeval))
                    return -LX_EINVAL;
                Result = LxCopyFromUser(&Timeval, Call->Args[3], sizeof(Timeval));
                if (Result == 0)
                    Socket->RecvTimeout = LxSocketTimeout(&Timeval);
                return Result;
            }
            case LX_SO_SNDTIMEO_OLD:
            case LX_SO_SNDTIMEO_NEW:
                return 0;
        }
    }
    else if (Level != LX_SOL_NETLINK)
    {
        return -LX_ENOPROTOOPT;
    }

    Result = LxSockoptInt(Call->Args[3], Call->Args[4], &Value);
    if (Result != 0)
        return Result;

    if (Level == LX_SOL_SOCKET)
    {
        switch (Name)
        {
            case LX_SO_RCVBUF:
            case LX_SO_RCVBUFFORCE:
                Socket->RecvBuffer = (LONG)max(min((LONG64)Value * 2, 64 * 1024 * 1024), 2304);
                return 0;
            case LX_SO_SNDBUF:
            case LX_SO_SNDBUFFORCE:
                Socket->SendBuffer = (LONG)max(min((LONG64)Value * 2, 64 * 1024 * 1024), 4608);
                return 0;
            case LX_SO_PASSCRED:
                Socket->PassCred = (Value != 0);
                return 0;
        }
        DPRINT1("Linux netlink option level %lu name %lu is not supported\n", Level, Name);
        return -LX_ENOPROTOOPT;
    }

    switch (Name)
    {
        case LX_NETLINK_ADD_MEMBERSHIP:
        case LX_NETLINK_DROP_MEMBERSHIP:
            if (Value <= 0)
                return -LX_EINVAL;
            LxNlAutobind(Socket);
            if (Value > 32)
                return Socket->Protocol == LX_NETLINK_GENERIC ? -LX_EINVAL : 0;
            if (Name == LX_NETLINK_ADD_MEMBERSHIP)
                return LxNlGroups(Socket, 1UL << (Value - 1), 0, NULL);
            return LxNlGroups(Socket, 0, 1UL << (Value - 1), NULL);
        case LX_NETLINK_PKTINFO:
            Socket->PktInfo = (Value != 0);
            return 0;
        case LX_NETLINK_BROADCAST_ERROR:
            Socket->BroadcastError = (Value != 0);
            return 0;
        case LX_NETLINK_NO_ENOBUFS:
            WriteBooleanRelease(&Socket->NoEnobufs, Value != 0);
            return 0;
        case LX_NETLINK_LISTEN_ALL_NSID:
            Socket->ListenAllNsid = (Value != 0);
            return 0;
        case LX_NETLINK_CAP_ACK:
            Socket->CapAck = (Value != 0);
            return 0;
        case LX_NETLINK_EXT_ACK:
            Socket->ExtAck = (Value != 0);
            return 0;
        case LX_NETLINK_GET_STRICT_CHK:
            Socket->StrictCheck = (Value != 0);
            return 0;
    }
    DPRINT1("Linux netlink option level %lu name %lu is not supported\n", Level, Name);
    return -LX_ENOPROTOOPT;
}

static
LONG64
LxNlGetsockopt(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File)
{
    PLX_NL_SOCKET Socket = File->Object;
    ULONG Level = (ULONG)Call->Args[1], Name = (ULONG)Call->Args[2];
    LONG Value;

    if (Level == LX_SOL_SOCKET)
    {
        switch (Name)
        {
            case LX_SO_TYPE:
                Value = (LONG)Socket->Type;
                break;
            case LX_SO_DOMAIN:
                Value = LX_AF_NETLINK;
                break;
            case LX_SO_PROTOCOL:
                Value = (LONG)Socket->Protocol;
                break;
            case LX_SO_ERROR:
            case LX_SO_ACCEPTCONN:
                Value = 0;
                break;
            case LX_SO_RCVBUF:
                Value = Socket->RecvBuffer;
                break;
            case LX_SO_SNDBUF:
                Value = Socket->SendBuffer;
                break;
            case LX_SO_PASSCRED:
                Value = Socket->PassCred;
                break;
            default:
                return -LX_ENOPROTOOPT;
        }
        return LxSockoptReturn(Call, &Value, sizeof(Value));
    }
    if (Level != LX_SOL_NETLINK)
        return -LX_ENOPROTOOPT;

    switch (Name)
    {
        case LX_NETLINK_PKTINFO:
            Value = Socket->PktInfo;
            break;
        case LX_NETLINK_BROADCAST_ERROR:
            Value = Socket->BroadcastError;
            break;
        case LX_NETLINK_NO_ENOBUFS:
            Value = ReadBooleanAcquire(&Socket->NoEnobufs);
            break;
        case LX_NETLINK_LISTEN_ALL_NSID:
            Value = Socket->ListenAllNsid;
            break;
        case LX_NETLINK_CAP_ACK:
            Value = Socket->CapAck;
            break;
        case LX_NETLINK_EXT_ACK:
            Value = Socket->ExtAck;
            break;
        case LX_NETLINK_GET_STRICT_CHK:
            Value = Socket->StrictCheck;
            break;
        case LX_NETLINK_LIST_MEMBERSHIPS:
            Value = (LONG)ReadULongAcquire(&Socket->Groups);
            break;
        default:
            return -LX_ENOPROTOOPT;
    }
    return LxSockoptReturn(Call, &Value, sizeof(Value));
}

static
LONG64
LxNlRead(
    _In_ PLX_FILE File,
    _In_ ULONG64 Buffer,
    _In_ ULONG64 Length,
    _Inout_opt_ PLONG64 Offset)
{
    LX_MSGHDR Header;
    LX_IOVEC Vector;

    UNREFERENCED_PARAMETER(Offset);
    if (Length == 0)
        return 0;
    RtlZeroMemory(&Header, sizeof(Header));
    Vector.Base = Buffer;
    Vector.Length = Length;
    Header.Iov = (ULONG64)(ULONG_PTR)&Vector;
    Header.IovLength = 1;
    return LxNlRecvmsg(File, &Header, TRUE, 0);
}

static
LONG64
LxNlWrite(
    _In_ PLX_FILE File,
    _In_ ULONG64 Buffer,
    _In_ ULONG64 Length,
    _Inout_opt_ PLONG64 Offset)
{
    LX_MSGHDR Header;
    LX_IOVEC Vector;

    UNREFERENCED_PARAMETER(Offset);
    RtlZeroMemory(&Header, sizeof(Header));
    Vector.Base = Buffer;
    Vector.Length = Length;
    Header.Iov = (ULONG64)(ULONG_PTR)&Vector;
    Header.IovLength = 1;
    return LxNlSendmsg(File, &Header, TRUE, 0);
}

static
ULONG
LxNlPoll(
    _In_ PLX_FILE File,
    _In_opt_ PLX_POLL_ENTRY Entry)
{
    PLX_NL_SOCKET Socket = File->Object;
    ULONG Mask = LX_POLLOUT | LX_POLLWRNORM;

    if (Entry != NULL)
        LxPollAdd(&Socket->Poll, Entry);
    if (LxNlReady(Socket))
        Mask |= LX_POLLIN | LX_POLLRDNORM;
    return Mask;
}

static
LONG
LxNlStat(
    _In_ PLX_FILE File,
    _Out_ PLX_STAT Stat)
{
    RtlZeroMemory(Stat, sizeof(*Stat));
    Stat->Mode = LX_S_IFSOCK | 0777;
    Stat->Nlink = 1;
    Stat->Ino = File->Ino;
    Stat->BlkSize = 4096;
    return 0;
}

static
VOID
LxNlRelease(
    _In_ PLX_FILE File)
{
    PLX_NL_SOCKET Socket = File->Object;
    KIRQL OldIrql;

    if (Socket == NULL)
        return;
    LxNlGroups(Socket, 0, MAXULONG, NULL);
    LxFree(Socket->Events);
    KeAcquireSpinLock(&LxNlSocketsLock, &OldIrql);
    RemoveEntryList(&Socket->GlobalLink);
    KeReleaseSpinLock(&LxNlSocketsLock, OldIrql);
    while (!IsListEmpty(&Socket->Queue))
        LxFree(CONTAINING_RECORD(RemoveHeadList(&Socket->Queue), LX_NL_MSG, Link));
    LxNsDereference(Socket->NetNs);
    LxInstanceDereference(Socket->Instance);
    LxFree(Socket);
}

const LX_SOCKET_OPS LxNetlinkSocketOps =
{
    LxNlBind,
    LxNlUnsupported,
    LxNlConnect,
    LxNlAccept,
    LxNlName,
    LxNlSendmsg,
    LxNlRecvmsg,
    LxNlUnsupported,
    LxNlSetsockopt,
    LxNlGetsockopt
};

#define LX_SIOCGIFNAME              0x8910
#define LX_SIOCGIFCONF              0x8912
#define LX_SIOCGIFFLAGS             0x8913
#define LX_SIOCSIFFLAGS             0x8914
#define LX_SIOCGIFADDR              0x8915
#define LX_SIOCGIFBRDADDR           0x8919
#define LX_SIOCGIFNETMASK           0x891B
#define LX_SIOCGIFMETRIC            0x891D
#define LX_SIOCGIFMTU               0x8921
#define LX_SIOCGIFHWADDR            0x8927
#define LX_SIOCGIFINDEX             0x8933
#define LX_SIOCGIFTXQLEN            0x8942

typedef struct _LX_IFREQ
{
    CHAR Name[16];
    union
    {
        struct
        {
            USHORT Family;
            UCHAR Data[14];
        } Addr;
        LONG Value;
        SHORT Flags;
        UCHAR Raw[24];
    } u;
} LX_IFREQ, *PLX_IFREQ;

C_ASSERT(sizeof(LX_IFREQ) == 40);

typedef struct _LX_IFCONF
{
    LONG Length;
    LONG Padding;
    ULONG64 Buffer;
} LX_IFCONF;

static
VOID
LxNlPutInet(
    _Out_ PLX_IFREQ Request,
    _In_ ULONG Address)
{
    RtlZeroMemory(&Request->u, sizeof(Request->u));
    Request->u.Addr.Family = LX_AF_INET;
    RtlCopyMemory(&Request->u.Addr.Data[2], &Address, sizeof(Address));
}

static
PLX_NL_LINK
LxNlLinkByIndex(
    _In_ PLX_NL_STATE State,
    _In_ ULONG Index)
{
    ULONG Item;

    for (Item = 0; Item < State->LinkCount; Item++)
    {
        if (State->Links[Item].Index == Index)
            return &State->Links[Item];
    }
    return NULL;
}

static
LONG64
LxNlIfconf(
    _In_ PLX_NL_STATE State,
    _In_ ULONG64 Argument)
{
    LX_IFCONF Conf;
    LX_IFREQ Request;
    ULONG Index, Used = 0;
    LONG64 Result;

    Result = LxCopyFromUser(&Conf, Argument, sizeof(Conf));
    if (Result != 0)
        return Result;
    for (Index = 0; Index < State->AddressCount; Index++)
    {
        PLX_NL_LINK Link = LxNlLinkByIndex(State, State->Addresses[Index].Index);

        if (Link == NULL)
            continue;
        if (Conf.Buffer != 0)
        {
            if ((Conf.Length < 0) || (Used + sizeof(Request) > (ULONG)Conf.Length))
                break;
            RtlZeroMemory(&Request, sizeof(Request));
            RtlStringCbCopyA(Request.Name, sizeof(Request.Name), Link->Name);
            LxNlPutInet(&Request, State->Addresses[Index].Address);
            Result = LxCopyToUser(Conf.Buffer + Used, &Request, sizeof(Request));
            if (Result != 0)
                return Result;
        }
        Used += sizeof(Request);
    }
    Conf.Length = (LONG)Used;
    return LxCopyToUser(Argument, &Conf, sizeof(Conf));
}

LONG64
LxNetDeviceIoctl(
    _In_ PLX_PROCESS Process,
    _In_ ULONG Request,
    _In_ ULONG64 Argument)
{
    PLX_NS NetNs = LxProcessNs(Process, LxNsNet);
    PLX_NL_ADDRESS Address = NULL;
    PLX_NL_LINK Link = NULL;
    PLX_NL_STATE State;
    LX_IFREQ IfReq;
    ULONG Index;
    LONG64 Result = 0;

    switch (Request)
    {
        case LX_SIOCGIFNAME:
        case LX_SIOCGIFCONF:
        case LX_SIOCGIFFLAGS:
        case LX_SIOCSIFFLAGS:
        case LX_SIOCGIFADDR:
        case LX_SIOCGIFBRDADDR:
        case LX_SIOCGIFNETMASK:
        case LX_SIOCGIFMETRIC:
        case LX_SIOCGIFMTU:
        case LX_SIOCGIFHWADDR:
        case LX_SIOCGIFINDEX:
        case LX_SIOCGIFTXQLEN:
            break;
        default:
            return -LX_ENOTTY;
    }

    if (Request != LX_SIOCGIFCONF)
    {
        Result = LxCopyFromUser(&IfReq, Argument, sizeof(IfReq));
        if (Result != 0)
            return Result;
        IfReq.Name[sizeof(IfReq.Name) - 1] = '\0';
    }

    State = LxNlSnapshot(NetNs);
    if (State == NULL)
        return -LX_ENOMEM;

    if (Request == LX_SIOCGIFCONF)
    {
        Result = LxNlIfconf(State, Argument);
        LxNlFreeState(State);
        return Result;
    }

    if (Request == LX_SIOCGIFNAME)
    {
        Link = (IfReq.u.Value > 0) ? LxNlLinkByIndex(State, (ULONG)IfReq.u.Value) : NULL;
    }
    else
    {
        for (Index = 0; Index < State->LinkCount; Index++)
        {
            if (strcmp(IfReq.Name, State->Links[Index].Name) == 0)
            {
                Link = &State->Links[Index];
                break;
            }
        }
    }
    if (Link == NULL)
    {
        LxNlFreeState(State);
        return -LX_ENODEV;
    }
    for (Index = 0; Index < State->AddressCount; Index++)
    {
        if (State->Addresses[Index].Index == Link->Index)
        {
            Address = &State->Addresses[Index];
            break;
        }
    }

    switch (Request)
    {
        case LX_SIOCGIFNAME:
            RtlStringCbCopyA(IfReq.Name, sizeof(IfReq.Name), Link->Name);
            break;

        case LX_SIOCGIFINDEX:
            IfReq.u.Value = (LONG)Link->Index;
            break;

        case LX_SIOCGIFFLAGS:
            IfReq.u.Flags = (SHORT)((Link->Up ? LX_IFF_UP : 0) |
                                    (Link->Loopback ? LX_IFF_LOOPBACK : (LX_IFF_BROADCAST | LX_IFF_MULTICAST)) |
                                    (Link->Running ? LX_IFF_RUNNING : 0));
            break;

        case LX_SIOCSIFFLAGS:
            Result = LxNlChangeFlags(NetNs, Link, (USHORT)IfReq.u.Flags, MAXULONG);
            break;

        case LX_SIOCGIFMTU:
            IfReq.u.Value = (LONG)Link->Mtu;
            break;

        case LX_SIOCGIFMETRIC:
            IfReq.u.Value = 0;
            break;

        case LX_SIOCGIFTXQLEN:
            IfReq.u.Value = 1000;
            break;

        case LX_SIOCGIFHWADDR:
            RtlZeroMemory(&IfReq.u, sizeof(IfReq.u));
            IfReq.u.Addr.Family = Link->Loopback ? LX_ARPHRD_LOOPBACK : LX_ARPHRD_ETHER;
            if (!Link->Loopback)
                RtlCopyMemory(IfReq.u.Addr.Data, Link->Mac, min(Link->MacLength, sizeof(IfReq.u.Addr.Data)));
            break;

        case LX_SIOCGIFADDR:
        case LX_SIOCGIFNETMASK:
        case LX_SIOCGIFBRDADDR:
            if (Address == NULL)
                Result = -LX_EADDRNOTAVAIL;
            else if (Request == LX_SIOCGIFADDR)
                LxNlPutInet(&IfReq, Address->Address);
            else if (Request == LX_SIOCGIFNETMASK)
                LxNlPutInet(&IfReq, Address->Mask);
            else
                LxNlPutInet(&IfReq, (((Address->Address & 0xFF) == 127) || (Address->Mask == 0xFFFFFFFF)) ?
                                    0 : (Address->Address | ~Address->Mask));
            break;
    }

    LxNlFreeState(State);
    if ((Result == 0) && (Request != LX_SIOCSIFFLAGS))
        Result = LxCopyToUser(Argument, &IfReq, sizeof(IfReq));
    return Result;
}
