/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names inside the records DnsQuery returns, answered by a server in the test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <windns.h>
#include <windns_undoc.h>

#define TEST_NAME L"names.apitest.test"
#define PACKET_SIZE 512
#define HEADER_SIZE 12

static SOCKET Sockets[2] = { INVALID_SOCKET, INVALID_SOCKET };
static WSAEVENT Events[3];

static
INT
PutWord(
    _Out_writes_(PACKET_SIZE) UCHAR *Packet,
    _In_ INT Offset,
    _In_ ULONG Value)
{
    Packet[Offset] = (UCHAR)(Value >> 8);
    Packet[Offset + 1] = (UCHAR)Value;
    return Offset + 2;
}

static
INT
PutName(
    _Out_writes_(PACKET_SIZE) UCHAR *Packet,
    _In_ INT Offset,
    _In_ PCSTR Name)
{
    while (*Name)
    {
        INT Length = (INT)strcspn(Name, ".");

        Packet[Offset++] = (UCHAR)Length;
        memcpy(Packet + Offset, Name, Length);
        Offset += Length;
        Name += Length + (Name[Length] == '.');
    }
    Packet[Offset++] = 0;
    return Offset;
}

static
INT
PutData(
    _Out_writes_(PACKET_SIZE) UCHAR *Packet,
    _In_ INT Offset,
    _In_ WORD Type)
{
    INT i;

    switch (Type)
    {
        case DNS_TYPE_MX:
            Offset = PutWord(Packet, Offset, 10);
            return PutName(Packet, Offset, "mail.apitest.test");

        case DNS_TYPE_SRV:
            Offset = PutWord(Packet, Offset, 1);
            Offset = PutWord(Packet, Offset, 2);
            Offset = PutWord(Packet, Offset, 389);
            return PutName(Packet, Offset, "server.apitest.test");

        case DNS_TYPE_SOA:
            Offset = PutName(Packet, Offset, "primary.apitest.test");
            Offset = PutName(Packet, Offset, "admin.apitest.test");
            for (i = 1; i <= 5; i++)
            {
                Offset = PutWord(Packet, Offset, 0);
                Offset = PutWord(Packet, Offset, 600 + i);
            }
            return Offset;

        default:
            return PutName(Packet, Offset, "host.apitest.test");
    }
}

static
VOID
Answer(
    _In_ SOCKET Socket)
{
    UCHAR Packet[PACKET_SIZE + PACKET_SIZE];
    SOCKADDR_STORAGE From;
    INT FromLength = sizeof(From), Length, Offset = HEADER_SIZE, Data;
    WORD Type;

    Length = recvfrom(Socket, (char *)Packet, PACKET_SIZE, 0, (SOCKADDR *)&From, &FromLength);
    if (Length < HEADER_SIZE)
        return;
    while (Offset < Length && Packet[Offset])
        Offset += Packet[Offset] + 1;
    if (Offset + 5 > Length)
        return;
    Type = (WORD)(Packet[Offset + 1] << 8 | Packet[Offset + 2]);
    Offset += 5;

    PutWord(Packet, 2, 0x8580);
    PutWord(Packet, 4, 1);
    PutWord(Packet, 6, 1);
    PutWord(Packet, 8, 0);
    PutWord(Packet, 10, 0);
    Offset = PutWord(Packet, Offset, 0xC000 | HEADER_SIZE);
    Offset = PutWord(Packet, Offset, Type);
    Offset = PutWord(Packet, Offset, 1);
    Offset = PutWord(Packet, Offset, 0);
    Offset = PutWord(Packet, Offset, 600);
    Data = Offset + 2;
    Length = PutData(Packet, Data, Type);
    PutWord(Packet, Offset, Length - Data);
    sendto(Socket, (const char *)Packet, Length, 0, (const SOCKADDR *)&From, FromLength);
}

