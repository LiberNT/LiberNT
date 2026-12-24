#include "ws2_32.h"
#include <iphlpapi.h>

static VOID CheckInterface6(VOID)
{
    PIP_ADAPTER_ADDRESSES List = NULL, Adapter;
    SOCKADDR_IN6 Address = {0};
    SOCKET Socket;
    ULONG Size = 0, Index = 0, Readback = MAXDWORD;
    int Result, Length = sizeof(Readback);

    Socket = WSASocketW(AF_INET6, SOCK_DGRAM, IPPROTO_UDP, NULL, 0, 0);
    ok(Socket != INVALID_SOCKET, "IPv6 socket error %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET) return;
    Result = getsockopt(Socket, IPPROTO_IPV6, IPV6_MULTICAST_IF, (char *)&Readback, &Length);
    ok(!Result && !Readback && Length == sizeof(Readback), "default IPv6 interface %d/%lu/%d\n", Result, Readback, Length);
    if (GetAdaptersAddresses(AF_INET6, 0, NULL, NULL, &Size) == ERROR_BUFFER_OVERFLOW)
        List = HeapAlloc(GetProcessHeap(), 0, Size);
    if (List && !GetAdaptersAddresses(AF_INET6, 0, NULL, List, &Size))
    {
        for (Adapter = List; Adapter; Adapter = Adapter->Next)
            if (Adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK && Adapter->Ipv6IfIndex)
            {
                Index = Adapter->Ipv6IfIndex;
                break;
            }
    }
    if (List) HeapFree(GetProcessHeap(), 0, List);
    if (Index)
    {
        Result = setsockopt(Socket, IPPROTO_IPV6, IPV6_MULTICAST_IF, (char *)&Index, sizeof(Index));
        ok(!Result, "select IPv6 loopback error %d\n", WSAGetLastError());
    }
    else skip("IPv6 loopback unavailable\n");
    Address.sin6_family = AF_INET6;
    Result = bind(Socket, (SOCKADDR *)&Address, sizeof(Address));
    ok(!Result, "IPv6 bind error %d\n", WSAGetLastError());
    Length = sizeof(Readback);
    Result = getsockopt(Socket, IPPROTO_IPV6, IPV6_MULTICAST_IF, (char *)&Readback, &Length);
    ok(!Result && Readback == Index, "IPv6 after bind %d/%lu expected %lu\n", Result, Readback, Index);
    Index = 0;
    Result = setsockopt(Socket, IPPROTO_IPV6, IPV6_MULTICAST_IF, (char *)&Index, sizeof(Index));
    ok(!Result, "clear IPv6 interface error %d\n", WSAGetLastError());
    Length = sizeof(Readback);
    Result = getsockopt(Socket, IPPROTO_IPV6, IPV6_MULTICAST_IF, (char *)&Readback, &Length);
    ok(!Result && !Readback, "IPv6 after reset %d/%lu\n", Result, Readback);
    closesocket(Socket);
}

/* The socket Java makes to find Minecraft games on the local network */
static VOID CheckDualStackInterface(VOID)
{
    struct ip_mreq Group = {0};
    SOCKADDR_IN6 Address = {0};
    SOCKET Socket;
    DWORD Value = 0, Readback = MAXDWORD;
    BOOL Reuse = TRUE;
    int Result, Length = sizeof(Readback);

    Socket = WSASocketW(AF_INET6, SOCK_DGRAM, 0, NULL, 0, 0);
    ok(Socket != INVALID_SOCKET, "dual-stack socket error %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET) return;
    Result = setsockopt(Socket, IPPROTO_IPV6, IPV6_V6ONLY, (char *)&Value, sizeof(Value));
    ok(!Result, "dual-stack mode error %d\n", WSAGetLastError());
    Result = getsockopt(Socket, IPPROTO_IPV6, IPV6_MULTICAST_IF, (char *)&Readback, &Length);
    ok(!Result && !Readback && Length == sizeof(Readback), "dual-stack interface %d/%lu/%d error %d\n",
       Result, Readback, Length, WSAGetLastError());
    Result = setsockopt(Socket, SOL_SOCKET, SO_REUSEADDR, (char *)&Reuse, sizeof(Reuse));
    ok(!Result, "dual-stack reuse error %d\n", WSAGetLastError());
    Address.sin6_family = AF_INET6;
    Address.sin6_port = htons(4445);
    Result = bind(Socket, (SOCKADDR *)&Address, sizeof(Address));
    ok(!Result, "dual-stack bind error %d\n", WSAGetLastError());
    Readback = MAXDWORD;
    Length = sizeof(Readback);
    Result = getsockopt(Socket, IPPROTO_IPV6, IPV6_MULTICAST_IF, (char *)&Readback, &Length);
    ok(!Result && !Readback && Length == sizeof(Readback), "bound dual-stack interface %d/%lu/%d error %d\n",
       Result, Readback, Length, WSAGetLastError());
    Readback = MAXDWORD;
    Length = sizeof(Readback);
    Result = getsockopt(Socket, IPPROTO_IP, IP_MULTICAST_IF, (char *)&Readback, &Length);
    ok(!Result && !Readback && Length == sizeof(Readback), "bound dual-stack IPv4 interface %d/%lu/%d error %d\n",
       Result, Readback, Length, WSAGetLastError());
    Group.imr_multiaddr.s_addr = inet_addr("224.0.2.60");
    Result = setsockopt(Socket, IPPROTO_IP, IP_ADD_MEMBERSHIP, (char *)&Group, sizeof(Group));
    ok(!Result, "dual-stack join error %d\n", WSAGetLastError());
    Result = setsockopt(Socket, IPPROTO_IP, IP_DROP_MEMBERSHIP, (char *)&Group, sizeof(Group));
    ok(!Result, "dual-stack leave error %d\n", WSAGetLastError());
    closesocket(Socket);
}

START_TEST(MulticastInterface)
{
    WSADATA data;
    SOCKET socket;
    ULONG value, readback;
    int result, length;
    struct sockaddr_in address = {0};
    result = WSAStartup(MAKEWORD(2,2), &data);
    ok(result == 0, "startup: %d\n", result);
    if (result) return;
    CheckInterface6();
    CheckDualStackInterface();
    socket = WSASocketW(AF_INET, SOCK_DGRAM, IPPROTO_UDP, NULL, 0, 0);
    ok(socket != INVALID_SOCKET, "socket: %d\n", WSAGetLastError());
    if (socket == INVALID_SOCKET) goto done;
    length = sizeof(readback);
    readback = 0xdeadbeef;
    result = getsockopt(socket, IPPROTO_IP, IP_MULTICAST_IF, (char *)&readback, &length);
    ok(!result && !readback && length == sizeof(readback), "default: %d/%lx/%d\n", result, readback, length);
    value = inet_addr("127.0.0.1");
    length = sizeof(readback);
    result = getsockopt(socket, IPPROTO_IP, IP_MULTICAST_TTL, (char *)&readback, &length);
    ok(!result && readback == 1, "multicast TTL default: %d/%lu\n", result, readback);
    result = setsockopt(socket, IPPROTO_IP, IP_MULTICAST_IF, (char *)&value, sizeof(value));
    ok(!result, "set before bind: %d\n", WSAGetLastError());
    address.sin_family = AF_INET;
    result = bind(socket, (struct sockaddr *)&address, sizeof(address));
    ok(!result, "bind: %d\n", WSAGetLastError());
    length = sizeof(readback);
    result = getsockopt(socket, IPPROTO_IP, IP_MULTICAST_IF, (char *)&readback, &length);
    ok(!result && readback == value, "after bind: %d/%lx\n", result, readback);
    value = inet_addr("192.0.2.254");
    result = setsockopt(socket, IPPROTO_IP, IP_MULTICAST_IF, (char *)&value, sizeof(value));
    ok(result == SOCKET_ERROR, "invalid interface accepted\n");
    length = sizeof(readback);
    result = getsockopt(socket, IPPROTO_IP, IP_MULTICAST_IF, (char *)&readback, &length);
    ok(!result && readback == inet_addr("127.0.0.1"), "failure changed selection\n");
    address.sin_addr.s_addr = inet_addr("239.255.0.1");
    address.sin_port = htons(49871);
    result = sendto(socket, "multicast", 9, 0, (struct sockaddr *)&address, sizeof(address));
    ok(result == 9, "multicast send: %d/%d\n", result, WSAGetLastError());
    value = 0;
    result = setsockopt(socket, IPPROTO_IP, IP_MULTICAST_IF, (char *)&value, sizeof(value));
    ok(!result, "clear selection: %d\n", WSAGetLastError());
    closesocket(socket);
done:
    WSACleanup();
}
