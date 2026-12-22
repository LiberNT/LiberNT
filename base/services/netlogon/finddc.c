/*
 * PROJECT:     LiberNT Netlogon Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find a domain controller for a client of the service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lmapibuf.h>
#include <dclocator.h>

static
BOOL
CopyText(
    _In_opt_ PCWSTR Text,
    _Outptr_result_maybenull_ PWSTR *Copy)
{
    SIZE_T Size;

    *Copy = NULL;
    if (!Text)
        return TRUE;
    Size = (wcslen(Text) + 1) * sizeof(WCHAR);
    *Copy = midl_user_allocate(Size);
    if (!*Copy)
        return FALSE;
    CopyMemory(*Copy, Text, Size);
    return TRUE;
}

static
VOID
FreeInfo(
    _In_ PDOMAIN_CONTROLLER_INFOW Info)
{
    midl_user_free(Info->DomainControllerName);
    midl_user_free(Info->DomainControllerAddress);
    midl_user_free(Info->DomainName);
    midl_user_free(Info->DnsForestName);
    midl_user_free(Info->DcSiteName);
    midl_user_free(Info->ClientSiteName);
    midl_user_free(Info);
}

DWORD
FindDomainController(
    _In_opt_ PCWSTR DomainName,
    _In_opt_ const GUID *DomainGuid,
    _In_opt_ PCWSTR SiteName,
    _In_ ULONG Flags,
    _Outptr_ PDOMAIN_CONTROLLER_INFOW *DomainControllerInfo)
{
    PDOMAIN_CONTROLLER_INFOW Found, Info;
    DWORD Error;

    *DomainControllerInfo = NULL;
    Error = LocateDomainController(DomainName, DomainGuid, SiteName, Flags, &Found);
    if (Error != ERROR_SUCCESS)
        return Error;

    Info = midl_user_allocate(sizeof(*Info));
    if (Info)
    {
        Info->DomainControllerAddressType = Found->DomainControllerAddressType;
        Info->DomainGuid = Found->DomainGuid;
        Info->Flags = Found->Flags;
        if (CopyText(Found->DomainControllerName, &Info->DomainControllerName) &&
            CopyText(Found->DomainControllerAddress, &Info->DomainControllerAddress) &&
            CopyText(Found->DomainName, &Info->DomainName) &&
            CopyText(Found->DnsForestName, &Info->DnsForestName) &&
            CopyText(Found->DcSiteName, &Info->DcSiteName) &&
            CopyText(Found->ClientSiteName, &Info->ClientSiteName))
        {
            *DomainControllerInfo = Info;
        }
        else
        {
            FreeInfo(Info);
        }
    }
    NetApiBufferFree(Found);
    return *DomainControllerInfo ? ERROR_SUCCESS : ERROR_NOT_ENOUGH_MEMORY;
}
