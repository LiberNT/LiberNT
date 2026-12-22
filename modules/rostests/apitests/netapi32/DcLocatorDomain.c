/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test DsGetDcNameW against the domain named in the DCLOCATOR_DOMAIN environment variable
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <lm.h>
#include <dsgetdc.h>
#include <windns.h>
#include <stdio.h>

#define DNS_NAME_FLAGS (DS_DNS_CONTROLLER_FLAG | DS_DNS_DOMAIN_FLAG | DS_DNS_FOREST_FLAG)

static WCHAR Domain[256];
static WCHAR FlatDomain[256];
static WCHAR FlatController[256];
static WCHAR Site[256];
static WCHAR Controller[256];
static GUID DomainGuid;

static
VOID
CheckInfo(
    _In_ PDOMAIN_CONTROLLER_INFOW Info,
    _In_ BOOL Flat)
{
    ok(!_wcsicmp(Info->DomainName, Flat ? FlatDomain : Domain), "domain %ls\n", Info->DomainName);
    ok(!_wcsicmp(Info->DomainControllerName, Flat ? FlatController : Controller),
       "controller %ls\n", Info->DomainControllerName);
    ok((Info->Flags & DNS_NAME_FLAGS) == (Flat ? DS_DNS_FOREST_FLAG : DNS_NAME_FLAGS), "flags %lx\n", Info->Flags);
    ok(Info->DomainControllerAddressType == DS_INET_ADDRESS, "address type %lu\n", Info->DomainControllerAddressType);
    ok(!wcsncmp(Info->DomainControllerAddress, L"\\\\", 2), "address %ls\n", Info->DomainControllerAddress);
    ok(Info->DcSiteName && !_wcsicmp(Info->DcSiteName, Site),
       "site %ls\n", Info->DcSiteName ? Info->DcSiteName : L"(null)");
    ok(IsEqualGUID(&Info->DomainGuid, &DomainGuid), "domain GUID differs\n");
}

static
VOID
TestLookup(
    _In_ PCWSTR Name,
    _In_opt_ const GUID *Guid,
    _In_opt_ PCWSTR SiteName,
    _In_ ULONG Flags,
    _In_ BOOL Flat)
{
    PDOMAIN_CONTROLLER_INFOW Info = NULL;
    DWORD Error;

    Error = DsGetDcNameW(NULL, Name, (GUID *)Guid, SiteName, Flags, &Info);
    ok(Error == ERROR_SUCCESS, "%ls %lx: got %lu\n", Name, Flags, Error);
    if (Error != ERROR_SUCCESS)
        return;
    CheckInfo(Info, Flat);
    NetApiBufferFree(Info);
}

static
VOID
TestMissing(
    _In_ PCWSTR Name,
    _In_opt_ PCWSTR SiteName,
    _In_ ULONG Flags)
{
    PDOMAIN_CONTROLLER_INFOW Info = (PDOMAIN_CONTROLLER_INFOW)(ULONG_PTR)0x5555;
    DWORD Error;

    Error = DsGetDcNameW(NULL, Name, NULL, SiteName, Flags, &Info);
    ok(Error == ERROR_NO_SUCH_DOMAIN, "%ls %lx: got %lu\n", Name, Flags, Error);
    ok(Info == NULL, "%ls %lx: info %p\n", Name, Flags, Info);
    if (Error == ERROR_SUCCESS)
        NetApiBufferFree(Info);
}

