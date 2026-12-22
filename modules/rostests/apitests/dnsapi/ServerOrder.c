/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Order of the DNS servers from the settings, DHCPv6 and router advertisements
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <windns.h>
#include <stdio.h>

#define LIST_SIZE (64 * 1024)
#define MAX_SERVERS 32

typedef struct _SERVERS
{
    ULONG Count;
    SOCKADDR_INET Address[MAX_SERVERS];
} SERVERS;

static
BOOL
IsConnected(
    _In_ const IP_ADAPTER_ADDRESSES *Adapter)
{
    return Adapter->OperStatus == IfOperStatusUp && Adapter->IfType != IF_TYPE_SOFTWARE_LOOPBACK &&
           Adapter->IfType != IF_TYPE_TUNNEL;
}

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
VOID
AddServer(
    _Inout_ SERVERS *Servers,
    _In_ const void *Address)
{
    const SOCKADDR *Source = Address;

    if (Servers->Count == MAX_SERVERS)
        return;
    ZeroMemory(&Servers->Address[Servers->Count], sizeof(SOCKADDR_INET));
    CopyMemory(&Servers->Address[Servers->Count++], Source,
               Source->sa_family == AF_INET6 ? sizeof(SOCKADDR_IN6) : sizeof(SOCKADDR_IN));
}

static
BOOL
IsSameServer(
    _In_ const SOCKADDR_INET *First,
    _In_ const SOCKADDR_INET *Second)
{
    if (First->si_family != Second->si_family)
        return FALSE;
    if (First->si_family == AF_INET)
        return First->Ipv4.sin_addr.s_addr == Second->Ipv4.sin_addr.s_addr;
    return !memcmp(&First->Ipv6.sin6_addr, &Second->Ipv6.sin6_addr, sizeof(IN6_ADDR));
}

static
BOOL
IsServer(
    _In_ const SERVERS *Servers,
    _In_ ULONG Index,
    _In_ PCWSTR Expected)
{
    WCHAR Text[INET6_ADDRSTRLEN];
    const SOCKADDR_INET *Address = &Servers->Address[Index];

    return Index < Servers->Count &&
           InetNtopW(Address->si_family,
                     Address->si_family == AF_INET6 ? (PVOID)&Address->Ipv6.sin6_addr : (PVOID)&Address->Ipv4.sin_addr,
                     Text, ARRAYSIZE(Text)) &&
           !wcscmp(Text, Expected);
}

static
VOID
TraceServers(
    _In_ PCSTR Label,
    _In_ PCSTR List,
    _In_ const SERVERS *Servers)
{
    WCHAR Line[MAX_SERVERS * (INET6_ADDRSTRLEN + 1) + 1] = L"", Text[INET6_ADDRSTRLEN];
    ULONG Index;

    for (Index = 0; Index < Servers->Count; Index++)
    {
        const SOCKADDR_INET *Address = &Servers->Address[Index];

        if (InetNtopW(Address->si_family,
                      Address->si_family == AF_INET6 ? (PVOID)&Address->Ipv6.sin6_addr
                                                     : (PVOID)&Address->Ipv4.sin_addr,
                      Text, ARRAYSIZE(Text)))
        {
            wcscat(Line, L" ");
            wcscat(Line, Text);
        }
    }
    trace("%s, %s:%ls\n", Label, List, Line);
}

static
VOID
AddAdapterServers(
    _In_ PIP_ADAPTER_ADDRESSES Adapter,
    _Inout_ SERVERS *Servers)
{
    PIP_ADAPTER_DNS_SERVER_ADDRESS Server;

    for (Server = Adapter->FirstDnsServerAddress; Server; Server = Server->Next)
        AddServer(Servers, Server->Address.lpSockaddr);
}

static
VOID
GetDhcpServers(
    _In_ const GUID *Interface,
    _Out_ SERVERS *Servers)
{
    WCHAR Path[160];
    IN6_ADDR Addresses[8];
    DWORD Size = sizeof(Addresses), Index;

    Servers->Count = 0;
    swprintf(Path, ARRAYSIZE(Path),
             L"SYSTEM\\CurrentControlSet\\Services\\Tcpip6\\Parameters\\Interfaces\\"
             L"{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
             Interface->Data1, Interface->Data2, Interface->Data3, Interface->Data4[0], Interface->Data4[1],
             Interface->Data4[2], Interface->Data4[3], Interface->Data4[4], Interface->Data4[5],
             Interface->Data4[6], Interface->Data4[7]);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"Dhcpv6DNSServers", RRF_RT_REG_BINARY, NULL, Addresses, &Size))
        return;
    for (Index = 0; Index < Size / sizeof(*Addresses); Index++)
    {
        SOCKADDR_IN6 Address = { AF_INET6 };

        Address.sin6_addr = Addresses[Index];
        AddServer(Servers, &Address);
    }
}

