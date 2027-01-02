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
static UCHAR OnlySession;

BOOLEAN NTAPI PsWin32CalloutsEstablished(VOID) { return TRUE; }
ULONG NTAPI MmGetSessionIdEx(PEPROCESS Process) { return 1; }
PVOID NTAPI MmGetNextSession(PVOID Session) { return Session == NULL ? &OnlySession : NULL; }
NTSTATUS NTAPI MmAttachSession(PVOID Session, PKAPC_STATE ApcState) { return STATUS_SUCCESS; }
VOID NTAPI MmDetachSession(PVOID Session, PKAPC_STATE ApcState) { }

BOOLEAN NTAPI PopLockConsoleOnWake(VOID) { return FALSE; }
ULONG NTAPI PopGetVideoTimeout(VOID) { return 0; }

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

NTSTATUS NTAPI PsInvokeWin32Callout(W32_CALLOUT_OPERATION Operation, PVOID Parameters)
{
    PW32_POWER_EVENT_CALLOUT Power = Parameters;

    HOST_CHECK(Operation == W32CalloutPowerEvent && *Power->Header.SessionId == 1);
    if (PopAoAc && PopDisplayState == PowerMonitorOff)
        HOST_CHECK(Power->Event == W32_POWER_TASK && Power->Argument == W32_POWER_TASK_DISPLAY_OFF);
    else
        HOST_CHECK(Power->Event == W32_POWER_EVENT && Power->Argument == W32_POWER_EVENT_DISPLAY_STATE && Power->Code == PopDisplayState);
    Win32kHears();
    return STATUS_SUCCESS;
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
