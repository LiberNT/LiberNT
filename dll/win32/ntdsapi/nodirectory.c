/*
 * PROJECT:     LiberNT Directory Service API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Directory service calls without a bound directory service
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "winerror.h"
#include "rpc.h"
#include "ntdsapi.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(ntdsapi);

DWORD WINAPI
DsBindWithCredA(LPCSTR DomainControllerName, LPCSTR DnsDomainName, RPC_AUTH_IDENTITY_HANDLE AuthIdentity, HANDLE *phDS)
{
    return DsBindA(DomainControllerName, DnsDomainName, phDS);
}

DWORD WINAPI
DsBindWithCredW(LPCWSTR DomainControllerName, LPCWSTR DnsDomainName, RPC_AUTH_IDENTITY_HANDLE AuthIdentity, HANDLE *phDS)
{
    return DsBindW(DomainControllerName, DnsDomainName, phDS);
}

DWORD WINAPI
DsBindWithSpnA(LPCSTR DomainControllerName, LPCSTR DnsDomainName, RPC_AUTH_IDENTITY_HANDLE AuthIdentity,
               LPCSTR ServicePrincipalName, HANDLE *phDS)
{
    return DsBindA(DomainControllerName, DnsDomainName, phDS);
}

DWORD WINAPI
DsBindWithSpnW(LPCWSTR DomainControllerName, LPCWSTR DnsDomainName, RPC_AUTH_IDENTITY_HANDLE AuthIdentity,
               LPCWSTR ServicePrincipalName, HANDLE *phDS)
{
    return DsBindW(DomainControllerName, DnsDomainName, phDS);
}

VOID WINAPI
DsFreeDomainControllerInfoA(DWORD InfoLevel, DWORD cInfo, VOID *pInfo)
{
    TRACE("nothing to free\n");
}

VOID WINAPI
DsFreeDomainControllerInfoW(DWORD InfoLevel, DWORD cInfo, VOID *pInfo)
{
    TRACE("nothing to free\n");
}

VOID WINAPI
DsFreeSchemaGuidMapA(PDS_SCHEMA_GUID_MAPA pGuidMap)
{
    TRACE("nothing to free\n");
}

VOID WINAPI
DsFreeSchemaGuidMapW(PDS_SCHEMA_GUID_MAPW pGuidMap)
{
    TRACE("nothing to free\n");
}

DWORD WINAPI
DsAddSidHistoryA(
    HANDLE hDS,
    DWORD Flags,
    LPCSTR SrcDomain,
    LPCSTR SrcPrincipal,
    LPCSTR SrcDomainController,
    RPC_AUTH_IDENTITY_HANDLE SrcDomainCreds,
    LPCSTR DstDomain,
    LPCSTR DstPrincipal)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsAddSidHistoryW(
    HANDLE hDS,
    DWORD Flags,
    LPCWSTR SrcDomain,
    LPCWSTR SrcPrincipal,
    LPCWSTR SrcDomainController,
    RPC_AUTH_IDENTITY_HANDLE SrcDomainCreds,
    LPCWSTR DstDomain,
    LPCWSTR DstPrincipal)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsGetDomainControllerInfoA(
    HANDLE hDs,
    LPCSTR DomainName,
    DWORD InfoLevel,
    DWORD *pcOut,
    VOID **ppInfo)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsGetDomainControllerInfoW(
    HANDLE hDs,
    LPCWSTR DomainName,
    DWORD InfoLevel,
    DWORD *pcOut,
    VOID **ppInfo)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsInheritSecurityIdentityA(HANDLE hDS, DWORD Flags, LPCSTR SrcPrincipal, LPCSTR DstPrincipal)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsInheritSecurityIdentityW(HANDLE hDS, DWORD Flags, LPCWSTR SrcPrincipal, LPCWSTR DstPrincipal)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListDomainsInSiteA(HANDLE hDs, LPCSTR site, PDS_NAME_RESULTA *ppDomains)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListDomainsInSiteW(HANDLE hDs, LPCWSTR site, PDS_NAME_RESULTW *ppDomains)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListInfoForServerA(HANDLE hDs, LPCSTR server, PDS_NAME_RESULTA *ppInfo)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListInfoForServerW(HANDLE hDs, LPCWSTR server, PDS_NAME_RESULTW *ppInfo)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListRolesA(HANDLE hDs, PDS_NAME_RESULTA *ppRoles)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListRolesW(HANDLE hDs, PDS_NAME_RESULTW *ppRoles)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListServersForDomainInSiteA(HANDLE hDs, LPCSTR domain, LPCSTR site, PDS_NAME_RESULTA *ppServers)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListServersForDomainInSiteW(HANDLE hDs, LPCWSTR domain, LPCWSTR site, PDS_NAME_RESULTW *ppServers)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListServersInSiteA(HANDLE hDs, LPCSTR site, PDS_NAME_RESULTA *ppServers)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListServersInSiteW(HANDLE hDs, LPCWSTR site, PDS_NAME_RESULTW *ppServers)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListSitesA(HANDLE hDs, PDS_NAME_RESULTA *ppSites)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsListSitesW(HANDLE hDs, PDS_NAME_RESULTW *ppSites)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsMapSchemaGuidsA(HANDLE hDs, DWORD cGuids, GUID *rGuids, DS_SCHEMA_GUID_MAPA **ppGuidMap)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsMapSchemaGuidsW(HANDLE hDs, DWORD cGuids, GUID *rGuids, DS_SCHEMA_GUID_MAPW **ppGuidMap)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsRemoveDsDomainA(HANDLE hDs, LPSTR DomainDN)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsRemoveDsDomainW(HANDLE hDs, LPWSTR DomainDN)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsRemoveDsServerA(HANDLE hDs, LPSTR ServerDN, LPSTR DomainDN, BOOL *fLastDcInDomain, BOOL fCommit)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsRemoveDsServerW(HANDLE hDs, LPWSTR ServerDN, LPWSTR DomainDN, BOOL *fLastDcInDomain, BOOL fCommit)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaAddA(
    HANDLE hDS,
    LPCSTR NameContext,
    LPCSTR SourceDsaDn,
    LPCSTR TransportDn,
    LPCSTR SourceDsaAddress,
    const PSCHEDULE pSchedule,
    DWORD Options)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaAddW(
    HANDLE hDS,
    LPCWSTR NameContext,
    LPCWSTR SourceDsaDn,
    LPCWSTR TransportDn,
    LPCWSTR SourceDsaAddress,
    const PSCHEDULE pSchedule,
    DWORD Options)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaConsistencyCheck(HANDLE hDS, DS_KCC_TASKID TaskID, DWORD dwFlags)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaDelA(HANDLE hDS, LPCSTR NameContext, LPCSTR DsaSrc, ULONG Options)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaDelW(HANDLE hDS, LPCWSTR NameContext, LPCWSTR DsaSrc, ULONG Options)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaGetInfo2W(
    HANDLE hDS,
    DS_REPL_INFO_TYPE InfoType,
    LPCWSTR pszObject,
    UUID *puuidForSourceDsaObjGuid,
    LPCWSTR pszAttributeName,
    LPCWSTR pszValue,
    DWORD dwFlags,
    DWORD dwEnumerationContext,
    VOID **ppInfo)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaGetInfoW(
    HANDLE hDS,
    DS_REPL_INFO_TYPE InfoType,
    LPCWSTR pszObject,
    UUID *puuidForSourceDsaObjGuid,
    VOID **ppInfo)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaModifyA(
    HANDLE hDS,
    LPCSTR NameContext,
    const UUID *pUuidSourceDsa,
    LPCSTR TransportDn,
    LPCSTR SourceDsaAddress,
    const PSCHEDULE pSchedule,
    DWORD ReplicaFlags,
    DWORD ModifyFields,
    DWORD Options)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaModifyW(
    HANDLE hDS,
    LPCWSTR NameContext,
    const UUID *pUuidSourceDsa,
    LPCWSTR TransportDn,
    LPCWSTR SourceDsaAddress,
    const PSCHEDULE pSchedule,
    DWORD ReplicaFlags,
    DWORD ModifyFields,
    DWORD Options)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaSyncA(HANDLE hDS, LPCSTR NameContext, const UUID *pUuidDsaSrc, ULONG Options)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaSyncAllA(
    HANDLE hDS,
    LPCSTR pszNameContext,
    ULONG ulFlags,
    BOOL (WINAPI *pFnCallBack)(LPVOID, PDS_REPSYNCALL_UPDATEA),
    LPVOID pCallbackData,
    PDS_REPSYNCALL_ERRINFOA **pErrors)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaSyncAllW(
    HANDLE hDS,
    LPCWSTR pszNameContext,
    ULONG ulFlags,
    BOOL (WINAPI *pFnCallBack)(LPVOID, PDS_REPSYNCALL_UPDATEW),
    LPVOID pCallbackData,
    PDS_REPSYNCALL_ERRINFOW **pErrors)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaSyncW(HANDLE hDS, LPCWSTR NameContext, const UUID *pUuidDsaSrc, ULONG Options)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaUpdateRefsA(
    HANDLE hDS,
    LPCSTR NameContext,
    LPCSTR DsaDest,
    const UUID *pUuidDsaDest,
    ULONG Options)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaUpdateRefsW(
    HANDLE hDS,
    LPCWSTR NameContext,
    LPCWSTR DsaDest,
    const UUID *pUuidDsaDest,
    ULONG Options)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaVerifyObjectsA(HANDLE hDS, LPCSTR NameContext, const UUID *pUuidDsaSrc, ULONG ulOptions)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsReplicaVerifyObjectsW(HANDLE hDS, LPCWSTR NameContext, const UUID *pUuidDsaSrc, ULONG ulOptions)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsWriteAccountSpnA(
    HANDLE hDS,
    DS_SPN_WRITE_OP Operation,
    LPCSTR pszAccount,
    DWORD cSpn,
    LPCSTR *rpszSpn)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DsWriteAccountSpnW(
    HANDLE hDS,
    DS_SPN_WRITE_OP Operation,
    LPCWSTR pszAccount,
    DWORD cSpn,
    LPCWSTR *rpszSpn)
{
    return ERROR_INVALID_PARAMETER;
}
