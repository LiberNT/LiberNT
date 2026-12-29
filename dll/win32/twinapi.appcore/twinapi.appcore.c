/*
 * PROJECT:     LiberNT twinapi.appcore.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     App state change notifications
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <appnotify.h>

struct _APPSTATE_REGISTRATION
{
    PAPPSTATE_CHANGE_ROUTINE Routine;
    PVOID Context;
};

ULONG NTAPI RegisterAppStateChangeNotification(_In_ PAPPSTATE_CHANGE_ROUTINE Routine, _In_opt_ PVOID Context, _Out_ PAPPSTATE_REGISTRATION *Registration)
{
    PAPPSTATE_REGISTRATION State = HeapAlloc(GetProcessHeap(), 0, sizeof(*State));

    if (!State)
        return ERROR_NOT_ENOUGH_MEMORY;
    /* TODO: call the routine when a packaged app is suspended or resumed */
    State->Routine = Routine;
    State->Context = Context;
    *Registration = State;
    return ERROR_SUCCESS;
}

VOID NTAPI UnregisterAppStateChangeNotification(_Inout_ PAPPSTATE_REGISTRATION Registration)
{
    Registration->Routine = NULL;
    HeapFree(GetProcessHeap(), 0, Registration);
}

/* Windows 11 accepts any arguments here and leaves the registration alone in a desktop program */
ULONG NTAPI RegisterAppConstrainedChangeNotification(_In_ PAPPCONSTRAIN_CHANGE_ROUTINE Routine, _In_opt_ PVOID Context, _Out_ PAPPCONSTRAIN_REGISTRATION *Registration)
{
    UNREFERENCED_PARAMETER(Routine);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Registration);
    return ERROR_SUCCESS;
}

VOID NTAPI UnregisterAppConstrainedChangeNotification(_Inout_ PAPPCONSTRAIN_REGISTRATION Registration)
{
    UNREFERENCED_PARAMETER(Registration);
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}
