/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the activation of a COM class that a service serves
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <wine/test.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winsvc.h>
#include <sddl.h>
#include <objbase.h>
#include <stdio.h>

#define TEST_SERVICE L"LntComServiceTest"
#define TEST_CLASS   L"{3D3A7A1C-52B5-4C0B-9C5E-6B1B0E7A4D21}"
#define CLASS_KEY    L"SOFTWARE\\Classes\\CLSID\\" TEST_CLASS
#define APPID_KEY    L"SOFTWARE\\Classes\\AppID\\" TEST_CLASS

static const CLSID CLSID_TestService = { 0x3d3a7a1c, 0x52b5, 0x4c0b, { 0x9c, 0x5e, 0x6b, 0x1b, 0x0e, 0x7a, 0x4d, 0x21 } };

static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory))
    {
        *ppv = iface;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Factory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI Factory_Release(IClassFactory *iface)
{
    return 1;
}

static HRESULT WINAPI Factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **ppv)
{
    *ppv = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *iface, BOOL lock)
{
    return S_OK;
}

static IClassFactoryVtbl FactoryVtbl =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_CreateInstance,
    Factory_LockServer
};

static IClassFactory Factory = { &FactoryVtbl };

static void ReportState(DWORD State, DWORD Error)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS };

    Status.dwCurrentState = State;
    Status.dwControlsAccepted = (State == SERVICE_RUNNING) ? SERVICE_ACCEPT_STOP : 0;
    Status.dwWin32ExitCode = Error;
    Status.dwWaitHint = (State == SERVICE_START_PENDING) ? 30000 : 0;
    SetServiceStatus(StatusHandle, &Status);
}

static DWORD WINAPI ServiceHandler(DWORD Control, DWORD EventType, void *EventData, void *Context)
{
    if (Control == SERVICE_CONTROL_STOP)
        SetEvent(StopEvent);
    return NO_ERROR;
}

static void WINAPI ServiceMain(DWORD Argc, WCHAR **Argv)
{
    DWORD Cookie;
    HRESULT hr;

    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    StatusHandle = RegisterServiceCtrlHandlerExW(TEST_SERVICE, ServiceHandler, NULL);
    ReportState(SERVICE_START_PENDING, NO_ERROR);

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr))
        hr = CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IDENTIFY, NULL, EOAC_NONE, NULL);
    if (SUCCEEDED(hr))
        hr = CoRegisterClassObject(&CLSID_TestService, (IUnknown *)&Factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &Cookie);
    if (SUCCEEDED(hr))
    {
        ReportState(SERVICE_RUNNING, NO_ERROR);
        WaitForSingleObject(StopEvent, INFINITE);
        CoRevokeClassObject(Cookie);
    }
    ReportState(SERVICE_STOPPED, hr);
}

static void SetLaunchPermission(const WCHAR *Sddl)
{
    PSECURITY_DESCRIPTOR Descriptor;
    ULONG Size;
    BOOL Ret;
    HKEY Key;
    LONG Error;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, APPID_KEY, 0, KEY_SET_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "RegOpenKeyExW failed with error %ld\n", Error);
    Ret = ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, &Descriptor, &Size);
    ok(Ret, "ConvertStringSecurityDescriptorToSecurityDescriptorW failed with error %lu\n", GetLastError());
    if (Ret)
    {
        Error = RegSetValueExW(Key, L"LaunchPermission", 0, REG_BINARY, (BYTE *)Descriptor, Size);
        ok(Error == ERROR_SUCCESS, "RegSetValueExW failed with error %ld\n", Error);
        LocalFree(Descriptor);
    }
    RegCloseKey(Key);
}

static void StopTestService(SC_HANDLE Service)
{
    SERVICE_STATUS_PROCESS Info;
    SERVICE_STATUS Status;
    HANDLE Process;
    DWORD Size;

    if (!QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (BYTE *)&Info, sizeof(Info), &Size) || !Info.dwProcessId)
        return;
    Process = OpenProcess(SYNCHRONIZE, FALSE, Info.dwProcessId);
    ok(Process != NULL, "OpenProcess failed with error %lu\n", GetLastError());
    ok(ControlService(Service, SERVICE_CONTROL_STOP, &Status), "ControlService failed with error %lu\n", GetLastError());
    if (Process)
    {
        WaitForSingleObject(Process, INFINITE);
        CloseHandle(Process);
    }
}

