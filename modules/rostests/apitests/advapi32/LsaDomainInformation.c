/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test setting the primary domain and the DNS domain information of the LSA policy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ntsecapi.h>
#include <sddl.h>

static const GUID TestGuid = { 0x12345678, 1, 2, { 3, 4, 5, 6, 7, 8, 9, 10 } };
static const GUID NoGuid;
static LSA_HANDLE Policy;

static
LSA_UNICODE_STRING
String(
    _In_opt_ PCWSTR Text)
{
    LSA_UNICODE_STRING Result = { 0 };

    if (Text)
    {
        Result.Length = (USHORT)(wcslen(Text) * sizeof(WCHAR));
        Result.MaximumLength = Result.Length + sizeof(WCHAR);
        Result.Buffer = (PWSTR)Text;
    }
    return Result;
}

static
BOOL
IsText(
    _In_ const LSA_UNICODE_STRING *Actual,
    _In_opt_ PCWSTR Expected)
{
    if (!Expected)
        return Actual->Length == 0 && Actual->MaximumLength == 0 && Actual->Buffer == NULL;
    return Actual->Length == wcslen(Expected) * sizeof(WCHAR) &&
           !memcmp(Actual->Buffer, Expected, Actual->Length);
}

static
BOOL
IsSid(
    _In_opt_ PSID Actual,
    _In_opt_ PSID Expected)
{
    return Actual && Expected ? EqualSid(Actual, Expected) : Actual == Expected;
}

static
VOID
Check(
    _In_ PCSTR Label,
    _In_opt_ PCWSTR Name,
    _In_opt_ PSID Sid,
    _In_opt_ PCWSTR DnsName,
    _In_opt_ PCWSTR ForestName,
    _In_ const GUID *Guid)
{
    PPOLICY_PRIMARY_DOMAIN_INFO Primary = NULL;
    PPOLICY_DNS_DOMAIN_INFO Dns = NULL;
    NTSTATUS Status;

    Status = LsaQueryInformationPolicy(Policy, PolicyPrimaryDomainInformation, (PVOID *)&Primary);
    ok(Status == STATUS_SUCCESS, "%s: primary 0x%lx\n", Label, Status);
    if (NT_SUCCESS(Status))
    {
        ok(IsText(&Primary->Name, Name), "%s: primary name %.*ls\n", Label,
           Primary->Name.Length / 2, Primary->Name.Buffer);
        ok(IsSid(Primary->Sid, Sid), "%s: primary SID differs\n", Label);
        LsaFreeMemory(Primary);
    }

    Status = LsaQueryInformationPolicy(Policy, PolicyDnsDomainInformation, (PVOID *)&Dns);
    ok(Status == STATUS_SUCCESS, "%s: DNS 0x%lx\n", Label, Status);
    if (NT_SUCCESS(Status))
    {
        ok(IsText(&Dns->Name, Name), "%s: name %.*ls\n", Label, Dns->Name.Length / 2, Dns->Name.Buffer);
        ok(IsText(&Dns->DnsDomainName, DnsName), "%s: DNS name %.*ls\n", Label,
           Dns->DnsDomainName.Length / 2, Dns->DnsDomainName.Buffer);
        ok(IsText(&Dns->DnsForestName, ForestName), "%s: forest name %.*ls\n", Label,
           Dns->DnsForestName.Length / 2, Dns->DnsForestName.Buffer);
        ok(IsEqualGUID(&Dns->DomainGuid, Guid), "%s: GUID %08lx\n", Label, Dns->DomainGuid.Data1);
        ok(IsSid(Dns->Sid, Sid), "%s: SID differs\n", Label);
        LsaFreeMemory(Dns);
    }
}

static
VOID
SetDns(
    _In_ PCSTR Label,
    _In_opt_ PCWSTR Name,
    _In_opt_ PSID Sid,
    _In_opt_ PCWSTR DnsName,
    _In_opt_ PCWSTR ForestName,
    _In_ const GUID *Guid)
{
    POLICY_DNS_DOMAIN_INFO Info = { String(Name), String(DnsName), String(ForestName), *Guid, Sid };
    NTSTATUS Status = LsaSetInformationPolicy(Policy, PolicyDnsDomainInformation, &Info);

    ok(Status == STATUS_SUCCESS, "%s: setting DNS returned 0x%lx\n", Label, Status);
    Check(Label, Name, Sid, DnsName, ForestName, Guid);
}

