/*
 * PROJECT:     LiberNT IP Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Per-interface DNS settings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "iphlpapi_private.h"
#include <netioapi.h>
#include <strsafe.h>

static DWORD
OpenDnsKey(const GUID *Id, BOOL Ipv6, BOOL Write, HKEY *Key)
{
    UNICODE_STRING Guid;
    WCHAR Path[128];
    NTSTATUS Status;
    HRESULT Result;

    Status = RtlStringFromGUID(Id, &Guid);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);
    Result = StringCchPrintfW(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Services\\%s\\Parameters\\Interfaces\\%s",
                              Ipv6 ? L"Tcpip6" : L"Tcpip", Guid.Buffer);
    RtlFreeUnicodeString(&Guid);
    if (FAILED(Result))
        return ERROR_INSUFFICIENT_BUFFER;

    if (Write)
        return RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_SET_VALUE, NULL, Key, NULL);
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, Key);
}

static BOOL
ValidDnsServers(PCWSTR List, BOOL Ipv6)
{
    IN_ADDR Address;
    IN6_ADDR Address6;
    PCWSTR End;
    NTSTATUS Status;

    /* A null or empty list clears the static servers. */
    while (List && *List)
    {
        List += wcsspn(List, L",; ");
        if (!*List)
            break;
        if (Ipv6)
            Status = RtlIpv6StringToAddressW(List, &End, &Address6);
        else
            Status = RtlIpv4StringToAddressW(List, FALSE, &End, &Address);
        if (!NT_SUCCESS(Status) || End == List || (*End && !wcschr(L",; ", *End)))
            return FALSE;
        List = End;
    }
    return TRUE;
}

static DWORD
DnsString(HKEY Key, PCWSTR Name, BOOL Write, PWSTR *Value)
{
    DWORD Size = 0, Error;
    PWSTR Buffer;

    if (Write)
    {
        PCWSTR Text = *Value ? *Value : L"";
        SIZE_T Length = wcslen(Text);

        if (Length >= MAXDWORD / sizeof(WCHAR))
            return ERROR_INVALID_PARAMETER;
        Size = (DWORD)((Length + 1) * sizeof(WCHAR));
        return RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Text, Size);
    }

    Error = RegGetValueW(Key, NULL, Name, RRF_RT_REG_SZ, NULL, NULL, &Size);
    if (Error == ERROR_FILE_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error)
        return Error;
    if (Size % sizeof(WCHAR) || Size > MAXDWORD - sizeof(WCHAR))
        return ERROR_INVALID_DATA;

    Size += sizeof(WCHAR);
    Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Buffer)
        return ERROR_NOT_ENOUGH_MEMORY;
    Error = RegGetValueW(Key, NULL, Name, RRF_RT_REG_SZ, NULL, Buffer, &Size);
    if (Error)
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        return Error;
    }
    *Value = Buffer;
    return ERROR_SUCCESS;
}

static DWORD
DnsBoolean(HKEY Key, PCWSTR Name, BOOL Write, PULONG Value, ULONG Default)
{
    DWORD Size = sizeof(*Value), Error;

    if (Write)
        return RegSetValueExW(Key, Name, 0, REG_DWORD, (const BYTE *)Value, Size);

    Error = RegGetValueW(Key, NULL, Name, RRF_RT_REG_DWORD, NULL, Value, &Size);
    if (Error == ERROR_FILE_NOT_FOUND)
    {
        *Value = Default;
        return ERROR_SUCCESS;
    }
    if (!Error)
        *Value = !!*Value;
    return Error;
}

