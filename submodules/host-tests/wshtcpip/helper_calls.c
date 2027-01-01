/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin what the TCP/IP helper says about addresses, protocols and providers, and how it opens a socket and joins a leaf
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "helper.h"

static INT Classify(const void *Address, DWORD Length, INT *AddressInfo, INT *EndpointInfo)
{
    SOCKADDR_INFO Info = { -1, -1 };
    INT Error = WSHGetSockaddrType((PSOCKADDR)Address, Length, &Info);

    *AddressInfo = Info.AddressInfo;
    *EndpointInfo = Info.EndpointInfo;
    return Error;
}

static void CheckTypes(void)
{
    static const struct { ULONG Address; INT Kind; } Four[] =
    {
        { 0, SockaddrAddressInfoWildcard }, { MAXULONG, SockaddrAddressInfoBroadcast }, { 0x7f000001, SockaddrAddressInfoLoopback },
        { 0x7f123456, SockaddrAddressInfoLoopback }, { 0xc0000201, SockaddrAddressInfoNormal }
    };
    static const struct { USHORT Port; INT Kind; } Ports[] =
    {
        { 0, SockaddrEndpointInfoWildcard }, { 1, SockaddrEndpointInfoReserved }, { 1024, SockaddrEndpointInfoReserved },
        { 1999, SockaddrEndpointInfoReserved }, { 2000, SockaddrEndpointInfoNormal }, { 65535, SockaddrEndpointInfoNormal }
    };
    SOCKADDR_IN Address = { AF_INET };
    SOCKADDR_IN6 Address6 = { AF_INET6 };
    INT Kind, Port;
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Four); i++)
    {
        Address.sin_addr.s_addr = htonl(Four[i].Address);
        HOST_CHECK(Classify(&Address, sizeof(Address), &Kind, &Port) == NO_ERROR && Kind == Four[i].Kind);
    }
    for (i = 0; i < ARRAYSIZE(Ports); i++)
    {
        Address.sin_port = Address6.sin6_port = htons(Ports[i].Port);
        HOST_CHECK(Classify(&Address, sizeof(Address), &Kind, &Port) == NO_ERROR && Port == Ports[i].Kind);
        HOST_CHECK(Classify(&Address6, sizeof(Address6), &Kind, &Port) == NO_ERROR && Port == Ports[i].Kind);
    }
    HOST_CHECK(Kind == SockaddrAddressInfoWildcard);
    Address6.sin6_addr.u.Byte[15] = 1;
    HOST_CHECK(Classify(&Address6, sizeof(Address6), &Kind, &Port) == NO_ERROR && Kind == SockaddrAddressInfoLoopback);
    Address6.sin6_addr.u.Byte[0] = 0x20;
    HOST_CHECK(Classify(&Address6, sizeof(Address6), &Kind, &Port) == NO_ERROR && Kind == SockaddrAddressInfoNormal);
    HOST_CHECK(Classify(&Address, sizeof(Address) - 1, &Kind, &Port) == WSAEFAULT);
    HOST_CHECK(Classify(&Address6, sizeof(Address6) - 1, &Kind, &Port) == WSAEFAULT);
    Address.sin_family = AF_UNIX;
    HOST_CHECK(Classify(&Address, sizeof(Address), &Kind, &Port) == WSAEAFNOSUPPORT);
}

