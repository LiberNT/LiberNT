/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for directory service calls without a directory service handle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <rpc.h>
#include <ntdsapi.h>

static BYTE Scratch[8][512];

START_TEST(NoDirectory)
{
    HANDLE Handle;
    DWORD Error;

    Handle = (HANDLE)(ULONG_PTR)0x5555;
    Error = DsBindWithCredW(NULL, NULL, NULL, &Handle);
    ok(Error == ERROR_NO_SUCH_DOMAIN && !Handle, "DsBindWithCredW: %lu %p\n", Error, Handle);
    Handle = (HANDLE)(ULONG_PTR)0x5555;
    Error = DsBindWithCredA(NULL, NULL, NULL, &Handle);
    ok(Error == ERROR_NO_SUCH_DOMAIN && !Handle, "DsBindWithCredA: %lu %p\n", Error, Handle);
    Handle = (HANDLE)(ULONG_PTR)0x5555;
    Error = DsBindWithSpnW(NULL, NULL, NULL, L"ldap/dc.example.invalid", &Handle);
    ok(Error == ERROR_NO_SUCH_DOMAIN && !Handle, "DsBindWithSpnW: %lu %p\n", Error, Handle);
    Handle = (HANDLE)(ULONG_PTR)0x5555;
    Error = DsBindWithSpnA(NULL, NULL, NULL, "ldap/dc.example.invalid", &Handle);
    ok(Error == ERROR_NO_SUCH_DOMAIN && !Handle, "DsBindWithSpnA: %lu %p\n", Error, Handle);
    ok(DsBindWithCredW(NULL, NULL, NULL, NULL) == ERROR_INVALID_PARAMETER, "DsBindWithCredW without a handle\n");

    DsFreeDomainControllerInfoW(1, 0, NULL);
    DsFreeDomainControllerInfoA(1, 0, NULL);
    DsFreeSchemaGuidMapW(NULL);
    DsFreeSchemaGuidMapA(NULL);

    SetLastError(0xdead);
    ok(DsAddSidHistoryA(NULL, 0, "x", "x", "x", (PVOID)Scratch[0], "x", "x") == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsAddSidHistoryA\n");
    SetLastError(0xdead);
    ok(DsAddSidHistoryW(NULL, 0, L"x", L"x", L"x", (PVOID)Scratch[0], L"x", L"x") == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsAddSidHistoryW\n");
    SetLastError(0xdead);
    ok(DsGetDomainControllerInfoA(NULL, "x", 0, (PVOID)Scratch[0], (PVOID)Scratch[1]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsGetDomainControllerInfoA\n");
    SetLastError(0xdead);
    ok(DsGetDomainControllerInfoW(NULL, L"x", 0, (PVOID)Scratch[0], (PVOID)Scratch[1]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsGetDomainControllerInfoW\n");
    SetLastError(0xdead);
    ok(DsInheritSecurityIdentityA(NULL, 0, "x", "x") == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsInheritSecurityIdentityA\n");
    SetLastError(0xdead);
    ok(DsInheritSecurityIdentityW(NULL, 0, L"x", L"x") == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsInheritSecurityIdentityW\n");
    SetLastError(0xdead);
    ok(DsListDomainsInSiteA(NULL, "x", (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListDomainsInSiteA\n");
    SetLastError(0xdead);
    ok(DsListDomainsInSiteW(NULL, L"x", (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListDomainsInSiteW\n");
    SetLastError(0xdead);
    ok(DsListInfoForServerA(NULL, "x", (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListInfoForServerA\n");
    SetLastError(0xdead);
    ok(DsListInfoForServerW(NULL, L"x", (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListInfoForServerW\n");
    SetLastError(0xdead);
    ok(DsListRolesA(NULL, (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListRolesA\n");
    SetLastError(0xdead);
    ok(DsListRolesW(NULL, (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListRolesW\n");
    SetLastError(0xdead);
    ok(DsListServersForDomainInSiteA(NULL, "x", "x", (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListServersForDomainInSiteA\n");
    SetLastError(0xdead);
    ok(DsListServersForDomainInSiteW(NULL, L"x", L"x", (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListServersForDomainInSiteW\n");
    SetLastError(0xdead);
    ok(DsListServersInSiteA(NULL, "x", (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListServersInSiteA\n");
    SetLastError(0xdead);
    ok(DsListServersInSiteW(NULL, L"x", (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListServersInSiteW\n");
    SetLastError(0xdead);
    ok(DsListSitesA(NULL, (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListSitesA\n");
    SetLastError(0xdead);
    ok(DsListSitesW(NULL, (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsListSitesW\n");
    SetLastError(0xdead);
    ok(DsMapSchemaGuidsA(NULL, 0, (PVOID)Scratch[0], (PVOID)Scratch[1]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsMapSchemaGuidsA\n");
    SetLastError(0xdead);
    ok(DsMapSchemaGuidsW(NULL, 0, (PVOID)Scratch[0], (PVOID)Scratch[1]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsMapSchemaGuidsW\n");
    SetLastError(0xdead);
    ok(DsRemoveDsDomainA(NULL, (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsRemoveDsDomainA\n");
    SetLastError(0xdead);
    ok(DsRemoveDsDomainW(NULL, (PVOID)Scratch[0]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsRemoveDsDomainW\n");
    SetLastError(0xdead);
    ok(DsRemoveDsServerA(NULL, (PVOID)Scratch[0], (PVOID)Scratch[1], (PVOID)Scratch[2], 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsRemoveDsServerA\n");
    SetLastError(0xdead);
    ok(DsRemoveDsServerW(NULL, (PVOID)Scratch[0], (PVOID)Scratch[1], (PVOID)Scratch[2], 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsRemoveDsServerW\n");
    SetLastError(0xdead);
    ok(DsReplicaAddA(NULL, "x", "x", "x", "x", (PVOID)Scratch[0], 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaAddA\n");
    SetLastError(0xdead);
    ok(DsReplicaAddW(NULL, L"x", L"x", L"x", L"x", (PVOID)Scratch[0], 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaAddW\n");
    SetLastError(0xdead);
    ok(DsReplicaConsistencyCheck(NULL, 0, 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaConsistencyCheck\n");
    SetLastError(0xdead);
    ok(DsReplicaDelA(NULL, "x", "x", 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaDelA\n");
    SetLastError(0xdead);
    ok(DsReplicaDelW(NULL, L"x", L"x", 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaDelW\n");
    SetLastError(0xdead);
    ok(DsReplicaGetInfo2W(NULL, 0, L"x", (PVOID)Scratch[0], L"x", L"x", 0, 0, (PVOID)Scratch[1]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaGetInfo2W\n");
    SetLastError(0xdead);
    ok(DsReplicaGetInfoW(NULL, 0, L"x", (PVOID)Scratch[0], (PVOID)Scratch[1]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaGetInfoW\n");
    SetLastError(0xdead);
    ok(DsReplicaModifyA(NULL, "x", (PVOID)Scratch[0], "x", "x", (PVOID)Scratch[1], 0, 0, 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaModifyA\n");
    SetLastError(0xdead);
    ok(DsReplicaModifyW(NULL, L"x", (PVOID)Scratch[0], L"x", L"x", (PVOID)Scratch[1], 0, 0, 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaModifyW\n");
    SetLastError(0xdead);
    ok(DsReplicaSyncA(NULL, "x", (PVOID)Scratch[0], 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaSyncA\n");
    SetLastError(0xdead);
    ok(DsReplicaSyncAllA(NULL, "x", 0, NULL, (PVOID)Scratch[0], (PVOID)Scratch[1]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaSyncAllA\n");
    SetLastError(0xdead);
    ok(DsReplicaSyncAllW(NULL, L"x", 0, NULL, (PVOID)Scratch[0], (PVOID)Scratch[1]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaSyncAllW\n");
    SetLastError(0xdead);
    ok(DsReplicaSyncW(NULL, L"x", (PVOID)Scratch[0], 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaSyncW\n");
    SetLastError(0xdead);
    ok(DsReplicaUpdateRefsA(NULL, "x", "x", (PVOID)Scratch[0], 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaUpdateRefsA\n");
    SetLastError(0xdead);
    ok(DsReplicaUpdateRefsW(NULL, L"x", L"x", (PVOID)Scratch[0], 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaUpdateRefsW\n");
    SetLastError(0xdead);
    ok(DsReplicaVerifyObjectsA(NULL, "x", (PVOID)Scratch[0], 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaVerifyObjectsA\n");
    SetLastError(0xdead);
    ok(DsReplicaVerifyObjectsW(NULL, L"x", (PVOID)Scratch[0], 0) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsReplicaVerifyObjectsW\n");
    SetLastError(0xdead);
    ok(DsWriteAccountSpnA(NULL, 0, "x", 0, (PVOID)Scratch[1]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsWriteAccountSpnA\n");
    SetLastError(0xdead);
    ok(DsWriteAccountSpnW(NULL, 0, L"x", 0, (PVOID)Scratch[1]) == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DsWriteAccountSpnW\n");
}
