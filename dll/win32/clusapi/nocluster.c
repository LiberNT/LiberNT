/*
 * PROJECT:     LiberNT Cluster API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cluster client on a node without the Cluster service
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "winsvc.h"
#include "winerror.h"
#include "clusapi.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(clusapi);

HCLUSTER WINAPI
OpenCluster(LPCWSTR lpszClusterName)
{
    TRACE("%s\n", debugstr_w(lpszClusterName));

    /* TODO: open a remote cluster over the cluster management RPC interface */
    SetLastError(EPT_S_NOT_REGISTERED);
    return NULL;
}

BOOL WINAPI
CloseCluster(HCLUSTER hCluster)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

DWORD WINAPI
GetClusterInformation(HCLUSTER hCluster, LPWSTR lpszClusterName, LPDWORD lpcchClusterName,
                      LPCLUSTERVERSIONINFO lpClusterInfo)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
GetNodeClusterState(LPCWSTR lpszNodeName, LPDWORD pdwClusterState)
{
    SC_HANDLE Manager, Service;
    SERVICE_STATUS Status;
    DWORD State = ClusterStateNotInstalled;

    TRACE("%s %p\n", debugstr_w(lpszNodeName), pdwClusterState);

    Manager = OpenSCManagerW(lpszNodeName, NULL, SC_MANAGER_CONNECT);
    if (!Manager)
        return GetLastError();
    Service = OpenServiceW(Manager, L"ClusSvc", SERVICE_QUERY_STATUS);
    if (Service)
    {
        /* FIXME: an installed service is not checked for a cluster configuration */
        State = ClusterStateNotRunning;
        if (QueryServiceStatus(Service, &Status) && Status.dwCurrentState == SERVICE_RUNNING)
            State = ClusterStateRunning;
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
    *pdwClusterState = State;
    return ERROR_SUCCESS;
}

HCLUSENUM WINAPI
ClusterOpenEnum(HCLUSTER hCluster, DWORD dwType)
{
    SetLastError(ERROR_INVALID_PARAMETER);
    return NULL;
}

DWORD WINAPI
ClusterCloseEnum(HCLUSENUM hEnum)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterEnum(HCLUSENUM hEnum, DWORD dwIndex, LPDWORD lpdwType, LPWSTR lpszName, LPDWORD lpcchName)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
AddClusterResourceDependency(HRESOURCE hResource, HRESOURCE hDependsOn)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
AddClusterResourceNode(HRESOURCE hResource, HNODE hNode)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
BackupClusterDatabase(HCLUSTER hCluster, LPCWSTR lpszPathName)
{
    return ERROR_INVALID_HANDLE;
}

BOOL WINAPI
CanResourceBeDependent(HRESOURCE hResource, HRESOURCE hResourceDependent)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
ChangeClusterResourceGroup(HRESOURCE hResource, HGROUP hGroup)
{
    return ERROR_INVALID_PARAMETER;
}

BOOL WINAPI
CloseClusterGroup(HGROUP hGroup)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL WINAPI
CloseClusterNetInterface(HNETINTERFACE hNetInterface)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL WINAPI
CloseClusterNetwork(HNETWORK hNetwork)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL WINAPI
CloseClusterNode(HNODE hNode)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL WINAPI
CloseClusterNotifyPort(HCHANGE hChange)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL WINAPI
CloseClusterResource(HRESOURCE hResource)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
ClusterControl(
    HCLUSTER hCluster,
    HNODE hHostNode,
    DWORD dwControlCode,
    LPVOID lpInBuffer,
    DWORD nInBufferSize,
    LPVOID lpOutBuffer,
    DWORD nOutBufferSize,
    LPDWORD lpBytesReturned)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterGetEnumCount(HCLUSENUM hEnum)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterGroupCloseEnum(HGROUPENUM hGroupEnum)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterGroupControl(
    HGROUP hGroup,
    HNODE hHostNode,
    DWORD dwControlCode,
    LPVOID lpInBuffer,
    DWORD nInBufferSize,
    LPVOID lpOutBuffer,
    DWORD nOutBufferSize,
    LPDWORD lpBytesReturned)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterGroupEnum(
    HGROUPENUM hGroupEnum,
    DWORD dwIndex,
    LPDWORD lpdwType,
    LPWSTR lpszResourceName,
    LPDWORD lpcchName)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterGroupGetEnumCount(HGROUPENUM hGroupEnum)
{
    return ERROR_INVALID_HANDLE;
}

HGROUPENUM WINAPI
ClusterGroupOpenEnum(HGROUP hGroup, DWORD dwType)
{
    SetLastError(ERROR_INVALID_PARAMETER);
    return NULL;
}

DWORD WINAPI
ClusterNetInterfaceControl(
    HNETINTERFACE hNetInterface,
    HNODE hHostNode,
    DWORD dwControlCode,
    LPVOID lpInBuffer,
    DWORD nInBufferSize,
    LPVOID lpOutBuffer,
    DWORD nOutBufferSize,
    LPDWORD lpBytesReturned)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterNetworkCloseEnum(HNETWORKENUM hNetworkEnum)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterNetworkControl(
    HNETWORK hNetwork,
    HNODE hHostNode,
    DWORD dwControlCode,
    LPVOID lpInBuffer,
    DWORD nInBufferSize,
    LPVOID lpOutBuffer,
    DWORD nOutBufferSize,
    LPDWORD lpBytesReturned)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterNetworkEnum(
    HNETWORKENUM hNetworkEnum,
    DWORD dwIndex,
    LPDWORD lpdwType,
    LPWSTR lpszName,
    LPDWORD lpcchName)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterNetworkGetEnumCount(HNETWORKENUM hNetworkEnum)
{
    return ERROR_INVALID_HANDLE;
}

HNETWORKENUM WINAPI
ClusterNetworkOpenEnum(HNETWORK hNetwork, DWORD dwType)
{
    SetLastError(ERROR_INVALID_PARAMETER);
    return NULL;
}

DWORD WINAPI
ClusterNodeCloseEnum(HNODEENUM hNodeEnum)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterNodeControl(
    HNODE hNode,
    HNODE hHostNode,
    DWORD dwControlCode,
    LPVOID lpInBuffer,
    DWORD nInBufferSize,
    LPVOID lpOutBuffer,
    DWORD nOutBufferSize,
    LPDWORD lpBytesReturned)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterNodeEnum(
    HNODEENUM hNodeEnum,
    DWORD dwIndex,
    LPDWORD lpdwType,
    LPWSTR lpszName,
    LPDWORD lpcchName)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterNodeGetEnumCount(HNODEENUM hNodeEnum)
{
    return ERROR_INVALID_HANDLE;
}

HNODEENUM WINAPI
ClusterNodeOpenEnum(HNODE hNode, DWORD dwType)
{
    SetLastError(ERROR_INVALID_PARAMETER);
    return NULL;
}

LONG WINAPI
ClusterRegCloseKey(HKEY hKey)
{
    return ERROR_INVALID_HANDLE;
}

LONG WINAPI
ClusterRegCreateKey(
    HKEY hKey,
    LPCWSTR lpszSubKey,
    DWORD dwOptions,
    REGSAM samDesired,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    PHKEY phkResult,
    LPDWORD lpdwDisposition)
{
    return ERROR_INVALID_HANDLE;
}

LONG WINAPI
ClusterRegDeleteKey(HKEY hKey, LPCWSTR lpszSubKey)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterRegDeleteValue(HKEY hKey, LPCWSTR lpszValueName)
{
    return ERROR_INVALID_HANDLE;
}

LONG WINAPI
ClusterRegEnumKey(
    HKEY hKey,
    DWORD dwIndex,
    LPWSTR lpszName,
    LPDWORD lpcchName,
    PFILETIME lpftLastWriteTime)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterRegEnumValue(
    HKEY hKey,
    DWORD dwIndex,
    LPWSTR lpszValueName,
    LPDWORD lpcchValueName,
    LPDWORD lpdwType,
    LPBYTE lpData,
    LPDWORD lpcbData)
{
    return ERROR_INVALID_HANDLE;
}

LONG WINAPI
ClusterRegGetKeySecurity(
    HKEY hKey,
    SECURITY_INFORMATION RequestedInformation,
    PSECURITY_DESCRIPTOR pSecurityDescriptor,
    LPDWORD lpcbSecurityDescriptor)
{
    return ERROR_INVALID_HANDLE;
}

LONG WINAPI
ClusterRegOpenKey(HKEY hKey, LPCWSTR lpszSubKey, REGSAM samDesired, PHKEY phkResult)
{
    return ERROR_INVALID_HANDLE;
}

LONG WINAPI
ClusterRegQueryInfoKey(
    HKEY hKey,
    LPDWORD lpcSubKeys,
    LPDWORD lpcchMaxSubKeyLen,
    LPDWORD lpcValues,
    LPDWORD lpcchMaxValueNameLen,
    LPDWORD lpcbMaxValueLen,
    LPDWORD lpcbSecurityDescriptor,
    PFILETIME lpftLastWriteTime)
{
    return ERROR_INVALID_HANDLE;
}

LONG WINAPI
ClusterRegQueryValue(
    HKEY hKey,
    LPCWSTR lpszValueName,
    LPDWORD lpdwValueType,
    LPBYTE lpData,
    LPDWORD lpcbData)
{
    return ERROR_INVALID_HANDLE;
}

LONG WINAPI
ClusterRegSetKeySecurity(
    HKEY hKey,
    SECURITY_INFORMATION SecurityInformation,
    PSECURITY_DESCRIPTOR pSecurityDescriptor)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterRegSetValue(
    HKEY hKey,
    LPCWSTR lpszValueName,
    DWORD dwType,
    CONST BYTE*lpData,
    DWORD cbData)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterResourceCloseEnum(HRESENUM hResEnum)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterResourceControl(
    HRESOURCE hResource,
    HNODE hHostNode,
    DWORD dwControlCode,
    LPVOID lpInBuffer,
    DWORD cbInBufferSize,
    LPVOID lpOutBuffer,
    DWORD cbOutBufferSize,
    LPDWORD lpBytesReturned)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterResourceEnum(
    HRESENUM hResEnum,
    DWORD dwIndex,
    LPDWORD lpdwType,
    LPWSTR lpszName,
    LPDWORD lpcchName)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterResourceGetEnumCount(HRESENUM hResEnum)
{
    return ERROR_INVALID_HANDLE;
}

HRESENUM WINAPI
ClusterResourceOpenEnum(HRESOURCE hResource, DWORD dwType)
{
    SetLastError(ERROR_INVALID_PARAMETER);
    return NULL;
}

DWORD WINAPI
ClusterResourceTypeCloseEnum(HRESTYPEENUM hResTypeEnum)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
ClusterResourceTypeControl(
    HCLUSTER hCluster,
    LPCWSTR lpszResourceTypeName,
    HNODE hHostNode,
    DWORD dwControlCode,
    LPVOID lpInBuffer,
    DWORD nInBufferSize,
    LPVOID lpOutBuffer,
    DWORD nOutBufferSize,
    LPDWORD lpBytesReturned)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterResourceTypeEnum(
    HRESTYPEENUM hResTypeEnum,
    DWORD dwIndex,
    LPDWORD lpdwType,
    LPWSTR lpszName,
    LPDWORD lpcchName)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
ClusterResourceTypeGetEnumCount(HRESTYPEENUM hResTypeEnum)
{
    return ERROR_INVALID_HANDLE;
}

HRESTYPEENUM WINAPI
ClusterResourceTypeOpenEnum(HCLUSTER hCluster, LPCWSTR lpszResourceTypeName, DWORD dwType)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

HGROUP WINAPI
CreateClusterGroup(HCLUSTER hCluster, LPCWSTR lpszGroupName)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

HCHANGE WINAPI
CreateClusterNotifyPort(
    HCHANGE hChange,
    HCLUSTER hCluster,
    DWORD dwFilter,
    DWORD_PTR dwNotifyKey)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

HRESOURCE WINAPI
CreateClusterResource(
    HGROUP hGroup,
    LPCWSTR lpszResourceName,
    LPCWSTR lpszResourceType,
    DWORD dwFlags)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

DWORD WINAPI
CreateClusterResourceType(
    HCLUSTER hCluster,
    LPCWSTR lpszResourceTypeName,
    LPCWSTR lpszDisplayName,
    LPCWSTR lpszResourceTypeDll,
    DWORD dwLooksAlivePollInterval,
    DWORD dwIsAlivePollInterval)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DeleteClusterGroup(HGROUP hGroup)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
DeleteClusterResource(HRESOURCE hResource)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
DeleteClusterResourceType(HCLUSTER hCluster, LPCWSTR lpszResourceTypeName)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
EvictClusterNode(HNODE hNode)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
EvictClusterNodeEx(HNODE hNode, DWORD dwTimeOut, HRESULT *phrCleanupStatus)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
FailClusterResource(HRESOURCE hResource)
{
    return ERROR_INVALID_PARAMETER;
}

HCLUSTER WINAPI
GetClusterFromGroup(HGROUP hGroup)
{
    SetLastError(ERROR_INVALID_PARAMETER);
    return NULL;
}

HCLUSTER WINAPI
GetClusterFromNetInterface(HNETINTERFACE hNetInterface)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

HCLUSTER WINAPI
GetClusterFromNetwork(HNETWORK hNetwork)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

HCLUSTER WINAPI
GetClusterFromNode(HNODE hNode)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

HCLUSTER WINAPI
GetClusterFromResource(HRESOURCE hResource)
{
    SetLastError(ERROR_INVALID_PARAMETER);
    return NULL;
}

HKEY WINAPI
GetClusterGroupKey(HGROUP hGroup, REGSAM samDesired)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

CLUSTER_GROUP_STATE WINAPI
GetClusterGroupState(HGROUP hGroup, LPWSTR lpszNodeName, LPDWORD lpcchNodeName)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return ClusterGroupStateUnknown;
}

