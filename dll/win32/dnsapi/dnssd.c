/*
 * PROJECT:     LiberNT DNS API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DNS-SD service registration over multicast DNS
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <iphlpapi.h>
#include <netioapi.h>

#include "mdns.h"

#define NDEBUG
#include <debug.h>

#define MDNS_PORT       5353
#define MDNS_GROUP      0xe00000fb
#define MAX_INTERFACES  32
#define MAX_ADDRESSES   128
#define MAX_RENAMES     16
#define RENAME_ROOM     32
#define RECORD_KINDS    6
#define MAX_PREFIXES    4
#define FAMILIES        2
#define HANDLES         (2 + FAMILIES)
/* A quarter of the shortest record lifetime, RFC 6762 section 5.4 */
#define UNICAST_WINDOW  30000

enum
{
    FamilyIpv4,
    FamilyIpv6
};

typedef struct _LINK
{
    ULONG Index[FAMILIES];
    ULONG Address;
    ULONG Mask;
    IN6_ADDR Address6;
    IN6_ADDR Global[MAX_PREFIXES];
    ULONG GlobalBits[MAX_PREFIXES];
    ULONG Globals;
    BOOL Has[FAMILIES];
    ULONGLONG Multicast[FAMILIES][RECORD_KINDS];
} LINK, *PLINK;

typedef struct _PACKET
{
    SOCKADDR_INET From;
    int Family;
    ULONG Index;
    BOOL ToGroup;
    int Length;
    unsigned char Data[MDNS_MAX_MESSAGE];
} PACKET, *PPACKET;

typedef struct _REGISTRATION
{
    LIST_ENTRY Entry;
    PVOID Id;
    PDNS_SERVICE_INSTANCE Instance;
    PDNS_SERVICE_REGISTER_COMPLETE Callback;
    PVOID Context;
    PDNS_SERVICE_REGISTER_COMPLETE StopCallback;
    PVOID StopContext;
    HANDLE StopEvent;
    HMODULE Module;
    ULONG InterfaceIndex;
    PWSTR Requested;
    ULONG Renames;
    BOOL Announced;
    BOOL Cancelled;
    BOOL Reprobing;
    ULONG Sent;
    ULONGLONG Due;
    PWSTR Reported;

    MDNS_SERVICE Service;
    IP4_ADDRESS Ip4;
    IP6_ADDRESS Ip6;
    SOCKET Socket[FAMILIES];
    LPFN_WSARECVMSG ReceiveMessage;
    LINK Links[MAX_INTERFACES];
    ULONG LinkCount;
} REGISTRATION, *PREGISTRATION;

static SRWLOCK RegistrationLock = SRWLOCK_INIT;
static LIST_ENTRY Registrations = { &Registrations, &Registrations };
static ULONG_PTR NextId;

static PWSTR
CopyString(PCWSTR String)
{
    SIZE_T Size;
    PWSTR Copy;

    if (!String)
        return NULL;

    Size = (wcslen(String) + 1) * sizeof(WCHAR);
    Copy = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Copy)
        memcpy(Copy, String, Size);
    return Copy;
}

static PVOID
CopyData(const VOID *Data, SIZE_T Size)
{
    PVOID Copy;

    if (!Data)
        return NULL;

    Copy = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Copy)
        memcpy(Copy, Data, Size);
    return Copy;
}

static VOID
FreeStrings(PWSTR *Strings, DWORD Count)
{
    DWORD i;

    if (!Strings)
        return;

    for (i = 0; i < Count; i++)
        HeapFree(GetProcessHeap(), 0, Strings[i]);
    HeapFree(GetProcessHeap(), 0, Strings);
}

VOID WINAPI
DnsServiceFreeInstance(PDNS_SERVICE_INSTANCE Instance)
{
    if (!Instance)
        return;

    HeapFree(GetProcessHeap(), 0, Instance->pszInstanceName);
    HeapFree(GetProcessHeap(), 0, Instance->pszHostName);
    HeapFree(GetProcessHeap(), 0, Instance->ip4Address);
    HeapFree(GetProcessHeap(), 0, Instance->ip6Address);
    FreeStrings(Instance->keys, Instance->dwPropertyCount);
    FreeStrings(Instance->values, Instance->dwPropertyCount);
    HeapFree(GetProcessHeap(), 0, Instance);
}

static PWSTR *
CopyStrings(PCWSTR *Strings, DWORD Count)
{
    PWSTR *Copy;
    DWORD i;

    Copy = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Count * sizeof(*Copy));
    if (!Copy)
        return NULL;

    for (i = 0; i < Count; i++)
    {
        Copy[i] = CopyString(Strings[i]);
        if (!Copy[i] && Strings[i])
        {
            FreeStrings(Copy, Count);
            return NULL;
        }
    }
    return Copy;
}

PDNS_SERVICE_INSTANCE WINAPI
DnsServiceConstructInstance(PCWSTR pServiceName,
                            PCWSTR pHostName,
                            PIP4_ADDRESS pIp4,
                            PIP6_ADDRESS pIp6,
                            WORD wPort,
                            WORD wPriority,
                            WORD wWeight,
                            DWORD dwPropertiesCount,
                            PCWSTR *keys,
                            PCWSTR *values)
{
    PDNS_SERVICE_INSTANCE Instance;

    if (!pServiceName || !pHostName || (dwPropertiesCount && (!keys || !values)) ||
        dwPropertiesCount > MAXUSHORT)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    Instance = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Instance));
    if (!Instance)
        goto Failed;

    Instance->wPort = wPort;
    Instance->wPriority = wPriority;
    Instance->wWeight = wWeight;
    Instance->pszInstanceName = CopyString(pServiceName);
    Instance->pszHostName = CopyString(pHostName);
    Instance->ip4Address = CopyData(pIp4, sizeof(*pIp4));
    Instance->ip6Address = CopyData(pIp6, sizeof(*pIp6));
    if (!Instance->pszInstanceName || !Instance->pszHostName ||
        (pIp4 && !Instance->ip4Address) || (pIp6 && !Instance->ip6Address))
    {
        goto Failed;
    }

    if (dwPropertiesCount)
    {
        Instance->dwPropertyCount = dwPropertiesCount;
        Instance->keys = CopyStrings(keys, dwPropertiesCount);
        Instance->values = CopyStrings(values, dwPropertiesCount);
        if (!Instance->keys || !Instance->values)
            goto Failed;
    }
    return Instance;

