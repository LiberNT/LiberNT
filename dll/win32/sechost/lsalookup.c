/*
 * PROJECT:     LiberNT Security Host
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Local lookup policy
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ntsecapi.h>

NTSTATUS
LsaLookupOpenLocalPolicy(
    _In_ PLSA_OBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ACCESS_MASK AccessMask,
    _Inout_ PLSA_LOOKUP_HANDLE PolicyHandle)
{
    *PolicyHandle = NULL;
    if (AccessMask & ~(LOOKUP_VIEW_LOCAL_INFORMATION | LOOKUP_TRANSLATE_NAMES))
        return STATUS_INVALID_PARAMETER;
    return LsaOpenPolicy(NULL, ObjectAttributes, AccessMask, PolicyHandle);
}

NTSTATUS
LsaLookupClose(
    _In_ LSA_LOOKUP_HANDLE ObjectHandle)
{
    return LsaClose(ObjectHandle);
}

NTSTATUS
LsaLookupTranslateSids(
    _In_ LSA_LOOKUP_HANDLE PolicyHandle,
    _In_ ULONG Count,
    _In_ PSID *Sids,
    _Out_ PLSA_REFERENCED_DOMAIN_LIST *ReferencedDomains,
    _Out_ PLSA_TRANSLATED_NAME *Names)
{
    return LsaLookupSids(PolicyHandle, Count, Sids, ReferencedDomains, Names);
}

NTSTATUS
LsaLookupTranslateNames(
    _In_ LSA_LOOKUP_HANDLE PolicyHandle,
    _In_ ULONG Flags,
    _In_ ULONG Count,
    _In_ PLSA_UNICODE_STRING Names,
    _Out_ PLSA_REFERENCED_DOMAIN_LIST *ReferencedDomains,
    _Out_ PLSA_TRANSLATED_SID2 *Sids)
{
    return LsaLookupNames2(PolicyHandle, Flags, Count, Names, ReferencedDomains, Sids);
}

NTSTATUS
LsaLookupGetDomainInfo(
    _In_ LSA_LOOKUP_HANDLE PolicyHandle,
    _In_ LSA_LOOKUP_DOMAIN_INFO_CLASS DomainInfoClass,
    _Out_ PVOID *DomainInfo)
{
    if (DomainInfoClass != AccountDomainInformation && DomainInfoClass != DnsDomainInformation)
        return STATUS_INVALID_INFO_CLASS;
    return LsaQueryInformationPolicy(PolicyHandle, (POLICY_INFORMATION_CLASS)DomainInfoClass, DomainInfo);
}

NTSTATUS
LsaLookupFreeMemory(
    _In_ PVOID Buffer)
{
    return LsaFreeMemory(Buffer);
}
