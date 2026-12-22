/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The service asks to be told of a stop and of nothing else: a sleep leaves its connections alone
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <string.h>
#define main ServiceMainFunction
#include "base/services/smbc/service.c"
#undef main
#include <hostcheck.h>

static SERVICE_STATUS Told;
static int Stops, Helpers;

BOOL WINAPI SetServiceStatus(SERVICE_STATUS_HANDLE Handle, LPSERVICE_STATUS Status)
{
    HOST_CHECK(Handle == g_StatusHandle);
    Told = *Status;
    return TRUE;
}

BOOL WINAPI SetEvent(HANDLE Event)
{
    HOST_CHECK(Event == g_StopEvent);
    Stops++;
    return TRUE;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Context,
                           DWORD Flags, LPDWORD Id)
{
    HOST_CHECK(Start == SmbcStopHelper && Context == NULL);
    Helpers++;
    return (HANDLE)3;
}

BOOL WINAPI CloseHandle(HANDLE Object)
{
    HOST_CHECK(Object == (HANDLE)3);
    return TRUE;
}

int main(void)
{
    static const DWORD Others[] = { SERVICE_START_PENDING, SERVICE_STOP_PENDING, SERVICE_STOPPED };
    size_t Index;

    g_StatusHandle = (SERVICE_STATUS_HANDLE)1;
    g_StopEvent = (HANDLE)2;

    HOST_CHECK(ReportStatus(SERVICE_RUNNING, NO_ERROR, 0));
    HOST_CHECK(Told.dwCurrentState == SERVICE_RUNNING);
    HOST_CHECK_MSG(Told.dwControlsAccepted == SERVICE_ACCEPT_STOP, "accepts %#lx", (unsigned long)Told.dwControlsAccepted);
    for (Index = 0; Index < RTL_NUMBER_OF(Others); Index++)
    {
        HOST_CHECK(ReportStatus(Others[Index], NO_ERROR, 0));
        HOST_CHECK(Told.dwCurrentState == Others[Index] && Told.dwControlsAccepted == 0);
    }

    HOST_CHECK(ServiceCtrlHandler(SERVICE_CONTROL_INTERROGATE, 0, NULL, NULL) == NO_ERROR);
    HOST_CHECK(Stops == 0 && Helpers == 0);
    HOST_CHECK(ServiceCtrlHandler(SERVICE_CONTROL_STOP, 0, NULL, NULL) == NO_ERROR);
    HOST_CHECK(Stops == 1 && Helpers == 1);
    return HOST_CHECK_DONE();
}