static void CheckStrings(void)
{
    SOCKADDR_IN Address = { AF_INET };
    SOCKADDR_IN6 Address6 = { AF_INET6 };
    WCHAR Text[8];
    DWORD Length = 8;

    HOST_CHECK(WSHAddressToString((PSOCKADDR)&Address, sizeof(Address), NULL, Text, &Length) == NO_ERROR);
    HOST_CHECK(Length == 5 && !wcscmp(Text, L"four"));
    Length = 8;
    HOST_CHECK(WSHAddressToString((PSOCKADDR)&Address6, sizeof(Address6), NULL, Text, &Length) == NO_ERROR);
    HOST_CHECK(Length == 4 && !wcscmp(Text, L"six"));
    Length = 2;
    HOST_CHECK(WSHAddressToString((PSOCKADDR)&Address, sizeof(Address), NULL, Text, &Length) == WSAEFAULT && Length == 5);
    Length = 8;
    HOST_CHECK(WSHAddressToString((PSOCKADDR)&Address, sizeof(Address) - 1, NULL, Text, &Length) == WSAEFAULT);
    HOST_CHECK(WSHAddressToString((PSOCKADDR)&Address6, sizeof(Address6) - 1, NULL, Text, &Length) == WSAEFAULT);
    HOST_CHECK(WSHAddressToString(NULL, sizeof(Address), NULL, Text, &Length) == WSAEFAULT);
    HOST_CHECK(WSHAddressToString((PSOCKADDR)&Address, sizeof(Address), NULL, Text, NULL) == WSAEFAULT);
    Address.sin_family = AF_UNIX;
    HOST_CHECK(WSHAddressToString((PSOCKADDR)&Address, sizeof(Address), NULL, Text, &Length) == WSAEINVAL);

    memset(&Address, 0xcc, sizeof(Address));
    Length = 100;
    HOST_CHECK(WSHStringToAddress((PWSTR)L"four", AF_INET, NULL, (PSOCKADDR)&Address, &Length) == NO_ERROR);
    HOST_CHECK(Length == sizeof(Address) && Address.sin_family == AF_INET && Address.sin_port == htons(80) &&
               Address.sin_addr.s_addr == NET4(192u, 0, 2, 1) && !Address.sin_zero[0]);
    Length = sizeof(Address6);
    HOST_CHECK(WSHStringToAddress((PWSTR)L"six", AF_INET6, NULL, (PSOCKADDR)&Address6, &Length) == NO_ERROR);
    HOST_CHECK(Length == sizeof(Address6) && Address6.sin6_family == AF_INET6 && Address6.sin6_scope_id == 3 &&
               Address6.sin6_port == htons(80) && Address6.sin6_addr.u.Byte[15] == 1);
    HOST_CHECK(WSHStringToAddress((PWSTR)L"five", AF_INET, NULL, (PSOCKADDR)&Address, &Length) == WSAEINVAL);
    HOST_CHECK(WSHStringToAddress((PWSTR)L"four", AF_UNIX, NULL, (PSOCKADDR)&Address, &Length) == WSAEINVAL);
    HOST_CHECK(WSHStringToAddress(NULL, AF_INET, NULL, (PSOCKADDR)&Address, &Length) == WSAEFAULT);
    Length = sizeof(Address) - 1;
    HOST_CHECK(WSHStringToAddress((PWSTR)L"four", AF_INET, NULL, (PSOCKADDR)&Address, &Length) == WSAEFAULT);
    Length = sizeof(Address6) - 1;
    HOST_CHECK(WSHStringToAddress((PWSTR)L"six", AF_INET6, NULL, (PSOCKADDR)&Address6, &Length) == WSAEFAULT);
}

static void CheckSpecialAddresses(void)
{
    PVOID Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP), Six = Open(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    SOCKADDR_IN6 Address, Zero = { 0 };
    PSOCKADDR_IN Four = (PSOCKADDR_IN)&Address;
    INT Length = 20;

    memset(&Address, 0xcc, sizeof(Address));
    HOST_CHECK(WSHGetWildcardSockaddr(Context, (PSOCKADDR)&Address, &Length) == NO_ERROR && Length == 16);
    Zero.sin6_family = AF_INET;
    HOST_CHECK(!memcmp(&Address, &Zero, 16) && ((PUCHAR)&Address)[16] == 0xcc);
    Length = 28;
    HOST_CHECK(WSHGetWildcardSockaddr(Six, (PSOCKADDR)&Address, &Length) == NO_ERROR && Length == 28);
    Zero.sin6_family = AF_INET6;
    HOST_CHECK(!memcmp(&Address, &Zero, 28));
    Length = 15;
    HOST_CHECK(WSHGetWildcardSockaddr(Context, (PSOCKADDR)&Address, &Length) == WSAEFAULT);
    Length = 27;
    HOST_CHECK(WSHGetWildcardSockaddr(Six, (PSOCKADDR)&Address, &Length) == WSAEFAULT);

    memset(&Address, 0xcc, sizeof(Address));
    Length = 28;
    HOST_CHECK(WSHGetBroadcastSockaddr(Context, (PSOCKADDR)&Address, &Length) == NO_ERROR && Length == 16);
    HOST_CHECK(Four->sin_family == AF_INET && !Four->sin_port && Four->sin_addr.s_addr == INADDR_BROADCAST && !Four->sin_zero[7]);
    Length = 15;
    HOST_CHECK(WSHGetBroadcastSockaddr(Context, (PSOCKADDR)&Address, &Length) == WSAEFAULT);
    Length = 28;
    HOST_CHECK(WSHGetBroadcastSockaddr(Six, (PSOCKADDR)&Address, &Length) == WSAENOPROTOOPT);
    Close(Context);
    Close(Six);
}