HKEY WINAPI
GetClusterKey(HCLUSTER hCluster, REGSAM samDesired)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

DWORD WINAPI
GetClusterNetInterface(
    HCLUSTER hCluster,
    LPCWSTR lpszNodeName,
    LPCWSTR lpszNetworkName,
    LPWSTR lpszInterfaceName,
    LPDWORD lpcchInterfaceName)
{
    return ERROR_INVALID_HANDLE;
}

HKEY WINAPI
GetClusterNetInterfaceKey(HNETINTERFACE hNetInterface, REGSAM samDesired)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

CLUSTER_NETINTERFACE_STATE WINAPI
GetClusterNetInterfaceState(HNETINTERFACE hNetInterface)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return ClusterNetInterfaceStateUnknown;
}

DWORD WINAPI
GetClusterNetworkId(HNETWORK hNetwork, LPWSTR lpszNetworkId, LPDWORD lpcchName)
{
    return ERROR_INVALID_HANDLE;
}

HKEY WINAPI
GetClusterNetworkKey(HNETWORK hNetwork, REGSAM samDesired)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

CLUSTER_NETWORK_STATE WINAPI
GetClusterNetworkState(HNETWORK hNetwork)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return ClusterNetworkStateUnknown;
}

DWORD WINAPI
GetClusterNodeId(HNODE hNode, LPWSTR lpszNodeId, LPDWORD lpcchName)
{
    if (hNode)
        return ERROR_INVALID_HANDLE;
    SetLastError(EPT_S_NOT_REGISTERED);
    return EPT_S_NOT_REGISTERED;
}

