/*
 * PROJECT:     LiberNT Netlogon Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find a domain controller for a client of the service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lmapibuf.h>
#include <dclocator.h>

#define OWN_DOMAIN_FLAGS (DS_DOMAIN_IN_FOREST | DS_DOMAIN_TREE_ROOT | DS_DOMAIN_PRIMARY | DS_DOMAIN_NATIVE_MODE)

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

DWORD
FindOwnSite(
    _Outptr_ PWSTR *SiteName)
{
    PDOMAIN_CONTROLLER_INFOW Info;
    DWORD Error;

    *SiteName = NULL;
    Error = LocateDomainController(NULL, NULL, NULL, 0, &Info);
    if (Error != ERROR_SUCCESS)
        return ERROR_NO_SITENAME;
    if (!Info->ClientSiteName)
        Error = ERROR_NO_SITENAME;
    else if (!CopyText(Info->ClientSiteName, SiteName))
        Error = ERROR_NOT_ENOUGH_MEMORY;
    NetApiBufferFree(Info);
    return Error;
}

DWORD
FindAnyController(
    _In_opt_ PCWSTR DomainName,
    _Outptr_ PWSTR *ControllerName)
{
    PDOMAIN_CONTROLLER_INFOW Info;
    PPOLICY_DNS_DOMAIN_INFO Domain;
    DWORD Error;

    *ControllerName = NULL;
    Error = QueryOwnDomain(&Domain);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (DomainName && DomainName[0] &&
        !IsDomainName(&Domain->Name, DomainName) && !IsDomainName(&Domain->DnsDomainName, DomainName))
    {
        Error = ERROR_NO_SUCH_DOMAIN;
    }
    LsaFreeMemory(Domain);

    if (Error == ERROR_SUCCESS)
        Error = LocateDomainController(NULL, NULL, NULL, DS_RETURN_FLAT_NAME, &Info);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!CopyText(Info->DomainControllerName, ControllerName))
        Error = ERROR_NOT_ENOUGH_MEMORY;
    NetApiBufferFree(Info);
    return Error;
}

static
PWSTR
CopyName(
    _In_ const LSA_UNICODE_STRING *Name)
{
    PWSTR Copy = midl_user_allocate(Name->Length + sizeof(WCHAR));

    if (Copy)
    {
        CopyMemory(Copy, Name->Buffer, Name->Length);
        Copy[Name->Length / sizeof(WCHAR)] = UNICODE_NULL;
    }
    return Copy;
}

DWORD
ListTrustedDomains(
    _In_ ULONG Flags,
    _Out_ PNETLOGON_TRUSTED_DOMAIN_ARRAY Domains)
{
    PPOLICY_DNS_DOMAIN_INFO Domain;
    PDS_DOMAIN_TRUSTSW Trust;
    ULONG SidLength;
    DWORD Error;

    Domains->DomainCount = 0;
    Domains->Domains = NULL;

    /* TODO: The domains that the own domain trusts are missing, which needs the secure channel */
    if (!(Flags & OWN_DOMAIN_FLAGS))
        return ERROR_SUCCESS;

    Error = QueryOwnDomain(&Domain);
    if (Error != ERROR_SUCCESS)
        return Error;

    Trust = midl_user_allocate(sizeof(*Trust));
    if (Trust)
    {
        SidLength = GetLengthSid(Domain->Sid);
        Trust->NetbiosDomainName = CopyName(&Domain->Name);
        Trust->DnsDomainName = CopyName(&Domain->DnsDomainName);
        Trust->DomainSid = midl_user_allocate(SidLength);
        if (Trust->DomainSid)
            CopySid(SidLength, Trust->DomainSid, Domain->Sid);
        Trust->Flags = OWN_DOMAIN_FLAGS;
        Trust->TrustType = TRUST_TYPE_UPLEVEL;
        Trust->DomainGuid = Domain->DomainGuid;
    }
    LsaFreeMemory(Domain);

    if (!Trust || !Trust->NetbiosDomainName || !Trust->DnsDomainName || !Trust->DomainSid)
    {
        if (Trust)
        {
            midl_user_free(Trust->NetbiosDomainName);
            midl_user_free(Trust->DnsDomainName);
            midl_user_free(Trust->DomainSid);
            midl_user_free(Trust);
        }
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    Domains->Domains = Trust;
    Domains->DomainCount = 1;
    return ERROR_SUCCESS;
}