static
VOID
SetPrimary(
    _In_ PCSTR Label,
    _In_ PCWSTR Name,
    _In_opt_ PSID Sid)
{
    POLICY_PRIMARY_DOMAIN_INFO Info = { String(Name), Sid };
    NTSTATUS Status = LsaSetInformationPolicy(Policy, PolicyPrimaryDomainInformation, &Info);

    ok(Status == STATUS_SUCCESS, "%s: setting primary returned 0x%lx\n", Label, Status);
}

static
VOID
TestAccess(
    _In_ PPOLICY_DNS_DOMAIN_INFO Info)
{
    LSA_OBJECT_ATTRIBUTES Attributes = { 0 };
    LSA_HANDLE Handle;
    NTSTATUS Status;

    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_VIEW_LOCAL_INFORMATION, &Handle);
    ok(Status == STATUS_SUCCESS, "got 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = LsaSetInformationPolicy(Handle, PolicyDnsDomainInformation, Info);
    ok(Status == STATUS_ACCESS_DENIED, "got 0x%lx\n", Status);
    LsaClose(Handle);
}

START_TEST(LsaDomainInformation)
{
    LSA_OBJECT_ATTRIBUTES Attributes = { 0 };
    PPOLICY_DNS_DOMAIN_INFO Saved = NULL;
    PVOID Unused = NULL;
    PSID First = NULL, Second = NULL;
    NTSTATUS Status;

    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_VIEW_LOCAL_INFORMATION | POLICY_TRUST_ADMIN, &Policy);
    if (Status == STATUS_ACCESS_DENIED)
    {
        skip("Changing the domain information needs an administrator\n");
        return;
    }
    ok(Status == STATUS_SUCCESS, "got 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    Status = LsaQueryInformationPolicy(Policy, PolicyDnsDomainInformation, (PVOID *)&Saved);
    ok(Status == STATUS_SUCCESS, "got 0x%lx\n", Status);
    if (NT_SUCCESS(Status) && Saved->Sid)
        skip("The computer is a member of a domain\n");
    else if (NT_SUCCESS(Status) &&
             ConvertStringSidToSidW(L"S-1-5-21-1-2-3", &First) && ConvertStringSidToSidW(L"S-1-5-21-4-5-6", &Second))
    {
        TestAccess(Saved);
        SetDns("all", L"LSAPITEST", First, L"lsa.test", L"forest.test", &TestGuid);
        SetPrimary("same", L"LSAPITEST", First);
        Check("same", L"LSAPITEST", First, L"lsa.test", L"forest.test", &TestGuid);
        SetPrimary("other case", L"lsapitest", First);
        Check("other case", L"LSAPITEST", First, L"lsa.test", L"forest.test", &TestGuid);
        SetPrimary("other name", L"OTHER", First);
        Check("other name", L"OTHER", First, NULL, NULL, &NoGuid);
        SetDns("all again", L"LSAPITEST", First, L"lsa.test", L"forest.test", &TestGuid);
        SetPrimary("other SID", L"LSAPITEST", Second);
        Check("other SID", L"LSAPITEST", Second, NULL, NULL, &NoGuid);
        SetDns("back", L"LSAPITEST", First, L"lsa.test", L"forest.test", &TestGuid);
        SetPrimary("no SID", L"LSAPITEST", NULL);
        Check("no SID", L"LSAPITEST", NULL, NULL, NULL, &NoGuid);
        SetDns("DNS without SID", L"LSAPITEST", NULL, L"lsa.test", L"forest.test", &TestGuid);
        SetDns("name and SID", L"LSAPITEST", First, NULL, NULL, &NoGuid);
        SetDns("no name", NULL, First, L"lsa.test", L"forest.test", &TestGuid);

        Status = LsaQueryInformationPolicy(Policy, PolicyDnsDomainInformationInt, &Unused);
        ok(Status == STATUS_INVALID_PARAMETER, "got 0x%lx\n", Status);
        Status = LsaSetInformationPolicy(Policy, PolicyDnsDomainInformationInt, Saved);
        ok(Status == STATUS_INVALID_PARAMETER, "got 0x%lx\n", Status);

        Status = LsaSetInformationPolicy(Policy, PolicyDnsDomainInformation, Saved);
        ok(Status == STATUS_SUCCESS, "got 0x%lx\n", Status);
        if (!NT_SUCCESS(Status))
        {
            POLICY_PRIMARY_DOMAIN_INFO Primary = { Saved->Name, NULL };

            LsaSetInformationPolicy(Policy, PolicyPrimaryDomainInformation, &Primary);
        }
    }

    LocalFree(First);
    LocalFree(Second);
    if (Saved)
        LsaFreeMemory(Saved);
    LsaClose(Policy);
}