static
VOID
CheckGlobal(
    _In_ PCSTR Label,
    _In_ PIP_ADAPTER_ADDRESSES List)
{
    static union { DNS_ADDR_ARRAY Array; BYTE Bytes[8192]; } Buffer;
    PIP_ADAPTER_ADDRESSES Adapter;
    SERVERS Global = { 0 }, Expected = { 0 };
    DWORD Size = sizeof(Buffer), Index;
    DNS_STATUS Status;

    for (Adapter = List; Adapter; Adapter = Adapter->Next)
    {
        if (IsConnected(Adapter))
            AddAdapterServers(Adapter, &Expected);
    }

    Status = DnsQueryConfig(DnsConfigDnsServersUnspec, 0, NULL, NULL, &Buffer, &Size);
    ok(Status == ERROR_SUCCESS, "%s: DnsQueryConfig returned %ld\n", Label, Status);
    if (Status != ERROR_SUCCESS)
        return;
    for (Index = 0; Index < Buffer.Array.AddrCount; Index++)
        AddServer(&Global, Buffer.Array.AddrArray[Index].MaxSa);
    TraceServers(Label, "expected", &Expected);
    TraceServers(Label, "actual", &Global);
    ok(Global.Count == Expected.Count, "%s: %lu servers in all, expected %lu\n", Label, Global.Count, Expected.Count);
    for (Index = 0; Index < min(Global.Count, Expected.Count); Index++)
        ok(IsSameServer(&Global.Address[Index], &Expected.Address[Index]), "%s: server %lu differs\n", Label, Index);
}

static
VOID
TestOrder(
    _In_ PIP_ADAPTER_ADDRESSES List,
    _In_ const NET_LUID *Luid,
    _In_ const GUID *Interface)
{
    PIP_ADAPTER_ADDRESSES Adapter;
    SERVERS Own = { 0 }, Dhcp;
    ULONG Index, Other;
    DWORD Error;

    GetDhcpServers(Interface, &Dhcp);
    Adapter = FindAdapter(List, Luid);
    ok(Adapter != NULL, "the adapter is gone\n");
    if (!Adapter)
        return;
    AddAdapterServers(Adapter, &Own);
    TraceServers("IPv4 set", "adapter", &Own);
    TraceServers("IPv4 set", "DHCPv6", &Dhcp);
    for (Index = 0; Index < Dhcp.Count; Index++)
    {
        ok(Index < Own.Count && IsSameServer(&Own.Address[Index], &Dhcp.Address[Index]),
           "server %lu is not the one from DHCPv6\n", Index);
    }
    ok(IsServer(&Own, Dhcp.Count, L"192.0.2.1"), "the IPv4 server does not follow those from DHCPv6\n");
    for (Index = Dhcp.Count + 1; Index < Own.Count; Index++)
    {
        ok(Own.Address[Index].si_family == AF_INET6, "server %lu: family %u\n", Index, Own.Address[Index].si_family);
        for (Other = 0; Other < Dhcp.Count; Other++)
            ok(!IsSameServer(&Own.Address[Index], &Dhcp.Address[Other]), "server %lu is there twice\n", Other);
    }
    CheckGlobal("IPv4 set", List);
    if (Own.Count == 1)
        skip("Neither DHCPv6 nor a router supplies a DNS server\n");

    Error = SetServers(Interface, DNS_SETTING_IPV6, L"2001:db8::1");
    ok(!Error, "both set: setting the server returned %lu\n", Error);
    if (Error)
        return;
    Adapter = FindAdapter(List, Luid);
    ok(Adapter != NULL, "the adapter is gone\n");
    if (!Adapter)
        return;
    Own.Count = 0;
    AddAdapterServers(Adapter, &Own);
    ok(Own.Count == 2, "both set: %lu servers\n", Own.Count);
    ok(IsServer(&Own, 0, L"2001:db8::1"), "both set: the IPv6 server is not first\n");
    ok(IsServer(&Own, 1, L"192.0.2.1"), "both set: the IPv4 server is not second\n");
    CheckGlobal("both set", List);
}

