/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the local lookup policy of sechost
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ntsecapi.h>
#include <sddl.h>

typedef NTSTATUS (*OPEN_FN)(PLSA_OBJECT_ATTRIBUTES, ACCESS_MASK, PVOID *);
typedef NTSTATUS (*CLOSE_FN)(PVOID);
typedef NTSTATUS (*INFO_FN)(PVOID, ULONG, PVOID *);
typedef NTSTATUS (*FREE_FN)(PVOID);
typedef NTSTATUS (*SIDS_FN)(PVOID, ULONG, PSID *, PLSA_REFERENCED_DOMAIN_LIST *, PLSA_TRANSLATED_NAME *);
typedef NTSTATUS (*NAMES_FN)(PVOID, ULONG, ULONG, PLSA_UNICODE_STRING, PLSA_REFERENCED_DOMAIN_LIST *,
                             PLSA_TRANSLATED_SID2 *);

#define UNTOUCHED ((PVOID)(ULONG_PTR)0x5555)

static OPEN_FN pOpen;
static CLOSE_FN pClose;
static INFO_FN pInfo;
static FREE_FN pFree;
static SIDS_FN pSids;
static NAMES_FN pNames;

static
VOID
TestOpen(VOID)
{
    static const ACCESS_MASK Refused[] = { MAXIMUM_ALLOWED, POLICY_ALL_ACCESS, GENERIC_READ, POLICY_TRUST_ADMIN };
    static const ACCESS_MASK Accepted[] = { 0, POLICY_VIEW_LOCAL_INFORMATION, POLICY_LOOKUP_NAMES,
                                            POLICY_VIEW_LOCAL_INFORMATION | POLICY_LOOKUP_NAMES };
    LSA_OBJECT_ATTRIBUTES Attributes = { 0 };
    PVOID Handle;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Refused); Index++)
    {
        Handle = UNTOUCHED;
        Status = pOpen(&Attributes, Refused[Index], &Handle);
        ok(Status == STATUS_INVALID_PARAMETER, "access %lx: %lx\n", Refused[Index], Status);
        ok(Handle == NULL, "access %lx: %p\n", Refused[Index], Handle);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Accepted); Index++)
    {
        Handle = UNTOUCHED;
        Status = pOpen(&Attributes, Accepted[Index], &Handle);
        ok(Status == STATUS_SUCCESS, "access %lx: %lx\n", Accepted[Index], Status);
        ok(Handle != NULL && Handle != UNTOUCHED, "access %lx: %p\n", Accepted[Index], Handle);
        if (Status == STATUS_SUCCESS)
            ok(pClose(Handle) == STATUS_SUCCESS, "access %lx: close failed\n", Accepted[Index]);
    }
}

static
VOID
TestDomainInfo(
    _In_ PVOID Handle)
{
    PPOLICY_ACCOUNT_DOMAIN_INFO Account, Reference = NULL;
    PPOLICY_DNS_DOMAIN_INFO Dns;
    LSA_OBJECT_ATTRIBUTES Attributes = { 0 };
    LSA_HANDLE Policy;
    PVOID Info;
    NTSTATUS Status;
    ULONG Class;

    for (Class = 0; Class < 16; Class++)
    {
        if (Class == 5 || Class == 12)
            continue;
        Info = UNTOUCHED;
        Status = pInfo(Handle, Class, &Info);
        ok(Status == STATUS_INVALID_INFO_CLASS, "class %lu: %lx\n", Class, Status);
        ok(Info == UNTOUCHED, "class %lu: %p\n", Class, Info);
    }

    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_VIEW_LOCAL_INFORMATION, &Policy);
    ok(Status == STATUS_SUCCESS, "LsaOpenPolicy: %lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return;
    Status = LsaQueryInformationPolicy(Policy, PolicyAccountDomainInformation, (PVOID *)&Reference);
    ok(Status == STATUS_SUCCESS, "LsaQueryInformationPolicy: %lx\n", Status);
    Account = UNTOUCHED;
    Status = pInfo(Handle, 5, (PVOID *)&Account);
    ok(Status == STATUS_SUCCESS, "account domain: %lx\n", Status);
    if (Status == STATUS_SUCCESS && Reference != NULL)
    {
        ok(Account->DomainName.Length == Reference->DomainName.Length &&
           !memcmp(Account->DomainName.Buffer, Reference->DomainName.Buffer, Account->DomainName.Length),
           "account domain [%.*ls], policy [%.*ls]\n", Account->DomainName.Length / 2, Account->DomainName.Buffer,
           Reference->DomainName.Length / 2, Reference->DomainName.Buffer);
        ok(Account->DomainSid != NULL && Reference->DomainSid != NULL &&
           EqualSid(Account->DomainSid, Reference->DomainSid), "account domain SID differs\n");
        ok(pFree(Account) == STATUS_SUCCESS, "free failed\n");
    }
    if (Reference != NULL)
        LsaFreeMemory(Reference);
    LsaClose(Policy);

    Dns = UNTOUCHED;
    Status = pInfo(Handle, 12, (PVOID *)&Dns);
    ok(Status == STATUS_SUCCESS, "DNS domain: %lx\n", Status);
    if (Status == STATUS_SUCCESS)
    {
        ok(Dns->Name.Length != 0, "DNS domain: no name\n");
        ok(Dns->DnsDomainName.Length == 0, "DNS domain name [%.*ls]\n", Dns->DnsDomainName.Length / 2,
           Dns->DnsDomainName.Buffer);
        ok(Dns->DnsForestName.Length == 0, "DNS forest name [%.*ls]\n", Dns->DnsForestName.Length / 2,
           Dns->DnsForestName.Buffer);
        ok(Dns->Sid == NULL, "DNS domain SID %p\n", Dns->Sid);
        ok(pFree(Dns) == STATUS_SUCCESS, "free failed\n");
    }

    Info = UNTOUCHED;
    Status = pInfo(NULL, 5, &Info);
    ok(Status == RPC_NT_SS_IN_NULL_CONTEXT, "account domain without a handle: %lx\n", Status);
    ok(Info == UNTOUCHED, "account domain without a handle: %p\n", Info);
}

