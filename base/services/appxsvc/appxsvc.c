/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Service entry points
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsvc.h"
#include <winsvc.h>
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>

static SERVICE_STATUS_HANDLE StatusHandle;
static SERVICE_STATUS ServiceStatus;

static
VOID
ReportStatus(
    _In_ DWORD State,
    _In_ DWORD ExitCode)
{
    assert(StatusHandle != NULL);
    ServiceStatus.dwServiceType = SERVICE_WIN32_SHARE_PROCESS;
    ServiceStatus.dwCurrentState = State;
    ServiceStatus.dwControlsAccepted = State == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    ServiceStatus.dwWin32ExitCode = ExitCode;
    ServiceStatus.dwWaitHint = State == SERVICE_START_PENDING || State == SERVICE_STOP_PENDING ? 10000 : 0;
    SetServiceStatus(StatusHandle, &ServiceStatus);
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
    UNREFERENCED_PARAMETER(EventType);
    UNREFERENCED_PARAMETER(EventData);
    UNREFERENCED_PARAMETER(Context);

    switch (Control)
    {
        case SERVICE_CONTROL_STOP:
        case SERVICE_CONTROL_SHUTDOWN:
            ReportStatus(SERVICE_STOP_PENDING, ERROR_SUCCESS);
            /* Waits for the deployment that is running */
            AppxStopRpcServer();
            ReportStatus(SERVICE_STOPPED, ERROR_SUCCESS);
            return ERROR_SUCCESS;

        case SERVICE_CONTROL_INTERROGATE:
            return ERROR_SUCCESS;

        default:
            return ERROR_CALL_NOT_IMPLEMENTED;
    }
}

VOID
WINAPI
ServiceMain(
    _In_ DWORD ArgumentCount,
    _In_ PWSTR *Arguments)
{
    DWORD Error;

    UNREFERENCED_PARAMETER(ArgumentCount);
    UNREFERENCED_PARAMETER(Arguments);

    StatusHandle = RegisterServiceCtrlHandlerExW(L"AppXSvc", ControlHandler, NULL);
    if (!StatusHandle)
        return;
    ReportStatus(SERVICE_START_PENDING, ERROR_SUCCESS);

    Error = AppxIndexCreate();
    if (Error == ERROR_SUCCESS)
        Error = AppxIndexRecover();
    /* No deployment runs yet, so nothing in the folder for deleted packages is in use. The files are deleted in the background. */
    AppxStageSweep();
    if (Error == ERROR_SUCCESS)
        Error = AppxStartRpcServer();
    if (Error != ERROR_SUCCESS)
        DbgPrint("AppXSvc: the service did not start, error %lu\n", Error);
    ReportStatus(Error == ERROR_SUCCESS ? SERVICE_RUNNING : SERVICE_STOPPED, Error);
}