Failed:
    DnsServiceFreeInstance(Instance);
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return NULL;
}

static PDNS_SERVICE_INSTANCE
CopyInstance(PDNS_SERVICE_INSTANCE Instance)
{
    PDNS_SERVICE_INSTANCE Copy;

    Copy = DnsServiceConstructInstance(Instance->pszInstanceName,
                                       Instance->pszHostName,
                                       Instance->ip4Address,
                                       Instance->ip6Address,
                                       Instance->wPort,
                                       Instance->wPriority,
                                       Instance->wWeight,
                                       Instance->dwPropertyCount,
                                       (PCWSTR *)Instance->keys,
                                       (PCWSTR *)Instance->values);
    if (Copy)
        Copy->dwInterfaceIndex = Instance->dwInterfaceIndex;
    return Copy;
}

static char *
ToUtf8(PCWSTR String)
{
    char *Utf8;
    int Size;

    if (!String)
        return NULL;

    Size = WideCharToMultiByte(CP_UTF8, 0, String, -1, NULL, 0, NULL, NULL);
    if (!Size)
        return NULL;
    Utf8 = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Utf8)
        WideCharToMultiByte(CP_UTF8, 0, String, -1, Utf8, Size, NULL, NULL);
    return Utf8;
}

static VOID
FreeService(MDNS_SERVICE *Service)
{
    unsigned int i;

    HeapFree(GetProcessHeap(), 0, (PVOID)Service->InstanceName);
    HeapFree(GetProcessHeap(), 0, (PVOID)Service->HostName);
    for (i = 0; i < Service->PropertyCount; i++)
    {
        if (Service->Keys)
            HeapFree(GetProcessHeap(), 0, Service->Keys[i]);
        if (Service->Values)
            HeapFree(GetProcessHeap(), 0, Service->Values[i]);
    }
    HeapFree(GetProcessHeap(), 0, Service->Keys);
    HeapFree(GetProcessHeap(), 0, Service->Values);
}

static VOID
FreeRegistration(PREGISTRATION Registration)
{
    if (Registration->StopEvent)
        CloseHandle(Registration->StopEvent);
    FreeService(&Registration->Service);
    DnsServiceFreeInstance(Registration->Instance);
    HeapFree(GetProcessHeap(), 0, Registration->Requested);
    HeapFree(GetProcessHeap(), 0, Registration->Reported);
    HeapFree(GetProcessHeap(), 0, Registration);
}

static BOOL
InitService(PREGISTRATION Registration)
{
    PDNS_SERVICE_INSTANCE Instance = Registration->Instance;
    MDNS_SERVICE *Service = &Registration->Service;
    DWORD i;

    Service->InstanceName = ToUtf8(Instance->pszInstanceName);
    Service->HostName = ToUtf8(Instance->pszHostName);
    if (!Service->InstanceName || !Service->HostName)
        return FALSE;

    if (Instance->ip4Address)
    {
        Registration->Ip4 = *Instance->ip4Address;
        Service->Ip4 = (const unsigned char *)&Registration->Ip4;
    }
    if (Instance->ip6Address)
    {
        Registration->Ip6 = *Instance->ip6Address;
        Service->Ip6 = (const unsigned char *)&Registration->Ip6;
    }
    Service->Port = Instance->wPort;
    Service->Priority = Instance->wPriority;
    Service->Weight = Instance->wWeight;
    Service->PropertyCount = Instance->dwPropertyCount;
    if (!Service->PropertyCount)
        return TRUE;

    Service->Keys = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                              Service->PropertyCount * sizeof(*Service->Keys));
    Service->Values = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                                Service->PropertyCount * sizeof(*Service->Values));
    if (!Service->Keys || !Service->Values)
        return FALSE;

    for (i = 0; i < Service->PropertyCount; i++)
    {
        Service->Keys[i] = ToUtf8(Instance->keys[i]);
        Service->Values[i] = ToUtf8(Instance->values[i]);
        if (!Service->Keys[i] || (!Service->Values[i] && Instance->values[i]))
            return FALSE;
    }
    return TRUE;
}

/* Windows appends "(1)", "(2)" and so on to the instance label of a name that is in use */
static BOOL
Rename(PREGISTRATION Registration)
{
    PCWSTR Original = Registration->Requested, Suffix = NULL, Next;
    WCHAR Number[16];
    PWSTR Name;
    SIZE_T Length;
    int Label;
    char *Utf8;

    for (Next = Original; *Next; Next++)
    {
        if (!_wcsnicmp(Next, L"._tcp", 5) || !_wcsnicmp(Next, L"._udp", 5))
            Suffix = Next;
    }
    if (!Suffix)
        return FALSE;
    while (Suffix > Original && Suffix[-1] != L'.')
        Suffix--;
    if (Suffix == Original)
        return FALSE;
    Suffix--;

    _snwprintf(Number, ARRAYSIZE(Number), L"(%lu)", ++Registration->Renames);

    /* A DNS label holds 63 bytes, and the number has to fit in it */
    Label = (int)(Suffix - Original);
    while (Label > 0 &&
           WideCharToMultiByte(CP_UTF8, 0, Original, Label, NULL, 0, NULL, NULL) +
           (int)wcslen(Number) > 63)
    {
        Label--;
        if (Label > 0 && IS_HIGH_SURROGATE(Original[Label - 1]))
            Label--;
    }

    Length = Label + wcslen(Number) + wcslen(Suffix) + 1;
    Name = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!Name)
        return FALSE;
    memcpy(Name, Original, Label * sizeof(WCHAR));
    wcscpy(Name + Label, Number);
    wcscat(Name, Suffix);
    Utf8 = ToUtf8(Name);
    if (!Utf8)
    {
        HeapFree(GetProcessHeap(), 0, Name);
        return FALSE;
    }

    HeapFree(GetProcessHeap(), 0, Registration->Instance->pszInstanceName);
    Registration->Instance->pszInstanceName = Name;
    HeapFree(GetProcessHeap(), 0, (PVOID)Registration->Service.InstanceName);
    Registration->Service.InstanceName = Utf8;
    return TRUE;
}

