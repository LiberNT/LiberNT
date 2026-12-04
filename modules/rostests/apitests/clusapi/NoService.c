/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the cluster client on a node without the Cluster service
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winreg.h>
#include <winsvc.h>
#include <clusapi.h>

static BYTE Scratch[16][512];
static DWORD Sizes[16];

static VOID Reset(VOID)
{
    DWORD i;

    for (i = 0; i < ARRAYSIZE(Sizes); i++)
        Sizes[i] = 64;
    ZeroMemory(Scratch, sizeof(Scratch));
    SetLastError(0xdead);
}

static VOID TestLocalCluster(HMODULE Module)
{
    HCLUSTER (WINAPI *pOpenCluster)(LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenCluster");
    BOOL (WINAPI *pCloseCluster)(HCLUSTER) = (PVOID)GetProcAddress(Module, "CloseCluster");
    DWORD (WINAPI *pGetNodeClusterState)(LPCWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetNodeClusterState");
    HCLUSENUM (WINAPI *pClusterOpenEnum)(HCLUSTER, DWORD) = (PVOID)GetProcAddress(Module, "ClusterOpenEnum");
    DWORD (WINAPI *pClusterEnum)(HCLUSENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterEnum");
    DWORD (WINAPI *pClusterCloseEnum)(HCLUSENUM) = (PVOID)GetProcAddress(Module, "ClusterCloseEnum");
    DWORD (WINAPI *pGetClusterInformation)(HCLUSTER, LPWSTR, LPDWORD, LPCLUSTERVERSIONINFO) =
        (PVOID)GetProcAddress(Module, "GetClusterInformation");
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1], Name[64];
    DWORD Length = ARRAYSIZE(Computer), State, Type;
    CLUSTERVERSIONINFO Version;
    SC_HANDLE Manager, Service;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    Service = Manager ? OpenServiceW(Manager, L"ClusSvc", SERVICE_QUERY_STATUS) : NULL;
    if (Service)
        CloseServiceHandle(Service);
    if (Manager)
        CloseServiceHandle(Manager);
    if (Service)
    {
        skip("the Cluster service is installed\n");
        return;
    }

    GetComputerNameW(Computer, &Length);
    SetLastError(0xdead);
    ok(!pOpenCluster(NULL) && GetLastError() == EPT_S_NOT_REGISTERED, "local cluster: %lu\n", GetLastError());
    SetLastError(0xdead);
    ok(!pOpenCluster(L"") && GetLastError() == EPT_S_NOT_REGISTERED, "empty name: %lu\n", GetLastError());
    SetLastError(0xdead);
    ok(!pOpenCluster(Computer) && GetLastError() == EPT_S_NOT_REGISTERED, "computer name: %lu\n", GetLastError());

    State = 0x77;
    SetLastError(0xdead);
    ok(pGetNodeClusterState(NULL, &State) == ERROR_SUCCESS && State == ClusterStateNotInstalled &&
       GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST, "local state %lu, error %lu\n", State, GetLastError());
    State = 0x77;
    ok(pGetNodeClusterState(L"", &State) == ERROR_SUCCESS && State == ClusterStateNotInstalled, "empty name state %lu\n",
       State);
    State = 0x77;
    ok(pGetNodeClusterState(Computer, &State) == ERROR_SUCCESS && State == ClusterStateNotInstalled,
       "computer name state %lu\n", State);

    SetLastError(0xdead);
    ok(!pCloseCluster((HCLUSTER)(ULONG_PTR)0x1234) && GetLastError() == ERROR_INVALID_HANDLE, "junk handle: %lu\n",
       GetLastError());
    SetLastError(0xdead);
    ok(!pClusterOpenEnum(NULL, CLUSTER_ENUM_NODE) && GetLastError() == ERROR_INVALID_PARAMETER, "open enum: %lu\n",
       GetLastError());
    Length = ARRAYSIZE(Name);
    SetLastError(0xdead);
    ok(pClusterEnum(NULL, 0, &Type, Name, &Length) == ERROR_INVALID_HANDLE && Length == ARRAYSIZE(Name) &&
       GetLastError() == 0xdead, "enum: %lu\n", Length);
    ok(pClusterCloseEnum(NULL) == ERROR_INVALID_HANDLE, "close enum\n");
    Version.dwVersionInfoSize = sizeof(Version);
    Length = ARRAYSIZE(Name);
    ok(pGetClusterInformation(NULL, Name, &Length, &Version) == ERROR_INVALID_HANDLE && Length == ARRAYSIZE(Name),
       "information: %lu\n", Length);
}

START_TEST(NoService)
{
    HMODULE Module = LoadLibraryW(L"clusapi.dll");

    ok(Module != NULL, "clusapi: %lu\n", GetLastError());
    if (!Module)
        return;
    TestLocalCluster(Module);
    {
        DWORD (WINAPI *Function)(HRESOURCE, HRESOURCE) = (PVOID)GetProcAddress(Module, "AddClusterResourceDependency");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "AddClusterResourceDependency: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, HNODE) = (PVOID)GetProcAddress(Module, "AddClusterResourceNode");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "AddClusterResourceNode: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "BackupClusterDatabase");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "BackupClusterDatabase: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HRESOURCE, HRESOURCE) = (PVOID)GetProcAddress(Module, "CanResourceBeDependent");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "CanResourceBeDependent: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, HGROUP) = (PVOID)GetProcAddress(Module, "ChangeClusterResourceGroup");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "ChangeClusterResourceGroup: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HGROUP) = (PVOID)GetProcAddress(Module, "CloseClusterGroup");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CloseClusterGroup: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HNETINTERFACE) = (PVOID)GetProcAddress(Module, "CloseClusterNetInterface");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CloseClusterNetInterface: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HNETWORK) = (PVOID)GetProcAddress(Module, "CloseClusterNetwork");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CloseClusterNetwork: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "CloseClusterNode");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CloseClusterNode: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HCHANGE) = (PVOID)GetProcAddress(Module, "CloseClusterNotifyPort");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CloseClusterNotifyPort: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "CloseClusterResource");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "CloseClusterResource: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterControl");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterControl: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSENUM) = (PVOID)GetProcAddress(Module, "ClusterGetEnumCount");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterGetEnumCount: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUPENUM) = (PVOID)GetProcAddress(Module, "ClusterGroupCloseEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterGroupCloseEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterGroupControl");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterGroupControl: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUPENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterGroupEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterGroupEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUPENUM) = (PVOID)GetProcAddress(Module, "ClusterGroupGetEnumCount");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterGroupGetEnumCount: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HGROUPENUM (WINAPI *Function)(HGROUP, DWORD) = (PVOID)GetProcAddress(Module, "ClusterGroupOpenEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "ClusterGroupOpenEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETINTERFACE, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterNetInterfaceControl");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNetInterfaceControl: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORKENUM) = (PVOID)GetProcAddress(Module, "ClusterNetworkCloseEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNetworkCloseEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORK, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterNetworkControl");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNetworkControl: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORKENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterNetworkEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNetworkEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORKENUM) = (PVOID)GetProcAddress(Module, "ClusterNetworkGetEnumCount");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNetworkGetEnumCount: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HNETWORKENUM (WINAPI *Function)(HNETWORK, DWORD) = (PVOID)GetProcAddress(Module, "ClusterNetworkOpenEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "ClusterNetworkOpenEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODEENUM) = (PVOID)GetProcAddress(Module, "ClusterNodeCloseEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNodeCloseEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterNodeControl");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNodeControl: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODEENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterNodeEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNodeEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODEENUM) = (PVOID)GetProcAddress(Module, "ClusterNodeGetEnumCount");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNodeGetEnumCount: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HNODEENUM (WINAPI *Function)(HNODE, DWORD) = (PVOID)GetProcAddress(Module, "ClusterNodeOpenEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "ClusterNodeOpenEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY) = (PVOID)GetProcAddress(Module, "ClusterRegCloseKey");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegCloseKey: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, LPCWSTR) = (PVOID)GetProcAddress(Module, "ClusterRegDeleteKey");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegDeleteKey: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HKEY, LPCWSTR) = (PVOID)GetProcAddress(Module, "ClusterRegDeleteValue");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegDeleteValue: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, DWORD, LPWSTR, LPDWORD, PFILETIME) = (PVOID)GetProcAddress(Module, "ClusterRegEnumKey");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0], &Sizes[1], (PVOID)Scratch[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegEnumKey: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HKEY, DWORD, LPWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterRegEnumValue");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0], &Sizes[1], &Sizes[2], (PVOID)Scratch[3], &Sizes[4]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegEnumValue: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterRegGetKeySecurity");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegGetKeySecurity: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, PFILETIME) = (PVOID)GetProcAddress(Module, "ClusterRegQueryInfoKey");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, &Sizes[0], &Sizes[1], &Sizes[2], &Sizes[3], &Sizes[4], &Sizes[5], (PVOID)Scratch[6]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegQueryInfoKey: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, LPCWSTR, LPDWORD, LPBYTE, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterRegQueryValue");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegQueryValue: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR) = (PVOID)GetProcAddress(Module, "ClusterRegSetKeySecurity");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegSetKeySecurity: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HKEY, LPCWSTR, DWORD, CONST BYTE*, DWORD) = (PVOID)GetProcAddress(Module, "ClusterRegSetValue");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", 0, (PVOID)Scratch[0], 0);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegSetValue: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESENUM) = (PVOID)GetProcAddress(Module, "ClusterResourceCloseEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceCloseEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceControl");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceControl: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESENUM) = (PVOID)GetProcAddress(Module, "ClusterResourceGetEnumCount");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceGetEnumCount: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HRESENUM (WINAPI *Function)(HRESOURCE, DWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceOpenEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "ClusterResourceOpenEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESTYPEENUM) = (PVOID)GetProcAddress(Module, "ClusterResourceTypeCloseEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "ClusterResourceTypeCloseEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceTypeControl");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceTypeControl: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESTYPEENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceTypeEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceTypeEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESTYPEENUM) = (PVOID)GetProcAddress(Module, "ClusterResourceTypeGetEnumCount");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceTypeGetEnumCount: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HRESTYPEENUM (WINAPI *Function)(HCLUSTER, LPCWSTR, DWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceTypeOpenEnum");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "ClusterResourceTypeOpenEnum: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HGROUP (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "CreateClusterGroup");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CreateClusterGroup: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HCHANGE (WINAPI *Function)(HCHANGE, HCLUSTER, DWORD, DWORD_PTR) = (PVOID)GetProcAddress(Module, "CreateClusterNotifyPort");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CreateClusterNotifyPort: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HRESOURCE (WINAPI *Function)(HGROUP, LPCWSTR, LPCWSTR, DWORD) = (PVOID)GetProcAddress(Module, "CreateClusterResource");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", L"x", 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CreateClusterResource: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR, LPCWSTR, LPCWSTR, DWORD, DWORD) = (PVOID)GetProcAddress(Module, "CreateClusterResourceType");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", L"x", L"x", 0, 0);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "CreateClusterResourceType: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP) = (PVOID)GetProcAddress(Module, "DeleteClusterGroup");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "DeleteClusterGroup: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "DeleteClusterResource");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DeleteClusterResource: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "DeleteClusterResourceType");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DeleteClusterResourceType: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "EvictClusterNode");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "EvictClusterNode: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE, DWORD, HRESULT *) = (PVOID)GetProcAddress(Module, "EvictClusterNodeEx");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "EvictClusterNodeEx: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "FailClusterResource");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "FailClusterResource: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HCLUSTER (WINAPI *Function)(HGROUP) = (PVOID)GetProcAddress(Module, "GetClusterFromGroup");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "GetClusterFromGroup: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HCLUSTER (WINAPI *Function)(HNETINTERFACE) = (PVOID)GetProcAddress(Module, "GetClusterFromNetInterface");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterFromNetInterface: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HCLUSTER (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "GetClusterFromNode");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterFromNode: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HCLUSTER (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "GetClusterFromResource");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "GetClusterFromResource: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HGROUP, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterGroupKey");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterGroupKey: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        CLUSTER_GROUP_STATE (WINAPI *Function)(HGROUP, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterGroupState");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1]);
        ok((LONG)Result == -1 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterGroupState: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HCLUSTER, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterKey");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterKey: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR, LPCWSTR, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterNetInterface");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", L"x", (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "GetClusterNetInterface: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HNETINTERFACE, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterNetInterfaceKey");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterNetInterfaceKey: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        CLUSTER_NETINTERFACE_STATE (WINAPI *Function)(HNETINTERFACE) = (PVOID)GetProcAddress(Module, "GetClusterNetInterfaceState");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok((LONG)Result == -1 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterNetInterfaceState: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORK, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterNetworkId");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "GetClusterNetworkId: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        CLUSTER_NETWORK_STATE (WINAPI *Function)(HNETWORK) = (PVOID)GetProcAddress(Module, "GetClusterNetworkState");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok((LONG)Result == -1 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterNetworkState: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterNodeId");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == EPT_S_NOT_REGISTERED && GetLastError() == EPT_S_NOT_REGISTERED, "GetClusterNodeId: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HNODE, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterNodeKey");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterNodeKey: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        CLUSTER_NODE_STATE (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "GetClusterNodeState");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok((LONG)Result == -1 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterNodeState: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCHANGE, DWORD_PTR *, LPDWORD, LPWSTR, LPDWORD, DWORD) = (PVOID)GetProcAddress(Module, "GetClusterNotify");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1], (PVOID)Scratch[2], &Sizes[3], 0);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "GetClusterNotify: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPWSTR, LPDWORD, LPWSTR, LPDWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterQuorumResource");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1], (PVOID)Scratch[2], &Sizes[3], &Sizes[4]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "GetClusterQuorumResource: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HRESOURCE, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterResourceKey");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterResourceKey: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HRESOURCE, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterResourceNetworkName");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterResourceNetworkName: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        CLUSTER_RESOURCE_STATE (WINAPI *Function)(HRESOURCE, LPWSTR, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterResourceState");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1], (PVOID)Scratch[2], &Sizes[3]);
        ok((LONG)Result == -1 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterResourceState: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HCLUSTER, LPCWSTR, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterResourceTypeKey");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterResourceTypeKey: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP, HNODE) = (PVOID)GetProcAddress(Module, "MoveClusterGroup");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "MoveClusterGroup: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP) = (PVOID)GetProcAddress(Module, "OfflineClusterGroup");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "OfflineClusterGroup: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "OfflineClusterResource");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "OfflineClusterResource: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP, HNODE) = (PVOID)GetProcAddress(Module, "OnlineClusterGroup");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "OnlineClusterGroup: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "OnlineClusterResource");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "OnlineClusterResource: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HGROUP (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenClusterGroup");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "OpenClusterGroup: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HNETINTERFACE (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenClusterNetInterface");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "OpenClusterNetInterface: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HNETWORK (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenClusterNetwork");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "OpenClusterNetwork: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HNODE (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenClusterNode");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "OpenClusterNode: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        HRESOURCE (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenClusterResource");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "OpenClusterResource: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "PauseClusterNode");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "PauseClusterNode: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCHANGE, DWORD, HANDLE, DWORD_PTR) = (PVOID)GetProcAddress(Module, "RegisterClusterNotify");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, NULL, 0);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "RegisterClusterNotify: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, HRESOURCE) = (PVOID)GetProcAddress(Module, "RemoveClusterResourceDependency");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "RemoveClusterResourceDependency: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, HNODE) = (PVOID)GetProcAddress(Module, "RemoveClusterResourceNode");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "RemoveClusterResourceNode: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(LPCWSTR, BOOL, LPCWSTR) = (PVOID)GetProcAddress(Module, "RestoreClusterDatabase");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(L"x", 0, L"x");
        ok(Result == ERROR_CALL_NOT_IMPLEMENTED && GetLastError() == 0xdead, "RestoreClusterDatabase: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "ResumeClusterNode");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ResumeClusterNode: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP, LPCWSTR) = (PVOID)GetProcAddress(Module, "SetClusterGroupName");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterGroupName: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP, DWORD, HNODE *) = (PVOID)GetProcAddress(Module, "SetClusterGroupNodeList");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterGroupNodeList: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "SetClusterName");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterName: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORK, LPCWSTR) = (PVOID)GetProcAddress(Module, "SetClusterNetworkName");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterNetworkName: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, DWORD, HNETWORK *) = (PVOID)GetProcAddress(Module, "SetClusterNetworkPriorityOrder");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterNetworkPriorityOrder: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, LPCWSTR, DWORD) = (PVOID)GetProcAddress(Module, "SetClusterQuorumResource");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", 0);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterQuorumResource: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, LPCWSTR) = (PVOID)GetProcAddress(Module, "SetClusterResourceName");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "SetClusterResourceName: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(LPCWSTR, LPCWSTR, DWORD, PCLUSTER_SET_PASSWORD_STATUS, LPDWORD) = (PVOID)GetProcAddress(Module, "SetClusterServiceAccountPassword");
        ULONG_PTR Result;

        Reset();
        Result = (ULONG_PTR)Function(L"x", L"x", 0, (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == ERROR_CALL_NOT_IMPLEMENTED && GetLastError() == 0xdead, "SetClusterServiceAccountPassword: %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    }
    FreeLibrary(Module);
}
