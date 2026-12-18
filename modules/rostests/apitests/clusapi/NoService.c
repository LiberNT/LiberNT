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
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "AddClusterResourceDependency: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, HNODE) = (PVOID)GetProcAddress(Module, "AddClusterResourceNode");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "AddClusterResourceNode: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "BackupClusterDatabase");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "BackupClusterDatabase: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HRESOURCE, HRESOURCE) = (PVOID)GetProcAddress(Module, "CanResourceBeDependent");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "CanResourceBeDependent: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, HGROUP) = (PVOID)GetProcAddress(Module, "ChangeClusterResourceGroup");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "ChangeClusterResourceGroup: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HGROUP) = (PVOID)GetProcAddress(Module, "CloseClusterGroup");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CloseClusterGroup: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HNETINTERFACE) = (PVOID)GetProcAddress(Module, "CloseClusterNetInterface");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CloseClusterNetInterface: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HNETWORK) = (PVOID)GetProcAddress(Module, "CloseClusterNetwork");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CloseClusterNetwork: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "CloseClusterNode");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CloseClusterNode: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HCHANGE) = (PVOID)GetProcAddress(Module, "CloseClusterNotifyPort");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CloseClusterNotifyPort: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "CloseClusterResource");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "CloseClusterResource: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterControl");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterControl: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSENUM) = (PVOID)GetProcAddress(Module, "ClusterGetEnumCount");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterGetEnumCount: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUPENUM) = (PVOID)GetProcAddress(Module, "ClusterGroupCloseEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterGroupCloseEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterGroupControl");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterGroupControl: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUPENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterGroupEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterGroupEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUPENUM) = (PVOID)GetProcAddress(Module, "ClusterGroupGetEnumCount");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterGroupGetEnumCount: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HGROUPENUM (WINAPI *Function)(HGROUP, DWORD) = (PVOID)GetProcAddress(Module, "ClusterGroupOpenEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "ClusterGroupOpenEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETINTERFACE, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterNetInterfaceControl");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNetInterfaceControl: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORKENUM) = (PVOID)GetProcAddress(Module, "ClusterNetworkCloseEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNetworkCloseEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORK, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterNetworkControl");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNetworkControl: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORKENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterNetworkEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNetworkEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORKENUM) = (PVOID)GetProcAddress(Module, "ClusterNetworkGetEnumCount");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNetworkGetEnumCount: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HNETWORKENUM (WINAPI *Function)(HNETWORK, DWORD) = (PVOID)GetProcAddress(Module, "ClusterNetworkOpenEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "ClusterNetworkOpenEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODEENUM) = (PVOID)GetProcAddress(Module, "ClusterNodeCloseEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNodeCloseEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterNodeControl");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNodeControl: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODEENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterNodeEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNodeEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODEENUM) = (PVOID)GetProcAddress(Module, "ClusterNodeGetEnumCount");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterNodeGetEnumCount: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HNODEENUM (WINAPI *Function)(HNODE, DWORD) = (PVOID)GetProcAddress(Module, "ClusterNodeOpenEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "ClusterNodeOpenEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY) = (PVOID)GetProcAddress(Module, "ClusterRegCloseKey");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegCloseKey: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, LPCWSTR) = (PVOID)GetProcAddress(Module, "ClusterRegDeleteKey");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegDeleteKey: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HKEY, LPCWSTR) = (PVOID)GetProcAddress(Module, "ClusterRegDeleteValue");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegDeleteValue: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, DWORD, LPWSTR, LPDWORD, PFILETIME) = (PVOID)GetProcAddress(Module, "ClusterRegEnumKey");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0], &Sizes[1], (PVOID)Scratch[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegEnumKey: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HKEY, DWORD, LPWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterRegEnumValue");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0], &Sizes[1], &Sizes[2], (PVOID)Scratch[3], &Sizes[4]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegEnumValue: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterRegGetKeySecurity");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegGetKeySecurity: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, PFILETIME) = (PVOID)GetProcAddress(Module, "ClusterRegQueryInfoKey");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, &Sizes[0], &Sizes[1], &Sizes[2], &Sizes[3], &Sizes[4], &Sizes[5], (PVOID)Scratch[6]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegQueryInfoKey: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, LPCWSTR, LPDWORD, LPBYTE, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterRegQueryValue");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegQueryValue: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        LONG (WINAPI *Function)(HKEY, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR) = (PVOID)GetProcAddress(Module, "ClusterRegSetKeySecurity");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegSetKeySecurity: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HKEY, LPCWSTR, DWORD, CONST BYTE*, DWORD) = (PVOID)GetProcAddress(Module, "ClusterRegSetValue");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", 0, (PVOID)Scratch[0], 0);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterRegSetValue: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESENUM) = (PVOID)GetProcAddress(Module, "ClusterResourceCloseEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceCloseEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceControl");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceControl: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESENUM) = (PVOID)GetProcAddress(Module, "ClusterResourceGetEnumCount");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceGetEnumCount: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HRESENUM (WINAPI *Function)(HRESOURCE, DWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceOpenEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "ClusterResourceOpenEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESTYPEENUM) = (PVOID)GetProcAddress(Module, "ClusterResourceTypeCloseEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "ClusterResourceTypeCloseEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR, HNODE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceTypeControl");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", NULL, 0, (PVOID)Scratch[0], 0, (PVOID)Scratch[1], 0, &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceTypeControl: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESTYPEENUM, DWORD, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceTypeEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, &Sizes[0], (PVOID)Scratch[1], &Sizes[2]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceTypeEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESTYPEENUM) = (PVOID)GetProcAddress(Module, "ClusterResourceTypeGetEnumCount");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ClusterResourceTypeGetEnumCount: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HRESTYPEENUM (WINAPI *Function)(HCLUSTER, LPCWSTR, DWORD) = (PVOID)GetProcAddress(Module, "ClusterResourceTypeOpenEnum");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "ClusterResourceTypeOpenEnum: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HGROUP (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "CreateClusterGroup");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CreateClusterGroup: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HCHANGE (WINAPI *Function)(HCHANGE, HCLUSTER, DWORD, DWORD_PTR) = (PVOID)GetProcAddress(Module, "CreateClusterNotifyPort");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL, 0, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CreateClusterNotifyPort: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HRESOURCE (WINAPI *Function)(HGROUP, LPCWSTR, LPCWSTR, DWORD) = (PVOID)GetProcAddress(Module, "CreateClusterResource");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", L"x", 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "CreateClusterResource: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR, LPCWSTR, LPCWSTR, DWORD, DWORD) = (PVOID)GetProcAddress(Module, "CreateClusterResourceType");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", L"x", L"x", 0, 0);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "CreateClusterResourceType: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP) = (PVOID)GetProcAddress(Module, "DeleteClusterGroup");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "DeleteClusterGroup: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "DeleteClusterResource");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DeleteClusterResource: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "DeleteClusterResourceType");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "DeleteClusterResourceType: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "EvictClusterNode");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "EvictClusterNode: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE, DWORD, HRESULT *) = (PVOID)GetProcAddress(Module, "EvictClusterNodeEx");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "EvictClusterNodeEx: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "FailClusterResource");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "FailClusterResource: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HCLUSTER (WINAPI *Function)(HGROUP) = (PVOID)GetProcAddress(Module, "GetClusterFromGroup");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "GetClusterFromGroup: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HCLUSTER (WINAPI *Function)(HNETINTERFACE) = (PVOID)GetProcAddress(Module, "GetClusterFromNetInterface");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterFromNetInterface: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HCLUSTER (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "GetClusterFromNode");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterFromNode: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HCLUSTER (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "GetClusterFromResource");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "GetClusterFromResource: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HGROUP, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterGroupKey");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterGroupKey: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        CLUSTER_GROUP_STATE (WINAPI *Function)(HGROUP, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterGroupState");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1]);
        ok((LONG)Result == -1 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterGroupState: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HCLUSTER, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterKey");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterKey: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR, LPCWSTR, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterNetInterface");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", L"x", (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "GetClusterNetInterface: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HNETINTERFACE, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterNetInterfaceKey");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterNetInterfaceKey: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        CLUSTER_NETINTERFACE_STATE (WINAPI *Function)(HNETINTERFACE) = (PVOID)GetProcAddress(Module, "GetClusterNetInterfaceState");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok((LONG)Result == -1 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterNetInterfaceState: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORK, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterNetworkId");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "GetClusterNetworkId: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        CLUSTER_NETWORK_STATE (WINAPI *Function)(HNETWORK) = (PVOID)GetProcAddress(Module, "GetClusterNetworkState");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok((LONG)Result == -1 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterNetworkState: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterNodeId");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == EPT_S_NOT_REGISTERED && GetLastError() == EPT_S_NOT_REGISTERED, "GetClusterNodeId: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HNODE, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterNodeKey");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterNodeKey: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        CLUSTER_NODE_STATE (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "GetClusterNodeState");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok((LONG)Result == -1 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterNodeState: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCHANGE, DWORD_PTR *, LPDWORD, LPWSTR, LPDWORD, DWORD) = (PVOID)GetProcAddress(Module, "GetClusterNotify");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1], (PVOID)Scratch[2], &Sizes[3], 0);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "GetClusterNotify: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPWSTR, LPDWORD, LPWSTR, LPDWORD, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterQuorumResource");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1], (PVOID)Scratch[2], &Sizes[3], &Sizes[4]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "GetClusterQuorumResource: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HRESOURCE, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterResourceKey");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterResourceKey: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        BOOL (WINAPI *Function)(HRESOURCE, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterResourceNetworkName");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterResourceNetworkName: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        CLUSTER_RESOURCE_STATE (WINAPI *Function)(HRESOURCE, LPWSTR, LPDWORD, LPWSTR, LPDWORD) = (PVOID)GetProcAddress(Module, "GetClusterResourceState");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, (PVOID)Scratch[0], &Sizes[1], (PVOID)Scratch[2], &Sizes[3]);
        ok((LONG)Result == -1 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterResourceState: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HKEY (WINAPI *Function)(HCLUSTER, LPCWSTR, REGSAM) = (PVOID)GetProcAddress(Module, "GetClusterResourceTypeKey");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", 0);
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "GetClusterResourceTypeKey: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP, HNODE) = (PVOID)GetProcAddress(Module, "MoveClusterGroup");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "MoveClusterGroup: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP) = (PVOID)GetProcAddress(Module, "OfflineClusterGroup");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "OfflineClusterGroup: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "OfflineClusterResource");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "OfflineClusterResource: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP, HNODE) = (PVOID)GetProcAddress(Module, "OnlineClusterGroup");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "OnlineClusterGroup: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE) = (PVOID)GetProcAddress(Module, "OnlineClusterResource");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "OnlineClusterResource: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HGROUP (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenClusterGroup");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "OpenClusterGroup: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HNETINTERFACE (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenClusterNetInterface");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "OpenClusterNetInterface: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HNETWORK (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenClusterNetwork");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "OpenClusterNetwork: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HNODE (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenClusterNode");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "OpenClusterNode: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        HRESOURCE (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "OpenClusterResource");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == 0 && GetLastError() == ERROR_INVALID_HANDLE, "OpenClusterResource: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "PauseClusterNode");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "PauseClusterNode: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCHANGE, DWORD, HANDLE, DWORD_PTR) = (PVOID)GetProcAddress(Module, "RegisterClusterNotify");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, NULL, 0);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "RegisterClusterNotify: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, HRESOURCE) = (PVOID)GetProcAddress(Module, "RemoveClusterResourceDependency");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "RemoveClusterResourceDependency: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, HNODE) = (PVOID)GetProcAddress(Module, "RemoveClusterResourceNode");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, NULL);
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "RemoveClusterResourceNode: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(LPCWSTR, BOOL, LPCWSTR) = (PVOID)GetProcAddress(Module, "RestoreClusterDatabase");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(L"x", 0, L"x");
        ok(Result == ERROR_CALL_NOT_IMPLEMENTED && GetLastError() == 0xdead, "RestoreClusterDatabase: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNODE) = (PVOID)GetProcAddress(Module, "ResumeClusterNode");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "ResumeClusterNode: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP, LPCWSTR) = (PVOID)GetProcAddress(Module, "SetClusterGroupName");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterGroupName: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HGROUP, DWORD, HNODE *) = (PVOID)GetProcAddress(Module, "SetClusterGroupNodeList");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterGroupNodeList: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, LPCWSTR) = (PVOID)GetProcAddress(Module, "SetClusterName");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterName: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HNETWORK, LPCWSTR) = (PVOID)GetProcAddress(Module, "SetClusterNetworkName");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterNetworkName: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HCLUSTER, DWORD, HNETWORK *) = (PVOID)GetProcAddress(Module, "SetClusterNetworkPriorityOrder");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, 0, (PVOID)Scratch[0]);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterNetworkPriorityOrder: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, LPCWSTR, DWORD) = (PVOID)GetProcAddress(Module, "SetClusterQuorumResource");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x", 0);
        ok(Result == ERROR_INVALID_HANDLE && GetLastError() == 0xdead, "SetClusterQuorumResource: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(HRESOURCE, LPCWSTR) = (PVOID)GetProcAddress(Module, "SetClusterResourceName");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(NULL, L"x");
        ok(Result == ERROR_INVALID_PARAMETER && GetLastError() == 0xdead, "SetClusterResourceName: %Ix, error %lu\n", Result, GetLastError());
    }
    {
        DWORD (WINAPI *Function)(LPCWSTR, LPCWSTR, DWORD, PCLUSTER_SET_PASSWORD_STATUS, LPDWORD) = (PVOID)GetProcAddress(Module, "SetClusterServiceAccountPassword");
        size_t Result;

        Reset();
        Result = (ULONG_PTR)Function(L"x", L"x", 0, (PVOID)Scratch[0], &Sizes[1]);
        ok(Result == ERROR_CALL_NOT_IMPLEMENTED && GetLastError() == 0xdead, "SetClusterServiceAccountPassword: %Ix, error %lu\n", Result, GetLastError());
    }
    FreeLibrary(Module);
}
