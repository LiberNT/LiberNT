/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the domain controller locator without the netlogon service
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <lm.h>
#include <dsgetdc.h>
#include <dsrole.h>

static
VOID
TestDcName(
    _In_opt_ PCWSTR DomainName,
    _In_ ULONG Flags)
{
    PDOMAIN_CONTROLLER_INFOW Info = (PDOMAIN_CONTROLLER_INFOW)(ULONG_PTR)0x5555;
    DWORD Error;

    Error = DsGetDcNameW(NULL, DomainName, NULL, NULL, Flags, &Info);
    ok(Error == ERROR_NO_SUCH_DOMAIN, "%ls %lx: %lu\n", DomainName ? DomainName : L"(null)", Flags, Error);
    ok(Info == NULL, "%ls %lx: %p\n", DomainName ? DomainName : L"(null)", Flags, Info);
    if (Error == ERROR_SUCCESS)
        NetApiBufferFree(Info);
}

static
BOOL
IsServiceStopped(
    _In_ DWORD Error)
{
    /* The second status means that Netlogon has run since the system started */
    return Error == RPC_S_SERVER_UNAVAILABLE || Error == RPC_S_UNKNOWN_IF;
}

START_TEST(DcLocator)
{
    PDSROLE_PRIMARY_DOMAIN_INFO_BASIC Role = NULL;
    PDS_DOMAIN_TRUSTSW Trusts;
    LPWSTR *Sites;
    LPWSTR Name;
    ULONG Count;
    DWORD Error;

    Error = DsRoleGetPrimaryDomainInformation(NULL, DsRolePrimaryDomainInfoBasic, (PBYTE *)&Role);
    ok(Error == ERROR_SUCCESS, "DsRoleGetPrimaryDomainInformation returned %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    if (Role->MachineRole != DsRole_RoleStandaloneWorkstation && Role->MachineRole != DsRole_RoleStandaloneServer)
    {
        skip("the machine is in a domain (role %d)\n", Role->MachineRole);
        DsRoleFreeMemory(Role);
        return;
    }
    DsRoleFreeMemory(Role);

    TestDcName(NULL, 0);
    TestDcName(NULL, DS_DIRECTORY_SERVICE_REQUIRED);
    TestDcName(NULL, DS_PDC_REQUIRED | DS_GC_SERVER_REQUIRED);
    TestDcName(L"example.invalid", 0);
    TestDcName(L"WORKGROUP", 0);

    Name = (LPWSTR)(ULONG_PTR)0x5555;
    Error = DsGetSiteNameW(NULL, &Name);
    ok(Error == ERROR_NO_SITENAME, "DsGetSiteNameW returned %lu\n", Error);
    ok(Name == NULL, "DsGetSiteNameW: %p\n", Name);

    Trusts = (PDS_DOMAIN_TRUSTSW)(ULONG_PTR)0x5555;
    Count = 0x5555;
    Error = DsEnumerateDomainTrustsW(NULL, DS_DOMAIN_PRIMARY, &Trusts, &Count);
    ok(IsServiceStopped(Error), "DsEnumerateDomainTrustsW returned %lu\n", Error);
    ok(Trusts == NULL, "DsEnumerateDomainTrustsW: %p\n", Trusts);
    ok(Count == 0, "DsEnumerateDomainTrustsW: count %lu\n", Count);

    Sites = (LPWSTR *)(ULONG_PTR)0x5555;
    Count = 0x5555;
    Error = DsGetDcSiteCoverageW(NULL, &Count, &Sites);
    ok(IsServiceStopped(Error), "DsGetDcSiteCoverageW returned %lu\n", Error);
    ok(Sites == NULL, "DsGetDcSiteCoverageW: %p\n", Sites);
    ok(Count == 0x5555, "DsGetDcSiteCoverageW: count %lu\n", Count);

    Name = (LPWSTR)(ULONG_PTR)0x5555;
    Error = NetGetAnyDCName(NULL, NULL, (LPBYTE *)&Name);
    ok(IsServiceStopped(Error), "NetGetAnyDCName returned %lu\n", Error);
    ok(Name == NULL, "NetGetAnyDCName: %p\n", Name);
}
