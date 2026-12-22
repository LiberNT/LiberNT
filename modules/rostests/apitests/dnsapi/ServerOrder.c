/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Order of the DNS servers of an adapter whose router advertises some
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>

#define LIST_SIZE (64 * 1024)

static
PIP_ADAPTER_ADDRESSES
FindAdapter(
    _In_ PIP_ADAPTER_ADDRESSES List,
    _In_opt_ const NET_LUID *Luid)
{
    ULONG Size = LIST_SIZE;

    if (GetAdaptersAddresses(AF_UNSPEC, 0, NULL, List, &Size))
        return NULL;
    for (; List; List = List->Next)
    {
        if (Luid ? List->Luid.Value == Luid->Value
                 : List->OperStatus == IfOperStatusUp && List->IfType != IF_TYPE_SOFTWARE_LOOPBACK &&
                   List->FirstDnsServerAddress)
        {
            break;
        }
    }
    return List;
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
ULONG
GetFamilies(
    _In_ PIP_ADAPTER_ADDRESSES List,
    _In_ const NET_LUID *Luid,
    _Out_writes_(Count) ADDRESS_FAMILY *Families,
    _In_ ULONG Count)
{
    PIP_ADAPTER_ADDRESSES Adapter = FindAdapter(List, Luid);
    PIP_ADAPTER_DNS_SERVER_ADDRESS Server;
    ULONG Found = 0;

    ZeroMemory(Families, Count * sizeof(*Families));
    for (Server = Adapter ? Adapter->FirstDnsServerAddress : NULL; Server; Server = Server->Next)
    {
        if (Found < Count)
            Families[Found] = Server->Address.lpSockaddr->sa_family;
        Found++;
    }
    return Found;
}

static
VOID
TestOrder(
    _In_ PIP_ADAPTER_ADDRESSES List,
    _In_ const NET_LUID *Luid,
    _In_ const GUID *Interface)
{
    ADDRESS_FAMILY Families[2];
    ULONG Count;

    ok_long(SetServers(Interface, DNS_SETTING_IPV6, L"2001:db8::1"), ERROR_SUCCESS);
    Count = GetFamilies(List, Luid, Families, ARRAYSIZE(Families));
    ok(Count == 2, "both set: %lu servers\n", Count);
    ok(Families[0] == AF_INET6 && Families[1] == AF_INET, "both set: %u, %u\n", Families[0], Families[1]);

    ok_long(SetServers(Interface, DNS_SETTING_IPV6, NULL), ERROR_SUCCESS);
    Count = GetFamilies(List, Luid, Families, ARRAYSIZE(Families));
    if (Count < 2)
    {
        skip("The router advertises no DNS server\n");
        return;
    }
    ok(Families[0] == AF_INET && Families[1] == AF_INET6, "advertised: %u, %u\n", Families[0], Families[1]);
}

START_TEST(ServerOrder)
{
    DNS_INTERFACE_SETTINGS Old4 = { DNS_INTERFACE_SETTINGS_VERSION1 }, Old6 = { DNS_INTERFACE_SETTINGS_VERSION1 };
    PIP_ADAPTER_ADDRESSES List, Adapter;
    DWORD Error, Error6;
    NET_LUID Luid;
    GUID Interface;

    List = HeapAlloc(GetProcessHeap(), 0, LIST_SIZE);
    if (!List)
    {
        skip("Out of memory\n");
        return;
    }
    Adapter = FindAdapter(List, NULL);
    if (!Adapter || ConvertInterfaceLuidToGuid(&Adapter->Luid, &Interface))
    {
        skip("No connected interface with DNS servers\n");
        HeapFree(GetProcessHeap(), 0, List);
        return;
    }
    Luid = Adapter->Luid;

    Old4.Flags = DNS_SETTING_NAMESERVER;
    Old6.Flags = DNS_SETTING_NAMESERVER | DNS_SETTING_IPV6;
    Error = GetInterfaceDnsSettings(Interface, &Old4);
    Error6 = GetInterfaceDnsSettings(Interface, &Old6);
    ok(!Error && !Error6, "reading the servers returned %lu and %lu\n", Error, Error6);
    if (!Error && !Error6)
    {
        Error = SetServers(&Interface, 0, L"192.0.2.1");
        if (Error == ERROR_ACCESS_DENIED)
        {
            skip("Changing the DNS servers requires an administrator\n");
        }
        else
        {
            ok_long(Error, ERROR_SUCCESS);
            TestOrder(List, &Luid, &Interface);
            ok_long(SetServers(&Interface, 0, Old4.NameServer), ERROR_SUCCESS);
            ok_long(SetServers(&Interface, DNS_SETTING_IPV6, Old6.NameServer), ERROR_SUCCESS);
        }
    }
    FreeInterfaceDnsSettings(&Old4);
    FreeInterfaceDnsSettings(&Old6);
    HeapFree(GetProcessHeap(), 0, List);
}
