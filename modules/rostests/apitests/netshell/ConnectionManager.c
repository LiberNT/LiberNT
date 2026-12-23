/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the network connection manager that the Network Connections service provides
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <winreg.h>
#include <winsvc.h>
#include <objbase.h>
#include <initguid.h>
#include <netcon.h>

#define MAX_CONNECTIONS 16
#define ELEVATION_REQUIRED HRESULT_FROM_WIN32(ERROR_ELEVATION_REQUIRED)
#define NULL_REF_POINTER HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER)

DEFINE_GUID(CLSID_TestManager, 0xBA126AD1, 0x2166, 0x11D1, 0xB1, 0xD0, 0x00, 0x80, 0x5F, 0xC1, 0x27, 0x0E);
DEFINE_GUID(CLSID_TestLan, 0xBA126ADB, 0x2166, 0x11D1, 0xB1, 0xD0, 0x00, 0x80, 0x5F, 0xC1, 0x27, 0x0E);
DEFINE_GUID(CLSID_TestLanUi, 0x7007ACC5, 0x3202, 0x11D1, 0xAA, 0xD2, 0x00, 0x80, 0x5F, 0xC1, 0x27, 0x0E);
DEFINE_GUID(IID_TestManager, 0xC08956A2, 0x1CD3, 0x11D1, 0xB1, 0xC5, 0x00, 0x80, 0x5F, 0xC1, 0x27, 0x0E);
DEFINE_GUID(IID_TestEnum, 0xC08956A0, 0x1CD3, 0x11D1, 0xB1, 0xC5, 0x00, 0x80, 0x5F, 0xC1, 0x27, 0x0E);

typedef VOID (WINAPI *FREE_PROPERTIES)(NETCON_PROPERTIES *);

static FREE_PROPERTIES FreeProperties;

static BOOL IsElevated(void)
{
    SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_NT_AUTHORITY };
    BOOL Member = FALSE;
    PSID Admins;

    if (!AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                  0, 0, 0, 0, 0, 0, &Admins))
    {
        return FALSE;
    }
    if (!CheckTokenMembership(NULL, Admins, &Member))
        Member = FALSE;
    FreeSid(Admins);
    return Member;
}

static void TestRegistration(void)
{
    static const WCHAR ClassKey[] = L"SOFTWARE\\Classes\\CLSID\\{BA126AD1-2166-11D1-B1D0-00805FC1270E}";
    static const WCHAR AppKey[] = L"SOFTWARE\\Classes\\AppID\\{27AF75ED-20D9-11D1-B1CE-00805FC1270E}";
    WCHAR Value[64];
    DWORD Size;
    HKEY Key;
    LONG Error;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, ClassKey, 0, KEY_READ | KEY_WOW64_64KEY, &Key);
    ok(Error == ERROR_SUCCESS, "The class key gave error %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Size = sizeof(Value);
        Error = RegGetValueW(Key, NULL, L"AppID", RRF_RT_REG_SZ, NULL, Value, &Size);
        ok(Error == ERROR_SUCCESS, "AppID gave error %ld\n", Error);
        if (Error == ERROR_SUCCESS)
            ok(!_wcsicmp(Value, L"{27AF75ED-20D9-11D1-B1CE-00805FC1270E}"), "AppID is %ls\n", Value);
        RegCloseKey(Key);
    }

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, AppKey, 0, KEY_READ | KEY_WOW64_64KEY, &Key);
    ok(Error == ERROR_SUCCESS, "The application key gave error %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Size = sizeof(Value);
        Error = RegGetValueW(Key, NULL, L"LocalService", RRF_RT_REG_SZ, NULL, Value, &Size);
        ok(Error == ERROR_SUCCESS, "LocalService gave error %ld\n", Error);
        if (Error == ERROR_SUCCESS)
            ok(!_wcsicmp(Value, L"netman"), "LocalService is %ls\n", Value);
        RegCloseKey(Key);
    }
}