static
DWORD
WINAPI
ServerThread(
    _In_ PVOID Context)
{
    WSANETWORKEVENTS NetworkEvents;
    DWORD Index;

    while ((Index = WSAWaitForMultipleEvents(ARRAYSIZE(Events), Events, FALSE, WSA_INFINITE, FALSE)) <
           WSA_WAIT_EVENT_0 + ARRAYSIZE(Sockets))
    {
        Index -= WSA_WAIT_EVENT_0;
        WSAEnumNetworkEvents(Sockets[Index], Events[Index], &NetworkEvents);
        if (NetworkEvents.lNetworkEvents & FD_READ)
            Answer(Sockets[Index]);
    }
    return 0;
}

static
BOOL
OpenServer(
    _In_ ULONG Index,
    _In_ const SOCKADDR *Address,
    _In_ INT Length)
{
    Sockets[Index] = socket(Address->sa_family, SOCK_DGRAM, IPPROTO_UDP);
    return Sockets[Index] != INVALID_SOCKET && !bind(Sockets[Index], Address, Length) &&
           !WSAEventSelect(Sockets[Index], Events[Index], FD_READ);
}

static
BOOL
FindInterface(
    _Out_ GUID *Interface)
{
    PIP_ADAPTER_ADDRESSES List, Adapter;
    ULONG Size = 64 * 1024;
    BOOL Found = FALSE;

    List = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!List)
        return FALSE;
    if (!GetAdaptersAddresses(AF_UNSPEC, 0, NULL, List, &Size))
    {
        for (Adapter = List; Adapter && !Found; Adapter = Adapter->Next)
        {
            Found = Adapter->OperStatus == IfOperStatusUp && Adapter->IfType != IF_TYPE_SOFTWARE_LOOPBACK &&
                    Adapter->FirstDnsServerAddress && !ConvertInterfaceLuidToGuid(&Adapter->Luid, Interface);
        }
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Found;
}

static
DWORD
SetServers(
    _In_ const GUID *Interface,
    _In_ ULONG64 Family,
    _In_opt_ PCWSTR Servers)
{
    DNS_INTERFACE_SETTINGS Settings = { DNS_INTERFACE_SETTINGS_VERSION1 };

    Settings.Flags = Family | DNS_SETTING_NAMESERVER;
    Settings.NameServer = (PWSTR)(Servers ? Servers : L"");
    return SetInterfaceDnsSettings(*Interface, &Settings);
}

static
PDNS_RECORDW
Query(
    _In_ WORD Type)
{
    PDNS_RECORDW Records = NULL;
    DNS_STATUS Status;

    Status = DnsQuery_W(TEST_NAME, Type, DNS_QUERY_STANDARD, NULL, (PDNS_RECORD *)&Records, NULL);
    ok(Status == ERROR_SUCCESS, "type %u: got %ld\n", Type, Status);
    ok(Records && Records->wType == Type, "type %u: got type %u\n", Type, Records ? Records->wType : 0);
    if (Records && Records->wType != Type)
    {
        DnsRecordListFree((PDNS_RECORD)Records, DnsFreeRecordList);
        return NULL;
    }
    return Records;
}

static
VOID
TestRecords(VOID)
{
    PDNS_RECORDW Record;

    Record = Query(DNS_TYPE_CNAME);
    if (Record)
    {
        ok_wstr(Record->Data.CNAME.pNameHost, L"host.apitest.test");
        DnsRecordListFree((PDNS_RECORD)Record, DnsFreeRecordList);
    }

    Record = Query(DNS_TYPE_MX);
    if (Record)
    {
        ok_wstr(Record->Data.MX.pNameExchange, L"mail.apitest.test");
        ok_int(Record->Data.MX.wPreference, 10);
        DnsRecordListFree((PDNS_RECORD)Record, DnsFreeRecordList);
    }

    Record = Query(DNS_TYPE_SRV);
    if (Record)
    {
        ok_wstr(Record->Data.SRV.pNameTarget, L"server.apitest.test");
        ok_int(Record->Data.SRV.wPriority, 1);
        ok_int(Record->Data.SRV.wWeight, 2);
        ok_int(Record->Data.SRV.wPort, 389);
        DnsRecordListFree((PDNS_RECORD)Record, DnsFreeRecordList);
    }

    Record = Query(DNS_TYPE_SOA);
    if (Record)
    {
        ok_wstr(Record->Data.SOA.pNamePrimaryServer, L"primary.apitest.test");
        ok_wstr(Record->Data.SOA.pNameAdministrator, L"admin.apitest.test");
        ok_long(Record->Data.SOA.dwSerialNo, 601);
        ok_long(Record->Data.SOA.dwRefresh, 602);
        ok_long(Record->Data.SOA.dwRetry, 603);
        ok_long(Record->Data.SOA.dwExpire, 604);
        ok_long(Record->Data.SOA.dwDefaultTtl, 605);
        DnsRecordListFree((PDNS_RECORD)Record, DnsFreeRecordList);
    }
}

