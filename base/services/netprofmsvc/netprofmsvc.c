/*
 * PROJECT:     LiberNT Network List Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Service entry point and the class that starts the service on demand
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "netprofmsvc.h"
#include <libernt/netlist.h>

static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;

static
HRESULT
WINAPI
ListUnknown_QueryInterface(
    IUnknown *This,
    REFIID Iid,
    void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown))
        return E_NOINTERFACE;
    *Object = This;
    return S_OK;
}

static
ULONG
WINAPI
ListUnknown_AddRef(
    IUnknown *This)
{
    return 2;
}

static
ULONG
WINAPI
ListUnknown_Release(
    IUnknown *This)
{
    return 1;
}

static IUnknownVtbl ListUnknownVtbl =
{
    ListUnknown_QueryInterface,
    ListUnknown_AddRef,
    ListUnknown_Release
};

/* TODO: serve INetworkListManager from here; netprofm.dll still builds the list inside each client */
static IUnknown ListUnknown = { &ListUnknownVtbl };

static
HRESULT
WINAPI
ListFactory_QueryInterface(
    IClassFactory *This,
    REFIID Iid,
    void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IClassFactory))
        return E_NOINTERFACE;
    *Object = This;
    return S_OK;
}

static
ULONG
WINAPI
ListFactory_AddRef(
    IClassFactory *This)
{
    return 2;
}

static
ULONG
WINAPI
ListFactory_Release(
    IClassFactory *This)
{
    return 1;
}

static
HRESULT
WINAPI
ListFactory_CreateInstance(
    IClassFactory *This,
    IUnknown *Outer,
    REFIID Iid,
    void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    return IUnknown_QueryInterface(&ListUnknown, Iid, Object);
}

static
HRESULT
WINAPI
ListFactory_LockServer(
    IClassFactory *This,
    BOOL Lock)
{
    return S_OK;
}

static IClassFactoryVtbl ListFactoryVtbl =
{
    ListFactory_QueryInterface,
    ListFactory_AddRef,
    ListFactory_Release,
    ListFactory_CreateInstance,
    ListFactory_LockServer
};

static IClassFactory ListFactory = { &ListFactoryVtbl };

static
VOID
ReportStatus(
    _In_ DWORD State,
    _In_ DWORD Error)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_SHARE_PROCESS, State, 0, Error };

    if (State == SERVICE_RUNNING)
        Status.dwControlsAccepted = SERVICE_ACCEPT_STOP;
    else if (State != SERVICE_STOPPED)
        Status.dwWaitHint = 5000;
    if (!SetServiceStatus(StatusHandle, &Status))
        DPRINT1("SetServiceStatus(%lu) failed with %lu\n", State, GetLastError());
}

static
DWORD
WINAPI
ControlHandler(
    _In_ DWORD Control,
    _In_ DWORD EventType,
    _In_ PVOID EventData,
    _In_ PVOID Context)
{
    switch (Control)
    {
        case SERVICE_CONTROL_STOP:
            ReportStatus(SERVICE_STOP_PENDING, ERROR_SUCCESS);
            SetEvent(StopEvent);
            return NO_ERROR;

        case SERVICE_CONTROL_INTERROGATE:
            return NO_ERROR;

        default:
            return ERROR_CALL_NOT_IMPLEMENTED;
    }
}

static
DWORD
RunService(VOID)
{
    DWORD Error, Cookie;
    HRESULT hr;

    Error = ProfileStartWatch();
    if (Error != ERROR_SUCCESS)
        return Error;

    ReportStatus(SERVICE_RUNNING, ERROR_SUCCESS);
    hr = CoRegisterClassObject(&CLSID_NetworkListService, (IUnknown *)&ListFactory, CLSCTX_LOCAL_SERVER,
                               REGCLS_MULTIPLEUSE, &Cookie);
    if (SUCCEEDED(hr))
    {
        WaitForSingleObject(StopEvent, INFINITE);
        CoRevokeClassObject(Cookie);
    }
    else
    {
        DPRINT1("CoRegisterClassObject failed with 0x%lx\n", hr);
    }

    ProfileStopWatch();
    return SUCCEEDED(hr) ? ERROR_SUCCESS : HRESULT_CODE(hr);
}

VOID
WINAPI
ServiceMain(
    _In_ DWORD ArgCount,
    _In_ PWSTR *Args)
{
    DWORD Error;
    HRESULT hr;

    StatusHandle = RegisterServiceCtrlHandlerExW(L"netprofm", ControlHandler, NULL);
    if (!StatusHandle)
    {
        DPRINT1("RegisterServiceCtrlHandlerExW failed with %lu\n", GetLastError());
        return;
    }

    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!StopEvent)
    {
        ReportStatus(SERVICE_STOPPED, GetLastError());
        return;
    }
    ReportStatus(SERVICE_START_PENDING, ERROR_SUCCESS);

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr))
    {
        Error = RunService();
        CoUninitialize();
    }
    else
    {
        Error = HRESULT_CODE(hr);
    }

    CloseHandle(StopEvent);
    StopEvent = NULL;
    ReportStatus(SERVICE_STOPPED, Error);
}
