/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     SystemPowerInformation buffer contract and returned state
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <winreg.h>
#include <ndk/umtypes.h>
#include <ndk/extypes.h>
#include <ndk/potypes.h>
#include <powrprof.h>

static void CheckWakeTimer(void)
{
    typedef NTSTATUS (NTAPI *SET_TIMER)(HANDLE, PLARGE_INTEGER, PTIMERAPCROUTINE, PVOID, BOOLEAN, LONG, PBOOLEAN);
    typedef NTSTATUS (NTAPI *QUERY_TIMER)(HANDLE, TIMER_INFORMATION_CLASS, PVOID, ULONG, PULONG);
    QUERY_TIMER Query = (QUERY_TIMER)(PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryTimer");
    TIMER_BASIC_INFORMATION Info = {0};
    SET_TIMER SetTimer = (SET_TIMER)(PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtSetTimer");
    SYSTEM_POWER_CAPABILITIES Caps = {0};
    REASON_CONTEXT Reason = {0};
    LARGE_INTEGER Due;
    HANDLE Timer;
    NTSTATUS Status;
    DWORD Error, Expected;
    BOOL Result;
    ULONG Wake;

    Status = CallNtPowerInformation(SystemPowerCapabilities, NULL, 0, &Caps, sizeof(Caps));
    ok_ntstatus(Status, STATUS_SUCCESS);
    trace("WakeAlarmPresent=%u RtcWake=%u S1-4=%u%u%u%u\n", Caps.WakeAlarmPresent, Caps.RtcWake, Caps.SystemS1, Caps.SystemS2, Caps.SystemS3, Caps.SystemS4);
    ok(SetTimer != NULL, "NtSetTimer missing\n");
    ok(Query != NULL, "NtQueryTimer missing\n");
    ok(Caps.RtcWake <= PowerSystemHibernate, "Invalid RTC state %u\n", Caps.RtcWake);
    ok(Caps.WakeAlarmPresent <= TRUE, "Invalid alarm flag %u\n", Caps.WakeAlarmPresent);
    if (!SetTimer || !Query)
        return;
    Timer = CreateWaitableTimerW(NULL, TRUE, NULL);
    ok(Timer != NULL, "CreateWaitableTimer failed %lu\n", GetLastError());
    if (!Timer)
        return;

    Reason.Version = POWER_REQUEST_CONTEXT_VERSION;
    Reason.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
    Reason.Reason.SimpleReasonString = L"Wake timer";
    Due.QuadPart = -3600LL * 10000000;
    for (Wake = 0; Wake <= 1; ++Wake)
    {
        Expected = Wake && !Caps.WakeAlarmPresent && Caps.RtcWake == PowerSystemUnspecified ? ERROR_NOT_SUPPORTED : ERROR_SUCCESS;
        SetLastError(0xdeadbeef);
        Status = SetTimer(Timer, &Due, NULL, NULL, (BOOLEAN)Wake, 0, NULL);
        Error = GetLastError();
        ok_ntstatus(Status, Expected == ERROR_SUCCESS ? STATUS_SUCCESS : STATUS_TIMER_RESUME_IGNORED);
        ok_hex(Error, 0xdeadbeef);
        Status = Query(Timer, TimerBasicInformation, &Info, sizeof(Info), NULL);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok(!Info.SignalState && Info.TimeRemaining.QuadPart > 0, "Timer not armed, state %u, remaining %I64d\n",
           Info.SignalState, Info.TimeRemaining.QuadPart);
        ok(CancelWaitableTimer(Timer), "Native cancel failed\n");

        SetLastError(0xdeadbeef);
        Result = SetWaitableTimer(Timer, &Due, 0, NULL, NULL, Wake);
        Error = GetLastError();
        ok(Result, "SetWaitableTimer failed for wake %lu, error %lu\n", Wake, Error);
        ok_long(Error, Expected);
        ok(CancelWaitableTimer(Timer), "Cancel failed\n");

        SetLastError(0xdeadbeef);
        Result = SetWaitableTimerEx(Timer, &Due, 0, NULL, NULL, Wake ? &Reason : NULL, 0);
        Error = GetLastError();
        ok(Result, "SetWaitableTimerEx failed for wake %lu, error %lu\n", Wake, Error);
        ok_long(Error, Expected);
        ok(CancelWaitableTimer(Timer), "Ex cancel failed\n");
    }
    CloseHandle(Timer);
}

START_TEST(SystemPowerInformation)
{
    struct
    {
        SYSTEM_POWER_INFORMATION Information;
        ULONG Guard;
    } Buffer;
    ULONG Input = 0;
    NTSTATUS Status;

    CheckWakeTimer();
    memset(&Buffer, 0xcc, sizeof(Buffer));
    Status = CallNtPowerInformation(SystemPowerInformation, NULL, 0,
                                   &Buffer, sizeof(Buffer));
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(Buffer.Information.MaxIdlenessAllowed <= 100, "Idle threshold %lu\n", Buffer.Information.MaxIdlenessAllowed);
        ok(Buffer.Information.Idleness <= 100, "Idleness %lu\n", Buffer.Information.Idleness);
        ok(Buffer.Information.CoolingMode <= 2, "Cooling mode %u\n", Buffer.Information.CoolingMode);
    }
    ok_hex(Buffer.Guard, 0xcccccccc);

    memset(&Buffer, 0xcc, sizeof(Buffer));
    Status = CallNtPowerInformation(SystemPowerInformation, NULL, 0,
                                   &Buffer, sizeof(Buffer.Information) - 1);
    ok_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok_hex(Buffer.Information.MaxIdlenessAllowed, 0xcccccccc);
    ok_hex(Buffer.Guard, 0xcccccccc);

    /* A zero input length selects a query even with a non-NULL input pointer. */
    Status = CallNtPowerInformation(SystemPowerInformation, &Input, 0,
                                   &Buffer, sizeof(Buffer.Information));
    ok_hex(Status, STATUS_SUCCESS);
    Status = CallNtPowerInformation(SystemPowerInformation, NULL, 0, NULL, sizeof(Buffer.Information));
    ok_hex(Status, STATUS_INVALID_PARAMETER);
    Status = CallNtPowerInformation(SystemPowerInformation, NULL, 0, &Buffer, 0);
    ok_hex(Status, STATUS_INVALID_PARAMETER);
}