static void TestService(void)
{
    union
    {
        QUERY_SERVICE_CONFIGW Config;
        BYTE Buffer[8192];
    } Query;
    SC_HANDLE Manager, Service;
    SERVICE_STATUS Status;
    DWORD Size;
    BOOL Ret;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    ok(Manager != NULL, "OpenSCManagerW failed with %lu\n", GetLastError());
    if (!Manager)
        return;

    Service = OpenServiceW(Manager, L"netman", SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS);
    ok(Service != NULL, "OpenServiceW failed with %lu\n", GetLastError());
    if (Service)
    {
        Ret = QueryServiceConfigW(Service, &Query.Config, sizeof(Query), &Size);
        ok(Ret, "QueryServiceConfigW failed with %lu\n", GetLastError());
        if (Ret)
        {
            ok(Query.Config.dwStartType == SERVICE_DEMAND_START, "start type %lu\n", Query.Config.dwStartType);
            ok(Query.Config.dwServiceType == SERVICE_WIN32_SHARE_PROCESS, "type 0x%lx\n", Query.Config.dwServiceType);
            ok(wcsstr(Query.Config.lpBinaryPathName, L"svchost.exe -k LocalSystemNetworkRestricted") != NULL,
               "path %ls\n", Query.Config.lpBinaryPathName);
        }
        memset(&Status, 0, sizeof(Status));
        Ret = QueryServiceStatus(Service, &Status);
        ok(Ret, "QueryServiceStatus failed with %lu\n", GetLastError());
        ok(Status.dwCurrentState == SERVICE_RUNNING || Status.dwCurrentState == SERVICE_START_PENDING,
           "state %lu while a manager is in use\n", Status.dwCurrentState);
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
}

static void TestProperties(INetConnection *Connection)
{
    static const DWORD Expected = NCCF_ALL_USERS | NCCF_ALLOW_RENAME | NCCF_HOMENET_CAPABLE;
    static const WCHAR Network[] =
        L"SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\";
    WCHAR Path[200], Name[256];
    NETCON_PROPERTIES *Properties = NULL;
    INetConnection *Copy = NULL;
    BOOL Elevated = IsElevated();
    DWORD Size = sizeof(Name);
    CLSID Class;
    HRESULT hr;
    LONG Error;

    hr = INetConnection_GetProperties(Connection, &Properties);
    ok(hr == S_OK, "GetProperties returned 0x%lx\n", hr);
    if (hr != S_OK || !Properties)
        return;

    ok(IsEqualGUID(&Properties->clsidThisObject, &CLSID_TestLan), "clsidThisObject is %s\n",
       wine_dbgstr_guid(&Properties->clsidThisObject));
    ok(IsEqualGUID(&Properties->clsidUiObject, &CLSID_TestLanUi), "clsidUiObject is %s\n",
       wine_dbgstr_guid(&Properties->clsidUiObject));
    ok((Properties->dwCharacter & Expected) == Expected, "dwCharacter is 0x%lx\n", Properties->dwCharacter);
    ok(Properties->pszwName != NULL, "no name\n");
    ok(Properties->pszwDeviceName != NULL, "no device name\n");

    memset(&Class, 0, sizeof(Class));
    hr = INetConnection_GetUiObjectClassId(Connection, &Class);
    ok(hr == S_OK, "GetUiObjectClassId returned 0x%lx\n", hr);
    ok(IsEqualGUID(&Class, &CLSID_TestLanUi), "the interface class is %s\n", wine_dbgstr_guid(&Class));

    hr = INetConnection_Duplicate(Connection, L"LiberNT test", &Copy);
    ok(hr == E_NOTIMPL, "Duplicate returned 0x%lx\n", hr);

    if (Properties->pszwName)
    {
        wcscpy(Path, Network);
        StringFromGUID2(&Properties->guidId, Path + wcslen(Path), 39);
        wcscat(Path, L"\\Connection");
        Error = RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"Name", RRF_RT_REG_SZ, NULL, Name, &Size);
        if (Error == ERROR_SUCCESS)
            ok(!wcscmp(Properties->pszwName, Name), "the name is %ls, expected %ls\n", Properties->pszwName, Name);

        hr = INetConnection_Rename(Connection, Properties->pszwName);
        ok(hr == ELEVATION_REQUIRED, "Rename without impersonation returned 0x%lx\n", hr);

        hr = CoSetProxyBlanket((IUnknown *)Connection, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL,
                               RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
        ok(hr == S_OK, "CoSetProxyBlanket returned 0x%lx\n", hr);

        hr = INetConnection_Rename(Connection, Properties->pszwName);
        ok(hr == (Elevated ? S_OK : ELEVATION_REQUIRED), "Rename returned 0x%lx\n", hr);
        hr = INetConnection_Rename(Connection, L"a\\b");
        ok(hr == (Elevated ? E_INVALIDARG : ELEVATION_REQUIRED), "Rename to a bad name returned 0x%lx\n", hr);
        hr = INetConnection_Rename(Connection, L"");
        ok(hr == (Elevated ? E_INVALIDARG : ELEVATION_REQUIRED), "Rename to an empty name returned 0x%lx\n", hr);
        hr = INetConnection_Rename(Connection, NULL);
        ok(hr == NULL_REF_POINTER, "Rename to no name returned 0x%lx\n", hr);
    }

    if (!Elevated)
    {
        hr = INetConnection_Connect(Connection);
        ok(hr == ELEVATION_REQUIRED, "Connect returned 0x%lx\n", hr);
        hr = INetConnection_Delete(Connection);
        ok(hr == ELEVATION_REQUIRED, "Delete returned 0x%lx\n", hr);
    }
    FreeProperties(Properties);
}

static void TestPosition(IEnumNetConnection *Enum, ULONG Total)
{
    INetConnection *Connection = NULL;
    IEnumNetConnection *Clone = NULL;
    ULONG Fetched = 0xdead;
    HRESULT hr;

    hr = IEnumNetConnection_Reset(Enum);
    ok(hr == S_OK, "Reset returned 0x%lx\n", hr);
    hr = IEnumNetConnection_Skip(Enum, 0);
    ok(hr == S_OK, "Skip 0 returned 0x%lx\n", hr);
    hr = IEnumNetConnection_Skip(Enum, Total);
    ok(hr == S_OK, "Skip to the end returned 0x%lx\n", hr);
    hr = IEnumNetConnection_Skip(Enum, 1);
    ok(hr == S_FALSE, "Skip at the end returned 0x%lx\n", hr);

    hr = IEnumNetConnection_Next(Enum, 1, &Connection, &Fetched);
    ok(hr == S_FALSE, "Next at the end returned 0x%lx\n", hr);
    ok(Fetched == 0, "Next at the end fetched %lu\n", Fetched);
    ok(Connection == NULL, "Next at the end gave a connection\n");

    hr = IEnumNetConnection_Clone(Enum, &Clone);
    ok(hr == S_OK && Clone, "Clone returned 0x%lx\n", hr);
    if (hr == S_OK && Clone)
    {
        hr = IEnumNetConnection_Reset(Clone);
        ok(hr == S_OK, "Reset of the clone returned 0x%lx\n", hr);
        hr = IEnumNetConnection_Skip(Clone, Total);
        ok(hr == S_OK, "The clone has less than %lu connections, 0x%lx\n", Total, hr);
        IEnumNetConnection_Release(Clone);
    }

    hr = IEnumNetConnection_Skip(Enum, 1);
    ok(hr == S_FALSE, "The clone moved its source, 0x%lx\n", hr);
    IEnumNetConnection_Reset(Enum);
    hr = IEnumNetConnection_Skip(Enum, Total + 1);
    ok(hr == S_FALSE, "Skip past the end returned 0x%lx\n", hr);
    IEnumNetConnection_Reset(Enum);
}

static void TestEnumerators(IEnumNetConnection *Enum, IEnumNetConnection *Other)
{
    INetConnection *Connections[MAX_CONNECTIONS] = { NULL }, *Connection = NULL;
    INetConnectionManager *Manager = NULL;
    ULONG Total = 0xdead, Fetched = 0xdead, i;
    HRESULT hr;

    ok(Enum != Other, "both calls gave the same enumerator\n");
    hr = IEnumNetConnection_QueryInterface(Enum, &IID_TestManager, (void **)&Manager);
    ok(hr == E_NOINTERFACE, "The enumerator answered 0x%lx for the manager\n", hr);

    hr = IEnumNetConnection_Next(Enum, MAX_CONNECTIONS, Connections, &Total);
    ok(hr == S_FALSE, "Next returned 0x%lx\n", hr);
    ok(Total < MAX_CONNECTIONS, "Next fetched %lu\n", Total);
    if (hr != S_FALSE || Total >= MAX_CONNECTIONS)
        return;

    hr = IEnumNetConnection_Next(Enum, 0, &Connection, &Fetched);
    ok(hr == S_OK, "Next 0 returned 0x%lx\n", hr);
    ok(Fetched == 0, "Next 0 fetched %lu\n", Fetched);
    hr = IEnumNetConnection_Next(Enum, 1, NULL, &Fetched);
    ok(hr == NULL_REF_POINTER, "Next without a result returned 0x%lx\n", hr);

    if (Total)
    {
        hr = IEnumNetConnection_Next(Other, 1, &Connection, &Fetched);
        ok(hr == S_OK, "Next of the other enumerator returned 0x%lx\n", hr);
        ok(Fetched == 1, "Next of the other enumerator fetched %lu\n", Fetched);
        if (hr == S_OK && Connection)
            INetConnection_Release(Connection);
    }
    else
    {
        skip("There is no network connection\n");
    }

    TestPosition(Enum, Total);
    for (i = 0; i < Total; i++)
    {
        winetest_push_context("connection %lu", i);
        TestProperties(Connections[i]);
        winetest_pop_context();
        INetConnection_Release(Connections[i]);
    }
}

static void TestManager(void)
{
    INetConnectionManager *Manager = NULL;
    IEnumNetConnection *Enum = NULL, *Other = NULL;
    IUnknown *Unknown = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_TestManager, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Unknown);
    ok(hr == REGDB_E_CLASSNOTREG, "CoCreateInstance in process returned 0x%lx\n", hr);
    if (hr == S_OK && Unknown)
        IUnknown_Release(Unknown);

    hr = CoCreateInstance(&CLSID_TestManager, NULL, CLSCTX_ALL, &IID_TestManager, (void **)&Manager);
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    if (hr != S_OK || !Manager)
        return;

    TestService();

    hr = INetConnectionManager_QueryInterface(Manager, &IID_TestEnum, (void **)&Enum);
    ok(hr == E_NOINTERFACE, "The manager answered 0x%lx for the enumerator\n", hr);
    hr = INetConnectionManager_EnumConnections(Manager, NCME_DEFAULT, NULL);
    ok(hr == NULL_REF_POINTER, "EnumConnections without a result returned 0x%lx\n", hr);

    Enum = NULL;
    hr = INetConnectionManager_EnumConnections(Manager, NCME_DEFAULT, &Enum);
    ok(hr == S_OK && Enum, "EnumConnections returned 0x%lx\n", hr);
    hr = INetConnectionManager_EnumConnections(Manager, NCME_HIDDEN, &Other);
    ok(hr == S_OK && Other, "EnumConnections with the hidden ones returned 0x%lx\n", hr);
    if (Enum && Other)
        TestEnumerators(Enum, Other);
    if (Other)
        IEnumNetConnection_Release(Other);
    if (Enum)
        IEnumNetConnection_Release(Enum);
    INetConnectionManager_Release(Manager);
}