START_TEST(DcLocatorDomain)
{
    static const ULONG Flags[] =
    {
        0, DS_FORCE_REDISCOVERY, DS_FORCE_REDISCOVERY | DS_PDC_REQUIRED, DS_FORCE_REDISCOVERY | DS_GC_SERVER_REQUIRED,
        DS_FORCE_REDISCOVERY | DS_KDC_REQUIRED, DS_FORCE_REDISCOVERY | DS_WRITABLE_REQUIRED,
        DS_FORCE_REDISCOVERY | DS_TIMESERV_REQUIRED, DS_FORCE_REDISCOVERY | DS_ONLY_LDAP_NEEDED,
        DS_FORCE_REDISCOVERY | DS_ONLY_LDAP_NEEDED | DS_GC_SERVER_REQUIRED,
        DS_FORCE_REDISCOVERY | DS_DIRECTORY_SERVICE_REQUIRED, DS_FORCE_REDISCOVERY | DS_DIRECTORY_SERVICE_6_REQUIRED,
        DS_DIRECTORY_SERVICE_PREFERRED, DS_BACKGROUND_ONLY, DS_IP_REQUIRED, DS_GOOD_TIMESERV_PREFERRED,
        DS_AVOID_SELF, DS_IS_DNS_NAME, DS_RETURN_DNS_NAME, DS_TRY_NEXTCLOSEST_SITE
    };
    PDOMAIN_CONTROLLER_INFOW Info = NULL;
    PDOMAIN_CONTROLLER_INFOA InfoA = NULL;
    WCHAR Name[300];
    CHAR NameA[300];
    PDNS_RECORD Records = NULL;
    DNS_STATUS Status;
    GUID OtherGuid;
    DWORD Error;
    ULONG i;

    if (!GetEnvironmentVariableW(L"DCLOCATOR_DOMAIN", Domain, ARRAYSIZE(Domain)))
    {
        skip("DCLOCATOR_DOMAIN does not name an Active Directory domain\n");
        return;
    }

    swprintf(Name, ARRAYSIZE(Name), L"_ldap._tcp.dc._msdcs.%s", Domain);
    Status = DnsQuery_W(Name, DNS_TYPE_SRV, DNS_QUERY_STANDARD, NULL, &Records, NULL);
    ok(Status == ERROR_SUCCESS, "no service record for %ls: %ld\n", Name, Status);
    if (Status == ERROR_SUCCESS)
        DnsRecordListFree(Records, DnsFreeRecordList);

    Error = DsGetDcNameW(NULL, Domain, NULL, NULL, DS_RETURN_FLAT_NAME, &Info);
    ok(Error == ERROR_SUCCESS, "DsGetDcNameW returned %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    lstrcpynW(FlatDomain, Info->DomainName, ARRAYSIZE(FlatDomain));
    lstrcpynW(FlatController, Info->DomainControllerName, ARRAYSIZE(FlatController));
    lstrcpynW(Site, Info->DcSiteName, ARRAYSIZE(Site));
    DomainGuid = Info->DomainGuid;
    ok(!wcschr(FlatDomain, L'.'), "flat domain name %ls\n", FlatDomain);
    ok(!wcschr(FlatController, L'.'), "flat controller name %ls\n", FlatController);
    ok(!_wcsicmp(Info->DnsForestName, Domain), "forest %ls\n", Info->DnsForestName);
    swprintf(Controller, ARRAYSIZE(Controller), L"%s.%s", FlatController, Domain);
    NetApiBufferFree(Info);

    for (i = 0; i < ARRAYSIZE(Flags); i++)
        TestLookup(Domain, NULL, NULL, Flags[i], FALSE);

    TestLookup(Domain, NULL, NULL, DS_FORCE_REDISCOVERY | DS_RETURN_FLAT_NAME, TRUE);
    TestLookup(Domain, NULL, Site, DS_FORCE_REDISCOVERY, FALSE);
    TestLookup(Domain, NULL, Site, 0, FALSE);
    TestLookup(Domain, NULL, Site, DS_FORCE_REDISCOVERY | DS_PDC_REQUIRED, FALSE);
    TestLookup(Domain, NULL, L"", 0, FALSE);
    TestLookup(FlatDomain, NULL, NULL, 0, TRUE);
    TestLookup(FlatDomain, NULL, NULL, DS_IS_FLAT_NAME, TRUE);
    TestLookup(FlatDomain, NULL, NULL, DS_RETURN_DNS_NAME, FALSE);

    swprintf(Name, ARRAYSIZE(Name), L"%s.", Domain);
    TestLookup(Name, NULL, NULL, DS_FORCE_REDISCOVERY, FALSE);

    OtherGuid = DomainGuid;
    TestLookup(Domain, &OtherGuid, NULL, DS_FORCE_REDISCOVERY, FALSE);
    OtherGuid.Data1 ^= 1;
    TestLookup(Domain, &OtherGuid, NULL, DS_FORCE_REDISCOVERY, FALSE);

    TestMissing(Domain, NULL, DS_IS_FLAT_NAME);
    TestMissing(Domain, L"NoSuchSite", 0);
    TestMissing(Domain, L"NoSuchSite", DS_FORCE_REDISCOVERY | DS_PDC_REQUIRED);
    TestMissing(FlatDomain, NULL, DS_FORCE_REDISCOVERY);
    TestMissing(FlatDomain, NULL, DS_IS_DNS_NAME);
    swprintf(Name, ARRAYSIZE(Name), L"nosuch.%s", Domain);
    TestMissing(Name, NULL, 0);

    ok(WideCharToMultiByte(CP_ACP, 0, Domain, -1, NameA, sizeof(NameA), NULL, NULL) != 0, "conversion failed\n");
    Error = DsGetDcNameA(NULL, NameA, NULL, NULL, 0, &InfoA);
    ok(Error == ERROR_SUCCESS, "DsGetDcNameA returned %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(!_stricmp(InfoA->DomainName, NameA), "domain %s\n", InfoA->DomainName);
        NetApiBufferFree(InfoA);
    }
}