static void CheckProviders(void)
{
    static const GUID Guid4 = { 0xe70f1aa0, 0xab8b, 0x11cf, { 0x8c, 0xa3, 0x00, 0x80, 0x5f, 0x48, 0xa1, 0x92 } };
    static const GUID Guid6 = { 0xf9eab0c0, 0x26d4, 0x11d0, { 0xbb, 0xbf, 0x00, 0xaa, 0x00, 0x6c, 0x34, 0xe4 } };
    static const struct { DWORD Service, Provider; INT Type, Protocol, Last; DWORD Message; } Rows[] =
    {
        { 0x20066, 0x8, SOCK_STREAM, IPPROTO_TCP, 0, 0 }, { 0x20609, 0x8, SOCK_DGRAM, IPPROTO_UDP, 0, 65527 },
        { 0x20609, 0xc, SOCK_RAW, 0, 255, 32768 }
    };
    LPWSAPROTOCOL_INFOW Info = NULL;
    DWORD Count = 0, Family;
    WCHAR Name[64];
    GUID Guid;
    unsigned i;

    HOST_CHECK(WSHGetProviderGuid((PWSTR)L"TCPIP", &Guid) == NO_ERROR && !memcmp(&Guid, &Guid4, sizeof(Guid)));
    HOST_CHECK(WSHGetProviderGuid((PWSTR)L"Tcpip6", &Guid) == NO_ERROR && !memcmp(&Guid, &Guid6, sizeof(Guid)));
    HOST_CHECK(WSHGetProviderGuid((PWSTR)L"Other", &Guid) == WSAEINVAL);
    HOST_CHECK(WSHGetProviderGuid(NULL, &Guid) == WSAEFAULT && WSHGetProviderGuid((PWSTR)L"Tcpip", NULL) == WSAEFAULT);

    HOST_CHECK(WSHGetWSAProtocolInfo((PWSTR)L"Other", &Info, &Count) == WSAEINVAL);
    HOST_CHECK(WSHGetWSAProtocolInfo(NULL, &Info, &Count) == WSAEFAULT);
    for (Family = 0; Family < 2; Family++)
    {
        HOST_CHECK(WSHGetWSAProtocolInfo((PWSTR)(Family ? L"Tcpip6" : L"Tcpip"), &Info, &Count) == NO_ERROR && Count == 3 && Info);
        for (i = 0; Info && i < Count; i++)
        {
            HOST_CHECK(Info[i].dwServiceFlags1 == Rows[i].Service && Info[i].dwProviderFlags == Rows[i].Provider);
            HOST_CHECK(Info[i].iVersion == 2 && Info[i].iAddressFamily == (Family ? AF_INET6 : AF_INET));
            HOST_CHECK(Info[i].iMaxSockAddr == (Family ? 28 : 16) && Info[i].iMinSockAddr == Info[i].iMaxSockAddr);
            HOST_CHECK(Info[i].iSocketType == Rows[i].Type && Info[i].iProtocol == Rows[i].Protocol);
            HOST_CHECK(Info[i].iProtocolMaxOffset == Rows[i].Last && Info[i].dwMessageSize == Rows[i].Message);
            HOST_CHECK(Info[i].ProtocolChain.ChainLen == 1 && !Info[i].dwCatalogEntryId && !Info[i].ProviderId.Data1);
            _snwprintf(Name, ARRAYSIZE(Name), L"@%%SystemRoot%%\\System32\\mswsock.dll,-60%d", 100 * (Family + 1) + i);
            HOST_CHECK(!wcscmp(Info[i].szProtocol, Name));
        }
    }
}