static
VOID
TestTwoAdapters(
    _In_ PIP_ADAPTER_ADDRESSES List,
    _In_ const NET_LUID *Luid,
    _In_ const GUID *Interface)
{
    static const struct
    {
        PCSTR Label;
        PCWSTR First4, First6, Second4, Second6;
    } Tests[] =
    {
        { "two adapters", L"192.0.2.1", L"2001:db8::1", L"192.0.2.2", L"2001:db8::2" },
        { "same IPv4 server", L"192.0.2.1,192.0.2.3", L"2001:db8::1", L"192.0.2.2,192.0.2.1", L"2001:db8::2" },
        { "same IPv6 server", L"192.0.2.1", L"2001:db8::1,2001:db8::3", L"192.0.2.2", L"2001:db8::2,2001:db8::1" },
        { "same servers", L"192.0.2.1", L"2001:db8::1", L"192.0.2.1", L"2001:db8::1" },
    };
    DNS_INTERFACE_SETTINGS Old4 = { DNS_INTERFACE_SETTINGS_VERSION1 }, Old6 = { DNS_INTERFACE_SETTINGS_VERSION1 };
    PIP_ADAPTER_ADDRESSES Adapter;
    BOOL Changed4 = FALSE, Changed6 = FALSE;
    DWORD Error, Error6;
    GUID Second;
    ULONG Index;

    Adapter = FindAdapter(List, Luid);
    ok(Adapter != NULL, "the adapter is gone\n");
    if (!Adapter)
        return;
    for (Adapter = List; Adapter; Adapter = Adapter->Next)
    {
        if (IsConnected(Adapter) && Adapter->Luid.Value != Luid->Value)
            break;
    }
    if (!Adapter || ConvertInterfaceLuidToGuid(&Adapter->Luid, &Second))
    {
        skip("Needs two connected adapters\n");
        return;
    }

    Old4.Flags = DNS_SETTING_NAMESERVER;
    Old6.Flags = DNS_SETTING_NAMESERVER | DNS_SETTING_IPV6;
    Error = GetInterfaceDnsSettings(Second, &Old4);
    Error6 = GetInterfaceDnsSettings(Second, &Old6);
    ok(!Error && !Error6, "reading the servers of the second adapter returned %lu and %lu\n", Error, Error6);
    if (!Error && !Error6)
    {
        for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
        {
            Error = SetServers(Interface, 0, Tests[Index].First4);
            if (!Error)
                Error = SetServers(Interface, DNS_SETTING_IPV6, Tests[Index].First6);
            if (!Error)
            {
                Error = SetServers(&Second, 0, Tests[Index].Second4);
                Changed4 |= !Error;
            }
            if (!Error)
            {
                Error = SetServers(&Second, DNS_SETTING_IPV6, Tests[Index].Second6);
                Changed6 |= !Error;
            }
            ok(!Error, "%s: setting the servers returned %lu\n", Tests[Index].Label, Error);
            if (Error)
                break;

            Adapter = FindAdapter(List, Luid);
            ok(Adapter != NULL, "%s: the adapter is gone\n", Tests[Index].Label);
            if (!Adapter)
                break;
            CheckGlobal(Tests[Index].Label, List);
        }
        if (Changed4)
            ok_long(SetServers(&Second, 0, Old4.NameServer), ERROR_SUCCESS);
        if (Changed6)
            ok_long(SetServers(&Second, DNS_SETTING_IPV6, Old6.NameServer), ERROR_SUCCESS);
    }
    FreeInterfaceDnsSettings(&Old4);
    FreeInterfaceDnsSettings(&Old6);
}

START_TEST(ServerOrder)
{
    DNS_INTERFACE_SETTINGS Old4 = { DNS_INTERFACE_SETTINGS_VERSION1 }, Old6 = { DNS_INTERFACE_SETTINGS_VERSION1 };
    PIP_ADAPTER_ADDRESSES List, Adapter;
    BOOL Changed4 = FALSE, Changed6 = FALSE;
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
        Changed4 = !Error;
        if (Changed4)
        {
            Error = SetServers(&Interface, DNS_SETTING_IPV6, NULL);
            Changed6 = !Error;
        }
        if (Error == ERROR_ACCESS_DENIED)
            skip("Changing the DNS servers requires an administrator\n");
        else
            ok(!Error, "setting the servers returned %lu\n", Error);

        if (Changed4 && Changed6)
        {
            TestOrder(List, &Luid, &Interface);
            TestTwoAdapters(List, &Luid, &Interface);
        }
        if (Changed4)
            ok_long(SetServers(&Interface, 0, Old4.NameServer), ERROR_SUCCESS);
        if (Changed6)
            ok_long(SetServers(&Interface, DNS_SETTING_IPV6, Old6.NameServer), ERROR_SUCCESS);
    }
    FreeInterfaceDnsSettings(&Old4);
    FreeInterfaceDnsSettings(&Old6);
    HeapFree(GetProcessHeap(), 0, List);
}
