/*
 * PROJECT:     ReactOS netapi32.dll API Tests
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Tests for DsRoleGetPrimaryDomainInformation
 * COPYRIGHT:   Copyright 2017 Colin Finck (colin@reactos.org)
 *              Copyright 2018 Serge Gautherie <reactos-git_serge_171003@gautherie.fr>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <dsrole.h>
#include <wchar.h>


static SIZE_T AlignNodeOffset(SIZE_T Offset)
{
    return (Offset + sizeof(PVOID) - 1) & ~(SIZE_T)(sizeof(PVOID) - 1);
}

static SIZE_T AddStringNode(SIZE_T Offset, PCWSTR String)
{
    if (!String)
        return Offset;
    Offset = AlignNodeOffset(Offset);
    return Offset + (wcslen(String) + 1) * sizeof(WCHAR);
}

static SIZE_T ExpectedBasicHeapSize(PDSROLE_PRIMARY_DOMAIN_INFO_BASIC Info)
{
    SIZE_T PayloadEnd = sizeof(*Info);
    SIZE_T CapacityEnd;
    SIZE_T ContextOffset;

    PayloadEnd = AddStringNode(PayloadEnd, Info->DomainNameFlat);
    PayloadEnd = AddStringNode(PayloadEnd, Info->DomainNameDns);
    PayloadEnd = AddStringNode(PayloadEnd, Info->DomainForestName);
    CapacityEnd = PayloadEnd + sizeof(*Info);
    ContextOffset = (CapacityEnd + 7) & ~(SIZE_T)7;
    return ContextOffset + 4 * sizeof(PVOID) + (sizeof(PVOID) == 8 ? 24 : 16);
}

static BOOL InsideBlock(PVOID Root, SIZE_T Size, PVOID Pointer)
{
    return (PBYTE)Pointer >= (PBYTE)Root &&
           (PBYTE)Pointer < (PBYTE)Root + Size;
}

START_TEST(DsRoleGetPrimaryDomainInformation)
{
    DWORD dwErrorCode;
    PDSROLE_PRIMARY_DOMAIN_INFO_BASIC pInfo = NULL;

    // Get information about the domain membership of this computer.
    dwErrorCode = DsRoleGetPrimaryDomainInformation(NULL, DsRolePrimaryDomainInfoBasic, (PBYTE*)&pInfo);
    ok(dwErrorCode == ERROR_SUCCESS, "DsRoleGetPrimaryDomainInformation returns %lu!\n", dwErrorCode);
    if (pInfo == NULL)
    {
        skip("pInfo is NULL\n");
        return;
    }

    ok(pInfo->MachineRole >= DsRole_RoleStandaloneWorkstation && pInfo->MachineRole <= DsRole_RolePrimaryDomainController, "pInfo->MachineRole is %u!\n", pInfo->MachineRole);

    {
        SIZE_T RootSize = HeapSize(GetProcessHeap(), 0, pInfo);
        SIZE_T ExpectedSize = ExpectedBasicHeapSize(pInfo);

        ok(RootSize != (SIZE_T)-1, "DsRole root is not in the process heap, size %Iu\n", (UINT_PTR)RootSize);
        if (RootSize != (SIZE_T)-1)
        {
            ok(RootSize == ExpectedSize, "DsRole root heap size %Iu, expected %Iu\n",
               (UINT_PTR)RootSize, (UINT_PTR)ExpectedSize);
            ok(pInfo->DomainNameFlat != NULL, "DsRole flat domain name is NULL\n");
            if (pInfo->DomainNameFlat)
            {
                ok(InsideBlock(pInfo, RootSize, pInfo->DomainNameFlat),
                   "DsRole flat domain name is outside the root allocation\n");
                ok((PBYTE)pInfo->DomainNameFlat - (PBYTE)pInfo == sizeof(*pInfo),
                   "DsRole flat domain name offset %Id, expected %Iu\n",
                   (INT_PTR)((PBYTE)pInfo->DomainNameFlat - (PBYTE)pInfo), (UINT_PTR)sizeof(*pInfo));
            }
            ok(!pInfo->DomainNameDns || InsideBlock(pInfo, RootSize, pInfo->DomainNameDns),
               "DsRole DNS domain name is outside the root allocation\n");
            ok(!pInfo->DomainForestName || InsideBlock(pInfo, RootSize, pInfo->DomainForestName),
               "DsRole forest name is outside the root allocation\n");
        }
        if (pInfo->MachineRole == DsRole_RoleStandaloneWorkstation ||
            pInfo->MachineRole == DsRole_RoleStandaloneServer)
        {
            ok(pInfo->Flags == 0, "DsRole standalone flags are 0x%lx\n", pInfo->Flags);
            ok(pInfo->DomainNameDns == NULL, "DsRole standalone DNS domain name is %p\n", pInfo->DomainNameDns);
            ok(pInfo->DomainForestName == NULL, "DsRole standalone forest name is %p\n", pInfo->DomainForestName);
        }
    }
    DsRoleFreeMemory(pInfo);
}
