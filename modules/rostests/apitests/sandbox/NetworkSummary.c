/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What GetAdaptersAddresses reports, in a form a sandboxed child can compare
 * COPYRIGHT:   Copyright 2026 logan <logan814106@gmail.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <iphlpapi.h>
#include <strsafe.h>

DWORD
SbxNetworkSummary(
    _Out_writes_(Count) PSTR Buffer,
    _In_ SIZE_T Count)
{
    const ULONG Flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST |
                        GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_FRIENDLY_NAME;
    PIP_ADAPTER_ADDRESSES Addresses = NULL, Adapter;
    ULONG Size = 0;
    DWORD Error;
    ULONG Attempt;

    if (Count == 0)
        return ERROR_INVALID_PARAMETER;
    Buffer[0] = ANSI_NULL;

    for (Attempt = 0; Attempt < 3; Attempt++)
    {
        Error = GetAdaptersAddresses(AF_INET, Flags, NULL, Addresses, &Size);
        if (Error != ERROR_BUFFER_OVERFLOW)
            break;
        if (Addresses)
            HeapFree(GetProcessHeap(), 0, Addresses);
        Addresses = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Addresses)
            return ERROR_NOT_ENOUGH_MEMORY;
    }

    if (Error == NO_ERROR)
    {
        for (Adapter = Addresses; Adapter; Adapter = Adapter->Next)
        {
            PIP_ADAPTER_UNICAST_ADDRESS Unicast;
            PIP_ADAPTER_GATEWAY_ADDRESS Gateway;
            PIP_ADAPTER_DNS_SERVER_ADDRESS Dns;
            ULONG Unicasts = 0, Gateways = 0, Servers = 0;
            CHAR Entry[64];

            for (Unicast = Adapter->FirstUnicastAddress; Unicast; Unicast = Unicast->Next)
                Unicasts++;
            for (Gateway = Adapter->FirstGatewayAddress; Gateway; Gateway = Gateway->Next)
                Gateways++;
            for (Dns = Adapter->FirstDnsServerAddress; Dns; Dns = Dns->Next)
                Servers++;

            StringCchPrintfA(Entry, ARRAYSIZE(Entry), "%lu.%lu.%lu.%lu.%lu-",
                             Adapter->IfIndex, (ULONG)Adapter->OperStatus, Unicasts, Gateways, Servers);
            if (FAILED(StringCchCatA(Buffer, Count, Entry)))
            {
                Error = ERROR_INSUFFICIENT_BUFFER;
                break;
            }
        }
    }

    if (Addresses)
        HeapFree(GetProcessHeap(), 0, Addresses);
    return Error;
}