static void CheckProtocols(void)
{
    static INT Udp[] = { IPPROTO_UDP, 0 }, None[] = { IPPROTO_ICMP, 0 };
    union { PROTOCOL_INFOW Info[2]; UCHAR Bytes[256]; } Buffer;
    const DWORD Each = sizeof(PROTOCOL_INFOW) + 7 * sizeof(WCHAR);
    DWORD Length = 2 * Each - 1;

    HOST_CHECK(WSHEnumProtocols(NULL, NULL, &Buffer, &Length) == -1 && Length == 2 * Each);
    Length = sizeof(Buffer);
    HOST_CHECK(WSHEnumProtocols(NULL, NULL, &Buffer, &Length) == 2);
    HOST_CHECK(Buffer.Info[0].dwServiceFlags == 0x1066 && Buffer.Info[0].iAddressFamily == AF_INET &&
               Buffer.Info[0].iMaxSockAddr == 16 && Buffer.Info[0].iMinSockAddr == 16 && Buffer.Info[0].iSocketType == SOCK_STREAM &&
               Buffer.Info[0].iProtocol == IPPROTO_TCP && !Buffer.Info[0].dwMessageSize);
    HOST_CHECK(Buffer.Info[1].dwServiceFlags == 0x1609 && Buffer.Info[1].iSocketType == SOCK_DGRAM &&
               Buffer.Info[1].iProtocol == IPPROTO_UDP && Buffer.Info[1].dwMessageSize == 0xfff7);
    HOST_CHECK((PUCHAR)Buffer.Info[0].lpProtocol == Buffer.Bytes + sizeof(Buffer) - 14 && !wcscmp(Buffer.Info[0].lpProtocol, L"TCP/IP"));
    HOST_CHECK((PUCHAR)Buffer.Info[1].lpProtocol == Buffer.Bytes + sizeof(Buffer) - 28 && !wcscmp(Buffer.Info[1].lpProtocol, L"UDP/IP"));
    Length = Each;
    HOST_CHECK(WSHEnumProtocols(Udp, NULL, &Buffer, &Length) == 1 && Buffer.Info[0].iProtocol == IPPROTO_UDP);
    Length = 0;
    HOST_CHECK(WSHEnumProtocols(None, NULL, &Buffer, &Length) == 0 && Length == 0);
}

static BOOL IsMapped(const WINSOCK_MAPPING *Mapping, DWORD Family, DWORD Type, DWORD Protocol)
{
    const DWORD *Triple = (const DWORD *)Mapping->Mapping;
    DWORD i;

    for (i = 0; i < Mapping->Rows; i++, Triple += 3)
    {
        if (Triple[0] == Family && Triple[1] == Type && Triple[2] == Protocol)
            return TRUE;
    }
    return FALSE;
}

/* The size comes back whether it was enough or not */
static void CheckMapping(void)
{
    static const DWORD Triples[][3] =
    {
        { 2, 1, 6 }, { 2, 1, 0 }, { 2, 0, 6 }, { 2, 2, 17 }, { 2, 2, 0 }, { 2, 0, 17 }, { 2, 3, 255 }, { 2, 3, 0 },
        { 2, 1, IPPROTO_MPTCP }, { 23, 1, IPPROTO_MPTCP }
    };
    union { WINSOCK_MAPPING Mapping; UCHAR Bytes[512]; } Buffer = { { 0 } };
    const DWORD Size = 2 * sizeof(DWORD) + sizeof(Triples);
    unsigned i;

    HOST_CHECK(WSHGetWinsockMapping(&Buffer.Mapping, Size - 1) == Size && !Buffer.Mapping.Rows);
    HOST_CHECK(WSHGetWinsockMapping(&Buffer.Mapping, sizeof(Buffer)) == Size);
    HOST_CHECK(Buffer.Mapping.Rows == ARRAYSIZE(Triples) && Buffer.Mapping.Columns == 3);
    for (i = 0; i < ARRAYSIZE(Triples); i++)
        HOST_CHECK_MSG(IsMapped(&Buffer.Mapping, Triples[i][0], Triples[i][1], Triples[i][2]), "row %u", i);
}