static
VOID
CheckName(
    _In_ PLSA_TRANSLATED_NAME Names,
    _In_ PLSA_REFERENCED_DOMAIN_LIST Domains,
    _In_ ULONG Index,
    _In_ SID_NAME_USE Use,
    _In_ PCWSTR Name,
    _In_opt_ PCWSTR Domain)
{
    ok(Names[Index].Use == Use, "name %lu: use %d\n", Index, Names[Index].Use);
    ok(Names[Index].Name.Length == wcslen(Name) * sizeof(WCHAR) &&
       !memcmp(Names[Index].Name.Buffer, Name, Names[Index].Name.Length), "name %lu: [%.*ls]\n", Index,
       Names[Index].Name.Length / 2, Names[Index].Name.Buffer);
    if (Domain == NULL)
    {
        ok(Names[Index].DomainIndex == -1, "name %lu: domain index %ld\n", Index, Names[Index].DomainIndex);
        return;
    }
    ok(Names[Index].DomainIndex >= 0 && (ULONG)Names[Index].DomainIndex < Domains->Entries,
       "name %lu: domain index %ld\n", Index, Names[Index].DomainIndex);
    if (Names[Index].DomainIndex >= 0 && (ULONG)Names[Index].DomainIndex < Domains->Entries)
    {
        PLSA_TRUST_INFORMATION Trust = &Domains->Domains[Names[Index].DomainIndex];

        ok(Trust->Name.Length == wcslen(Domain) * sizeof(WCHAR) &&
           !memcmp(Trust->Name.Buffer, Domain, Trust->Name.Length), "name %lu: domain [%.*ls]\n", Index,
           Trust->Name.Length / 2, Trust->Name.Buffer);
    }
}

static
VOID
TestTranslateSids(
    _In_ PVOID Handle)
{
    static const PCWSTR Strings[] = { L"S-1-5-32-544", L"S-1-1-0", L"S-1-5-18", L"S-1-5-21-1-2-3-500",
                                      L"S-1-5-32-545" };
    PLSA_REFERENCED_DOMAIN_LIST Domains;
    PLSA_TRANSLATED_NAME Names;
    PSID Sids[RTL_NUMBER_OF(Strings)];
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Strings); Index++)
        ok(ConvertStringSidToSidW(Strings[Index], &Sids[Index]), "%ls\n", Strings[Index]);

    Domains = UNTOUCHED;
    Names = UNTOUCHED;
    Status = pSids(Handle, RTL_NUMBER_OF(Sids), Sids, &Domains, &Names);
    ok(Status == STATUS_SOME_NOT_MAPPED, "all: %lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        CheckName(Names, Domains, 0, SidTypeAlias, L"Administrators", L"BUILTIN");
        CheckName(Names, Domains, 1, SidTypeWellKnownGroup, L"Everyone", L"");
        CheckName(Names, Domains, 2, SidTypeWellKnownGroup, L"SYSTEM", L"NT AUTHORITY");
        CheckName(Names, Domains, 3, SidTypeUnknown, L"S-1-5-21-1-2-3-500", NULL);
        CheckName(Names, Domains, 4, SidTypeAlias, L"Users", L"BUILTIN");
        ok(Domains->Entries == 3, "all: %lu domains\n", Domains->Entries);
        pFree(Names);
        pFree(Domains);
    }

    Domains = UNTOUCHED;
    Names = UNTOUCHED;
    Status = pSids(Handle, 1, &Sids[3], &Domains, &Names);
    ok(Status == STATUS_NONE_MAPPED, "unknown: %lx\n", Status);
    if (Names != UNTOUCHED && Names != NULL)
    {
        CheckName(Names, Domains, 0, SidTypeUnknown, L"S-1-5-21-1-2-3-500", NULL);
        pFree(Names);
    }
    if (Domains != UNTOUCHED && Domains != NULL)
        pFree(Domains);

    Domains = UNTOUCHED;
    Names = UNTOUCHED;
    Status = pSids(NULL, 1, Sids, &Domains, &Names);
    ok(Status == RPC_NT_SS_IN_NULL_CONTEXT, "without a handle: %lx\n", Status);
    ok(Domains == NULL, "without a handle: %p\n", Domains);
    ok(Names == NULL, "without a handle: %p\n", Names);

    for (Index = 0; Index < RTL_NUMBER_OF(Sids); Index++)
        LocalFree(Sids[Index]);
}