static BOOL
NameInUse(PREGISTRATION Self)
{
    PREGISTRATION Registration;
    PLIST_ENTRY Entry;

    for (Entry = Registrations.Flink; Entry != &Registrations; Entry = Entry->Flink)
    {
        Registration = CONTAINING_RECORD(Entry, REGISTRATION, Entry);
        if (Registration != Self &&
            !_wcsicmp(Registration->Instance->pszInstanceName, Self->Instance->pszInstanceName))
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* Takes the next name that no registration of this process uses, with RegistrationLock held */
static BOOL
RenameToUnused(PREGISTRATION Registration)
{
    do
    {
        if (Registration->Renames >= MAX_RENAMES || !Rename(Registration))
            return FALSE;
    } while (NameInUse(Registration));
    return TRUE;
}

static const IN6_ADDR Group6 = { { { 0xff, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xfb } } };

static VOID
ReadLink(PLINK Link, PIP_ADAPTER_ADDRESSES Adapter)
{
    PIP_ADAPTER_UNICAST_ADDRESS Unicast;
    const SOCKADDR_INET *Address;

    ZeroMemory(Link, sizeof(*Link));
    Link->Index[FamilyIpv4] = Adapter->IfIndex;
    Link->Index[FamilyIpv6] = Adapter->Ipv6IfIndex;
    for (Unicast = Adapter->FirstUnicastAddress; Unicast; Unicast = Unicast->Next)
    {
        Address = (const SOCKADDR_INET *)Unicast->Address.lpSockaddr;
        if (Address->si_family == AF_INET && !Link->Has[FamilyIpv4])
        {
            Link->Has[FamilyIpv4] = TRUE;
            Link->Address = Address->Ipv4.sin_addr.s_addr;
        }
        else if (Address->si_family == AF_INET6 && IN6_IS_ADDR_LINKLOCAL(&Address->Ipv6.sin6_addr))
        {
            Link->Has[FamilyIpv6] = TRUE;
            Link->Address6 = Address->Ipv6.sin6_addr;
        }
        else if (Address->si_family == AF_INET6 && Link->Globals < MAX_PREFIXES)
        {
            Link->Global[Link->Globals] = Address->Ipv6.sin6_addr;
            Link->GlobalBits[Link->Globals++] = Unicast->OnLinkPrefixLength;
        }
    }
}

static VOID
FindInterfaces(PREGISTRATION Registration)
{
    PIP_ADAPTER_ADDRESSES Adapters = NULL, Adapter;
    ULONG Size = 16 * 1024, Error, Flags, i;
    PIP_ADAPTER_ADDRESSES Loopback = NULL;

    Registration->LinkCount = 0;
    Flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    for (i = 0; i < 3; i++)
    {
        Adapters = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Adapters)
            return;
        Error = GetAdaptersAddresses(AF_UNSPEC, Flags, NULL, Adapters, &Size);
        if (Error == NO_ERROR)
            break;
        HeapFree(GetProcessHeap(), 0, Adapters);
        Adapters = NULL;
        if (Error != ERROR_BUFFER_OVERFLOW)
            return;
    }

    for (Adapter = Adapters; Adapter; Adapter = Adapter->Next)
    {
        if (Adapter->OperStatus != IfOperStatusUp || !Adapter->FirstUnicastAddress ||
            (Registration->InterfaceIndex && Adapter->IfIndex != Registration->InterfaceIndex))
        {
            continue;
        }

        if (Adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
            Loopback = Adapter;
        else if (Registration->LinkCount < MAX_INTERFACES)
            ReadLink(&Registration->Links[Registration->LinkCount++], Adapter);
    }

    for (i = 0; i < Registration->LinkCount; i++)
    {
        if (Registration->Links[i].Has[FamilyIpv4] || Registration->Links[i].Has[FamilyIpv6])
            break;
    }
    if (i == Registration->LinkCount && i < MAX_INTERFACES && Loopback)
        ReadLink(&Registration->Links[Registration->LinkCount++], Loopback);
    HeapFree(GetProcessHeap(), 0, Adapters);
}

static VOID
CloseSockets(PREGISTRATION Registration)
{
    int Family;

    for (Family = 0; Family < FAMILIES; Family++)
    {
        if (Registration->Socket[Family] != INVALID_SOCKET)
            closesocket(Registration->Socket[Family]);
        Registration->Socket[Family] = INVALID_SOCKET;
    }
}

static BOOL
OpenSocket(PREGISTRATION Registration, int Family)
{
    GUID Extension = WSAID_WSARECVMSG;
    SOCKADDR_INET Local;
    struct ip_mreq Group;
    struct ipv6_mreq Membership;
    DWORD Enable = TRUE, Ttl = 255, Bytes, Joined = 0, i;
    int Level = Family == FamilyIpv4 ? IPPROTO_IP : IPPROTO_IPV6, Size;
    SOCKET Socket;

    Socket = socket(Family == FamilyIpv4 ? AF_INET : AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (Socket == INVALID_SOCKET)
        return FALSE;
    Registration->Socket[Family] = Socket;

    ZeroMemory(&Local, sizeof(Local));
    if (Family == FamilyIpv4)
    {
        Local.Ipv4.sin_family = AF_INET;
        Local.Ipv4.sin_port = htons(MDNS_PORT);
        Size = sizeof(Local.Ipv4);
    }
    else
    {
        Local.Ipv6.sin6_family = AF_INET6;
        Local.Ipv6.sin6_port = htons(MDNS_PORT);
        Size = sizeof(Local.Ipv6);
        setsockopt(Socket, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&Enable, sizeof(Enable));
    }

    if (setsockopt(Socket, SOL_SOCKET, SO_REUSEADDR, (const char *)&Enable, sizeof(Enable)) ||
        bind(Socket, (struct sockaddr *)&Local, Size) ||
        setsockopt(Socket, Level, Family == FamilyIpv4 ? IP_PKTINFO : IPV6_PKTINFO,
                   (const char *)&Enable, sizeof(Enable)) ||
        WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Extension, sizeof(Extension),
                 &Registration->ReceiveMessage, sizeof(Registration->ReceiveMessage), &Bytes, NULL, NULL))
    {
        return FALSE;
    }

    for (i = 0; i < Registration->LinkCount; i++)
    {
        if (!Registration->Links[i].Has[Family])
            continue;

        if (Family == FamilyIpv4)
        {
            Group.imr_multiaddr.s_addr = htonl(MDNS_GROUP);
            Group.imr_interface.s_addr = Registration->Links[i].Address;
            if (!setsockopt(Socket, Level, IP_ADD_MEMBERSHIP, (const char *)&Group, sizeof(Group)))
                Joined++;
        }
        else
        {
            Membership.ipv6mr_multiaddr = Group6;
            Membership.ipv6mr_interface = Registration->Links[i].Index[FamilyIpv6];
            if (!setsockopt(Socket, Level, IPV6_ADD_MEMBERSHIP, (const char *)&Membership, sizeof(Membership)))
                Joined++;
        }
    }
    setsockopt(Socket, Level, Family == FamilyIpv4 ? IP_MULTICAST_TTL : IPV6_MULTICAST_HOPS,
               (const char *)&Ttl, sizeof(Ttl));
    return Joined != 0;
}

/* Joins every interface again, and succeeds when either family works */
static BOOL
Listen(PREGISTRATION Registration, HANDLE *Events)
{
    BOOL Open = FALSE;
    int Family;

    CloseSockets(Registration);
    FindInterfaces(Registration);
    for (Family = 0; Family < FAMILIES; Family++)
    {
        if (OpenSocket(Registration, Family) &&
            !WSAEventSelect(Registration->Socket[Family], Events[Family], FD_READ))
        {
            Open = TRUE;
        }
        else if (Registration->Socket[Family] != INVALID_SOCKET)
        {
            closesocket(Registration->Socket[Family]);
            Registration->Socket[Family] = INVALID_SOCKET;
        }
    }
    return Open;
}

/* The records of the instance as one interface advertises them */
static VOID
LinkService(PREGISTRATION Registration, const LINK *Link, MDNS_SERVICE *Service)
{
    *Service = Registration->Service;
    if (!Registration->Instance->ip4Address && Link->Has[FamilyIpv4])
        Service->Ip4 = (const unsigned char *)&Link->Address;
    if (!Registration->Instance->ip6Address && Link->Has[FamilyIpv6])
        Service->Ip6 = (const unsigned char *)&Link->Address6;
}

static VOID
SendToGroup(PREGISTRATION Registration, const LINK *Link, int Family, const unsigned char *Message, int Length)
{
    SOCKET Socket = Registration->Socket[Family];
    SOCKADDR_INET Group;
    struct in_addr Interface;
    DWORD Index;
    int Size;

    ZeroMemory(&Group, sizeof(Group));
    if (Family == FamilyIpv4)
    {
        Interface.s_addr = Link->Address;
        setsockopt(Socket, IPPROTO_IP, IP_MULTICAST_IF, (const char *)&Interface, sizeof(Interface));
        Group.Ipv4.sin_family = AF_INET;
        Group.Ipv4.sin_port = htons(MDNS_PORT);
        Group.Ipv4.sin_addr.s_addr = htonl(MDNS_GROUP);
        Size = sizeof(Group.Ipv4);
    }
    else
    {
        Index = Link->Index[FamilyIpv6];
        setsockopt(Socket, IPPROTO_IPV6, IPV6_MULTICAST_IF, (const char *)&Index, sizeof(Index));
        Group.Ipv6.sin6_family = AF_INET6;
        Group.Ipv6.sin6_port = htons(MDNS_PORT);
        Group.Ipv6.sin6_addr = Group6;
        Group.Ipv6.sin6_scope_id = Index;
        Size = sizeof(Group.Ipv6);
    }
    sendto(Socket, (const char *)Message, Length, 0, (struct sockaddr *)&Group, Size);
}

static VOID
MarkMulticast(PLINK Link, int Family, unsigned int Records)
{
    ULONGLONG Now = GetTickCount64() + 1;
    ULONG i;

    for (i = 0; i < RECORD_KINDS; i++)
    {
        if (Records & (1u << i))
            Link->Multicast[Family][i] = Now;
    }
}

static unsigned int
RecentRecords(const LINK *Link, int Family, ULONG Within)
{
    ULONGLONG Now = GetTickCount64() + 1;
    unsigned int Records = 0;
    ULONG i;

    for (i = 0; i < RECORD_KINDS; i++)
    {
        if (Link->Multicast[Family][i] && Now - Link->Multicast[Family][i] < Within)
            Records |= 1u << i;
    }
    return Records;
}

typedef enum _MDNS_MESSAGE
{
    MdnsProbe,
    MdnsAnnouncement,
    MdnsGoodbye
} MDNS_MESSAGE;

static VOID
Multicast(PREGISTRATION Registration, MDNS_MESSAGE Kind)
{
    unsigned char Message[MDNS_MAX_MESSAGE];
    MDNS_SERVICE Service;
    int Family, Length;
    PLINK Link;
    ULONG i;

    for (i = 0; i < Registration->LinkCount; i++)
    {
        Link = &Registration->Links[i];
        LinkService(Registration, Link, &Service);
        if (Kind == MdnsProbe)
            Length = MdnsBuildProbe(&Service, Message, sizeof(Message));
        else
            Length = MdnsBuildAnnouncement(&Service, Kind == MdnsGoodbye, Message, sizeof(Message));
        if (!Length)
            continue;

        for (Family = 0; Family < FAMILIES; Family++)
        {
            if (!Link->Has[Family] || Registration->Socket[Family] == INVALID_SOCKET)
                continue;
            SendToGroup(Registration, Link, Family, Message, Length);
            if (Kind == MdnsAnnouncement)
                MarkMulticast(Link, Family, (1u << RECORD_KINDS) - 1);
        }
    }
}

static BOOL
ReadPacket(PREGISTRATION Registration, int Family, PPACKET Packet)
{
    UCHAR Control[WSA_CMSG_SPACE(sizeof(IN6_PKTINFO)) + WSA_CMSG_SPACE(sizeof(IN_PKTINFO))];
    WSABUF Buffer = { sizeof(Packet->Data), (PCHAR)Packet->Data };
    WSAMSG Message = { 0 };
    WSACMSGHDR *Header;
    DWORD Length = 0;

    if (Registration->Socket[Family] == INVALID_SOCKET)
        return FALSE;

    Message.name = (LPSOCKADDR)&Packet->From;
    Message.namelen = sizeof(Packet->From);
    Message.lpBuffers = &Buffer;
    Message.dwBufferCount = 1;
    Message.Control.buf = (PCHAR)Control;
    Message.Control.len = sizeof(Control);
    if (Registration->ReceiveMessage(Registration->Socket[Family], &Message, &Length, NULL, NULL) || !Length)
        return FALSE;

    Packet->Family = Family;
    Packet->Length = (int)Length;
    Packet->Index = 0;
    Packet->ToGroup = FALSE;
    for (Header = WSA_CMSG_FIRSTHDR(&Message); Header; Header = WSA_CMSG_NXTHDR(&Message, Header))
    {
        if (Family == FamilyIpv4 && Header->cmsg_level == IPPROTO_IP && Header->cmsg_type == IP_PKTINFO)
        {
            const IN_PKTINFO *Info = (const IN_PKTINFO *)WSA_CMSG_DATA(Header);

            Packet->Index = Info->ipi_ifindex;
            Packet->ToGroup = Info->ipi_addr.s_addr == htonl(MDNS_GROUP);
        }
        else if (Family == FamilyIpv6 && Header->cmsg_level == IPPROTO_IPV6 && Header->cmsg_type == IPV6_PKTINFO)
        {
            const IN6_PKTINFO *Info = (const IN6_PKTINFO *)WSA_CMSG_DATA(Header);

            Packet->Index = Info->ipi6_ifindex;
            Packet->ToGroup = IN6_ADDR_EQUAL(&Info->ipi6_addr, &Group6);
        }
    }
    return TRUE;
}

static BOOL
SamePrefix(const IN6_ADDR *First, const IN6_ADDR *Second, ULONG Bits)
{
    if (!Bits || Bits > 128 || memcmp(First, Second, Bits / 8) != 0)
        return FALSE;
    return !(Bits % 8) || !((First->s6_addr[Bits / 8] ^ Second->s6_addr[Bits / 8]) & (0xff << (8 - Bits % 8)));
}

/* Whether the sender is on a subnet of this host, on any address of any adapter */
static BOOL
OnLink(PREGISTRATION Registration, const PACKET *Packet)
{
    struct { DWORD Count; MIB_IPADDRROW Rows[MAX_ADDRESSES]; } Table;
    ULONG Size = sizeof(Table), i, j, Source;
    const IN6_ADDR *Source6;

    if (Packet->Family == FamilyIpv6)
    {
        Source6 = &Packet->From.Ipv6.sin6_addr;
        if (IN6_IS_ADDR_LINKLOCAL(Source6) || IN6_IS_ADDR_LOOPBACK(Source6))
            return TRUE;
        for (i = 0; i < Registration->LinkCount; i++)
        {
            const LINK *Link = &Registration->Links[i];

            for (j = 0; j < Link->Globals; j++)
            {
                if (SamePrefix(Source6, &Link->Global[j], Link->GlobalBits[j]))
                    return TRUE;
            }
        }
        return FALSE;
    }

    Source = Packet->From.Ipv4.sin_addr.s_addr;
    if (GetIpAddrTable((PMIB_IPADDRTABLE)&Table, &Size, FALSE) != NO_ERROR)
        return FALSE;

    for (i = 0; i < Table.Count; i++)
    {
        if (Table.Rows[i].dwAddr && !((Source ^ Table.Rows[i].dwAddr) & Table.Rows[i].dwMask))
            return TRUE;
    }
    return FALSE;
}

static PLINK
ArrivalLink(PREGISTRATION Registration, const PACKET *Packet)
{
    ULONG i;

    for (i = 0; i < Registration->LinkCount; i++)
    {
        if (Registration->Links[i].Has[Packet->Family] &&
            Registration->Links[i].Index[Packet->Family] == Packet->Index)
        {
            return &Registration->Links[i];
        }
    }

    /* A host talking to itself arrives on an interface that was not joined */
    if (!Registration->InterfaceIndex && Registration->LinkCount &&
        Registration->Links[0].Has[Packet->Family])
    {
        return &Registration->Links[0];
    }
    return NULL;
}

static VOID
SendToSender(PREGISTRATION Registration, const PACKET *Packet, const unsigned char *Message, int Length)
{
    sendto(Registration->Socket[Packet->Family], (const char *)Message, Length, 0,
           (const struct sockaddr *)&Packet->From,
           Packet->Family == FamilyIpv4 ? sizeof(Packet->From.Ipv4) : sizeof(Packet->From.Ipv6));
}

/* A record multicast lately is not multicast again for a querier that takes a unicast reply */
static BOOL
AnswerByUnicast(PREGISTRATION Registration, const LINK *Link, const PACKET *Packet, const MDNS_SERVICE *Service)
{
    unsigned char Response[MDNS_MAX_MESSAGE];
    unsigned int Records;
    int Length;

    if (!MdnsWantsUnicast(Packet->Data, Packet->Length) || !OnLink(Registration, Packet))
        return FALSE;

    Records = MdnsResponseRecords(Service, Packet->Data, Packet->Length);
    if (!Records || (Records & RecentRecords(Link, Packet->Family, UNICAST_WINDOW)) != Records)
        return FALSE;

    Length = MdnsBuildResponse(Service, Packet->Data, Packet->Length, FALSE, Response, sizeof(Response));
    if (Length)
        SendToSender(Registration, Packet, Response, Length);
    return TRUE;
}

static VOID
Answer(PREGISTRATION Registration, PLINK Link, const PACKET *Packet)
{
    unsigned char Response[MDNS_MAX_MESSAGE];
    MDNS_SERVICE Service;
    unsigned int Records;
    BOOL Legacy;
    int Length;

    Legacy = Packet->From.Ipv4.sin_port != htons(MDNS_PORT);
    LinkService(Registration, Link, &Service);

    if (!Legacy && AnswerByUnicast(Registration, Link, Packet, &Service))
        return;

    /* A record is multicast once a second, a defense against a probe every 250 ms, RFC 6762 section 6 */
    if (!Legacy && Packet->Length >= 12)
        Service.Recent = RecentRecords(Link, Packet->Family, Packet->Data[9] || Packet->Data[8] ? 250 : 1000);

    Length = MdnsBuildResponse(&Service, Packet->Data, Packet->Length, Legacy, Response, sizeof(Response));
    if (!Length)
        return;

    if (Legacy)
    {
        SendToSender(Registration, Packet, Response, Length);
        return;
    }

    Records = MdnsResponseRecords(&Service, Packet->Data, Packet->Length);
    SendToGroup(Registration, Link, Packet->Family, Response, Length);
    MarkMulticast(Link, Packet->Family, Records);
}

/* Takes the next name after another host won this one */
static DWORD
TakeNextName(PREGISTRATION Registration)
{
    BOOL Renamed;

    AcquireSRWLockExclusive(&RegistrationLock);
    Renamed = RenameToUnused(Registration);
    ReleaseSRWLockExclusive(&RegistrationLock);
    return Renamed ? ERROR_SUCCESS : DNS_ERROR_RECORD_ALREADY_EXISTS;
}

static DWORD
Receive(PREGISTRATION Registration, int Family)
{
    MDNS_SERVICE Service;
    PACKET Packet;
    PLINK Link;
    BOOL Legacy;

    if (!ReadPacket(Registration, Family, &Packet))
        return ERROR_SUCCESS;

    Link = ArrivalLink(Registration, &Packet);
    if (!Link)
        return ERROR_SUCCESS;

    /* The port sits at the same offset in both address families */
    Legacy = Packet.From.Ipv4.sin_port != htons(MDNS_PORT);

    /* Unicast counts from local subnets only, multicast traffic from any, RFC 6762 section 11 */
    if ((Legacy || !Packet.ToGroup) && !OnLink(Registration, &Packet))
        return ERROR_SUCCESS;

    LinkService(Registration, Link, &Service);
    if (!Legacy && MdnsIsConflict(&Service, Packet.Data, Packet.Length))
    {
        if (Registration->Sent < 3)
        {
            DWORD Status;

            /* Other copies of the announcement that started the probing arrive before the first probe */
            if (Registration->Reprobing && !Registration->Sent)
                return ERROR_SUCCESS;

            Status = TakeNextName(Registration);

            Registration->Sent = 0;
            Registration->Due = GetTickCount64();
            return Status;
        }

        /* A conflict with an announced name is probed again first, RFC 6762 section 9 */
        Registration->Reprobing = TRUE;
        Registration->Sent = 0;
        Registration->Due = GetTickCount64() + 250;
        return ERROR_SUCCESS;
    }

    if (Registration->Sent < 3)
    {
        if (!Legacy && MdnsProbeLoses(&Service, Packet.Data, Packet.Length))
        {
            Registration->Sent = 0;
            Registration->Due = GetTickCount64() + 1000;
        }
        return ERROR_SUCCESS;
    }

    Answer(Registration, Link, &Packet);
    return ERROR_SUCCESS;
}

static VOID
Complete(PDNS_SERVICE_REGISTER_COMPLETE Callback, PVOID Context, DWORD Status,
         PDNS_SERVICE_INSTANCE Instance)
{
    if (Callback)
        Callback(Status, Context, Instance ? CopyInstance(Instance) : NULL);
}

static VOID WINAPI
AddressChanged(PVOID Context, PMIB_UNICASTIPADDRESS_ROW Row, MIB_NOTIFICATION_TYPE Type)
{
    SetEvent(Context);
}

static DWORD WINAPI
RegistrationThread(PVOID Parameter)
{
    PREGISTRATION Registration = Parameter;
    HMODULE Module = Registration->Module;
    HANDLE Handles[HANDLES] = { Registration->StopEvent };
    HANDLE Change = NULL;
    DWORD Status = ERROR_SUCCESS, Wait, Timeout, i;
    ULONGLONG Now;
    BOOL WsaStarted, Cancelled;
    WSADATA WsaData;

    WsaStarted = !WSAStartup(MAKEWORD(2, 2), &WsaData);
    Registration->Socket[FamilyIpv4] = Registration->Socket[FamilyIpv6] = INVALID_SOCKET;
    for (i = 1; i < HANDLES; i++)
    {
        Handles[i] = WsaStarted ? CreateEventW(NULL, FALSE, FALSE, NULL) : NULL;
        if (!Handles[i])
            Status = ERROR_NETWORK_UNREACHABLE;
    }
    if (Status == ERROR_SUCCESS)
    {
        /* Armed before the interfaces are read, so that no change is lost */
        NotifyUnicastIpAddressChange(AF_UNSPEC, AddressChanged, Handles[1], FALSE, &Change);
        if (!Listen(Registration, &Handles[2]))
            Status = ERROR_NETWORK_UNREACHABLE;
    }

    /* Three probes 250 ms apart, then two announcements 1 s apart, RFC 6762 section 8 */
    Registration->Due = GetTickCount64();
    while (Status == ERROR_SUCCESS)
    {
        /* The timer is checked first, so that steady traffic cannot hold it back */
        Now = GetTickCount64();
        if (Registration->Due != MAXULONGLONG && Now >= Registration->Due)
        {
            if (Registration->Sent < 3)
            {
                Multicast(Registration, MdnsProbe);
                Registration->Due = Now + 250;
            }
            else if (Registration->Sent == 3)
            {
                Multicast(Registration, MdnsAnnouncement);
                Registration->Reprobing = FALSE;
                Registration->Due = Now + 1000;

                if (!Registration->Announced)
                {
                    AcquireSRWLockExclusive(&RegistrationLock);
                    Cancelled = Registration->Cancelled;
                    if (!Cancelled)
                    {
                        Registration->Announced = TRUE;
                        Registration->Reported = CopyString(Registration->Instance->pszInstanceName);
                    }
                    ReleaseSRWLockExclusive(&RegistrationLock);
                    if (Cancelled)
                    {
                        Multicast(Registration, MdnsGoodbye);
                        break;
                    }

                    Complete(Registration->Callback, Registration->Context, ERROR_SUCCESS,
                             Registration->Instance);
                }
            }
            else
            {
                Multicast(Registration, MdnsAnnouncement);
                Registration->Due = MAXULONGLONG;
            }
            Registration->Sent++;
        }

        Timeout = Registration->Due == MAXULONGLONG ? INFINITE :
                  Registration->Due > Now ? (DWORD)(Registration->Due - Now) : 0;
        Wait = WaitForMultipleObjects(HANDLES, Handles, FALSE, Timeout);
        if (Wait == WAIT_OBJECT_0)
            break;

        if (Wait == WAIT_OBJECT_0 + 1)
        {
            /* Join the new interfaces and advertise again */
            if (Listen(Registration, &Handles[2]))
            {
                Registration->Sent = Registration->Announced && Registration->Sent >= 3 ? 3 : 0;
                Registration->Due = GetTickCount64();
            }
        }
        else if (Wait >= WAIT_OBJECT_0 + 2 && Wait < WAIT_OBJECT_0 + HANDLES)
        {
            /* The other family gets a turn too, so that one cannot starve it */
            for (i = 0; Status == ERROR_SUCCESS && i < FAMILIES; i++)
                Status = Receive(Registration, (Wait - WAIT_OBJECT_0 - 2 + i) % FAMILIES);
        }
        else if (Wait != WAIT_TIMEOUT)
        {
            Status = GetLastError();
        }
    }

    /* Returns after the last callback, so that the event can be closed */
    if (Change)
        CancelMibChangeNotify2(Change);

    AcquireSRWLockExclusive(&RegistrationLock);
    RemoveEntryList(&Registration->Entry);
    ReleaseSRWLockExclusive(&RegistrationLock);

    if (Registration->Announced)
    {
        if (!Registration->Reprobing)
            Multicast(Registration, MdnsGoodbye);
        Complete(Registration->StopCallback, Registration->StopContext, ERROR_SUCCESS,
                 Registration->Instance);
    }
    else
    {
        Complete(Registration->Callback, Registration->Context,
                 Status == ERROR_SUCCESS ? ERROR_CANCELLED : Status, NULL);
    }

    CloseSockets(Registration);
    for (i = 1; i < HANDLES; i++)
    {
        if (Handles[i])
            CloseHandle(Handles[i]);
    }
    if (WsaStarted)
        WSACleanup();
    FreeRegistration(Registration);
    FreeLibraryAndExitThread(Module, 0);
}

static BOOL
ValidRequest(PDNS_SERVICE_REGISTER_REQUEST Request)
{
    return Request && Request->pServiceInstance &&
           Request->pServiceInstance->pszInstanceName && Request->pRegisterCompletionCallback;
}

DWORD WINAPI
DnsServiceRegister(PDNS_SERVICE_REGISTER_REQUEST pRequest, PDNS_SERVICE_CANCEL pCancel)
{
    static const unsigned char Any[16];
    PREGISTRATION Registration;
    MDNS_SERVICE Service;
    HANDLE Thread;

    if (!ValidRequest(pRequest) || !pRequest->pServiceInstance->pszHostName)
        return ERROR_INVALID_PARAMETER;

    /* TODO: unicast DNS registration */
    if (pRequest->unicastEnabled)
        return ERROR_CALL_NOT_IMPLEMENTED;

    Registration = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Registration));
    if (!Registration)
        return ERROR_NOT_ENOUGH_MEMORY;

    Registration->Instance = CopyInstance(pRequest->pServiceInstance);
    Registration->Requested = CopyString(pRequest->pServiceInstance->pszInstanceName);
    Registration->StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Registration->Instance || !Registration->Requested || !Registration->StopEvent ||
        !InitService(Registration))
    {
        FreeRegistration(Registration);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    Service = Registration->Service;
    if (!Service.Ip4)
        Service.Ip4 = Any;
    if (!Service.Ip6)
        Service.Ip6 = Any;
    if (!MdnsCheckService(&Service, MDNS_MAX_MESSAGE - RENAME_ROOM))
    {
        FreeRegistration(Registration);
        return ERROR_INVALID_PARAMETER;
    }

    Registration->Callback = pRequest->pRegisterCompletionCallback;
    Registration->Context = pRequest->pQueryContext;
    Registration->InterfaceIndex = pRequest->InterfaceIndex;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            (PCWSTR)RegistrationThread, &Registration->Module))
    {
        FreeRegistration(Registration);
        return GetLastError();
    }

    AcquireSRWLockExclusive(&RegistrationLock);
    if (NameInUse(Registration) && !RenameToUnused(Registration))
    {
        ReleaseSRWLockExclusive(&RegistrationLock);
        FreeLibrary(Registration->Module);
        FreeRegistration(Registration);
        return DNS_ERROR_RECORD_ALREADY_EXISTS;
    }
    Registration->Id = (PVOID)++NextId;
    InsertTailList(&Registrations, &Registration->Entry);
    if (pCancel)
        pCancel->reserved = Registration->Id;
    Thread = CreateThread(NULL, 0, RegistrationThread, Registration, 0, NULL);
    if (!Thread)
        RemoveEntryList(&Registration->Entry);
    ReleaseSRWLockExclusive(&RegistrationLock);

    if (!Thread)
    {
        FreeLibrary(Registration->Module);
        FreeRegistration(Registration);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    CloseHandle(Thread);
    return DNS_REQUEST_PENDING;
}