static void CheckOpen(void)
{
    static const struct { INT Family, Type, Protocol, Error, NewType, NewProtocol; PCWSTR Name; } Rows[] =
    {
        { AF_INET, SOCK_STREAM, IPPROTO_TCP, NO_ERROR, SOCK_STREAM, IPPROTO_TCP, L"\\Device\\Tcp" },
        { AF_INET, SOCK_STREAM, 0, NO_ERROR, SOCK_STREAM, IPPROTO_TCP, L"\\Device\\Tcp" },
        { AF_INET, 0, IPPROTO_TCP, NO_ERROR, SOCK_STREAM, IPPROTO_TCP, L"\\Device\\Tcp" },
        { AF_INET, SOCK_DGRAM, 0, NO_ERROR, SOCK_DGRAM, IPPROTO_UDP, L"\\Device\\Udp" },
        { AF_INET, 0, IPPROTO_UDP, NO_ERROR, SOCK_DGRAM, IPPROTO_UDP, L"\\Device\\Udp" },
        { AF_INET, SOCK_RAW, 0, NO_ERROR, SOCK_RAW, 0, L"\\Device\\RawIp\\0" },
        { AF_INET, SOCK_RAW, IPPROTO_ICMP, NO_ERROR, SOCK_RAW, IPPROTO_ICMP, L"\\Device\\RawIp\\1" },
        { AF_INET, SOCK_RAW, 255, NO_ERROR, SOCK_RAW, 255, L"\\Device\\RawIp\\255" },
        { AF_INET, SOCK_STREAM, IPPROTO_MPTCP, NO_ERROR, SOCK_STREAM, IPPROTO_MPTCP, L"\\Device\\Tcp\\262" },
        { AF_INET6, SOCK_STREAM, IPPROTO_MPTCP, NO_ERROR, SOCK_STREAM, IPPROTO_MPTCP, L"\\Device\\Tcp6\\262" },
        { AF_INET6, SOCK_STREAM, 0, NO_ERROR, SOCK_STREAM, IPPROTO_TCP, L"\\Device\\Tcp6" },
        { AF_INET6, SOCK_DGRAM, IPPROTO_UDP, NO_ERROR, SOCK_DGRAM, IPPROTO_UDP, L"\\Device\\Udp6" },
        { AF_INET, SOCK_RAW, 256, WSAEINVAL }, { AF_INET, SOCK_RAW, -1, WSAEINVAL }, { AF_INET, SOCK_STREAM, IPPROTO_UDP, WSAEINVAL },
        { AF_INET, SOCK_DGRAM, IPPROTO_TCP, WSAEINVAL }, { AF_INET, SOCK_DGRAM, IPPROTO_MPTCP, WSAEINVAL }, { AF_INET, 0, 0, WSAEINVAL }
    };
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        INT Family = Rows[i].Family, Type = Rows[i].Type, Protocol = Rows[i].Protocol;
        UNICODE_STRING Name = { 0 };
        PSOCKET_CONTEXT Context = NULL;
        DWORD Events = 0;

        HOST_CHECK_MSG(WSHOpenSocket(&Family, &Type, &Protocol, &Name, &Context, &Events) == Rows[i].Error, "row %u", i);
        if (!Context)
            continue;
        HOST_CHECK_MSG(Family == Rows[i].Family && Type == Rows[i].NewType && Protocol == Rows[i].NewProtocol, "row %u", i);
        HOST_CHECK_MSG(Rows[i].Name && Name.Length == wcslen(Rows[i].Name) * sizeof(WCHAR) &&
                       !memcmp(Name.Buffer, Rows[i].Name, Name.Length), "row %u", i);
        HOST_CHECK(Events == (WSH_NOTIFY_CLOSE | WSH_NOTIFY_BIND));
        HeapFree(GetProcessHeap(), 0, Name.Buffer);
        Close(Context);
    }
}