HKEY WINAPI
GetClusterNodeKey(HNODE hNode, REGSAM samDesired)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

CLUSTER_NODE_STATE WINAPI
GetClusterNodeState(HNODE hNode)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return ClusterNodeStateUnknown;
}

DWORD WINAPI
GetClusterNotify(
    HCHANGE hChange,
    DWORD_PTR *lpdwNotifyKey,
    LPDWORD lpdwFilterType,
    LPWSTR lpszName,
    LPDWORD lpcchName,
    DWORD dwMilliseconds)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
GetClusterQuorumResource(
    HCLUSTER hCluster,
    LPWSTR lpszResourceName,
    LPDWORD lpcchResourceName,
    LPWSTR lpszDeviceName,
    LPDWORD lpcchDeviceName,
    LPDWORD lpdwMaxQuorumLogSize)
{
    return ERROR_INVALID_HANDLE;
}

HKEY WINAPI
GetClusterResourceKey(HRESOURCE hResource, REGSAM samDesired)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

BOOL WINAPI
GetClusterResourceNetworkName(HRESOURCE hResource, LPWSTR lpBuffer, LPDWORD nSize)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

CLUSTER_RESOURCE_STATE WINAPI
GetClusterResourceState(
    HRESOURCE hResource,
    LPWSTR lpszNodeName,
    LPDWORD lpcchNodeName,
    LPWSTR lpszGroupName,
    LPDWORD lpcchGroupName)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return ClusterResourceStateUnknown;
}