static DWORD
InterfaceDnsSettings(const GUID *Id, DNS_INTERFACE_SETTINGS *Settings, BOOL Write)
{
    BOOL Ipv6 = !!(Settings->Flags & DNS_SETTING_IPV6);
    ULONG64 Flags = Write ? Settings->Flags : MAXULONGLONG;
    HKEY Shared, Family;
    DWORD Error;

    /* Windows 11 shares the domain and registration options through Tcpip.
     * Each address family has its own server lists and search suffixes. */
    Error = OpenDnsKey(Id, FALSE, Write, &Shared);
    if (Error)
        return Error;
    Family = Shared;
    if (Ipv6)
    {
        Error = OpenDnsKey(Id, TRUE, Write, &Family);
        if (Error)
        {
            RegCloseKey(Shared);
            return Error;
        }
    }

    if (Flags & DNS_SETTING_REGISTRATION_ENABLED)
        Error = DnsBoolean(Shared, L"RegistrationEnabled", Write, &Settings->RegistrationEnabled, 1);
    if (!Error && (Flags & DNS_SETTING_REGISTER_ADAPTER_NAME))
        Error = DnsBoolean(Shared, L"RegisterAdapterName", Write, &Settings->RegisterAdapterName, 0);
    if (!Error && (Flags & DNS_SETTINGS_ENABLE_LLMNR))
        Error = DnsBoolean(Shared, L"EnableMulticast", Write, &Settings->EnableLLMNR, 1);
    if (!Error && (Flags & DNS_SETTINGS_QUERY_ADAPTER_NAME))
        Error = DnsBoolean(Shared, L"QueryAdapterName", Write, &Settings->QueryAdapterName, 1);
    if (!Error && (Flags & DNS_SETTING_DOMAIN))
        Error = DnsString(Shared, L"Domain", Write, &Settings->Domain);
    if (!Error && (Flags & DNS_SETTING_SEARCHLIST))
        Error = DnsString(Family, L"SearchList", Write, &Settings->SearchList);
    if (!Error && (Flags & DNS_SETTING_NAMESERVER))
        Error = DnsString(Family, L"NameServer", Write, &Settings->NameServer);
    if (!Error && (Flags & DNS_SETTING_PROFILE_NAMESERVER))
        Error = DnsString(Family, L"ProfileNameServer", Write, &Settings->ProfileNameServer);

    if (Ipv6)
        RegCloseKey(Family);
    RegCloseKey(Shared);
    return Error;
}

VOID NETIOAPI_API_
FreeInterfaceDnsSettings(DNS_INTERFACE_SETTINGS *Settings)
{
    if (!Settings || Settings->Version != DNS_INTERFACE_SETTINGS_VERSION1)
        return;

    HeapFree(GetProcessHeap(), 0, Settings->Domain);
    HeapFree(GetProcessHeap(), 0, Settings->NameServer);
    HeapFree(GetProcessHeap(), 0, Settings->SearchList);
    HeapFree(GetProcessHeap(), 0, Settings->ProfileNameServer);
    Settings->Domain = NULL;
    Settings->NameServer = NULL;
    Settings->SearchList = NULL;
    Settings->ProfileNameServer = NULL;
}

NETIOAPI_API
GetInterfaceDnsSettings(GUID Interface, DNS_INTERFACE_SETTINGS *Settings)
{
    DNS_INTERFACE_SETTINGS Result = { DNS_INTERFACE_SETTINGS_VERSION1 };
    DWORD Error;

    if (!Settings || !Settings->Version || Settings->Version > DNS_INTERFACE_SETTINGS_VERSION4)
        return ERROR_INVALID_PARAMETER;
    if (Settings->Version != DNS_INTERFACE_SETTINGS_VERSION1)
        return ERROR_NOT_SUPPORTED;

    Result.Flags = Settings->Flags;
    Error = InterfaceDnsSettings(&Interface, &Result, FALSE);
    if (Error)
        FreeInterfaceDnsSettings(&Result);
    else
        *Settings = Result;
    return Error;
}

NETIOAPI_API
SetInterfaceDnsSettings(GUID Interface, const DNS_INTERFACE_SETTINGS *Settings)
{
    DNS_INTERFACE_SETTINGS Input;
    BOOL Ipv6;

    if (!Settings || !Settings->Version || Settings->Version > DNS_INTERFACE_SETTINGS_VERSION4)
        return ERROR_INVALID_PARAMETER;
    if (Settings->Version != DNS_INTERFACE_SETTINGS_VERSION1)
        return ERROR_NOT_SUPPORTED;

    Input = *Settings;
    Ipv6 = !!(Input.Flags & DNS_SETTING_IPV6);
    if (((Input.Flags & DNS_SETTING_DOMAIN) && !Input.Domain) ||
        ((Input.Flags & DNS_SETTING_SEARCHLIST) && !Input.SearchList) ||
        ((Input.Flags & DNS_SETTING_NAMESERVER) && !ValidDnsServers(Input.NameServer, Ipv6)) ||
        ((Input.Flags & DNS_SETTING_PROFILE_NAMESERVER) && !ValidDnsServers(Input.ProfileNameServer, Ipv6)))
    {
        return ERROR_INVALID_PARAMETER;
    }

    return InterfaceDnsSettings(&Interface, &Input, TRUE);
}
