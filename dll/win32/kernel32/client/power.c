/*
 *
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/power.c
 * PURPOSE:         Power Management Functions
 * PROGRAMMER:      Dmitry Chapyshev <dmitry@reactos.org>
 *
 * UPDATE HISTORY:
 *                  01/15/2009 Created
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <k32.h>
#include <ndk/pofuncs.h>

#define NDEBUG
#include <debug.h>

static const GUID BasepPowerSavingStatus = {0xe00958c0, 0xc213, 0x4ace, {0xac, 0x77, 0xfe, 0xcc, 0xed, 0x2e, 0xee, 0xa5}};

/* TODO: device wake-up, wake-up latency and message indicator requests have no driver support */

static BOOL
BasepPowerResult(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

BOOL
WINAPI
GetSystemPowerStatus(LPSYSTEM_POWER_STATUS PowerStatus)
{
    SYSTEM_BATTERY_STATE Battery;
    ULONG Record[16];
    NTSTATUS Status;

    Status = NtPowerInformation(SystemBatteryState, NULL, 0, &Battery, sizeof(Battery));
    if (!NT_SUCCESS(Status))
        return BasepPowerResult(Status);

    PowerStatus->ACLineStatus = Battery.AcOnLine ? AC_LINE_ONLINE : AC_LINE_OFFLINE;
    PowerStatus->BatteryFlag = BATTERY_FLAG_NO_BATTERY;
    PowerStatus->BatteryLifePercent = BATTERY_PERCENTAGE_UNKNOWN;
    PowerStatus->SystemStatusFlag = 0;
    PowerStatus->BatteryLifeTime = BATTERY_LIFE_UNKNOWN;
    PowerStatus->BatteryFullLifeTime = BATTERY_LIFE_UNKNOWN;

    if (Battery.BatteryPresent)
    {
        ULONG Percent = 0;

        if (Battery.MaxCapacity)
            Percent = (ULONG)min(((ULONG64)Battery.RemainingCapacity * 100 + Battery.MaxCapacity / 2) / Battery.MaxCapacity, 100);
        PowerStatus->BatteryLifePercent = (BYTE)Percent;
        PowerStatus->BatteryFlag = (Battery.Charging ? BATTERY_FLAG_CHARGING : 0) |
                                   (Percent > 66 ? BATTERY_FLAG_HIGH : 0) |
                                   (Percent < 33 ? BATTERY_FLAG_LOW : 0) |
                                   (Percent < 5 ? BATTERY_FLAG_CRITICAL : 0);
        if (!Battery.AcOnLine && Battery.EstimatedTime)
            PowerStatus->BatteryLifeTime = Battery.EstimatedTime;
    }

    /* The record of a setting holds the length of its value at offset 8 and the value at 12 */
    Status = NtPowerInformation(GetPowerSettingValue, (PVOID)&BasepPowerSavingStatus, sizeof(BasepPowerSavingStatus),
                                Record, sizeof(Record));
    if (NT_SUCCESS(Status) && Record[2] == sizeof(ULONG) && Record[3])
        PowerStatus->SystemStatusFlag = SYSTEM_STATUS_FLAG_POWER_SAVING_ON;
    return TRUE;
}

BOOL
WINAPI
SetSystemPowerState(BOOL fSuspend, BOOL fForce)
{
    return BasepPowerResult(NtInitiatePowerAction(fSuspend ? PowerActionSleep : PowerActionHibernate,
                                                  fSuspend ? PowerSystemSleeping1 : PowerSystemHibernate,
                                                  fForce ? 0 : POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_UI_ALLOWED,
                                                  FALSE));
}

BOOL
WINAPI
GetDevicePowerState(HANDLE hDevice, BOOL *pfOn)
{
    DEVICE_POWER_STATE State;
    NTSTATUS Status = NtGetDevicePowerState(hDevice, &State);

    if (NT_SUCCESS(Status))
        *pfOn = State == PowerDeviceD0 || State == PowerDeviceUnspecified;
    return BasepPowerResult(Status);
}

BOOL
WINAPI
IsSystemResumeAutomatic(VOID)
{
    return NtIsSystemResumeAutomatic();
}

BOOL
WINAPI
RequestDeviceWakeup(HANDLE hDevice)
{
    UNREFERENCED_PARAMETER(hDevice);
    return BasepPowerResult(STATUS_NOT_IMPLEMENTED);
}

BOOL
WINAPI
CancelDeviceWakeupRequest(HANDLE hDevice)
{
    UNREFERENCED_PARAMETER(hDevice);
    return BasepPowerResult(STATUS_NOT_IMPLEMENTED);
}

BOOL
WINAPI
RequestWakeupLatency(LATENCY_TIME latency)
{
    UNREFERENCED_PARAMETER(latency);
    return BasepPowerResult(STATUS_NOT_IMPLEMENTED);
}

BOOL
WINAPI
SetMessageWaitingIndicator(HANDLE hMsgIndicator, ULONG ulMsgCount)
{
    UNREFERENCED_PARAMETER(hMsgIndicator);
    UNREFERENCED_PARAMETER(ulMsgCount);
    return BasepPowerResult(STATUS_NOT_IMPLEMENTED);
}

EXECUTION_STATE
WINAPI
SetThreadExecutionState(EXECUTION_STATE esFlags)
{
    EXECUTION_STATE Previous;

    return BasepPowerResult(NtSetThreadExecutionState(esFlags, &Previous)) ? Previous : 0;
}

typedef struct _BASE_POWER_REQUEST_ACTION
{
    HANDLE PowerRequestHandle;
    POWER_REQUEST_TYPE RequestType;
    ULONG SetAction;
    PVOID Reserved;
} BASE_POWER_REQUEST_ACTION, *PBASE_POWER_REQUEST_ACTION;

typedef struct _BASE_COUNTED_REASON_CONTEXT
{
    ULONG Version;
    ULONG Flags;
    union
    {
        struct
        {
            UNICODE_STRING ResourceFileName;
            USHORT ResourceReasonId;
            ULONG StringCount;
            PUNICODE_STRING ReasonStrings;
        };
        UNICODE_STRING SimpleString;
    };
} BASE_COUNTED_REASON_CONTEXT, *PBASE_COUNTED_REASON_CONTEXT;

HANDLE
WINAPI
PowerCreateRequest(
    _In_opt_ PREASON_CONTEXT Context)
{
    BASE_COUNTED_REASON_CONTEXT CountedContext;
    PUNICODE_STRING ReasonStrings = NULL;
    WCHAR ModulePath[MAX_PATH];
    HANDLE Handle;
    NTSTATUS Status;
    ULONG i;

    RtlZeroMemory(&CountedContext, sizeof(CountedContext));
    CountedContext.Version = POWER_REQUEST_CONTEXT_VERSION;

    if (!Context)
    {
        CountedContext.Flags = DIAGNOSTIC_REASON_NOT_SPECIFIED;
    }
    else if (Context->Version != POWER_REQUEST_CONTEXT_VERSION)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    else if (Context->Flags == POWER_REQUEST_CONTEXT_SIMPLE_STRING)
    {
        if (!Context->Reason.SimpleReasonString || !*Context->Reason.SimpleReasonString)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return INVALID_HANDLE_VALUE;
        }
        CountedContext.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
        RtlInitUnicodeString(&CountedContext.SimpleString, Context->Reason.SimpleReasonString);
    }
    else if (Context->Flags == POWER_REQUEST_CONTEXT_DETAILED_STRING)
    {
        if (!GetModuleFileNameW(Context->Reason.Detailed.LocalizedReasonModule, ModulePath, ARRAYSIZE(ModulePath))) return INVALID_HANDLE_VALUE;
        if (Context->Reason.Detailed.ReasonStringCount > MAXULONG / sizeof(*ReasonStrings))
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return INVALID_HANDLE_VALUE;
        }

        CountedContext.Flags = POWER_REQUEST_CONTEXT_DETAILED_STRING;
        RtlInitUnicodeString(&CountedContext.ResourceFileName, ModulePath);
        CountedContext.ResourceReasonId = (USHORT)Context->Reason.Detailed.LocalizedReasonId;
        CountedContext.StringCount = Context->Reason.Detailed.ReasonStringCount;
        if (CountedContext.StringCount)
        {
            ReasonStrings = RtlAllocateHeap(RtlGetProcessHeap(), 0, CountedContext.StringCount * sizeof(*ReasonStrings));
            if (!ReasonStrings)
            {
                SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                return INVALID_HANDLE_VALUE;
            }

            for (i = 0; i < CountedContext.StringCount; i++) RtlInitUnicodeString(&ReasonStrings[i], Context->Reason.Detailed.ReasonStrings[i]);
            CountedContext.ReasonStrings = ReasonStrings;
        }
    }
    else
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }

    Status = NtPowerInformation(PowerRequestCreate, &CountedContext, sizeof(CountedContext), &Handle, sizeof(Handle));
    if (ReasonStrings) RtlFreeHeap(RtlGetProcessHeap(), 0, ReasonStrings);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }

    if (Context && Context->Flags == POWER_REQUEST_CONTEXT_DETAILED_STRING) SetLastError(ERROR_SUCCESS);
    return Handle;
}

static BOOL
BasepChangePowerRequest(
    _In_ HANDLE Request,
    _In_ POWER_REQUEST_TYPE Type,
    _In_ BOOLEAN Set)
{
    BASE_POWER_REQUEST_ACTION Action = { Request, Type, Set, NULL };

    return BasepPowerResult(NtPowerInformation(PowerRequestAction, &Action, sizeof(Action), NULL, 0));
}

BOOL
WINAPI
PowerSetRequest(
    _In_ HANDLE PowerRequest,
    _In_ POWER_REQUEST_TYPE RequestType)
{
    return BasepChangePowerRequest(PowerRequest, RequestType, TRUE);
}

BOOL
WINAPI
PowerClearRequest(
    _In_ HANDLE PowerRequest,
    _In_ POWER_REQUEST_TYPE RequestType)
{
    return BasepChangePowerRequest(PowerRequest, RequestType, FALSE);
}

/* EOF */