static BOOL FindConnection(INetConnectionManager *Manager, const GUID *Id, NETCON_STATUS *Status)
{
    NETCON_PROPERTIES *Properties;
    IEnumNetConnection *Enum = NULL;
    INetConnection *Connection;
    BOOL Found = FALSE;
    ULONG Fetched;
    HRESULT hr;

    hr = INetConnectionManager_EnumConnections(Manager, NCME_DEFAULT, &Enum);
    ok(hr == S_OK, "EnumConnections returned 0x%lx\n", hr);
    if (hr != S_OK)
        return FALSE;

    while (!Found && IEnumNetConnection_Next(Enum, 1, &Connection, &Fetched) == S_OK)
    {
        Properties = NULL;
        if (INetConnection_GetProperties(Connection, &Properties) == S_OK && Properties)
        {
            Found = IsEqualGUID(&Properties->guidId, Id);
            *Status = Properties->Status;
            FreeProperties(Properties);
        }
        INetConnection_Release(Connection);
    }
    IEnumNetConnection_Release(Enum);
    return Found;
}

static void TestState(INetConnectionManager *Manager, INetConnection *Connection, const GUID *Id, BOOL Enabled)
{
    NETCON_PROPERTIES *Properties = NULL;
    NETCON_STATUS Status = NCS_CONNECTING;
    HRESULT hr;

    hr = INetConnection_GetProperties(Connection, &Properties);
    ok(hr == S_OK, "GetProperties returned 0x%lx\n", hr);
    if (hr == S_OK && Properties)
    {
        Status = Properties->Status;
        if (Enabled)
            ok(Status == NCS_CONNECTED || Status == NCS_MEDIA_DISCONNECTED, "the status is %d\n", Status);
        else
            ok(Status == NCS_DISCONNECTED, "the status is %d\n", Status);
        FreeProperties(Properties);
    }

    Status = NCS_CONNECTING;
    ok(FindConnection(Manager, Id, &Status), "the connection is not in the list\n");
    if (Enabled)
        ok(Status == NCS_CONNECTED || Status == NCS_MEDIA_DISCONNECTED, "the status in the list is %d\n", Status);
    else
        ok(Status == NCS_DISCONNECTED, "the status in the list is %d\n", Status);
}