typedef struct _NOT_FOUND
{
    PDNS_SERVICE_REGISTER_COMPLETE Callback;
    PVOID Context;
    HMODULE Module;
} NOT_FOUND, *PNOT_FOUND;

static DWORD WINAPI
ReportNotFound(PVOID Parameter)
{
    PNOT_FOUND NotFound = Parameter;
    HMODULE Module = NotFound->Module;

    Complete(NotFound->Callback, NotFound->Context, DNS_ERROR_RECORD_DOES_NOT_EXIST, NULL);
    HeapFree(GetProcessHeap(), 0, NotFound);
    FreeLibraryAndExitThread(Module, 0);
}

/* The announced registration of a name, with RegistrationLock held */
static PREGISTRATION
FindAnnounced(PCWSTR Name, BOOL Reported)
{
    PREGISTRATION Registration;
    PLIST_ENTRY Entry;
    PCWSTR Current;

    for (Entry = Registrations.Flink; Entry != &Registrations; Entry = Entry->Flink)
    {
        Registration = CONTAINING_RECORD(Entry, REGISTRATION, Entry);
        Current = Reported ? Registration->Reported : Registration->Instance->pszInstanceName;
        if (Registration->Announced && !Registration->StopCallback && Current && !_wcsicmp(Current, Name))
            return Registration;
    }
    return NULL;
}

