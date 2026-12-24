/*
 * PROJECT:     LiberNT Audio Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs one audio service inside svchost
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "audioservice.h"

static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;

static VOID
ReportState(DWORD State, DWORD Error)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_SHARE_PROCESS, State };

    Status.dwWin32ExitCode = Error;
    if (State == SERVICE_RUNNING)
        Status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SESSIONCHANGE | SERVICE_ACCEPT_POWEREVENT;
    if (State == SERVICE_START_PENDING || State == SERVICE_STOP_PENDING)
        Status.dwWaitHint = 30000;

    SetServiceStatus(StatusHandle, &Status);
}

static DWORD WINAPI
HandleControl(DWORD Control, DWORD EventType, PVOID EventData, PVOID Context)
{
    switch (Control)
    {
        case SERVICE_CONTROL_STOP:
            ReportState(SERVICE_STOP_PENDING, NO_ERROR);
            SetEvent(StopEvent);
            return NO_ERROR;

        case SERVICE_CONTROL_SESSIONCHANGE:
        case SERVICE_CONTROL_POWEREVENT:
            AudioServiceUpdate();
            return NO_ERROR;

        case SERVICE_CONTROL_INTERROGATE:
            return NO_ERROR;
    }

    return ERROR_CALL_NOT_IMPLEMENTED;
}

VOID WINAPI
ServiceMain(DWORD ArgumentCount, PWSTR *Arguments)
{
    DWORD Error;

    StatusHandle = RegisterServiceCtrlHandlerExW(AudioServiceName, HandleControl, NULL);
    if (!StatusHandle)
        return;

    ReportState(SERVICE_START_PENDING, NO_ERROR);

    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!StopEvent)
    {
        ReportState(SERVICE_STOPPED, GetLastError());
        return;
    }

    Error = AudioServiceStart();
    if (Error == NO_ERROR)
    {
        ReportState(SERVICE_RUNNING, NO_ERROR);
        WaitForSingleObject(StopEvent, INFINITE);
        AudioServiceStop();
    }

    /* The host may unload this module as soon as the service has stopped */
    CloseHandle(StopEvent);
    StopEvent = NULL;
    ReportState(SERVICE_STOPPED, Error);
}

VOID WINAPI
SvchostPushServiceGlobals(PVOID Globals)
{
}
