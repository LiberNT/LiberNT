/*
 * PROJECT:     LiberNT Local Security Authority Server DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Set the primary domain and the DNS domain information of the policy object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "lsasrv.h"

static RTL_SRWLOCK DomainInfoLock = RTL_SRWLOCK_INIT;

static
NTSTATUS
SetNameAttribute(
    _In_ PLSA_DB_OBJECT PolicyObject,
    _In_ PWSTR AttributeName,
    _In_opt_ const RPC_UNICODE_STRING *Name)
{
    PUNICODE_STRING Attribute;
    NTSTATUS Status;
    ULONG Size;

    if (Name == NULL || Name->Length == 0)
        return LsapSetObjectAttribute(PolicyObject, AttributeName, NULL, 0);

    if (Name->Buffer == NULL || Name->Length > Name->MaximumLength)
        return STATUS_INVALID_PARAMETER;

    Size = sizeof(*Attribute) + Name->MaximumLength;
    Attribute = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (Attribute == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Attribute->Length = Name->Length;
    Attribute->MaximumLength = Name->MaximumLength;
    Attribute->Buffer = (PWSTR)sizeof(*Attribute);
    RtlCopyMemory(Attribute + 1, Name->Buffer, Name->Length);
    Status = LsapSetObjectAttribute(PolicyObject, AttributeName, Attribute, Size);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Attribute);
    return Status;
}

static
NTSTATUS
SetDomainAttributes(
    _In_ PLSA_DB_OBJECT PolicyObject,
    _In_ const RPC_UNICODE_STRING *Name,
    _In_opt_ PSID Sid,
    _In_opt_ const RPC_UNICODE_STRING *DnsDomainName,
    _In_opt_ const RPC_UNICODE_STRING *DnsForestName,
    _In_ GUID DomainGuid)
{
    NTSTATUS Status;

    Status = SetNameAttribute(PolicyObject, L"PolDnDDN", DnsDomainName);
    if (NT_SUCCESS(Status))
        Status = SetNameAttribute(PolicyObject, L"PolDnTrN", DnsForestName);
    if (NT_SUCCESS(Status))
        Status = LsapSetObjectAttribute(PolicyObject, L"PolDnDmG", &DomainGuid, sizeof(DomainGuid));
    if (NT_SUCCESS(Status))
        Status = SetNameAttribute(PolicyObject, L"PolPrDmN", Name);
    if (NT_SUCCESS(Status))
        Status = LsapSetObjectAttribute(PolicyObject, L"PolPrDmS", Sid, Sid ? RtlLengthSid(Sid) : 0);
    return Status;
}

static
NTSTATUS
IsCurrentDomain(
    _In_ PLSA_DB_OBJECT PolicyObject,
    _In_ const LSAPR_POLICY_PRIMARY_DOM_INFO *Info,
    _Out_ PBOOLEAN Same)
{
    PLSAPR_POLICY_INFORMATION Current;
    NTSTATUS Status;
    PSID Sid;

    *Same = FALSE;
    Status = LsarQueryPrimaryDomain(PolicyObject, &Current);
    if (!NT_SUCCESS(Status))
        return Status;

    Sid = Current->PolicyPrimaryDomInfo.Sid;
    *Same = RtlEqualUnicodeString((PCUNICODE_STRING)&Current->PolicyPrimaryDomInfo.Name,
                                  (PCUNICODE_STRING)&Info->Name, TRUE) &&
            (Sid && Info->Sid ? RtlEqualSid(Sid, Info->Sid) : Sid == (PSID)Info->Sid);
    LsaIFree_LSAPR_POLICY_INFORMATION(PolicyPrimaryDomainInformation, Current);
    return STATUS_SUCCESS;
}

NTSTATUS
LsarSetPrimaryDomain(
    PLSA_DB_OBJECT PolicyObject,
    PLSAPR_POLICY_PRIMARY_DOM_INFO Info)
{
    static const GUID NoGuid;
    NTSTATUS Status;
    BOOLEAN Same;

    RtlAcquireSRWLockExclusive(&DomainInfoLock);
    Status = IsCurrentDomain(PolicyObject, Info, &Same);
    if (NT_SUCCESS(Status) && !Same)
        Status = SetDomainAttributes(PolicyObject, &Info->Name, Info->Sid, NULL, NULL, NoGuid);
    RtlReleaseSRWLockExclusive(&DomainInfoLock);
    return Status;
}

NTSTATUS
LsarSetDnsDomain(
    PLSA_DB_OBJECT PolicyObject,
    PLSAPR_POLICY_DNS_DOMAIN_INFO Info)
{
    NTSTATUS Status;

    RtlAcquireSRWLockExclusive(&DomainInfoLock);
    Status = SetDomainAttributes(PolicyObject, &Info->Name, Info->Sid, &Info->DnsDomainName,
                                 &Info->DnsForestName, Info->DomainGuid);
    RtlReleaseSRWLockExclusive(&DomainInfoLock);
    return Status;
}