DWORD WINAPI
DnsServiceDeRegister(PDNS_SERVICE_REGISTER_REQUEST pRequest, PDNS_SERVICE_CANCEL pCancel)
{
    DWORD Status = ERROR_NOT_FOUND;
    PREGISTRATION Registration;
    PNOT_FOUND NotFound;
    HANDLE Thread;

    UNREFERENCED_PARAMETER(pCancel);

    if (!ValidRequest(pRequest))
        return ERROR_INVALID_PARAMETER;

    AcquireSRWLockExclusive(&RegistrationLock);
    Registration = FindAnnounced(pRequest->pServiceInstance->pszInstanceName, FALSE);
    if (!Registration)
        Registration = FindAnnounced(pRequest->pServiceInstance->pszInstanceName, TRUE);
    if (Registration)
    {
        Registration->StopCallback = pRequest->pRegisterCompletionCallback;
        Registration->StopContext = pRequest->pQueryContext;
        SetEvent(Registration->StopEvent);
        Status = DNS_REQUEST_PENDING;
    }
    ReleaseSRWLockExclusive(&RegistrationLock);
    if (Status == DNS_REQUEST_PENDING)
        return Status;

    NotFound = HeapAlloc(GetProcessHeap(), 0, sizeof(*NotFound));
    if (!NotFound)
        return ERROR_NOT_ENOUGH_MEMORY;
    NotFound->Callback = pRequest->pRegisterCompletionCallback;
    NotFound->Context = pRequest->pQueryContext;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            (PCWSTR)ReportNotFound, &NotFound->Module))
    {
        HeapFree(GetProcessHeap(), 0, NotFound);
        return GetLastError();
    }
    Thread = CreateThread(NULL, 0, ReportNotFound, NotFound, 0, NULL);
    if (!Thread)
    {
        FreeLibrary(NotFound->Module);
        HeapFree(GetProcessHeap(), 0, NotFound);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    CloseHandle(Thread);
    return DNS_REQUEST_PENDING;
}

DWORD WINAPI
DnsServiceRegisterCancel(PDNS_SERVICE_CANCEL pCancelHandle)
{
    DWORD Status = ERROR_NOT_FOUND;
    PREGISTRATION Registration;
    PLIST_ENTRY Entry;

    if (!pCancelHandle)
        return ERROR_INVALID_PARAMETER;

    AcquireSRWLockExclusive(&RegistrationLock);
    for (Entry = Registrations.Flink; Entry != &Registrations; Entry = Entry->Flink)
    {
        Registration = CONTAINING_RECORD(Entry, REGISTRATION, Entry);
        if (Registration->Id == pCancelHandle->reserved)
        {
            if (!Registration->Announced && !Registration->Cancelled)
            {
                Registration->Cancelled = TRUE;
                SetEvent(Registration->StopEvent);
            }
            Status = ERROR_SUCCESS;
            break;
        }
    }
    ReleaseSRWLockExclusive(&RegistrationLock);
    return Status;
}