static void CheckActivation(SC_HANDLE Service, const char *Name, HRESULT Expected)
{
    IClassFactory *ClassFactory = NULL;
    SERVICE_STATUS Status = { 0 };
    DWORD State = (Expected == S_OK) ? SERVICE_RUNNING : SERVICE_STOPPED;
    HRESULT hr;

    winetest_push_context("%s", Name);
    hr = CoGetClassObject(&CLSID_TestService, CLSCTX_LOCAL_SERVER, NULL, &IID_IClassFactory, (void **)&ClassFactory);
    ok(hr == Expected, "CoGetClassObject returned %#lx, expected %#lx\n", hr, Expected);
    ok(QueryServiceStatus(Service, &Status), "QueryServiceStatus failed with error %lu\n", GetLastError());
    ok(Status.dwCurrentState == State, "The service is in state %lu, expected %lu\n", Status.dwCurrentState, State);
    if (ClassFactory)
        IClassFactory_Release(ClassFactory);
    StopTestService(Service);
    winetest_pop_context();
}

static void SetKeyValue(const WCHAR *Path, const WCHAR *Name, const WCHAR *Value)
{
    LONG Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Path, Name, REG_SZ, Value, (lstrlenW(Value) + 1) * sizeof(WCHAR));
    ok(Error == ERROR_SUCCESS, "Setting %ls in %ls failed with error %ld\n", Name, Path, Error);
}

START_TEST(ServiceActivation)
{
    static const SERVICE_TABLE_ENTRYW Table[] = { { (WCHAR *)TEST_SERVICE, ServiceMain }, { NULL, NULL } };
    WCHAR FileName[MAX_PATH], CommandLine[MAX_PATH + 64];
    SC_HANDLE Manager, Service;
    char **Argv;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 3 && !strcmp(Argv[2], "service"))
    {
        StartServiceCtrlDispatcherW(Table);
        return;
    }

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    if (!Manager)
    {
        skip("The test needs an administrator, error %lu\n", GetLastError());
        return;
    }

    GetModuleFileNameW(NULL, FileName, ARRAY_SIZE(FileName));
    swprintf(CommandLine, ARRAY_SIZE(CommandLine), L"\"%ls\" ServiceActivation service", FileName);
    Service = CreateServiceW(Manager, TEST_SERVICE, TEST_SERVICE, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, CommandLine, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW failed with error %lu\n", GetLastError());
    if (!Service)
    {
        CloseServiceHandle(Manager);
        return;
    }

    SetKeyValue(CLASS_KEY, L"AppID", TEST_CLASS);
    SetKeyValue(APPID_KEY, L"LocalService", TEST_SERVICE);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    CheckActivation(Service, "default permission", S_OK);

    SetLaunchPermission(L"O:BAG:BAD:(A;;0x1f;;;LS)");
    CheckActivation(Service, "another account", E_ACCESSDENIED);

    SetLaunchPermission(L"O:BAG:BAD:(A;;0x1;;;BA)(A;;0x1;;;SY)");
    CheckActivation(Service, "execute only", S_OK);

    SetLaunchPermission(L"O:BAG:BAD:(A;;0x15;;;BA)(A;;0x15;;;SY)");
    CheckActivation(Service, "remote only", E_ACCESSDENIED);

    SetLaunchPermission(L"O:BAG:BAD:(A;;0xb;;;BA)(A;;0xb;;;SY)");
    CheckActivation(Service, "local only", S_OK);

    ok(ChangeServiceConfigW(Service, SERVICE_NO_CHANGE, SERVICE_DISABLED, SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL),
       "ChangeServiceConfigW failed with error %lu\n", GetLastError());
    CheckActivation(Service, "disabled service", HRESULT_FROM_WIN32(ERROR_SERVICE_DISABLED));

    CoUninitialize();
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, CLASS_KEY);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, APPID_KEY);
    ok(DeleteService(Service), "DeleteService failed with error %lu\n", GetLastError());
    CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
}
