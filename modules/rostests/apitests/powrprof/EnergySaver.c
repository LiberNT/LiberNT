/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Energy saver turns on below its battery threshold on battery power
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <powrprof.h>
#include <powersetting.h>

static volatile LONG Mode = -1;
static volatile LONG Status = -1, Legacy = -1;

static const GUID Subgroup = {0xDE830923, 0xA562, 0x41AF, {0xA0, 0x86, 0xE3, 0xA2, 0xC6, 0xBA, 0xD2, 0xDA}};
static const GUID Threshold = {0xE69653CA, 0xCF7F, 0x4F05, {0xAA, 0x73, 0xCB, 0x83, 0x3F, 0xA9, 0x0A, 0xD4}};
static const GUID Policy = {0x5c5bb349, 0xad29, 0x4ee2, {0x9d, 0x0b, 0x2b, 0x25, 0x27, 0x0f, 0x7a, 0x81}};
static const GUID Brightness = {0x13D09884, 0xF74E, 0x474A, {0xA8, 0x52, 0xB6, 0xBD, 0xE8, 0xAD, 0x03, 0xA8}};
static const GUID StatusSetting = {0x550e8400, 0xe29b, 0x41d4, {0xa7, 0x16, 0x44, 0x66, 0x55, 0x44, 0x00, 0x00}};
static const GUID LegacySetting = {0xe00958c0, 0xc213, 0x4ace, {0xac, 0x77, 0xfe, 0xcc, 0xed, 0x2e, 0xee, 0xa5}};

static const struct
{
    GUID Plan;
    DWORD Values[3][2];
} Defaults[] =
{
    {{0x381b4222, 0xf694, 0x41f0, {0x96, 0x85, 0xff, 0x5b, 0xb2, 0x60, 0xdf, 0x2e}}, {{0, 30}, {0, 1}, {70, 70}}},
    {{0xa1841308, 0x3541, 0x4fab, {0xbc, 0x81, 0xf7, 0x15, 0x56, 0xf2, 0x0b, 0x4a}}, {{0, 0}, {0, 0}, {100, 100}}},
    {{0x8c5e7fda, 0xe8bf, 0x4a96, {0x9a, 0x85, 0xa6, 0xe2, 0x3a, 0x8c, 0x63, 0x5c}}, {{0, 0}, {0, 0}, {100, 100}}},
};

static ULONG CALLBACK SettingChanged(PVOID Context, ULONG Type, PVOID Setting)
{
    POWERBROADCAST_SETTING *Value = Setting;

    if (Type == PBT_POWERSETTINGCHANGE && Value && Value->DataLength >= sizeof(DWORD))
        InterlockedExchange(Context ? &Legacy : &Status, *(PLONG)Value->Data);
    return 0;
}

static VOID WINAPI ModeChanged(EFFECTIVE_POWER_MODE NewMode, VOID *Context)
{
    UNREFERENCED_PARAMETER(Context);
    InterlockedExchange(&Mode, (LONG)NewMode);
}

START_TEST(EnergySaver)
{
    const GUID *Settings[3] = {&Threshold, &Policy, &Brightness};
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS StatusParameters = {SettingChanged, NULL}, LegacyParameters = {SettingChanged, (PVOID)1};
    HPOWERNOTIFY StatusHandle = NULL, LegacyHandle = NULL;
    SYSTEM_POWER_STATUS PowerStatus;
    GUID *Active = NULL;
    VOID *ModeHandle = NULL;
    DWORD Ac, Dc, Limit = 0;
    ULONG Plan, Setting;
    BOOL Engaged;

    for (Plan = 0; Plan < _countof(Defaults); Plan++)
    {
        for (Setting = 0; Setting < _countof(Settings); Setting++)
        {
            Ac = Dc = MAXDWORD;
            ok_long(PowerReadACValueIndex(NULL, &Defaults[Plan].Plan, &Subgroup, Settings[Setting], &Ac), ERROR_SUCCESS);
            ok_long(PowerReadDCValueIndex(NULL, &Defaults[Plan].Plan, &Subgroup, Settings[Setting], &Dc), ERROR_SUCCESS);
            ok(Ac == Defaults[Plan].Values[Setting][0] && Dc == Defaults[Plan].Values[Setting][1],
               "plan %lu setting %lu: AC %lu DC %lu\n", Plan, Setting, Ac, Dc);
        }
    }

    ok(GetSystemPowerStatus(&PowerStatus), "GetSystemPowerStatus failed: %lu\n", GetLastError());
    if ((PowerStatus.BatteryFlag & BATTERY_FLAG_NO_BATTERY) || PowerStatus.BatteryLifePercent > 100)
    {
        skip("No system battery\n");
        return;
    }
    if (PowerGetActiveScheme(NULL, &Active) == ERROR_SUCCESS)
    {
        PowerReadDCValueIndex(NULL, Active, &Subgroup, &Threshold, &Limit);
        LocalFree(Active);
    }
    Engaged = PowerStatus.ACLineStatus == AC_LINE_OFFLINE && Limit != 0 && PowerStatus.BatteryLifePercent <= Limit;

    ok_long(PowerSettingRegisterNotification(&StatusSetting, DEVICE_NOTIFY_CALLBACK, &StatusParameters, &StatusHandle), ERROR_SUCCESS);
    ok_long(PowerSettingRegisterNotification(&LegacySetting, DEVICE_NOTIFY_CALLBACK, &LegacyParameters, &LegacyHandle), ERROR_SUCCESS);
    ok_long(PowerRegisterForEffectivePowerModeNotifications(EFFECTIVE_POWER_MODE_V2, ModeChanged, NULL, &ModeHandle), S_OK);
    Sleep(3000);
    ok(GetSystemPowerStatus(&PowerStatus), "GetSystemPowerStatus failed: %lu\n", GetLastError());
    trace("AC %u, battery %u%%, threshold %lu: saver %u, status %ld, legacy %ld, mode %ld\n", PowerStatus.ACLineStatus,
          PowerStatus.BatteryLifePercent, Limit, PowerStatus.SystemStatusFlag, Status, Legacy, Mode);

    /* The kernel decides energy saver; user mode is not yet told about it */
    todo_ros_if(Engaged) ok_long(PowerStatus.SystemStatusFlag, Engaged ? 1 : 0);
    todo_ros ok_long(Status, Engaged ? 2 : 0);
    todo_ros ok_long(Legacy, Engaged ? 1 : 0);
    todo_ros_if(Engaged) ok(Engaged ? Mode == EffectivePowerModeBatterySaver : Mode != EffectivePowerModeBatterySaver,
                            "effective power mode %ld\n", Mode);

    if (ModeHandle)
        PowerUnregisterFromEffectivePowerModeNotifications(ModeHandle);
    if (StatusHandle)
        PowerSettingUnregisterNotification(StatusHandle);
    if (LegacyHandle)
        PowerSettingUnregisterNotification(LegacyHandle);
}