HKEY WINAPI
GetClusterResourceTypeKey(HCLUSTER hCluster, LPCWSTR lpszTypeName, REGSAM samDesired)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

DWORD WINAPI
MoveClusterGroup(HGROUP hGroup, HNODE hDestinationNode)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
OfflineClusterGroup(HGROUP hGroup)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
OfflineClusterResource(HRESOURCE hResource)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
OnlineClusterGroup(HGROUP hGroup, HNODE hDestinationNode)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
OnlineClusterResource(HRESOURCE hResource)
{
    return ERROR_INVALID_PARAMETER;
}

HGROUP WINAPI
OpenClusterGroup(HCLUSTER hCluster, LPCWSTR lpszGroupName)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

HNETINTERFACE WINAPI
OpenClusterNetInterface(HCLUSTER hCluster, LPCWSTR lpszInterfaceName)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

HNETWORK WINAPI
OpenClusterNetwork(HCLUSTER hCluster, LPCWSTR lpszNetworkName)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

HNODE WINAPI
OpenClusterNode(HCLUSTER hCluster, LPCWSTR lpszNodeName)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

HRESOURCE WINAPI
OpenClusterResource(HCLUSTER hCluster, LPCWSTR lpszResourceName)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return NULL;
}

DWORD WINAPI
PauseClusterNode(HNODE hNode)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
RegisterClusterNotify(
    HCHANGE hChange,
    DWORD dwFilterType,
    HANDLE hObject,
    DWORD_PTR dwNotifyKey)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