static void TestDisable(INetConnectionManager *Manager)
{
    NETCON_PROPERTIES *Properties = NULL;
    IEnumNetConnection *Enum = NULL;
    INetConnection *Connection = NULL;
    ULONG Fetched;
    HRESULT hr;

    hr = INetConnectionManager_EnumConnections(Manager, NCME_DEFAULT, &Enum);
    ok(hr == S_OK, "EnumConnections returned 0x%lx\n", hr);
    if (hr != S_OK)
        return;
    hr = IEnumNetConnection_Next(Enum, 1, &Connection, &Fetched);
    IEnumNetConnection_Release(Enum);
    if (hr != S_OK)
    {
        skip("There is no network connection\n");
        return;
    }

    hr = INetConnection_GetProperties(Connection, &Properties);
    ok(hr == S_OK, "GetProperties returned 0x%lx\n", hr);
    if (hr == S_OK && Properties)
    {
        if (Properties->Status == NCS_CONNECTED || Properties->Status == NCS_MEDIA_DISCONNECTED)
        {
            hr = CoSetProxyBlanket((IUnknown *)Connection, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL,
                                   RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
            ok(hr == S_OK, "CoSetProxyBlanket returned 0x%lx\n", hr);

            hr = INetConnection_Disconnect(Connection);
            ok(hr == S_OK, "Disconnect returned 0x%lx\n", hr);
            TestState(Manager, Connection, &Properties->guidId, FALSE);
            hr = INetConnection_Rename(Connection, Properties->pszwName);
            ok(hr == S_OK, "Rename of a disabled connection returned 0x%lx\n", hr);
            hr = INetConnection_Connect(Connection);
            ok(hr == S_OK, "Connect returned 0x%lx\n", hr);
            TestState(Manager, Connection, &Properties->guidId, TRUE);
        }
        else
        {
            skip("The first connection has status %d\n", Properties->Status);
        }
        FreeProperties(Properties);
    }
    INetConnection_Release(Connection);
}

START_TEST(DisabledConnection)
{
    INetConnectionManager *Manager = NULL;
    HRESULT hr;

    if (!IsElevated())
    {
        skip("Only an administrator can disable a connection\n");
        return;
    }

    FreeProperties = (FREE_PROPERTIES)GetProcAddress(LoadLibraryW(L"netshell.dll"), "NcFreeNetconProperties");
    ok(FreeProperties != NULL, "NcFreeNetconProperties is missing\n");
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    if (hr != S_OK)
        return;

    hr = CoCreateInstance(&CLSID_TestManager, NULL, CLSCTX_ALL, &IID_TestManager, (void **)&Manager);
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    if (hr == S_OK && Manager)
    {
        if (FreeProperties)
            TestDisable(Manager);
        INetConnectionManager_Release(Manager);
    }
    CoUninitialize();
}

START_TEST(ConnectionManager)
{
    HRESULT hr;

    FreeProperties = (FREE_PROPERTIES)GetProcAddress(LoadLibraryW(L"netshell.dll"), "NcFreeNetconProperties");
    ok(FreeProperties != NULL, "NcFreeNetconProperties is missing\n");
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    if (FreeProperties && hr == S_OK)
    {
        TestRegistration();
        TestManager();
    }
    if (hr == S_OK)
        CoUninitialize();
}