/* The provider stores the context of the helper with a socket that it hands to another process */
static void CheckContext(void)
{
    PVOID Context = Open(AF_INET, SOCK_STREAM, IPPROTO_TCP), Read = NULL;
    INT Length = 0;

    HOST_CHECK(WSHGetSocketInformation(Context, 1, NULL, NULL, SOL_INTERNAL, SO_CONTEXT, NULL, &Length) == NO_ERROR);
    HOST_CHECK(Length == sizeof(PVOID));
    Length = sizeof(PVOID) - 1;
    HOST_CHECK(WSHGetSocketInformation(Context, 1, NULL, NULL, SOL_INTERNAL, SO_CONTEXT, (PCHAR)&Read, &Length) == WSAEFAULT);
    Length = sizeof(PVOID);
    HOST_CHECK(WSHGetSocketInformation(Context, 1, NULL, NULL, SOL_INTERNAL, SO_CONTEXT, (PCHAR)&Read, &Length) == NO_ERROR);
    HOST_CHECK(WSHSetSocketInformation(Context, 1, NULL, NULL, SOL_INTERNAL, SO_CONTEXT, (PCHAR)&Read, sizeof(Read)) == NO_ERROR);
    HOST_CHECK(WSHNotify(Context, 1, NULL, NULL, WSH_NOTIFY_LISTEN) == NO_ERROR);
    Close(Context);
}

static INT Join(PVOID Context, PVOID Leaf, SOCKET Socket, const void *Address, DWORD Length, LPWSABUF Data, LPQOS Quality)
{
    return WSHJoinLeaf(Context, 1, NULL, NULL, Leaf, Socket, (PSOCKADDR)Address, Length, Data, NULL, Quality, NULL, 0);
}

static void CheckLeaf(void)
{
    PVOID Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP), Stream = Open(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    SOCKADDR_IN Group = { AF_INET };
    SOCKADDR_IN6 Other = { AF_INET6 };
    WSABUF Data = { 1, "x" };
    QOS Quality;

    ForMembership = TRUE;
    memset(&Quality, 0, sizeof(Quality));
    Group.sin_addr.s_addr = NET4(239u, 9, 8, 7);
    HOST_CHECK(Join(Context, Context, INVALID_SOCKET, &Group, sizeof(Group), NULL, NULL) == WSAEINVAL);
    HOST_CHECK(Join(Context, NULL, 5, &Group, sizeof(Group), NULL, NULL) == WSAEINVAL);
    HOST_CHECK(Join(Context, NULL, INVALID_SOCKET, &Group, sizeof(Group) - 1, NULL, NULL) == WSAEINVAL);
    HOST_CHECK(Join(Context, NULL, INVALID_SOCKET, &Other, sizeof(Other), NULL, NULL) == WSAEINVAL);
    HOST_CHECK(Join(Context, NULL, INVALID_SOCKET, &Group, sizeof(Group), &Data, NULL) == WSAEINVAL);
    HOST_CHECK(Join(Context, NULL, INVALID_SOCKET, &Group, sizeof(Group), NULL, &Quality) == WSAEINVAL);
    HOST_CHECK(Join(Stream, NULL, INVALID_SOCKET, &Group, sizeof(Group), NULL, NULL) == WSAEINVAL && !MembershipCount);
    Data.len = 0;
    HOST_CHECK(Join(Context, NULL, INVALID_SOCKET, &Group, sizeof(Group), &Data, NULL) == NO_ERROR);
    HOST_CHECK(MembershipCount == 1 && Membership.Join && !Membership.Interface && !memcmp(Membership.Group, &Group.sin_addr, 4));
    Close(Context);
    Close(Stream);
    HOST_CHECK(OpenHandles == 0);
}

int main(void)
{
    CheckTypes();
    CheckStrings();
    CheckSpecialAddresses();
    CheckProviders();
    CheckProtocols();
    CheckMapping();
    CheckOpen();
    CheckContext();
    CheckLeaf();
    return HOST_CHECK_DONE();
}
