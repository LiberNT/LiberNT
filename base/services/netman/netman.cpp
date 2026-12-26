/*
 * PROJECT:     LiberNT Network Connections Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Service entry point
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "netman.h"

class CNetmanModule : public CComModule
{
};

BEGIN_OBJECT_MAP(ObjectMap)
    OBJECT_ENTRY(CLSID_ConnectionManager, CNetConnectionManager)
END_OBJECT_MAP()

static CNetmanModule Module;
static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;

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
HRESULT
RunService()
{
    CComPtr<IUnknown> Factory;
    DWORD Cookie;
    HRESULT hr;

    hr = Module.GetClassObject(CLSID_ConnectionManager, IID_IUnknown, reinterpret_cast<void **>(&Factory));
    if (SUCCEEDED(hr))
        hr = CoRegisterClassObject(CLSID_ConnectionManager, Factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &Cookie);
    if (FAILED(hr))
    {
        DPRINT1("The connection manager was not registered, 0x%lx\n", hr);
        return hr;
    }

    ReportStatus(SERVICE_RUNNING, ERROR_SUCCESS);
    WaitForSingleObject(StopEvent, INFINITE);
    CoRevokeClassObject(Cookie);
    return S_OK;
}

extern "C"
VOID
WINAPI
ServiceMain(
    _In_ DWORD ArgCount,
    _In_ PWSTR *Args)
{
    HRESULT hr;

    StatusHandle = RegisterServiceCtrlHandlerExW(L"netman", ControlHandler, NULL);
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
        hr = RunService();
        CoUninitialize();
    }

    CloseHandle(StopEvent);
    StopEvent = NULL;
    ReportStatus(SERVICE_STOPPED, SUCCEEDED(hr) ? ERROR_SUCCESS : HRESULT_CODE(hr));
}

extern "C"
BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ PVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Instance);
        Module.Init(ObjectMap, Instance, NULL);
    }
    return TRUE;
}