static
VOID
TestWithServer(
    _In_ const GUID *Interface)
{
    DNS_INTERFACE_SETTINGS Old4 = { DNS_INTERFACE_SETTINGS_VERSION1 }, Old6 = { DNS_INTERFACE_SETTINGS_VERSION1 };
    BOOL Changed4 = FALSE, Changed6 = FALSE;
    DWORD Error, Error6;

    Old4.Flags = DNS_SETTING_NAMESERVER;
    Old6.Flags = DNS_SETTING_NAMESERVER | DNS_SETTING_IPV6;
    Error = GetInterfaceDnsSettings(*Interface, &Old4);
    Error6 = GetInterfaceDnsSettings(*Interface, &Old6);
    ok(!Error && !Error6, "reading the servers returned %lu and %lu\n", Error, Error6);

    if (!Error && !Error6)
    {
        Error = SetServers(Interface, 0, L"127.0.0.1");
        Changed4 = !Error;
        if (Changed4)
        {
            Error = SetServers(Interface, DNS_SETTING_IPV6, L"::1");
            Changed6 = !Error;
        }
        if (Error == ERROR_ACCESS_DENIED)
            skip("Changing the DNS servers requires an administrator\n");
        else
            ok(!Error, "setting the servers returned %lu\n", Error);

        if (Changed4 && Changed6)
        {
            DnsFlushResolverCache();
            TestRecords();
        }
        if (Changed4)
            ok_long(SetServers(Interface, 0, Old4.NameServer), ERROR_SUCCESS);
        if (Changed6)
            ok_long(SetServers(Interface, DNS_SETTING_IPV6, Old6.NameServer), ERROR_SUCCESS);
        if (Changed4)
            DnsFlushResolverCache();
    }
    FreeInterfaceDnsSettings(&Old4);
    FreeInterfaceDnsSettings(&Old6);
}

START_TEST(RecordNames)
{
    SOCKADDR_IN Address4 = { AF_INET };
    SOCKADDR_IN6 Address6 = { AF_INET6 };
    WSADATA WsaData;
    HANDLE Thread;
    GUID Interface;
    ULONG i;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData))
    {
        skip("No sockets\n");
        return;
    }
    for (i = 0; i < ARRAYSIZE(Events); i++)
        Events[i] = WSACreateEvent();
    Address4.sin_port = Address6.sin6_port = htons(53);
    Address4.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Address6.sin6_addr.s6_addr[15] = 1;

    if (!FindInterface(&Interface))
    {
        skip("No connected interface with DNS servers\n");
    }
    else if (!OpenServer(0, (SOCKADDR *)&Address4, sizeof(Address4)) ||
             !OpenServer(1, (SOCKADDR *)&Address6, sizeof(Address6)))
    {
        skip("Port 53 is not available: %d\n", WSAGetLastError());
    }
    else if (!(Thread = CreateThread(NULL, 0, ServerThread, NULL, 0, NULL)))
    {
        skip("No server thread\n");
    }
    else
    {
        TestWithServer(&Interface);
        WSASetEvent(Events[ARRAYSIZE(Sockets)]);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }

    for (i = 0; i < ARRAYSIZE(Sockets); i++)
    {
        if (Sockets[i] != INVALID_SOCKET)
            closesocket(Sockets[i]);
    }
    for (i = 0; i < ARRAYSIZE(Events); i++)
        WSACloseEvent(Events[i]);
    WSACleanup();
}
