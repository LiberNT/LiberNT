/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Local Session Manager reports and handles neither a stop nor a shutdown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsvc.h>
#include <stdio.h>

static HANDLE StopEvent;
static SERVICE_STATUS Reported;
static unsigned Checks, Failures, Reports;

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%d: %s\n", __LINE__, #e); } } while (0)

BOOL WINAPI SetEvent(HANDLE Event) { return Event == StopEvent; }

BOOL WINAPI SetServiceStatus(SERVICE_STATUS_HANDLE Handle, LPSERVICE_STATUS NewStatus)
{
    Reported = *NewStatus;
    Reports++;
    return TRUE;
}

#include "lsm_controls_code.h"

int main(void)
{
    static const DWORD States[] = { SERVICE_START_PENDING, SERVICE_RUNNING, SERVICE_STOPPED };
    static const DWORD Refused[] = { SERVICE_CONTROL_STOP, SERVICE_CONTROL_SHUTDOWN, SERVICE_CONTROL_PAUSE,
                                     SERVICE_CONTROL_CONTINUE };
    unsigned i;

    for (i = 0; i < ARRAYSIZE(States); i++)
    {
        SetState(States[i], NO_ERROR);
        CHECK(Reported.dwCurrentState == States[i]);
        CHECK(Reported.dwControlsAccepted == 0);
    }

    for (i = 0; i < ARRAYSIZE(Refused); i++)
    {
        SetState(SERVICE_RUNNING, NO_ERROR);
        Reports = 0;
        CHECK(Control(Refused[i], 0, NULL, NULL) == ERROR_CALL_NOT_IMPLEMENTED);
        CHECK(Reports == 0 && Status.dwCurrentState == SERVICE_RUNNING);
    }

    SetState(SERVICE_RUNNING, NO_ERROR);
    Reports = 0;
    CHECK(Control(SERVICE_CONTROL_INTERROGATE, 0, NULL, NULL) == NO_ERROR);
    CHECK(Reports == 1 && Reported.dwCurrentState == SERVICE_RUNNING);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