RemoveClusterResourceDependency(HRESOURCE hResource, HRESOURCE hDependsOn)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
RemoveClusterResourceNode(HRESOURCE hResource, HNODE hNode)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
RestoreClusterDatabase(LPCWSTR lpszPathName, BOOL bForce, LPCWSTR lpszQuorumDriveLetter)
{
    return ERROR_CALL_NOT_IMPLEMENTED;
}

DWORD WINAPI
ResumeClusterNode(HNODE hNode)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
SetClusterGroupName(HGROUP hGroup, LPCWSTR lpszGroupName)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
SetClusterGroupNodeList(HGROUP hGroup, DWORD NodeCount, HNODE *NodeList)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
SetClusterName(HCLUSTER hCluster, LPCWSTR lpszNewClusterName)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
SetClusterNetworkName(HNETWORK hNetwork, LPCWSTR lpszName)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
SetClusterNetworkPriorityOrder(HCLUSTER hCluster, DWORD NetworkCount, HNETWORK *NetworkList)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
SetClusterQuorumResource(HRESOURCE hResource, LPCWSTR lpszDeviceName, DWORD dwMaxQuoLogSize)
{
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI
SetClusterResourceName(HRESOURCE hResource, LPCWSTR lpszResourceName)
{
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI
SetClusterServiceAccountPassword(
    LPCWSTR lpszClusterName,
    LPCWSTR lpszNewPassword,
    DWORD dwFlags,
    PCLUSTER_SET_PASSWORD_STATUS lpReturnStatusBuffer,
    LPDWORD lpcbReturnStatusBufferSize)
{
    return ERROR_CALL_NOT_IMPLEMENTED;
}
