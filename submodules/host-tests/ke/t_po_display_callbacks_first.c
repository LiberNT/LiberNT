/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The drivers have been told of a display change before win32k hears of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <ntoskrnl.h>
#include "ntos/po/standby.c"
#include "ntos/po/podevice.c"
#include <hostrt.h>

static ULONG Untold, Told, HeardByWin32k;

static NTSTATUS NTAPI DisplayEvent(PWIN32_POWEREVENT_PARAMETERS Parameters);
PKWIN32_POWEREVENT_CALLOUT PopEventCallout = DisplayEvent;

BOOLEAN NTAPI PopLockConsoleOnWake(VOID) { return FALSE; }
ULONG NTAPI PopGetVideoTimeout(VOID) { return 0; }
VOID NTAPI PopLeaveConsoleSession(PVOID Session, PKAPC_STATE ApcState) { }

BOOLEAN NTAPI PopEnterConsoleSession(PVOID *Session, PKAPC_STATE ApcState)
{
    *Session = NULL;
    return TRUE;
}

NTSTATUS NTAPI PoRegisterPowerSettingCallback(PDEVICE_OBJECT DeviceObject, LPCGUID Guid, PPOWER_SETTING_CALLBACK Callback, PVOID Context, PVOID *Handle)
{
    return STATUS_SUCCESS;
}

/* The callbacks for a value run later, on a worker */
NTSTATUS NTAPI PopSetPowerSettingValue(LPCGUID Guid, SYSTEM_POWER_CONDITION Condition, PVOID Value, ULONG Length)
{
    Untold++;
    return STATUS_SUCCESS;
}

VOID NTAPI PopWaitForSettingCalls(VOID)
{
    Told += Untold;
    Untold = 0;
}

static VOID Win32kHears(VOID)
{
    HeardByWin32k++;
    HOST_CHECK_MSG(Told != 0 && Untold == 0, "win32k hears of the change before the drivers: %u values told, %u not", (unsigned)Told, (unsigned)Untold);
}

static NTSTATUS NTAPI DisplayEvent(PWIN32_POWEREVENT_PARAMETERS Parameters)
{
    HOST_CHECK(Parameters->EventNumber == PsW32DisplayState);
    Win32kHears();
    return STATUS_SUCCESS;
}

VOID PopSleepCallWin32(POWERSTATETASK Task, POWER_ACTION SystemAction, SYSTEM_POWER_STATE SystemState, ULONG Flags)
{
    HOST_CHECK(Task == PowerState_MonitorOff);
    Win32kHears();
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &PopDisplayLock && Timeout == NULL && PopDisplayLock.OwnerThread == NULL);
    PopDisplayLock.OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &PopDisplayLock && Mutex->OwnerThread == KeGetCurrentThread());
    Mutex->OwnerThread = NULL;
    return 0;
}

static VOID Change(MONITOR_DISPLAY_STATE State)
{
    Untold = Told = HeardByWin32k = 0;
    PopRequestDisplayState(State);
    HostRunWorkItems();
    HOST_CHECK(PopDisplayState == State && HeardByWin32k == 1);
}

int main(void)
{
    PopInitializeDevicePower();
    PopInitializeStandby();
    for (PopAoAc = FALSE; ; PopAoAc = TRUE)
    {
        Change(PowerMonitorOff);
        Change(PowerMonitorOn);
        if (PopAoAc)
            break;
    }
    return HOST_CHECK_DONE();
}
