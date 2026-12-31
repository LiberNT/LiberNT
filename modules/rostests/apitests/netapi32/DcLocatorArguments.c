/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the argument checks of DsGetDcNameW, which need no domain controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <lm.h>
#include <dsgetdc.h>
#include <dsrole.h>
#include <windns.h>

#define LABEL_64 L"aaaaaaaaaabbbbbbbbbbccccccccccddddddddddeeeeeeeeeeffffffffffgggg"

static const struct
{
    PCWSTR DomainName;
    PCWSTR SiteName;
    ULONG Flags;
    DWORD Error;
} Cases[] =
{
    { NULL, NULL, 0x00000002, ERROR_NO_SUCH_DOMAIN },
    { NULL, L"bad site!", 0, ERROR_NO_SUCH_DOMAIN },
    { L"", NULL, 0x00000002, ERROR_NO_SUCH_DOMAIN },
    { L"a b", NULL, 0, ERROR_INVALID_DOMAINNAME },
    { L"a b", L"bad site!", 0x00000002, ERROR_INVALID_DOMAINNAME },
    { L"a,b", NULL, 0, ERROR_INVALID_DOMAINNAME },
    { L"a\\b", NULL, 0, ERROR_INVALID_DOMAINNAME },
    { L"a*b", NULL, 0, ERROR_INVALID_DOMAINNAME },
    { L"a b.example.invalid", NULL, 0, ERROR_INVALID_DOMAINNAME },
    { L"aaaaaaaaaaaaaaaaaaaa..b", NULL, 0, ERROR_INVALID_DOMAINNAME },
    { L"a..b", NULL, 0, ERROR_NO_SUCH_DOMAIN },
    { L"example.invalid", NULL, 0x00000002, ERROR_INVALID_FLAGS },
    { L"example.invalid", NULL, 0x00000004, ERROR_INVALID_FLAGS },
    { L"example.invalid", NULL, 0x00000008, ERROR_INVALID_FLAGS },
    { L"example.invalid", NULL, 0x08000000, ERROR_INVALID_FLAGS },
    { L"example.invalid", NULL, 0x10000000, ERROR_INVALID_FLAGS },
    { L"example.invalid", NULL, DS_PDC_REQUIRED | DS_GC_SERVER_REQUIRED, ERROR_INVALID_FLAGS },
    { L"example.invalid", NULL, DS_PDC_REQUIRED | DS_KDC_REQUIRED, ERROR_INVALID_FLAGS },
    { L"example.invalid", NULL, DS_GC_SERVER_REQUIRED | DS_KDC_REQUIRED, ERROR_INVALID_FLAGS },
    { L"example.invalid", NULL, DS_IS_FLAT_NAME | DS_IS_DNS_NAME, ERROR_INVALID_FLAGS },
    { L"example.invalid", NULL, DS_RETURN_FLAT_NAME | DS_RETURN_DNS_NAME, ERROR_INVALID_FLAGS },
    { L"example.invalid", L"bad site!", 0x00000002, ERROR_INVALID_FLAGS },
    { L"EXAMPLE", NULL, 0x00000002, ERROR_INVALID_FLAGS },
    { L"EXAMPLE", L"bad site!", 0, ERROR_NO_SUCH_DOMAIN },
    { L"example.invalid", L"bad site!", DS_IS_FLAT_NAME, ERROR_NO_SUCH_DOMAIN },
    { L"example.invalid", L"bad site!", 0, DNS_ERROR_INVALID_NAME_CHAR },
    { L"example.invalid", LABEL_64, 0, ERROR_INVALID_NAME },
};

static
VOID
TestAnsi(
    _In_ ULONG Index)
{
    CHAR DomainName[256], SiteName[256];
    PCWSTR DomainNameW = Cases[Index].DomainName, SiteNameW = Cases[Index].SiteName;
    PDOMAIN_CONTROLLER_INFOA Info = (PDOMAIN_CONTROLLER_INFOA)(ULONG_PTR)0x5555;
    DWORD Error;

    if (DomainNameW)
        WideCharToMultiByte(CP_ACP, 0, DomainNameW, -1, DomainName, sizeof(DomainName), NULL, NULL);
    if (SiteNameW)
        WideCharToMultiByte(CP_ACP, 0, SiteNameW, -1, SiteName, sizeof(SiteName), NULL, NULL);
    Error = DsGetDcNameA(NULL,
                         DomainNameW ? DomainName : NULL,
                         NULL,
                         SiteNameW ? SiteName : NULL,
                         Cases[Index].Flags,
                         &Info);
    ok(Error == Cases[Index].Error, "%lu: ANSI got %lu, expected %lu\n", Index, Error, Cases[Index].Error);
    ok(Info == NULL, "%lu: ANSI info %p\n", Index, Info);
    if (Error == ERROR_SUCCESS)
        NetApiBufferFree(Info);
}

START_TEST(DcLocatorArguments)
{
    PDSROLE_PRIMARY_DOMAIN_INFO_BASIC Role = NULL;
    PDOMAIN_CONTROLLER_INFOW Info;
    DWORD Error;
    ULONG i;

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

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Info = (PDOMAIN_CONTROLLER_INFOW)(ULONG_PTR)0x5555;
        Error = DsGetDcNameW(NULL, Cases[i].DomainName, NULL, Cases[i].SiteName, Cases[i].Flags, &Info);
        ok(Error == Cases[i].Error, "%lu: got %lu, expected %lu\n", i, Error, Cases[i].Error);
        ok(Info == NULL, "%lu: info %p\n", i, Info);
        if (Error == ERROR_SUCCESS)
            NetApiBufferFree(Info);
        TestAnsi(i);
    }
}
