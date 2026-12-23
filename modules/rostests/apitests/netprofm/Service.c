/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the Network List Service and the network dates it records
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <winreg.h>
#include <winsvc.h>
#include <initguid.h>
#include <netlistmgr.h>

static
VOID
CALLBACK
NotifyRoutine(
    _In_ PVOID Parameter)
{
    SERVICE_NOTIFYW *Notify = Parameter;

    *(PBOOL)Notify->pContext = TRUE;
}

static
VOID
TestService(VOID)
{
    union
    {
        QUERY_SERVICE_CONFIGW Config;
        BYTE Buffer[8192];
    } Query;
    SERVICE_NOTIFYW Notify;
    SERVICE_STATUS Status;
    SC_HANDLE Manager, Service;
    DWORD Size, Error;
    BOOL Ret, Called = FALSE;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    ok(Manager != NULL, "OpenSCManagerW failed with %lu\n", GetLastError());
    if (!Manager)
        return;

    Service = OpenServiceW(Manager, L"netprofm", SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS | SERVICE_START);
    ok(Service != NULL, "OpenServiceW failed with %lu\n", GetLastError());
    if (!Service)
    {
        CloseServiceHandle(Manager);
        return;
    }

    Ret = QueryServiceConfigW(Service, &Query.Config, sizeof(Query), &Size);
    ok(Ret, "QueryServiceConfigW failed with %lu\n", GetLastError());
    if (Ret)
    {
        ok(Query.Config.dwStartType == SERVICE_DEMAND_START, "start type %lu\n", Query.Config.dwStartType);
        ok(Query.Config.dwServiceType == SERVICE_WIN32_SHARE_PROCESS, "type 0x%lx\n", Query.Config.dwServiceType);
        ok(wcsstr(Query.Config.lpBinaryPathName, L"svchost.exe -k netprofm") != NULL, "path %ls\n",
           Query.Config.lpBinaryPathName);
    }

    memset(&Status, 0, sizeof(Status));
    Ret = QueryServiceStatus(Service, &Status);
    ok(Ret, "QueryServiceStatus failed with %lu\n", GetLastError());
    ok(Status.dwCurrentState == SERVICE_RUNNING, "state %lu after the network list was read\n", Status.dwCurrentState);

    SetLastError(0xdeadbeef);
    Ret = StartServiceW(Service, 0, NULL);
    Error = GetLastError();
    ok(!Ret && Error == ERROR_SERVICE_ALREADY_RUNNING, "StartServiceW returned %d, error %lu\n", Ret, Error);

    if (!Ret && Error == ERROR_SERVICE_ALREADY_RUNNING)
    {
        memset(&Notify, 0, sizeof(Notify));
        Notify.dwVersion = SERVICE_NOTIFY_STATUS_CHANGE;
        Notify.pfnNotifyCallback = NotifyRoutine;
        Notify.pContext = &Called;
        Error = NotifyServiceStatusChangeW(Service, SERVICE_NOTIFY_RUNNING, &Notify);
        ok(Error == ERROR_SUCCESS, "NotifyServiceStatusChangeW returned %lu\n", Error);
        if (Error == ERROR_SUCCESS)
        {
            SleepEx(10000, TRUE);
            ok(Called, "no notification for a running service\n");
            ok(Notify.ServiceStatus.dwCurrentState == SERVICE_RUNNING, "notified state %lu\n",
               Notify.ServiceStatus.dwCurrentState);
        }
    }

    CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
}

static
BOOL
ReadProfileDate(
    _In_ HKEY Key,
    _In_ PCWSTR Value,
    _Out_ FILETIME *Date)
{
    SYSTEMTIME Time;
    DWORD Type, Size = sizeof(Time);
    LONG Error;

    Error = RegQueryValueExW(Key, Value, NULL, &Type, (BYTE *)&Time, &Size);
    ok(Error == ERROR_SUCCESS, "%ls: error %ld\n", Value, Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    ok(Type == REG_BINARY, "%ls: type %lu\n", Value, Type);
    ok(Size == sizeof(Time), "%ls: size %lu\n", Value, Size);
    return SystemTimeToFileTime(&Time, Date);
}

static
VOID
TestDates(
    _In_ INetwork *Network)
{
    FILETIME Created, Connected, Date;
    WCHAR Path[256];
    GUID Id;
    HKEY Key;
    HRESULT hr;

    memset(&Created, 0, sizeof(Created));
    memset(&Connected, 0, sizeof(Connected));
    hr = INetwork_GetTimeCreatedAndConnected(Network, &Created.dwLowDateTime, &Created.dwHighDateTime,
                                             &Connected.dwLowDateTime, &Connected.dwHighDateTime);
    ok(hr == S_OK, "GetTimeCreatedAndConnected returned 0x%lx\n", hr);
    if (hr != S_OK)
        return;
    ok(Created.dwHighDateTime != 0, "no creation date\n");
    ok(CompareFileTime(&Created, &Connected) <= 0, "created after the last connection\n");

    hr = INetwork_GetNetworkId(Network, &Id);
    ok(hr == S_OK, "GetNetworkId returned 0x%lx\n", hr);
    wcscpy(Path, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\NetworkList\\Profiles\\");
    StringFromGUID2(&Id, Path + wcslen(Path), 39);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Key))
    {
        skip("no profile for an unidentified network\n");
        return;
    }
    if (ReadProfileDate(Key, L"DateCreated", &Date))
        ok(!CompareFileTime(&Date, &Created), "the creation date differs from the profile\n");
    if (ReadProfileDate(Key, L"DateLastConnected", &Date))
        ok(!CompareFileTime(&Date, &Connected), "the connection date differs from the profile\n");
    RegCloseKey(Key);
}

START_TEST(Service)
{
    INetworkListManager *Manager = NULL;
    IEnumNetworks *Networks = NULL;
    INetwork *Network;
    ULONG Fetched, Count = 0;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);

    hr = CoCreateInstance(&CLSID_NetworkListManager, NULL, CLSCTX_ALL, &IID_INetworkListManager, (void **)&Manager);
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    hr = INetworkListManager_GetNetworks(Manager, NLM_ENUM_NETWORK_CONNECTED, &Networks);
    ok(hr == S_OK, "GetNetworks returned 0x%lx\n", hr);

    TestService();

    while (Networks && IEnumNetworks_Next(Networks, 1, &Network, &Fetched) == S_OK && Fetched)
    {
        TestDates(Network);
        INetwork_Release(Network);
        Count++;
    }
    if (!Count)
        skip("no connected network\n");

    if (Networks)
        IEnumNetworks_Release(Networks);
    INetworkListManager_Release(Manager);
    CoUninitialize();
}