static
VOID
TestTranslateNames(
    _In_ PVOID Handle)
{
    static const PCWSTR Strings[] = { L"Administrators", L"Everyone", L"BUILTIN\\Users", L"NoSuchAccountXyz" };
    static const PCWSTR Expected[] = { L"S-1-5-32-544", L"S-1-1-0", L"S-1-5-32-545", NULL };
    static const SID_NAME_USE Uses[] = { SidTypeAlias, SidTypeWellKnownGroup, SidTypeAlias, SidTypeUnknown };
    LSA_UNICODE_STRING Names[RTL_NUMBER_OF(Strings)];
    PLSA_REFERENCED_DOMAIN_LIST Domains = UNTOUCHED;
    PLSA_TRANSLATED_SID2 Sids = UNTOUCHED;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Strings); Index++)
    {
        Names[Index].Buffer = (PWSTR)Strings[Index];
        Names[Index].Length = Names[Index].MaximumLength = (USHORT)(wcslen(Strings[Index]) * sizeof(WCHAR));
    }
    Status = pNames(Handle, 0, RTL_NUMBER_OF(Names), Names, &Domains, &Sids);
    ok(Status == STATUS_SOME_NOT_MAPPED, "names: %lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(Strings); Index++)
    {
        LPWSTR String = NULL;

        ok(Sids[Index].Use == Uses[Index], "%ls: use %d\n", Strings[Index], Sids[Index].Use);
        if (Expected[Index] == NULL)
        {
            ok(Sids[Index].Sid == NULL, "%ls: SID %p\n", Strings[Index], Sids[Index].Sid);
            ok(Sids[Index].DomainIndex == -1, "%ls: domain index %ld\n", Strings[Index], Sids[Index].DomainIndex);
            continue;
        }
        ok(Sids[Index].Sid != NULL && ConvertSidToStringSidW(Sids[Index].Sid, &String) &&
           !wcscmp(String, Expected[Index]), "%ls: SID %ls\n", Strings[Index], String ? String : L"(none)");
        LocalFree(String);
    }
    pFree(Sids);
    pFree(Domains);
}

START_TEST(LsaLookupPolicy)
{
    HMODULE Module = LoadLibraryW(L"sechost.dll");
    LSA_OBJECT_ATTRIBUTES Attributes = { 0 };
    PVOID Handle = UNTOUCHED;
    NTSTATUS Status;

    pOpen = (OPEN_FN)GetProcAddress(Module, "LsaLookupOpenLocalPolicy");
    pClose = (CLOSE_FN)GetProcAddress(Module, "LsaLookupClose");
    pInfo = (INFO_FN)GetProcAddress(Module, "LsaLookupGetDomainInfo");
    pFree = (FREE_FN)GetProcAddress(Module, "LsaLookupFreeMemory");
    pSids = (SIDS_FN)GetProcAddress(Module, "LsaLookupTranslateSids");
    pNames = (NAMES_FN)GetProcAddress(Module, "LsaLookupTranslateNames");
    ok(pOpen && pClose && pInfo && pFree && pSids && pNames, "missing exports\n");
    if (!pOpen || !pClose || !pInfo || !pFree || !pSids || !pNames)
        return;

    TestOpen();
    Status = pOpen(&Attributes, POLICY_LOOKUP_NAMES | POLICY_VIEW_LOCAL_INFORMATION, &Handle);
    ok(Status == STATUS_SUCCESS, "open: %lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return;
    TestDomainInfo(Handle);
    TestTranslateSids(Handle);
    TestTranslateNames(Handle);
    ok(pFree(NULL) == STATUS_SUCCESS, "free of NULL failed\n");
    ok(LsaFreeMemory(NULL) == STATUS_SUCCESS, "LsaFreeMemory of NULL failed\n");
    ok(pClose(Handle) == STATUS_SUCCESS, "close failed\n");
    Status = pClose(NULL);
    ok(Status == RPC_NT_INVALID_BINDING, "close of NULL: %lx\n", Status);
}
