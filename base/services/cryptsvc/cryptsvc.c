/*
 * PROJECT:     LiberNT Cryptographic Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cryptographic Services service entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winsvc.h>
#include <svc.h>

#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>

static SERVICE_STATUS_HANDLE CryptStatusHandle;
static SERVICE_STATUS CryptStatus;

static
VOID
CryptReportStatus(
    _In_ DWORD State)
{
    ASSERT(CryptStatusHandle != NULL);

    CryptStatus.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    CryptStatus.dwCurrentState = State;
    CryptStatus.dwControlsAccepted =
        (State == SERVICE_RUNNING) ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN | SERVICE_ACCEPT_SESSIONCHANGE : 0;
    CryptStatus.dwWin32ExitCode = ERROR_SUCCESS;
    CryptStatus.dwServiceSpecificExitCode = 0;
    CryptStatus.dwCheckPoint = 0;
    CryptStatus.dwWaitHint = 0;
    SetServiceStatus(CryptStatusHandle, &CryptStatus);
}

static
DWORD
WINAPI
CryptControlHandler(
    _In_ DWORD Control,
    _In_ DWORD EventType,
    _In_opt_ PVOID EventData,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(EventType);
    UNREFERENCED_PARAMETER(EventData);
    UNREFERENCED_PARAMETER(Context);

    switch (Control)
    {
        case SERVICE_CONTROL_STOP:
        case SERVICE_CONTROL_SHUTDOWN:
            CryptReportStatus(SERVICE_STOPPED);
            return ERROR_SUCCESS;

        case SERVICE_CONTROL_SESSIONCHANGE:
            return ERROR_SUCCESS;

        case SERVICE_CONTROL_INTERROGATE:
            SetServiceStatus(CryptStatusHandle, &CryptStatus);
            return ERROR_SUCCESS;

        default:
            return ERROR_CALL_NOT_IMPLEMENTED;
    }
}

VOID
WINAPI
SvchostPushServiceGlobals(
    _In_ PSVCHOST_GLOBAL_DATA Globals)
{
    UNREFERENCED_PARAMETER(Globals);
}

VOID
WINAPI
CryptServiceMain(
    _In_ DWORD ArgCount,
    _In_ LPWSTR *ArgVector)
{
    UNREFERENCED_PARAMETER(ArgCount);
    UNREFERENCED_PARAMETER(ArgVector);

    CryptStatusHandle = RegisterServiceCtrlHandlerExW(L"CryptSvc", CryptControlHandler, NULL);
    if (CryptStatusHandle == NULL)
        return;

    /* TODO: Serve the catalog database, protected root store and key isolation RPC interfaces */
    CryptReportStatus(SERVICE_RUNNING);
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ PVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);

    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}
