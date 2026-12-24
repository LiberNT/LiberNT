/*
 * PROJECT:     LiberNT IP Helper API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Return the unicast addresses once they are usable
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define IPHLPAPI_DLL_LINKAGE

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

NETIOAPI_API
NotifyStableUnicastIpAddressTable(
    _In_ ADDRESS_FAMILY Family,
    _Inout_ PMIB_UNICASTIPADDRESS_TABLE *Table,
    _In_ PSTABLE_UNICAST_IPADDRESS_TABLE_CALLBACK CallerCallback,
    _In_opt_ PVOID CallerContext,
    _Inout_ HANDLE *NotificationHandle)
{
    UNREFERENCED_PARAMETER(CallerCallback);
    UNREFERENCED_PARAMETER(CallerContext);

    if (NotificationHandle == NULL)
        return ERROR_INVALID_PARAMETER;
    *NotificationHandle = NULL;
    /* TODO: wait for tentative addresses and call the callback, they are returned as they are now */
    return GetUnicastIpAddressTable(Family, Table);
}
