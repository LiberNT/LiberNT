/*
 * Copyright (C) 2005 Benjamin Cutler
 * Copyright (C) 2008 Dmitry Chapyshev
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */


#include <stdarg.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winuser.h>
#define NTOS_MODE_USER
#include <ndk/pofuncs.h>
#include <ndk/rtlfuncs.h>
#include <ndk/setypes.h>
#include <powersetting.h>
#include <powrprof.h>
#include <rpc.h>
#include <wine/debug.h>
#include <wine/unicode.h>

WINE_DEFAULT_DEBUG_CHANNEL(powrprof);


static const WCHAR szPowerCfgSubKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Controls Folder\\PowerCfg";
static const WCHAR szUserPowerConfigSubKey[] =
    L"Control Panel\\PowerCfg";
static const WCHAR szCurrentPowerPolicies[] =
    L"CurrentPowerPolicy";
static const WCHAR szPolicies[] = L"Policies";
static const WCHAR szName[] = L"Name";
static const WCHAR szDescription[] = L"Description";
static const WCHAR szDiskMax[] = L"DiskSpindownMax";
static const WCHAR szDiskMin[] = L"DiskSpindownMin";
static const WCHAR szLastID[] = L"LastID";

static UINT g_LastID = (UINT)-1;
BOOLEAN WINAPI WritePwrPolicy(PUINT puiID, PPOWER_POLICY pPowerPolicy);
static BOOLEAN POWRPROF_GetUserPowerPolicy(LPWSTR szNum, PUSER_POWER_POLICY puserPwrPolicy, DWORD cchName, LPWSTR szName, DWORD cchDesc, LPWSTR szDesc);
static BOOLEAN POWRPROF_GetMachinePowerPolicy(LPWSTR szNum, PMACHINE_POWER_POLICY pmachinePwrPolicy);
static HANDLE PPRegSemaphore = NULL;

#ifdef __LIBERNT__
static const GUID PowrProfVideoSubgroup = { 0x7516B95F, 0xF776, 0x4464, { 0x8C, 0x53, 0x06, 0x16, 0x7F, 0x40, 0xCC, 0x99 } };
static const GUID PowrProfAcDcPowerSource = { 0x5D3E9A59, 0xE9D5, 0x4B00, { 0xA6, 0xBD, 0xFF, 0x34, 0xFF, 0x51, 0x65, 0x48 } };
static const GUID PowrProfVideoPowerdownTimeout = { 0x3C0BC021, 0xC8A8, 0x4E07, { 0xA9, 0x73, 0x6B, 0x14, 0xCB, 0xCB, 0x2B, 0x7E } };
static const GUID PowrProfSleepSubgroup = { 0x238C9FA8, 0x0AAD, 0x41ED, { 0x83, 0xF4, 0x97, 0xBE, 0x24, 0x2C, 0x8F, 0x20 } };
static const GUID PowrProfStandbyTimeout = { 0x29F6C1DB, 0x86DA, 0x48C5, { 0x9F, 0xDB, 0xF2, 0xB6, 0x7B, 0x1F, 0x44, 0xDA } };
static const GUID PowrProfHibernateTimeout = { 0x9D7815A6, 0x7EE4, 0x497E, { 0x88, 0x88, 0x51, 0x5A, 0x05, 0xF0, 0x23, 0x64 } };
static const GUID PowrProfDiskSubgroup = { 0x0012EE47, 0x9041, 0x4B5D, { 0x9B, 0x77, 0x53, 0x5F, 0xBA, 0x8B, 0x14, 0x42 } };
static const GUID PowrProfDiskPowerdownTimeout = { 0x6738E2C4, 0xE8A5, 0x4A42, { 0xB1, 0x6A, 0xE0, 0x40, 0xE7, 0x69, 0x75, 0x6E } };
static const GUID PowrProfButtonSubgroup = { 0x4F971E89, 0xEEBD, 0x4455, { 0xA8, 0xDE, 0x9E, 0x59, 0x04, 0x0E, 0x73, 0x47 } };
static const GUID PowrProfPowerButtonAction = { 0x7648EFA3, 0xDD9C, 0x4E3E, { 0xB5, 0x66, 0x50, 0xF9, 0x29, 0x38, 0x62, 0x80 } };
static const POWER_ACTION PowrProfButtonActions[] = { PowerActionNone, PowerActionSleep, PowerActionHibernate, PowerActionShutdownOff };

typedef struct _POWRPROF_SCHEME_DEFAULTS
{
    const GUID *Guid;
    UINT LegacyId;
    DWORD AcMinimum;
    DWORD DcMinimum;
    DWORD AcMaximum;
    DWORD DcMaximum;
    DWORD AcEnergyPreference;
    DWORD DcEnergyPreference;
    DWORD AcVideoTimeout;
    DWORD DcVideoTimeout;
    DWORD AcSleepTimeout;
    DWORD DcSleepTimeout;
    DWORD AcDiskTimeout;
    DWORD DcDiskTimeout;
    LPCWSTR Name;
    LPCWSTR Description;
} POWRPROF_SCHEME_DEFAULTS;

typedef struct _POWRPROF_SETTING_INFO
{
    const GUID *Subgroup;
    const GUID *Setting;
    LPCWSTR Name;
    LPCWSTR Description;
    DWORD Attributes;
} POWRPROF_SETTING_INFO;

typedef struct _POWRPROF_PROCESSOR_DEFAULT
{
    const GUID *Setting;
    DWORD Values[3][2];
} POWRPROF_PROCESSOR_DEFAULT;

typedef struct _POWRPROF_PROCESSOR_POLICY_VALUES
{
    DWORD Minimum;
    DWORD Maximum;
    DWORD AutonomousMode;
    DWORD EnergyPreference;
} POWRPROF_PROCESSOR_POLICY_VALUES;

/* TODO: Windows 11 keeps the schemes machine-wide in Control\Power\User\PowerSchemes, written only by the Power service; this per-user store has no broker */
static const WCHAR szModernPowerSchemes[] = L"Control Panel\\PowerCfg\\PowerSchemes";
static const WCHAR szActivePowerScheme[] = L"ActivePowerScheme";
static const WCHAR szAcSettingIndex[] = L"ACSettingIndex";
static const WCHAR szDcSettingIndex[] = L"DCSettingIndex";
static const WCHAR szPersonality[] = L"Personality";
static const WCHAR szDeleted[] = L"Deleted";
static const POWRPROF_SCHEME_DEFAULTS PowrProfSchemes[] =
{
    {&GUID_TYPICAL_POWER_SAVINGS, 0, 5, 5, 100, 100, 33, 50, 0, 0, 0, 0, 1200, 600,
     L"Balanced", L"Automatically balances performance with energy consumption on capable hardware."},
    {&GUID_MAX_POWER_SAVINGS, 5, 5, 5, 100, 100, 60, 60, 0, 0, 0, 0, 1200, 300,
     L"Power saver", L"Saves energy by reducing your computer's performance where possible."},
    {&GUID_MIN_POWER_SAVINGS, 4, 100, 5, 100, 100, 0, 0, 0, 0, 0, 0, 1200, 1200,
     L"High performance", L"Favors performance, but may use more energy."}
};

/* Windows 11 defaults, in the order of PowrProfSchemes, on AC then on DC */
static const POWRPROF_PROCESSOR_DEFAULT PowrProfProcessorDefaults[] =
{
    {&GUID_PROCESSOR_PERF_INCREASE_THRESHOLD, {{60, 90}, {90, 90}, {30, 30}}},
    {&GUID_PROCESSOR_PERF_DECREASE_THRESHOLD, {{20, 30}, {60, 60}, {10, 10}}},
    {&GUID_PROCESSOR_PERF_INCREASE_POLICY, {{3, 3}, {1, 1}, {2, 2}}},
    {&GUID_PROCESSOR_PERF_DECREASE_POLICY, {{0, 0}, {2, 2}, {1, 1}}},
    {&GUID_PROCESSOR_PERF_INCREASE_TIME, {{1, 1}, {3, 3}, {1, 1}}},
    {&GUID_PROCESSOR_PERF_DECREASE_TIME, {{1, 1}, {1, 1}, {1, 1}}},
    {&GUID_PROCESSOR_PERF_TIME_CHECK, {{30, 30}, {200, 200}, {15, 15}}},
    {&GUID_PROCESSOR_PERF_BOOST_POLICY, {{60, 40}, {0, 0}, {100, 100}}},
    {&GUID_PROCESSOR_PERF_BOOST_MODE, {{2, 2}, {2, 2}, {2, 2}}},
    {&GUID_PROCESSOR_PERF_INCREASE_THRESHOLD_1, {{60, 90}, {60, 90}, {60, 90}}},
    {&GUID_PROCESSOR_PERF_DECREASE_THRESHOLD_1, {{20, 30}, {20, 30}, {20, 30}}},
    {&GUID_PROCESSOR_PERF_INCREASE_POLICY_1, {{3, 3}, {3, 3}, {3, 3}}},
    {&GUID_PROCESSOR_PERF_DECREASE_POLICY_1, {{0, 0}, {0, 0}, {0, 0}}},
    {&GUID_PROCESSOR_PERF_INCREASE_TIME_1, {{1, 1}, {3, 3}, {1, 1}}},
    {&GUID_PROCESSOR_PERF_DECREASE_TIME_1, {{2, 2}, {2, 2}, {2, 2}}},
    {&GUID_PROCESSOR_THROTTLE_MINIMUM_1, {{5, 5}, {5, 5}, {100, 5}}},
    {&GUID_PROCESSOR_THROTTLE_MAXIMUM_1, {{100, 100}, {75, 75}, {100, 100}}},
    {&GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE_1, {{33, 50}, {60, 60}, {0, 0}}},
    {&GUID_PROCESSOR_FREQUENCY_LIMIT, {{0, 0}, {0, 0}, {0, 0}}},
    {&GUID_PROCESSOR_FREQUENCY_LIMIT_1, {{0, 0}, {0, 0}, {0, 0}}},
    {&GUID_PROCESSOR_CORE_PARKING_MIN_CORES, {{10, 10}, {10, 10}, {100, 100}}},
    {&GUID_PROCESSOR_CORE_PARKING_MIN_CORES_1, {{0, 0}, {0, 0}, {0, 0}}},
    {&GUID_PROCESSOR_CORE_PARKING_MAX_CORES, {{100, 100}, {100, 100}, {100, 100}}},
    {&GUID_PROCESSOR_CORE_PARKING_MAX_CORES_1, {{100, 100}, {100, 100}, {100, 100}}},
    {&GUID_PROCESSOR_CORE_PARKING_INCREASE_TIME, {{1, 1}, {1, 1}, {7, 7}}},
    {&GUID_PROCESSOR_CORE_PARKING_DECREASE_TIME, {{10, 10}, {2, 2}, {20, 20}}},
    {&GUID_PROCESSOR_CORE_PARKING_INCREASE_POLICY, {{0, 0}, {0, 0}, {0, 0}}},
    {&GUID_PROCESSOR_CORE_PARKING_DECREASE_POLICY, {{0, 0}, {0, 0}, {0, 0}}},
    {&GUID_PROCESSOR_PARKING_CONCURRENCY_THRESHOLD, {{97, 97}, {97, 97}, {97, 97}}},
    {&GUID_PROCESSOR_PARKING_HEADROOM_THRESHOLD, {{20, 20}, {20, 20}, {20, 20}}},
    {&GUID_PROCESSOR_CORE_PARKING_OVER_UTILIZATION_THRESHOLD, {{85, 85}, {90, 90}, {60, 60}}},
    {&GUID_SYSTEM_COOLING_POLICY, {{1, 0}, {0, 0}, {1, 1}}}
};

C_ASSERT(_countof(PowrProfSchemes) == _countof(PowrProfProcessorDefaults[0].Values));

/* Energy saver: the charge it engages at, its policy and the brightness it keeps, in the order of PowrProfSchemes */
static const POWRPROF_PROCESSOR_DEFAULT PowrProfEnergySaverDefaults[] =
{
    {&GUID_ENERGY_SAVER_BATTERY_THRESHOLD, {{0, 30}, {0, 0}, {0, 0}}},
    {&GUID_ENERGY_SAVER_POLICY, {{0, 1}, {0, 0}, {0, 0}}},
    {&GUID_ENERGY_SAVER_BRIGHTNESS, {{70, 70}, {100, 100}, {100, 100}}}
};

static const POWRPROF_SETTING_INFO PowrProfSubgroups[] =
{
    {&GUID_PROCESSOR_SETTINGS_SUBGROUP, NULL, L"Processor power management", L"Settings that control the power management of the processor."},
    {&PowrProfVideoSubgroup, NULL, L"Display", L"Display settings."},
    {&PowrProfSleepSubgroup, NULL, L"Sleep", L"Sleep settings."},
    {&PowrProfDiskSubgroup, NULL, L"Hard disk", L"Hard disk settings."}
};

static const POWRPROF_SETTING_INFO PowrProfSettings[] =
{
    {&GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_THROTTLE_MINIMUM, L"Minimum processor state", L"Specify the minimum processor performance state in percent.", POWER_ATTRIBUTE_SHOW_AOAC},
    {&GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_THROTTLE_MAXIMUM, L"Maximum processor state", L"Specify the maximum processor performance state in percent.", POWER_ATTRIBUTE_SHOW_AOAC},
    {&GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_PERF_AUTONOMOUS_MODE, L"Processor performance autonomous mode", L"Specify whether the processor manages its own performance state.", POWER_ATTRIBUTE_HIDE},
    {&GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE, L"Processor energy performance preference policy", L"Specify how much processor performance to trade for energy savings.", POWER_ATTRIBUTE_HIDE},
    {&PowrProfVideoSubgroup, &PowrProfVideoPowerdownTimeout, L"Turn off display after", L"Specify how long the computer is inactive before the display turns off.", POWER_ATTRIBUTE_SHOW_AOAC},
    {&PowrProfSleepSubgroup, &PowrProfStandbyTimeout, L"Sleep after", L"Specify how long the computer is inactive before it sleeps.", POWER_ATTRIBUTE_SHOW_AOAC},
    {&PowrProfSleepSubgroup, &PowrProfHibernateTimeout, L"Hibernate after", L"Specify how long the computer is inactive before it hibernates."},
    {&PowrProfDiskSubgroup, &PowrProfDiskPowerdownTimeout, L"Turn off hard disk after", L"Specify how long the computer is inactive before the hard disk turns off."},
    {&GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_SYSTEM_COOLING_POLICY, L"System cooling policy", L"Specify whether the processor slows down before the fans speed up.", POWER_ATTRIBUTE_HIDE}
};

typedef struct _POWRPROF_SETTING_RANGE
{
    const GUID *Setting;
    DWORD Minimum;
    DWORD Maximum;
    DWORD Increment;
    LPCWSTR Units;
} POWRPROF_SETTING_RANGE;

static const POWRPROF_SETTING_RANGE PowrProfRanges[] =
{
    {&GUID_PROCESSOR_THROTTLE_MINIMUM, 0, 100, 1, L"%"},
    {&GUID_PROCESSOR_THROTTLE_MAXIMUM, 0, 100, 1, L"%"},
    {&GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE, 0, 100, 1, L"%"},
    {&PowrProfVideoPowerdownTimeout, 0, MAXDWORD, 1, L"Seconds"},
    {&PowrProfStandbyTimeout, 0, MAXDWORD, 1, L"Seconds"},
    {&PowrProfHibernateTimeout, 0, MAXDWORD, 1, L"Seconds"},
    {&PowrProfDiskPowerdownTimeout, 0, MAXDWORD, 1, L"Seconds"}
};

typedef struct _POWRPROF_SETTING_CHOICE
{
    const GUID *Setting;
    ULONG Index;
    DWORD Value;
    LPCWSTR Name;
    LPCWSTR Description;
} POWRPROF_SETTING_CHOICE;

static const POWRPROF_SETTING_CHOICE PowrProfChoices[] =
{
    {&GUID_PROCESSOR_PERF_AUTONOMOUS_MODE, 0, 0, L"Disabled", L"The operating system chooses the processor performance state."},
    {&GUID_PROCESSOR_PERF_AUTONOMOUS_MODE, 1, 1, L"Enabled", L"The processor chooses its own performance state."},
    {&GUID_SYSTEM_COOLING_POLICY, 0, 1, L"Passive", L"Slow the processor down before speeding the fans up."},
    {&GUID_SYSTEM_COOLING_POLICY, 1, 0, L"Active", L"Speed the fans up before slowing the processor down."}
};

static BOOL
POWRPROF_IsPercentSetting(
    const GUID *Setting)
{
    return IsEqualGUID(Setting, &GUID_PROCESSOR_THROTTLE_MINIMUM) ||
           IsEqualGUID(Setting, &GUID_PROCESSOR_THROTTLE_MAXIMUM) ||
           IsEqualGUID(Setting, &GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE);
}

static DWORD
POWRPROF_OpenSchemeKey(
    const GUID *Scheme,
    REGSAM Access,
    BOOL Create,
    HKEY *Key);

static const POWRPROF_SCHEME_DEFAULTS *
POWRPROF_FindBuiltinScheme(
    const GUID *Scheme)
{
    UINT Index;

    for (Index = 0; Index < sizeof(PowrProfSchemes) / sizeof(PowrProfSchemes[0]); Index++)
    {
        if (IsEqualGUID(PowrProfSchemes[Index].Guid, Scheme))
            return &PowrProfSchemes[Index];
    }
    return NULL;
}

static const POWRPROF_SCHEME_DEFAULTS *
POWRPROF_FindScheme(
    const GUID *Scheme)
{
    const POWRPROF_SCHEME_DEFAULTS *Builtin, *Defaults;
    GUID Personality;
    HKEY Key;
    DWORD Type, Size, Error;

    if (!Scheme)
        return NULL;
    Builtin = POWRPROF_FindBuiltinScheme(Scheme);
    if (POWRPROF_OpenSchemeKey(Scheme, KEY_QUERY_VALUE, FALSE, &Key) != ERROR_SUCCESS)
        return Builtin;
    if (Builtin && RegQueryValueExW(Key, szDeleted, NULL, NULL, NULL, NULL) == ERROR_SUCCESS)
    {
        RegCloseKey(Key);
        return NULL;
    }
    Size = sizeof(Personality);
    Error = RegQueryValueExW(Key, szPersonality, NULL, &Type, (BYTE *)&Personality, &Size);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS || Type != REG_BINARY || Size != sizeof(Personality))
        return Builtin;
    Defaults = POWRPROF_FindBuiltinScheme(&Personality);
    return Defaults ? Defaults : Builtin;
}

static const GUID *
POWRPROF_MapLegacyScheme(
    UINT LegacyId)
{
    if (LegacyId == 4)
        return &GUID_MIN_POWER_SAVINGS;
    if (LegacyId == 5)
        return &GUID_MAX_POWER_SAVINGS;
    return &GUID_TYPICAL_POWER_SAVINGS;
}

static void
POWRPROF_FormatGuid(
    WCHAR Buffer[39],
    const GUID *Guid)
{
    swprintf(Buffer, L"{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}", Guid->Data1, Guid->Data2, Guid->Data3, Guid->Data4[0], Guid->Data4[1], Guid->Data4[2], Guid->Data4[3], Guid->Data4[4], Guid->Data4[5], Guid->Data4[6], Guid->Data4[7]);
}

static void
POWRPROF_FormatKeyGuid(
    WCHAR Buffer[37],
    const GUID *Guid)
{
    swprintf(Buffer, L"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", Guid->Data1, Guid->Data2, Guid->Data3, Guid->Data4[0], Guid->Data4[1], Guid->Data4[2], Guid->Data4[3], Guid->Data4[4], Guid->Data4[5], Guid->Data4[6], Guid->Data4[7]);
}

static DWORD
POWRPROF_OpenSettingKey(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting,
    REGSAM Access,
    BOOL Create,
    HKEY *Key)
{
    WCHAR SchemeString[39], SubgroupString[39], SettingString[39];
    WCHAR Path[192];
    DWORD Disposition;

    POWRPROF_FormatGuid(SchemeString, Scheme);
    POWRPROF_FormatGuid(SubgroupString, Subgroup);
    POWRPROF_FormatGuid(SettingString, Setting);
    swprintf(Path, L"%s\\%s\\%s\\%s", szModernPowerSchemes, SchemeString, SubgroupString, SettingString);
    if (Create)
        return RegCreateKeyExW(HKEY_CURRENT_USER, Path, 0, NULL, 0, Access, NULL, Key, &Disposition);
    return RegOpenKeyExW(HKEY_CURRENT_USER, Path, 0, Access, Key);
}

static const WCHAR szPowerSettings[] = L"SYSTEM\\CurrentControlSet\\Control\\Power\\PowerSettings";
static const WCHAR szDefaultPowerSchemeValues[] = L"DefaultPowerSchemeValues";
static const WCHAR szFriendlyName[] = L"FriendlyName";
static const WCHAR szSettingDescription[] = L"Description";
static const WCHAR szAttributes[] = L"Attributes";

static DWORD
POWRPROF_OpenDefinitionKey(
    const GUID *Subgroup,
    const GUID *Setting,
    LPCWSTR SubKey,
    REGSAM Access,
    BOOL Create,
    HKEY *Key)
{
    WCHAR GuidString[37];
    WCHAR Path[MAX_PATH];
    DWORD Disposition;

    wcscpy(Path, szPowerSettings);
    if (Subgroup && !IsEqualGUID(Subgroup, &NO_SUBGROUP_GUID))
    {
        POWRPROF_FormatKeyGuid(GuidString, Subgroup);
        wcscat(Path, L"\\");
        wcscat(Path, GuidString);
    }
    if (Setting)
    {
        POWRPROF_FormatKeyGuid(GuidString, Setting);
        wcscat(Path, L"\\");
        wcscat(Path, GuidString);
    }
    if (SubKey)
    {
        wcscat(Path, L"\\");
        wcscat(Path, SubKey);
    }
    if (Create)
        return RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, Access, NULL, Key, &Disposition);
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, Access, Key);
}

static DWORD
POWRPROF_GetDefinedSettingDefault(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting,
    BOOL AcValue,
    DWORD *Value)
{
    WCHAR SubKey[64];
    HKEY Key;
    DWORD Type, Size, Error;

    Error = POWRPROF_OpenDefinitionKey(Subgroup, Setting, NULL, KEY_QUERY_VALUE, FALSE, &Key);
    if (Error != ERROR_SUCCESS)
        return ERROR_FILE_NOT_FOUND;
    RegCloseKey(Key);

    *Value = 0;
    wcscpy(SubKey, szDefaultPowerSchemeValues);
    wcscat(SubKey, L"\\");
    POWRPROF_FormatKeyGuid(SubKey + wcslen(SubKey), Scheme);
    if (POWRPROF_OpenDefinitionKey(Subgroup, Setting, SubKey, KEY_QUERY_VALUE, FALSE, &Key) != ERROR_SUCCESS)
        return ERROR_SUCCESS;
    Size = sizeof(*Value);
    Error = RegQueryValueExW(Key, AcValue ? szAcSettingIndex : szDcSettingIndex, NULL, &Type, (BYTE *)Value, &Size);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS || Type != REG_DWORD || Size != sizeof(*Value))
        *Value = 0;
    return ERROR_SUCCESS;
}

static DWORD
POWRPROF_GetBuiltinSettingDefaults(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting,
    BOOL AcValue,
    DWORD *Value);

static DWORD
POWRPROF_GetProcessorDefault(
    const POWRPROF_SCHEME_DEFAULTS *Defaults,
    const GUID *Setting,
    BOOL AcValue,
    DWORD *Value)
{
    UINT Index;

    for (Index = 0; Index < _countof(PowrProfProcessorDefaults); Index++)
    {
        if (IsEqualGUID(PowrProfProcessorDefaults[Index].Setting, Setting))
        {
            *Value = PowrProfProcessorDefaults[Index].Values[Defaults - PowrProfSchemes][AcValue ? PoAc : PoDc];
            return ERROR_SUCCESS;
        }
    }
    return ERROR_FILE_NOT_FOUND;
}

static DWORD
POWRPROF_GetSettingDefaults(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting,
    BOOL AcValue,
    DWORD *Value)
{
    const POWRPROF_SCHEME_DEFAULTS *Defaults;
    DWORD Error;

    Error = POWRPROF_GetBuiltinSettingDefaults(Scheme, Subgroup, Setting, AcValue, Value);
    if (Error == ERROR_FILE_NOT_FOUND && (Defaults = POWRPROF_FindScheme(Scheme)) != NULL)
        Error = POWRPROF_GetDefinedSettingDefault(Defaults->Guid, Subgroup, Setting, AcValue, Value);
    return Error;
}

static DWORD
POWRPROF_GetBuiltinSettingDefaults(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting,
    BOOL AcValue,
    DWORD *Value)
{
    const POWRPROF_SCHEME_DEFAULTS *Defaults;

    if (!Scheme || !Setting || !Value)
        return ERROR_INVALID_PARAMETER;
    Defaults = POWRPROF_FindScheme(Scheme);
    if (!Defaults)
        return ERROR_FILE_NOT_FOUND;
    if (!Subgroup)
        return ERROR_FILE_NOT_FOUND;
    if (IsEqualGUID(Subgroup, &PowrProfVideoSubgroup))
    {
        if (!IsEqualGUID(Setting, &PowrProfVideoPowerdownTimeout))
            return ERROR_FILE_NOT_FOUND;
        *Value = AcValue ? Defaults->AcVideoTimeout : Defaults->DcVideoTimeout;
        return ERROR_SUCCESS;
    }
    if (IsEqualGUID(Subgroup, &PowrProfSleepSubgroup))
    {
        if (IsEqualGUID(Setting, &PowrProfStandbyTimeout))
            *Value = AcValue ? Defaults->AcSleepTimeout : Defaults->DcSleepTimeout;
        else if (IsEqualGUID(Setting, &PowrProfHibernateTimeout))
            *Value = 0;
        else
            return ERROR_FILE_NOT_FOUND;
        return ERROR_SUCCESS;
    }
    if (IsEqualGUID(Subgroup, &PowrProfDiskSubgroup))
    {
        if (!IsEqualGUID(Setting, &PowrProfDiskPowerdownTimeout))
            return ERROR_FILE_NOT_FOUND;
        *Value = AcValue ? Defaults->AcDiskTimeout : Defaults->DcDiskTimeout;
        return ERROR_SUCCESS;
    }
    if (IsEqualGUID(Subgroup, &PowrProfButtonSubgroup))
    {
        if (!IsEqualGUID(Setting, &PowrProfPowerButtonAction))
            return ERROR_FILE_NOT_FOUND;
        *Value = 3;
        return ERROR_SUCCESS;
    }
    if (IsEqualGUID(Subgroup, &GUID_ENERGY_SAVER_SUBGROUP))
    {
        UINT Index;

        for (Index = 0; Index < _countof(PowrProfEnergySaverDefaults); Index++)
        {
            if (IsEqualGUID(PowrProfEnergySaverDefaults[Index].Setting, Setting))
            {
                *Value = PowrProfEnergySaverDefaults[Index].Values[Defaults - PowrProfSchemes][AcValue ? PoAc : PoDc];
                return ERROR_SUCCESS;
            }
        }
        return ERROR_FILE_NOT_FOUND;
    }
    if (!IsEqualGUID(Subgroup, &GUID_PROCESSOR_SETTINGS_SUBGROUP))
        return ERROR_FILE_NOT_FOUND;
    if (IsEqualGUID(Setting, &GUID_PROCESSOR_THROTTLE_MINIMUM))
        *Value = AcValue ? Defaults->AcMinimum : Defaults->DcMinimum;
    else if (IsEqualGUID(Setting, &GUID_PROCESSOR_THROTTLE_MAXIMUM))
        *Value = AcValue ? Defaults->AcMaximum : Defaults->DcMaximum;
    else if (IsEqualGUID(Setting, &GUID_PROCESSOR_PERF_AUTONOMOUS_MODE))
        *Value = PROCESSOR_PERF_AUTONOMOUS_MODE_DISABLED;
    else if (IsEqualGUID(Setting, &GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE))
        *Value = AcValue ? Defaults->AcEnergyPreference : Defaults->DcEnergyPreference;
    else
        return POWRPROF_GetProcessorDefault(Defaults, Setting, AcValue, Value);
    return ERROR_SUCCESS;
}

static DWORD
POWRPROF_ReadValueIndex(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting,
    BOOL AcValue,
    DWORD *Value)
{
    const WCHAR *ValueName = AcValue ? szAcSettingIndex : szDcSettingIndex;
    HKEY Key;
    DWORD Type, Size, Error;
    DWORD IgnoredValue;

    if (!Value)
        Value = &IgnoredValue;

    Error = POWRPROF_GetSettingDefaults(Scheme, Subgroup, Setting, AcValue, Value);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_OpenSettingKey(Scheme, Subgroup, Setting, KEY_QUERY_VALUE, FALSE, &Key);
    if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        return Error;
    Size = sizeof(*Value);
    Error = RegQueryValueExW(Key, ValueName, NULL, &Type, (BYTE *)Value, &Size);
    RegCloseKey(Key);
    if (Error == ERROR_FILE_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Type != REG_DWORD || Size != sizeof(*Value))
        return ERROR_INVALID_DATA;
    if (POWRPROF_IsPercentSetting(Setting) && *Value > 100)
        return ERROR_INVALID_DATA;
    if (IsEqualGUID(Setting, &GUID_PROCESSOR_PERF_AUTONOMOUS_MODE) && *Value > PROCESSOR_PERF_AUTONOMOUS_MODE_ENABLED)
        return ERROR_INVALID_DATA;
    return ERROR_SUCCESS;
}

static DWORD
POWRPROF_WriteValueIndex(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting,
    BOOL AcValue,
    DWORD Value)
{
    const WCHAR *ValueName = AcValue ? szAcSettingIndex : szDcSettingIndex;
    HKEY Key;
    DWORD DefaultValue, Error;

    Error = POWRPROF_GetSettingDefaults(Scheme, Subgroup, Setting, AcValue, &DefaultValue);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (IsEqualGUID(Setting, &GUID_PROCESSOR_PERF_AUTONOMOUS_MODE) ? Value > PROCESSOR_PERF_AUTONOMOUS_MODE_ENABLED : (POWRPROF_IsPercentSetting(Setting) && Value > 100))
        return ERROR_INVALID_DATA;
    Error = POWRPROF_OpenSettingKey(Scheme, Subgroup, Setting, KEY_SET_VALUE, TRUE, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, ValueName, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);
    return Error;
}

static DWORD
POWRPROF_ReadLegacySchemeId(
    UINT *LegacyId)
{
    WCHAR Buffer[16];
    HKEY Key;
    DWORD Type, Size, Error;

    *LegacyId = 0;
    Error = RegOpenKeyExW(HKEY_CURRENT_USER, szUserPowerConfigSubKey, 0, KEY_QUERY_VALUE, &Key);
    if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        return Error;
    Size = sizeof(Buffer);
    Error = RegQueryValueExW(Key, szCurrentPowerPolicies, NULL, &Type, (BYTE *)Buffer, &Size);
    RegCloseKey(Key);
    if (Error == ERROR_FILE_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        return Error;
    if ((Type != REG_SZ && Type != REG_EXPAND_SZ) || Size < sizeof(WCHAR) || Size > sizeof(Buffer))
        return ERROR_INVALID_DATA;
    Buffer[sizeof(Buffer) / sizeof(Buffer[0]) - 1] = UNICODE_NULL;
    *LegacyId = _wtoi(Buffer);
    return ERROR_SUCCESS;
}

static DWORD
POWRPROF_ReadActiveScheme(
    GUID *Scheme,
    UINT *LegacyId)
{
    HKEY Key;
    DWORD Type, Size, Error;
    UINT Id;

    Error = POWRPROF_ReadLegacySchemeId(&Id);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (LegacyId)
        *LegacyId = Id;
    *Scheme = *POWRPROF_MapLegacyScheme(Id);
    Error = RegOpenKeyExW(HKEY_CURRENT_USER, szUserPowerConfigSubKey, 0, KEY_QUERY_VALUE, &Key);
    if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        return Error;
    Size = sizeof(*Scheme);
    Error = RegQueryValueExW(Key, szActivePowerScheme, NULL, &Type, (BYTE *)Scheme, &Size);
    RegCloseKey(Key);
    if (Error == ERROR_FILE_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Type != REG_BINARY || Size != sizeof(*Scheme) || !POWRPROF_FindScheme(Scheme))
        return ERROR_INVALID_DATA;
    return ERROR_SUCCESS;
}

static DWORD
POWRPROF_PersistActiveScheme(
    const GUID *Scheme,
    UINT LegacyId,
    BOOL UpdateLegacy)
{
    WCHAR LegacyIdString[16];
    HKEY Key;
    DWORD Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, szUserPowerConfigSubKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, szActivePowerScheme, 0, REG_BINARY, (const BYTE *)Scheme, sizeof(*Scheme));
    if (Error == ERROR_SUCCESS && UpdateLegacy)
    {
        swprintf(LegacyIdString, L"%u", LegacyId);
        Error = RegSetValueExW(Key, szCurrentPowerPolicies, 0, REG_SZ, (const BYTE *)LegacyIdString, (strlenW(LegacyIdString) + 1) * sizeof(WCHAR));
    }
    RegCloseKey(Key);
    return Error;
}

static DWORD
POWRPROF_ApplySettingValue(
    const GUID *SettingGuid,
    SYSTEM_POWER_CONDITION PowerCondition,
    const void *Data,
    ULONG DataLength)
{
    union
    {
        SET_POWER_SETTING_VALUE Value;
        UCHAR Bytes[FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data) + sizeof(GUID)];
    } Buffer;
    PSET_POWER_SETTING_VALUE Setting = &Buffer.Value;
    NTSTATUS Status;

    ASSERT(DataLength <= sizeof(Buffer.Bytes) - FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data));
    Setting->Version = POWER_SETTING_VALUE_VERSION;
    Setting->Guid = *SettingGuid;
    Setting->PowerCondition = PowerCondition;
    Setting->DataLength = DataLength;
    memcpy(Setting->Data, Data, DataLength);
    Status = CallNtPowerInformation(SetPowerSettingValue, Setting, FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data) + DataLength, NULL, 0);
    return RtlNtStatusToDosError(Status);
}

static DWORD
POWRPROF_ApplyPowerSetting(
    const GUID *SettingGuid,
    SYSTEM_POWER_CONDITION PowerCondition,
    DWORD Value)
{
    return POWRPROF_ApplySettingValue(SettingGuid, PowerCondition, &Value, sizeof(Value));
}

static DWORD
POWRPROF_ApplyGuidPowerSetting(
    const GUID *SettingGuid,
    SYSTEM_POWER_CONDITION PowerCondition,
    const GUID *Value)
{
    return POWRPROF_ApplySettingValue(SettingGuid, PowerCondition, Value, sizeof(*Value));
}

static DWORD
POWRPROF_ReadProcessorPolicyValues(
    const GUID *Scheme,
    BOOL AcValue,
    POWRPROF_PROCESSOR_POLICY_VALUES *Values)
{
    DWORD Error;

    Error = POWRPROF_ReadValueIndex(Scheme, &GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_THROTTLE_MINIMUM, AcValue, &Values->Minimum);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_ReadValueIndex(Scheme, &GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_THROTTLE_MAXIMUM, AcValue, &Values->Maximum);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_ReadValueIndex(Scheme, &GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_PERF_AUTONOMOUS_MODE, AcValue, &Values->AutonomousMode);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_ReadValueIndex(Scheme, &GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE, AcValue, &Values->EnergyPreference);
    if (Error != ERROR_SUCCESS)
        return Error;
    return Values->Minimum <= Values->Maximum ? ERROR_SUCCESS : ERROR_INVALID_DATA;
}

/* The system cooling policy index 0 is passive and 1 active; the kernel takes the cooling mode itself */
static DWORD
POWRPROF_SettingValueFromIndex(
    const GUID *Setting,
    DWORD Index)
{
    if (IsEqualGUID(Setting, &GUID_SYSTEM_COOLING_POLICY))
        return (Index == 0) ? 1 : 0;
    return Index;
}

static DWORD
POWRPROF_ApplyProcessorPolicyValues(
    const GUID *Scheme,
    SYSTEM_POWER_CONDITION PowerCondition,
    const POWRPROF_PROCESSOR_POLICY_VALUES *Values)
{
    DWORD Error;
    DWORD Value;
    UINT Index;

    Error = POWRPROF_ApplyPowerSetting(&GUID_PROCESSOR_THROTTLE_MAXIMUM, PowerCondition, Values->Maximum);
    if (Error == ERROR_SUCCESS)
        Error = POWRPROF_ApplyPowerSetting(&GUID_PROCESSOR_THROTTLE_MINIMUM, PowerCondition, Values->Minimum);
    if (Error == ERROR_SUCCESS)
        Error = POWRPROF_ApplyPowerSetting(&GUID_PROCESSOR_PERF_AUTONOMOUS_MODE, PowerCondition, Values->AutonomousMode);
    if (Error == ERROR_SUCCESS)
        Error = POWRPROF_ApplyPowerSetting(&GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE, PowerCondition, Values->EnergyPreference);
    for (Index = 0; Index < _countof(PowrProfProcessorDefaults) && Error == ERROR_SUCCESS; Index++)
    {
        Error = POWRPROF_ReadValueIndex(Scheme, &GUID_PROCESSOR_SETTINGS_SUBGROUP, PowrProfProcessorDefaults[Index].Setting,
                                        PowerCondition == PoAc, &Value);
        if (Error == ERROR_SUCCESS)
            Error = POWRPROF_ApplyPowerSetting(PowrProfProcessorDefaults[Index].Setting, PowerCondition,
                                               POWRPROF_SettingValueFromIndex(PowrProfProcessorDefaults[Index].Setting, Value));
    }
    for (Index = 0; Index < _countof(PowrProfEnergySaverDefaults) && Error == ERROR_SUCCESS; Index++)
    {
        Error = POWRPROF_ReadValueIndex(Scheme, &GUID_ENERGY_SAVER_SUBGROUP, PowrProfEnergySaverDefaults[Index].Setting,
                                        PowerCondition == PoAc, &Value);
        if (Error == ERROR_SUCCESS)
            Error = POWRPROF_ApplyPowerSetting(PowrProfEnergySaverDefaults[Index].Setting, PowerCondition, Value);
    }
    if (Error == ERROR_SUCCESS)
        Error = POWRPROF_ApplyGuidPowerSetting(&GUID_POWERSCHEME_PERSONALITY, PowerCondition, Scheme);
    if (Error == ERROR_SUCCESS)
        Error = POWRPROF_ApplyGuidPowerSetting(&GUID_ACTIVE_POWERSCHEME, PowerCondition, Scheme);
    return Error;
}

static DWORD
POWRPROF_WriteLegacyPolicy(
    const GUID *Scheme,
    const POWER_POLICY *Policy)
{
    DWORD Values[4][2];
    const GUID *Subgroups[4] = { &PowrProfVideoSubgroup, &PowrProfSleepSubgroup, &PowrProfSleepSubgroup, &PowrProfDiskSubgroup };
    const GUID *Settings[4] = { &PowrProfVideoPowerdownTimeout, &PowrProfStandbyTimeout, &PowrProfHibernateTimeout, &PowrProfDiskPowerdownTimeout };
    DWORD Error = ERROR_SUCCESS;
    UINT Index;

    Values[0][PoAc] = Policy->user.VideoTimeoutAc;
    Values[0][PoDc] = Policy->user.VideoTimeoutDc;
    Values[1][PoAc] = Policy->user.IdleAc.Action == PowerActionSleep ? Policy->user.IdleTimeoutAc : 0;
    Values[1][PoDc] = Policy->user.IdleDc.Action == PowerActionSleep ? Policy->user.IdleTimeoutDc : 0;
    Values[2][PoAc] = Policy->mach.DozeS4TimeoutAc ? Policy->user.IdleTimeoutAc + Policy->mach.DozeS4TimeoutAc : 0;
    Values[2][PoDc] = Policy->mach.DozeS4TimeoutDc ? Policy->user.IdleTimeoutDc + Policy->mach.DozeS4TimeoutDc : 0;
    Values[3][PoAc] = Policy->user.SpindownTimeoutAc;
    Values[3][PoDc] = Policy->user.SpindownTimeoutDc;
    for (Index = 0; Index < _countof(Values) && Error == ERROR_SUCCESS; Index++)
    {
        Error = POWRPROF_WriteValueIndex(Scheme, Subgroups[Index], Settings[Index], TRUE, Values[Index][PoAc]);
        if (Error == ERROR_SUCCESS)
            Error = POWRPROF_WriteValueIndex(Scheme, Subgroups[Index], Settings[Index], FALSE, Values[Index][PoDc]);
    }
    return Error;
}

static BOOL
POWRPROF_IsBuiltinDefinition(
    const GUID *Subgroup,
    const GUID *Setting);

static BOOL
POWRPROF_GuidFromKeyName(
    LPCWSTR Name,
    GUID *Guid)
{
    WCHAR Braced[39];
    UNICODE_STRING String;

    if (wcslen(Name) != 36)
        return FALSE;
    swprintf(Braced, L"{%s}", Name);
    RtlInitUnicodeString(&String, Braced);
    return NT_SUCCESS(RtlGUIDFromString(&String, Guid));
}

static VOID
POWRPROF_ApplyDefinedSetting(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting,
    SYSTEM_POWER_CONDITION PowerCondition)
{
    BYTE Value[sizeof(GUID)];
    DWORD Index, Size, Error;
    ULONG Type;

    if (POWRPROF_ReadValueIndex(Scheme, Subgroup, Setting, PowerCondition == PoAc, &Index) != ERROR_SUCCESS)
        return;
    Size = sizeof(Value);
    Error = PowerReadPossibleValue(NULL, Subgroup, Setting, &Type, Index, Value, &Size);
    if (Error == ERROR_SUCCESS && Size != 0)
        (void)POWRPROF_ApplySettingValue(Setting, PowerCondition, Value, Size);
    else if (Error == ERROR_FILE_NOT_FOUND)
        (void)POWRPROF_ApplyPowerSetting(Setting, PowerCondition, Index);
}

static VOID
POWRPROF_ApplyDefinedSettings(
    const GUID *Scheme,
    SYSTEM_POWER_CONDITION PowerCondition)
{
    WCHAR SubgroupName[40], SettingName[40];
    GUID Subgroup, Setting;
    HKEY Settings, SubgroupKey;
    DWORD SubgroupIndex, SettingIndex, Length, Error;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, szPowerSettings, 0, KEY_ENUMERATE_SUB_KEYS, &Settings) != ERROR_SUCCESS)
        return;
    for (SubgroupIndex = 0;; SubgroupIndex++)
    {
        Length = _countof(SubgroupName);
        Error = RegEnumKeyExW(Settings, SubgroupIndex, SubgroupName, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_MORE_DATA)
            continue;
        if (Error != ERROR_SUCCESS)
            break;
        if (!POWRPROF_GuidFromKeyName(SubgroupName, &Subgroup) ||
            RegOpenKeyExW(Settings, SubgroupName, 0, KEY_ENUMERATE_SUB_KEYS, &SubgroupKey) != ERROR_SUCCESS)
            continue;
        for (SettingIndex = 0;; SettingIndex++)
        {
            Length = _countof(SettingName);
            Error = RegEnumKeyExW(SubgroupKey, SettingIndex, SettingName, &Length, NULL, NULL, NULL, NULL);
            if (Error == ERROR_MORE_DATA)
                continue;
            if (Error != ERROR_SUCCESS)
                break;
            if (POWRPROF_GuidFromKeyName(SettingName, &Setting) && !POWRPROF_IsBuiltinDefinition(&Subgroup, &Setting))
                POWRPROF_ApplyDefinedSetting(Scheme, &Subgroup, &Setting, PowerCondition);
        }
        RegCloseKey(SubgroupKey);
    }
    RegCloseKey(Settings);
}

static DWORD
POWRPROF_ApplyScheme(
    const GUID *Scheme,
    BOOL UpdateLegacy)
{
    const POWRPROF_SCHEME_DEFAULTS *Defaults;
    SYSTEM_BATTERY_STATE BatteryState;
    POWRPROF_PROCESSOR_POLICY_VALUES Values[2];
    POWRPROF_PROCESSOR_POLICY_VALUES OldValues[2];
    GUID OldScheme;
    UINT OldLegacyId;
    SYSTEM_POWER_CONDITION PowerCondition;
    DWORD Error;
    NTSTATUS Status;

    Defaults = POWRPROF_FindScheme(Scheme);
    if (!Defaults)
        return ERROR_INVALID_PARAMETER;
    Status = CallNtPowerInformation(SystemBatteryState, NULL, 0, &BatteryState, sizeof(BatteryState));
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);
    Error = POWRPROF_ReadProcessorPolicyValues(Scheme, TRUE, &Values[PoAc]);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_ReadProcessorPolicyValues(Scheme, FALSE, &Values[PoDc]);
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = POWRPROF_ReadActiveScheme(&OldScheme, &OldLegacyId);
    if (Error != ERROR_SUCCESS)
        return Error;

    for (PowerCondition = PoAc; PowerCondition <= PoDc && Error == ERROR_SUCCESS; PowerCondition++)
        Error = POWRPROF_ApplyProcessorPolicyValues(Scheme, PowerCondition, &Values[PowerCondition]);
    for (PowerCondition = PoAc; PowerCondition <= PoDc && Error == ERROR_SUCCESS; PowerCondition++)
        POWRPROF_ApplyDefinedSettings(Scheme, PowerCondition);
    for (PowerCondition = PoAc; PowerCondition <= PoDc && Error == ERROR_SUCCESS; PowerCondition++)
    {
        POWER_ACTION_POLICY ButtonPolicy = { 0 };
        DWORD ButtonIndex;

        Error = POWRPROF_ReadValueIndex(Scheme, &PowrProfButtonSubgroup, &PowrProfPowerButtonAction,
                                        PowerCondition == PoAc, &ButtonIndex);
        if (Error == ERROR_SUCCESS && ButtonIndex < _countof(PowrProfButtonActions))
        {
            ButtonPolicy.Action = PowrProfButtonActions[ButtonIndex];
            Error = POWRPROF_ApplySettingValue(&PowrProfPowerButtonAction, PowerCondition, &ButtonPolicy,
                                               sizeof(ButtonPolicy));
        }
    }
    for (PowerCondition = PoAc; PowerCondition <= PoDc && Error == ERROR_SUCCESS; PowerCondition++)
    {
        DWORD VideoTimeout;

        Error = POWRPROF_ReadValueIndex(Scheme, &PowrProfVideoSubgroup, &PowrProfVideoPowerdownTimeout,
                                        PowerCondition == PoAc, &VideoTimeout);
        if (Error == ERROR_SUCCESS)
            Error = POWRPROF_ApplyPowerSetting(&PowrProfVideoPowerdownTimeout, PowerCondition, VideoTimeout);
    }
    if (Error == ERROR_SUCCESS)
        Error = POWRPROF_PersistActiveScheme(Scheme, Defaults->LegacyId, UpdateLegacy);
    if (Error == ERROR_SUCCESS)
        return ERROR_SUCCESS;

    if (POWRPROF_ReadProcessorPolicyValues(&OldScheme, TRUE, &OldValues[PoAc]) == ERROR_SUCCESS &&
        POWRPROF_ReadProcessorPolicyValues(&OldScheme, FALSE, &OldValues[PoDc]) == ERROR_SUCCESS)
    {
        for (PowerCondition = PoAc; PowerCondition <= PoDc; PowerCondition++)
            (void)POWRPROF_ApplyProcessorPolicyValues(&OldScheme, PowerCondition, &OldValues[PowerCondition]);
    }
    for (PowerCondition = PoAc; PowerCondition <= PoDc; PowerCondition++)
        POWRPROF_ApplyDefinedSettings(&OldScheme, PowerCondition);
    (void)POWRPROF_PersistActiveScheme(&OldScheme, OldLegacyId, UpdateLegacy);
    return Error;
}

static const WCHAR szPowerSettingsPolicy[] = L"Software\\Policies\\Microsoft\\Power\\PowerSettings";

DWORD WINAPI
PowerSettingAccessCheckEx(
    POWER_DATA_ACCESSOR AccessFlags,
    const GUID *PowerGuid,
    REGSAM AccessType)
{
    WCHAR Path[RTL_NUMBER_OF(szPowerSettingsPolicy) + 39];
    WCHAR Guid[39];
    LPCWSTR KeyPath = szPowerSettingsPolicy;
    LPCWSTR Value;
    HKEY Key;
    DWORD Error;

    TRACE("(%d,%s,0x%lx)\n", AccessFlags, debugstr_guid(PowerGuid), AccessType);

    switch (AccessFlags)
    {
        case ACCESS_AC_POWER_SETTING_INDEX:
            Value = szAcSettingIndex;
            break;

        case ACCESS_DC_POWER_SETTING_INDEX:
            Value = szDcSettingIndex;
            break;

        case ACCESS_ACTIVE_SCHEME:
            Value = szActivePowerScheme;
            break;

        case ACCESS_SCHEME:
        case ACCESS_CREATE_SCHEME:
            return ERROR_SUCCESS;

        default:
            return ERROR_INVALID_PARAMETER;
    }

    if (AccessFlags != ACCESS_ACTIVE_SCHEME)
    {
        if (!PowerGuid)
            return ERROR_SUCCESS;

        POWRPROF_FormatGuid(Guid, PowerGuid);
        Guid[37] = UNICODE_NULL;
        swprintf(Path, L"%s\\%s", szPowerSettingsPolicy, Guid + 1);
        KeyPath = Path;
    }

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyPath, 0, KEY_QUERY_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
        return ERROR_SUCCESS;

    Error = RegQueryValueExW(Key, Value, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS ? ERROR_ACCESS_DISABLED_BY_POLICY : ERROR_SUCCESS;
}

DWORD WINAPI
PowerSettingAccessCheck(
    POWER_DATA_ACCESSOR AccessFlags,
    const GUID *PowerGuid)
{
    return PowerSettingAccessCheckEx(AccessFlags, PowerGuid, KEY_READ);
}
#endif


/**
 * @brief
 * Creates a security descriptor for the registry semaphore.
 *
 * @param[out]  PowrProfSd
 * A pointer to an allocated security descriptor for the semaphore.
 *
 * @return
 * Returns TRUE if the function succeeds, otherwise FALSE is returned.
 *
 * @remarks
 * Authenticated users are only given a subset of specific rights for
 * the semaphore access, local system and administrators have full power.
 **/
static BOOLEAN
CreatePwrProfSemaphoreSecurity(
    _Out_ PSECURITY_DESCRIPTOR *PowrProfSd)
{
    BOOLEAN Success = FALSE;
    PSID AuthenticatedUsersSid = NULL, SystemSid = NULL, AdminsSid = NULL;
    PACL Dacl = NULL;
    PSECURITY_DESCRIPTOR RelSd = NULL;
    ULONG DaclSize, RelSDSize = 0;
    SECURITY_DESCRIPTOR AbsSd;
    static SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};

    if (!AllocateAndInitializeSid(&NtAuthority,
                                  1,
                                  SECURITY_AUTHENTICATED_USER_RID,
                                  0, 0, 0, 0, 0, 0, 0,
                                  &AuthenticatedUsersSid))
    {
        return FALSE;
    }

    if (!AllocateAndInitializeSid(&NtAuthority,
                                  1,
                                  SECURITY_LOCAL_SYSTEM_RID,
                                  0, 0, 0, 0, 0, 0, 0,
                                  &SystemSid))
    {
        goto Quit;
    }

    if (!AllocateAndInitializeSid(&NtAuthority,
                                  2,
                                  SECURITY_BUILTIN_DOMAIN_RID,
                                  DOMAIN_ALIAS_RID_ADMINS,
                                  0, 0, 0, 0, 0, 0,
                                  &AdminsSid))
    {
        goto Quit;
    }

    if (!InitializeSecurityDescriptor(&AbsSd, SECURITY_DESCRIPTOR_REVISION))
        goto Quit;

    /* Compute the size needed for the DACL and allocate it */
    DaclSize = sizeof(ACL) +
               sizeof(ACCESS_ALLOWED_ACE) + GetLengthSid(AuthenticatedUsersSid) +
               sizeof(ACCESS_ALLOWED_ACE) + GetLengthSid(SystemSid) +
               sizeof(ACCESS_ALLOWED_ACE) + GetLengthSid(AdminsSid);

    Dacl = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, DaclSize);
    if (!Dacl || !InitializeAcl(Dacl, DaclSize, ACL_REVISION))
        goto Quit;

    if (!AddAccessAllowedAce(Dacl,
                             ACL_REVISION,
                             SYNCHRONIZE | READ_CONTROL | SEMAPHORE_MODIFY_STATE | SEMAPHORE_QUERY_STATE,
                             AuthenticatedUsersSid))
    {
        goto Quit;
    }

    if (!AddAccessAllowedAce(Dacl,
                             ACL_REVISION,
                             SEMAPHORE_ALL_ACCESS,
                             SystemSid))
    {
        goto Quit;
    }

    if (!AddAccessAllowedAce(Dacl,
                             ACL_REVISION,
                             SEMAPHORE_ALL_ACCESS,
                             AdminsSid))
    {
        goto Quit;
    }

    if (!SetSecurityDescriptorDacl(&AbsSd, TRUE, Dacl, FALSE))
        goto Quit;

    if (!SetSecurityDescriptorOwner(&AbsSd, AdminsSid, FALSE))
        goto Quit;

    if (!SetSecurityDescriptorGroup(&AbsSd, SystemSid, FALSE))
        goto Quit;

    /* Retrieve the size needed for the relative SD */
    if (MakeSelfRelativeSD(&AbsSd, NULL, &RelSDSize) ||
        (GetLastError() != ERROR_INSUFFICIENT_BUFFER))
    {
        goto Quit;
    }

    /* Build the relative SD */
    RelSd = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, RelSDSize);
    if (!RelSd || !MakeSelfRelativeSD(&AbsSd, RelSd, &RelSDSize))
    {
        if (RelSd)
            HeapFree(GetProcessHeap(), 0, RelSd);
        goto Quit;
    }

    *PowrProfSd = RelSd;
    Success = TRUE;

Quit:
    if (Dacl)
        HeapFree(GetProcessHeap(), 0, Dacl);

    if (AdminsSid)
        FreeSid(AdminsSid);

    if (SystemSid)
        FreeSid(SystemSid);

    if (AuthenticatedUsersSid)
        FreeSid(AuthenticatedUsersSid);

    return Success;
}

/**
 * @brief
 * Creates or opens a registry-synchronizing semaphore, with access for
 * SYNCHRONIZE | READ_CONTROL | SEMAPHORE_MODIFY_STATE | SEMAPHORE_QUERY_STATE
 * by everyone.
 *
 * @note
 * Because this semaphore aims at synchronizing registry accesses for both
 * the global HKEY_LOCAL_MACHINE and the per-user HKEY_CURRENT_USER, this
 * Windows <= 2003 - compatible mechanism isn't fully reliable. On Win7+,
 * synchronization is ensured with the help of the "User-mode Power Service"
 * ("Power", umpo.dll), using RPC calls.
 * https://redplait.blogspot.com/2010/11/umpodll-rpc-interfaces.html
 **/
static BOOLEAN
CreatePwrProfSemaphore(VOID)
{
    SECURITY_ATTRIBUTES SecAttrs;
    PSECURITY_DESCRIPTOR Sd;
    HANDLE hSemaphore;
    DWORD dwError;

    while (TRUE)
    {
    /* Return early if we have already obtained the semaphore handle */
    if (PPRegSemaphore)
        return TRUE;

    /*
     * Suppose first that the semaphore already exists and try only to open it
     * with the necessary access rights. The semaphore may have been created
     * by another instance from a different user (e.g. powrprof.dll loaded by
     * a LocalSystem service) and attempting to create-or-open it instead would
     * fail with ERROR_ACCESS_DENIED.
     */
    hSemaphore = OpenSemaphoreW(SYNCHRONIZE | SEMAPHORE_MODIFY_STATE | SEMAPHORE_QUERY_STATE,
                                FALSE, L"PowerProfileRegistrySemaphore");
    if (hSemaphore)
        break;
    dwError = GetLastError();
    if (dwError == ERROR_ACCESS_DENIED)
    {
        ERR("Couldn't open POWRPROF semaphore: %ld\n", dwError);
        return FALSE;
    }

    /* The semaphore may not exist. Create it so that all logged-in users
     * can access it with the necessary but limited access rights. */
    if (!CreatePwrProfSemaphoreSecurity(&Sd))
    {
        ERR("Couldn't create POWRPROF semaphore security descriptor\n");
        return FALSE;
    }
    // TODO: Consider using no SD (or no security attributes i.e. falling back to defaults?) if creating the SD failed.

    SecAttrs.nLength = sizeof(SecAttrs);
    SecAttrs.lpSecurityDescriptor = Sd;
    SecAttrs.bInheritHandle = FALSE;

    hSemaphore = CreateSemaphoreW(&SecAttrs, 1, 1, L"PowerProfileRegistrySemaphore");
    dwError = GetLastError();
    HeapFree(GetProcessHeap(), 0, Sd);
    if (hSemaphore)
        break;

    /* If a process from a different user created the semaphore in the
     * meantime, we failed with ERROR_ACCESS_DENIED. Then, retry again
     * by only opening the semaphore this time. Otherwise, bail out. */
    if (dwError != ERROR_ACCESS_DENIED)
    {
        ERR("Couldn't create POWRPROF semaphore: %ld\n", dwError);
        return FALSE;
    }
    }

    /* Store the handle; if another thread already succeeded, close the handle */
    if (InterlockedCompareExchangePointer((PVOID*)&PPRegSemaphore, hSemaphore, NULL) != NULL)
        CloseHandle(hSemaphore);
    return TRUE;
}

static BOOLEAN
AcquirePwrProfSemaphore(VOID)
{
    if (!PPRegSemaphore && !CreatePwrProfSemaphore())
        return FALSE;
    return (WaitForSingleObject(PPRegSemaphore, INFINITE) == WAIT_OBJECT_0);
}

static DWORD
AcquirePwrProfSemaphoreError(VOID)
{
    DWORD Error;

    if (AcquirePwrProfSemaphore())
        return ERROR_SUCCESS;
    Error = GetLastError();
    return Error ? Error : ERROR_GEN_FAILURE;
}


BOOLEAN WINAPI WritePwrPolicy(PUINT puiID, PPOWER_POLICY pPowerPolicy);

NTSTATUS WINAPI
CallNtPowerInformation(POWER_INFORMATION_LEVEL InformationLevel,
                       PVOID lpInputBuffer,
                       ULONG nInputBufferSize,
                       PVOID lpOutputBuffer,
                       ULONG nOutputBufferSize)
{
    BOOLEAN old;

	//Lohnegrim: In order to get the right results, we have to adjust our Privileges
    RtlAdjustPrivilege(SE_SHUTDOWN_PRIVILEGE, TRUE, FALSE, &old);
    RtlAdjustPrivilege(SE_CREATE_PAGEFILE_PRIVILEGE, TRUE, FALSE, &old);

    return NtPowerInformation(InformationLevel,
                              lpInputBuffer,
                              nInputBufferSize,
                              lpOutputBuffer,
                              nOutputBufferSize);
}

BOOLEAN WINAPI
CanUserWritePwrScheme(VOID)
{
    HKEY hKey = NULL;
    LONG Ret;

    TRACE("()\n");

    Ret = RegOpenKeyExW(HKEY_LOCAL_MACHINE, szPowerCfgSubKey, 0, KEY_READ | KEY_WRITE, &hKey);
    if (Ret != ERROR_SUCCESS)
    {
        TRACE("RegOpenKeyEx failed: %d\n", Ret);
        SetLastError(Ret);
        return FALSE;
    }

    RegCloseKey(hKey);
    return TRUE;
}

BOOLEAN WINAPI
DeletePwrScheme(UINT uiIndex)
{
    WCHAR Buf[MAX_PATH];
    UINT Current;
    LONG Err;

    swprintf(Buf, L"Control Panel\\PowerCfg\\PowerPolicies\\%u", uiIndex);

    if (!GetActivePwrScheme(&Current))
        return FALSE;

    if (Current == uiIndex)
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Err = RegDeleteKey(HKEY_CURRENT_USER, (LPCTSTR)Buf);
    if (Err != ERROR_SUCCESS)
    {
        TRACE("RegDeleteKey failed: %d\n", Err);
        SetLastError(Err);
        return FALSE;
    }

    return TRUE;
}

static BOOLEAN
POWRPROF_GetUserPowerPolicy(LPWSTR szNum,
                            PUSER_POWER_POLICY puserPwrPolicy,
                            DWORD cchName, LPWSTR szName,
                            DWORD cchDesc, LPWSTR szDesc)
{
    HKEY hSubKey = NULL;
    DWORD dwSize;
    LONG Err;
    WCHAR szPath[MAX_PATH];
    BOOL bRet = FALSE;

    swprintf(szPath, L"Control Panel\\PowerCfg\\PowerPolicies\\%s", szNum);

    Err = RegOpenKeyExW(HKEY_CURRENT_USER, szPath, 0, KEY_READ, &hSubKey);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegOpenKeyExW failed: %d\n", Err);
        SetLastError(Err);
        return FALSE;
    }

    dwSize = cchName * sizeof(WCHAR);
    Err = RegQueryValueExW(hSubKey, L"Name", NULL, NULL, (LPBYTE)szName, &dwSize);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegQueryValueExW failed: %d\n", Err);
        SetLastError(Err);
        goto cleanup;
    }

    dwSize = cchDesc * sizeof(WCHAR);
    Err = RegQueryValueExW(hSubKey, L"Description", NULL, NULL, (LPBYTE)szDesc, &dwSize);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegQueryValueExW failed: %d\n", Err);
        SetLastError(Err);
        goto cleanup;
    }

    dwSize = sizeof(USER_POWER_POLICY);
    Err = RegQueryValueExW(hSubKey, L"Policies", NULL, NULL, (LPBYTE)puserPwrPolicy, &dwSize);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegQueryValueExW failed: %d\n", Err);
        SetLastError(Err);
        goto cleanup;
    }

    bRet = TRUE;

cleanup:
    RegCloseKey(hSubKey);

    return bRet;
}

static BOOLEAN
POWRPROF_GetMachinePowerPolicy(LPWSTR szNum, PMACHINE_POWER_POLICY pmachinePwrPolicy)
{
    HKEY hKey;
    LONG Err;
    WCHAR szPath[MAX_PATH];
    DWORD dwSize;

    swprintf(szPath, L"Software\\Microsoft\\Windows\\CurrentVersion\\Controls Folder\\PowerCfg\\PowerPolicies\\%s", szNum);

    Err = RegOpenKeyExW(HKEY_LOCAL_MACHINE, szPath, 0, KEY_READ, &hKey);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegOpenKeyExW failed: %d\n", Err);
        SetLastError(Err);
        return FALSE;
    }

    dwSize = sizeof(MACHINE_POWER_POLICY);
    Err = RegQueryValueExW(hKey, L"Policies", NULL, NULL, (LPBYTE)pmachinePwrPolicy, &dwSize);

    if (Err != ERROR_SUCCESS)
    {
        ERR("RegQueryValueExW failed: %d\n", Err);
        SetLastError(Err);
        RegCloseKey(hKey);
        return FALSE;
    }

    RegCloseKey(hKey);

    return TRUE;
}

BOOLEAN WINAPI
EnumPwrSchemes(PWRSCHEMESENUMPROC lpfnPwrSchemesEnumProc,
               LPARAM lParam)
{
    HKEY hKey;
    LONG Err;
    DWORD dwSize, dwNameSize = MAX_PATH, dwDescSize = MAX_PATH, dwIndex = 0;
    WCHAR szNum[3 + 1], szName[MAX_PATH], szDesc[MAX_PATH];
    POWER_POLICY PwrPolicy;
    USER_POWER_POLICY userPwrPolicy;
    MACHINE_POWER_POLICY machinePwrPolicy;
    BOOLEAN bRet = FALSE;

    if (!lpfnPwrSchemesEnumProc)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!AcquirePwrProfSemaphore())
        return FALSE;

    Err = RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\PowerCfg\\PowerPolicies", 0, KEY_READ, &hKey);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegOpenKeyW failed: %d\n", Err);
        SetLastError(Err);
        ReleaseSemaphore(PPRegSemaphore, 1, NULL);
        return FALSE;
    }

    dwSize = sizeof(szNum) / sizeof(WCHAR);

    while (RegEnumKeyExW(hKey, dwIndex, szNum, &dwSize, NULL, NULL, NULL, NULL) == ERROR_SUCCESS)
    {
        if (!POWRPROF_GetUserPowerPolicy(szNum, &userPwrPolicy,
                                         dwNameSize, szName,
                                         dwDescSize, szDesc))
        {
            WARN("POWRPROF_GetUserPowerPolicy failed\n");
            goto cleanup;
        }

        if (!POWRPROF_GetMachinePowerPolicy(szNum, &machinePwrPolicy))
        {
            WARN("POWRPROF_GetMachinePowerPolicy failed\n");
            goto cleanup;
        }

        memcpy(&PwrPolicy.user, &userPwrPolicy, sizeof(USER_POWER_POLICY));
        memcpy(&PwrPolicy.mach, &machinePwrPolicy, sizeof(MACHINE_POWER_POLICY));

        if (!lpfnPwrSchemesEnumProc(_wtoi(szNum), (wcslen(szName) + 1) * sizeof(WCHAR), szName, (wcslen(szDesc) + 1) * sizeof(WCHAR), szDesc, &PwrPolicy, lParam))
            goto cleanup;
        else
            bRet = TRUE;

        dwSize = sizeof(szNum) / sizeof(WCHAR);
        dwIndex++;
    }

cleanup:
    RegCloseKey(hKey);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);

    return bRet;
}

BOOLEAN WINAPI
GetActivePwrScheme(PUINT puiID)
{
    HKEY hKey;
    WCHAR szBuf[MAX_PATH];
    DWORD dwSize;
    LONG Err;

    TRACE("GetActivePwrScheme(%u)", puiID);

    Err = RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\PowerCfg", 0, KEY_READ, &hKey);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegOpenKey failed: %d\n", Err);
        SetLastError(Err);
        return FALSE;
    }

    dwSize = sizeof(szBuf);
    Err = RegQueryValueExW(hKey, L"CurrentPowerPolicy",
                           NULL, NULL,
                           (LPBYTE)&szBuf, &dwSize);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegQueryValueEx failed: %d\n", Err);
        RegCloseKey(hKey);
        SetLastError(Err);
        return FALSE;
    }

    RegCloseKey(hKey);
    *puiID = _wtoi(szBuf);

    return TRUE;
}

BOOLEAN WINAPI
GetCurrentPowerPolicies(PGLOBAL_POWER_POLICY pGlobalPowerPolicy,
                        PPOWER_POLICY pPowerPolicy)
{
    /*
    SYSTEM_POWER_POLICY ACPower, DCPower;

    FIXME("(%p, %p) stub!\n", pGlobalPowerPolicy, pPowerPolicy);

    NtPowerInformation(SystemPowerPolicyAc, 0, 0, &ACPower, sizeof(SYSTEM_POWER_POLICY));
    NtPowerInformation(SystemPowerPolicyDc, 0, 0, &DCPower, sizeof(SYSTEM_POWER_POLICY));

    return FALSE;
    */
/*
   Lohnegrim: I don't know why this Function should call NtPowerInformation, because as far as I know,
      it simply returns the GlobalPowerPolicy and the AktivPowerScheme!
 */
    UINT uiID;

    if (pGlobalPowerPolicy != NULL)
    {
        if (!ReadGlobalPwrPolicy(pGlobalPowerPolicy))
            return FALSE;
    }
    if (pPowerPolicy != NULL)
    {
        if (!GetActivePwrScheme(&uiID))
            return FALSE;

        if (!ReadPwrScheme(uiID, pPowerPolicy))
            return FALSE;
    }

    return TRUE;
}

BOOLEAN WINAPI
GetPwrCapabilities(PSYSTEM_POWER_CAPABILITIES lpSystemPowerCapabilities)
{
    NTSTATUS Status;

    TRACE("(%p)\n", lpSystemPowerCapabilities);

    if (!lpSystemPowerCapabilities)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Status = NtPowerInformation(SystemPowerCapabilities, 0, 0, lpSystemPowerCapabilities, sizeof(SYSTEM_POWER_CAPABILITIES));
    if(!NT_SUCCESS(Status))
    {
        SetLastError(RtlNtStatusToDosError(Status));
        return FALSE;
    }

    return TRUE;
}

BOOLEAN WINAPI
GetPwrDiskSpindownRange(PUINT RangeMax, PUINT RangeMin)
{
    HKEY hKey;
    BYTE lpValue[40];
    LONG Ret;
    DWORD cbValue = sizeof(lpValue);

    TRACE("(%p, %p)\n", RangeMax, RangeMin);

    if (RangeMax == NULL || RangeMin == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!AcquirePwrProfSemaphore())
        return FALSE;

    Ret = RegOpenKeyExW(HKEY_LOCAL_MACHINE, szPowerCfgSubKey, 0, KEY_READ, &hKey);
    if (Ret != ERROR_SUCCESS)
    {
        TRACE("RegOpenKeyEx failed: %d\n", Ret);
        TRACE("Using defaults: 3600, 3\n");
        *RangeMax = 3600;
        *RangeMin = 3;
        ReleaseSemaphore(PPRegSemaphore, 1, NULL);
        return TRUE;
    }

    Ret = RegQueryValueExW(hKey, szDiskMax, 0, 0, lpValue, &cbValue);
    if (Ret != ERROR_SUCCESS)
    {
        TRACE("Couldn't open DiskSpinDownMax: %d\n", Ret);
        TRACE("Using default: 3600\n");
        *RangeMax = 3600;
    }
    else
    {
        *RangeMax = _wtoi((LPCWSTR)lpValue);
    }

    cbValue = sizeof(lpValue);

    Ret = RegQueryValueExW(hKey, szDiskMin, 0, 0, lpValue, &cbValue);
    if (Ret != ERROR_SUCCESS)
    {
        TRACE("Couldn't open DiskSpinDownMin: %d\n", Ret);
        TRACE("Using default: 3\n");
        *RangeMin = 3;
    }
    else
    {
        *RangeMin = _wtoi((LPCWSTR)lpValue);
    }

    RegCloseKey(hKey);

    ReleaseSemaphore(PPRegSemaphore, 1, NULL);

    return TRUE;
}

BOOLEAN WINAPI
IsAdminOverrideActive(PADMINISTRATOR_POWER_POLICY p)
{
    TRACE("(%p)\n", p);
    return FALSE;
}

BOOLEAN WINAPI
IsPwrHibernateAllowed(VOID)
{
    SYSTEM_POWER_CAPABILITIES PowerCaps;
    NTSTATUS Status;
    BOOLEAN old;

    RtlAdjustPrivilege(SE_SHUTDOWN_PRIVILEGE, TRUE, FALSE, &old);

    Status = NtPowerInformation(SystemPowerCapabilities, NULL, 0, &PowerCaps, sizeof(PowerCaps));
    if (!NT_SUCCESS(Status))
    {
        SetLastError(RtlNtStatusToDosError(Status));
        return FALSE;
    }

    return IS_PWR_HIBERNATE_ALLOWED(&PowerCaps);
}

BOOLEAN WINAPI
IsPwrShutdownAllowed(VOID)
{
    SYSTEM_POWER_CAPABILITIES PowerCaps;
    NTSTATUS Status;
    BOOLEAN old;

    RtlAdjustPrivilege(SE_SHUTDOWN_PRIVILEGE, TRUE, FALSE, &old);

    Status = NtPowerInformation(SystemPowerCapabilities, NULL, 0, &PowerCaps, sizeof(PowerCaps));
    if (!NT_SUCCESS(Status))
    {
        SetLastError(RtlNtStatusToDosError(Status));
        return FALSE;
    }

    return IS_PWR_POWEROFF_ALLOWED(&PowerCaps);
}

BOOLEAN WINAPI
IsPwrSuspendAllowed(VOID)
{
    SYSTEM_POWER_CAPABILITIES PowerCaps;
    NTSTATUS Status;
    BOOLEAN old;

    RtlAdjustPrivilege(SE_SHUTDOWN_PRIVILEGE, TRUE, FALSE, &old);

    Status = NtPowerInformation(SystemPowerCapabilities, NULL, 0, &PowerCaps, sizeof(PowerCaps));
    if (!NT_SUCCESS(Status))
    {
        SetLastError(RtlNtStatusToDosError(Status));
        return FALSE;
    }

    // NOTE for possible future wine-syncs: wine erroneously use '&&'
    // instead of: PowerCaps.SystemS1 || PowerCaps.SystemS2 || PowerCaps.SystemS3;
    return IS_PWR_SUSPEND_ALLOWED(&PowerCaps);
}

DWORD WINAPI
PowerGetActiveScheme(HKEY UserRootPowerKey, GUID **polguid)
{
#ifdef __LIBERNT__
    GUID Scheme;
    DWORD Error;

    UNREFERENCED_PARAMETER(UserRootPowerKey);
    if (!polguid)
        return ERROR_INVALID_PARAMETER;
    *polguid = NULL;
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_ReadActiveScheme(&Scheme, NULL);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    *polguid = LocalAlloc(LMEM_FIXED, sizeof(**polguid));
    if (!*polguid)
        return ERROR_NOT_ENOUGH_MEMORY;
    **polguid = Scheme;
    return ERROR_SUCCESS;
#else
   FIXME("(%p,%p) stub!\n", UserRootPowerKey, polguid);
   return ERROR_CALL_NOT_IMPLEMENTED;
#endif
}

DWORD WINAPI PowerSetActiveScheme(HKEY UserRootPowerKey, const GUID *polguid)
{
#ifdef __LIBERNT__
    DWORD Error;

    UNREFERENCED_PARAMETER(UserRootPowerKey);
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_ApplyScheme(polguid, TRUE);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
#else
   FIXME("(%p,%s) stub!\n", UserRootPowerKey, wine_dbgstr_guid(polguid));
   return ERROR_SUCCESS;
#endif
}

static DWORD
POWRPROF_DeleteSchemeKey(
    const GUID *Scheme)
{
    WCHAR SchemeString[39];
    WCHAR Path[MAX_PATH];

    POWRPROF_FormatGuid(SchemeString, Scheme);
    swprintf(Path, L"%s\\%s", szModernPowerSchemes, SchemeString);
    return RegDeleteTreeW(HKEY_CURRENT_USER, Path);
}

static DWORD
POWRPROF_DeleteBuiltinScheme(
    const GUID *Scheme)
{
    HKEY Key;
    DWORD Value = 1, Error;

    ASSERT(POWRPROF_FindBuiltinScheme(Scheme));
    Error = POWRPROF_DeleteSchemeKey(Scheme);
    if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND && Error != ERROR_PATH_NOT_FOUND)
        return Error;
    Error = POWRPROF_OpenSchemeKey(Scheme, KEY_SET_VALUE, TRUE, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, szDeleted, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);
    return Error;
}

static DWORD
POWRPROF_SetMissingSchemeText(
    HKEY Key,
    LPCWSTR ValueName,
    LPCWSTR Text)
{
    DWORD Error;

    Error = RegQueryValueExW(Key, ValueName, NULL, NULL, NULL, NULL);
    if (Error != ERROR_FILE_NOT_FOUND)
        return Error;
    return RegSetValueExW(Key, ValueName, 0, REG_SZ, (const BYTE *)Text, (strlenW(Text) + 1) * sizeof(WCHAR));
}

static DWORD
POWRPROF_CopyScheme(
    const GUID *Source,
    const GUID *Destination)
{
    const POWRPROF_SCHEME_DEFAULTS *Defaults;
    HKEY SourceKey, DestinationKey;
    DWORD Error;

    Defaults = POWRPROF_FindScheme(Source);
    if (!Defaults)
        return ERROR_FILE_NOT_FOUND;
    if (POWRPROF_FindScheme(Destination))
        return ERROR_ALREADY_EXISTS;
    Error = POWRPROF_OpenSchemeKey(Destination, KEY_QUERY_VALUE, FALSE, &DestinationKey);
    if (Error == ERROR_SUCCESS)
    {
        RegCloseKey(DestinationKey);
        if (!POWRPROF_FindBuiltinScheme(Destination))
            return ERROR_ALREADY_EXISTS;
        Error = POWRPROF_DeleteSchemeKey(Destination);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    Error = POWRPROF_OpenSchemeKey(Destination, KEY_ALL_ACCESS, TRUE, &DestinationKey);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_OpenSchemeKey(Source, KEY_READ, FALSE, &SourceKey);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegCopyTreeW(SourceKey, NULL, DestinationKey);
        RegCloseKey(SourceKey);
    }
    else if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND)
    {
        Error = ERROR_SUCCESS;
    }
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(DestinationKey, szPersonality, 0, REG_BINARY, (const BYTE *)Defaults->Guid, sizeof(*Defaults->Guid));
    if (Error == ERROR_SUCCESS)
        Error = POWRPROF_SetMissingSchemeText(DestinationKey, szFriendlyName, Defaults->Name);
    if (Error == ERROR_SUCCESS)
        Error = POWRPROF_SetMissingSchemeText(DestinationKey, szSettingDescription, Defaults->Description);
    RegCloseKey(DestinationKey);
    if (Error != ERROR_SUCCESS)
        (void)POWRPROF_DeleteSchemeKey(Destination);
    ASSERT(Error != ERROR_SUCCESS || POWRPROF_FindScheme(Destination) == Defaults);
    return Error;
}

DWORD WINAPI
PowerDuplicateScheme(HKEY RootPowerKey, const GUID *SourceSchemeGuid, GUID **DestinationSchemeGuid)
{
    GUID *Allocated = NULL;
    GUID Destination;
    RPC_STATUS RpcStatus;
    DWORD Error;

    TRACE("(%p,%s,%p)\n", RootPowerKey, debugstr_guid(SourceSchemeGuid), DestinationSchemeGuid);
    UNREFERENCED_PARAMETER(RootPowerKey);
    if (!SourceSchemeGuid || !DestinationSchemeGuid)
        return ERROR_INVALID_PARAMETER;
    if (*DestinationSchemeGuid)
    {
        Destination = **DestinationSchemeGuid;
    }
    else
    {
        RpcStatus = UuidCreate(&Destination);
        if (RpcStatus != RPC_S_OK && RpcStatus != RPC_S_UUID_LOCAL_ONLY)
            return RpcStatus;
        Allocated = LocalAlloc(LMEM_FIXED, sizeof(*Allocated));
        if (!Allocated)
            return ERROR_NOT_ENOUGH_MEMORY;
    }
    Error = AcquirePwrProfSemaphoreError();
    if (Error == ERROR_SUCCESS)
    {
        Error = POWRPROF_CopyScheme(SourceSchemeGuid, &Destination);
        ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    }
    if (Error != ERROR_SUCCESS)
    {
        LocalFree(Allocated);
        return Error;
    }
    if (Allocated)
    {
        *Allocated = Destination;
        *DestinationSchemeGuid = Allocated;
    }
    return ERROR_SUCCESS;
}

DWORD WINAPI
PowerDeleteScheme(HKEY RootPowerKey, const GUID *SchemeGuid)
{
    GUID Active;
    DWORD Error;

    TRACE("(%p,%s)\n", RootPowerKey, debugstr_guid(SchemeGuid));
    UNREFERENCED_PARAMETER(RootPowerKey);
    if (!SchemeGuid)
        return ERROR_INVALID_PARAMETER;
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!POWRPROF_FindScheme(SchemeGuid))
        Error = ERROR_FILE_NOT_FOUND;
    else
        Error = POWRPROF_ReadActiveScheme(&Active, NULL);
    if (Error == ERROR_SUCCESS && IsEqualGUID(&Active, SchemeGuid))
        Error = ERROR_NOT_SUPPORTED;
    else if (Error == ERROR_SUCCESS && POWRPROF_FindBuiltinScheme(SchemeGuid))
        Error = POWRPROF_DeleteBuiltinScheme(SchemeGuid);
    else if (Error == ERROR_SUCCESS)
        Error = POWRPROF_DeleteSchemeKey(SchemeGuid);
    ASSERT(Error != ERROR_SUCCESS || !POWRPROF_FindScheme(SchemeGuid));
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
}

static DWORD
POWRPROF_ReadValue(
    const GUID *Scheme,
    const GUID *SubGroup,
    const GUID *PowerSettings,
    BOOL AcValue,
    PULONG Type,
    PUCHAR Buffer,
    DWORD *BufferSize)
{
    DWORD Value, Error;

    if (!BufferSize)
        return ERROR_INVALID_PARAMETER;
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_ReadValueIndex(Scheme, SubGroup, PowerSettings, AcValue, &Value);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Type)
        *Type = REG_DWORD;
    if (!Buffer || *BufferSize < sizeof(Value))
    {
        *BufferSize = sizeof(Value);
        return Buffer ? ERROR_MORE_DATA : ERROR_SUCCESS;
    }
    memcpy(Buffer, &Value, sizeof(Value));
    *BufferSize = sizeof(Value);
    return ERROR_SUCCESS;
}

DWORD WINAPI
PowerReadDCValue(HKEY RootPowerKey, const GUID *Scheme, const GUID *SubGroup, const GUID *PowerSettings, PULONG Type, PUCHAR Buffer, DWORD *BufferSize)
{
    TRACE("(%p,%s,%s,%s,%p,%p,%p)\n", RootPowerKey, debugstr_guid(Scheme), debugstr_guid(SubGroup), debugstr_guid(PowerSettings), Type, Buffer, BufferSize);
    return POWRPROF_ReadValue(Scheme, SubGroup, PowerSettings, FALSE, Type, Buffer, BufferSize);
}

static DWORD
POWRPROF_ReturnString(
    LPCWSTR String,
    UCHAR *Buffer,
    DWORD *BufferSize)
{
    DWORD Needed;

    if (!BufferSize)
        return ERROR_INVALID_PARAMETER;
    Needed = (strlenW(String) + 1) * sizeof(WCHAR);
    if (!Buffer || *BufferSize < Needed)
    {
        *BufferSize = Needed;
        return Buffer ? ERROR_MORE_DATA : ERROR_SUCCESS;
    }
    memcpy(Buffer, String, Needed);
    *BufferSize = Needed;
    return ERROR_SUCCESS;
}

static DWORD
POWRPROF_OpenSchemeKey(
    const GUID *Scheme,
    REGSAM Access,
    BOOL Create,
    HKEY *Key)
{
    WCHAR SchemeString[39];
    WCHAR Path[MAX_PATH];
    DWORD Disposition;

    POWRPROF_FormatGuid(SchemeString, Scheme);
    swprintf(Path, L"%s\\%s", szModernPowerSchemes, SchemeString);
    if (Create)
        return RegCreateKeyExW(HKEY_CURRENT_USER, Path, 0, NULL, 0, Access, NULL, Key, &Disposition);
    return RegOpenKeyExW(HKEY_CURRENT_USER, Path, 0, Access, Key);
}

static DWORD
POWRPROF_ReadDefinedText(
    const GUID *Scheme,
    const GUID *SubGroup,
    const GUID *PowerSettings,
    BOOL Description,
    UCHAR *Buffer,
    DWORD *BufferSize)
{
    HKEY Key;
    DWORD Type, Size, Error;

    if (!BufferSize)
        return ERROR_INVALID_PARAMETER;
    if (PowerSettings || SubGroup)
        Error = POWRPROF_OpenDefinitionKey(SubGroup, PowerSettings, NULL, KEY_QUERY_VALUE, FALSE, &Key);
    else if (Scheme)
        Error = POWRPROF_OpenSchemeKey(Scheme, KEY_QUERY_VALUE, FALSE, &Key);
    else
        return ERROR_INVALID_PARAMETER;
    if (Error != ERROR_SUCCESS)
        return ERROR_FILE_NOT_FOUND;

    Size = Buffer ? *BufferSize : 0;
    Error = RegQueryValueExW(Key, Description ? szSettingDescription : szFriendlyName, NULL, &Type, Buffer, &Size);
    RegCloseKey(Key);
    if (Error == ERROR_SUCCESS || Error == ERROR_MORE_DATA)
    {
        if (Type != REG_SZ && Type != REG_EXPAND_SZ)
            return ERROR_FILE_NOT_FOUND;
        *BufferSize = Size;
        return (Error == ERROR_MORE_DATA && Buffer) ? ERROR_MORE_DATA : ERROR_SUCCESS;
    }
    return ERROR_FILE_NOT_FOUND;
}

static DWORD
POWRPROF_ReadText(
    const GUID *Scheme,
    const GUID *SubGroup,
    const GUID *PowerSettings,
    BOOL Description,
    UCHAR *Buffer,
    DWORD *BufferSize)
{
    UINT Index;
    DWORD Error;

    Error = POWRPROF_ReadDefinedText(Scheme, SubGroup, PowerSettings, Description, Buffer, BufferSize);
    if (Error != ERROR_FILE_NOT_FOUND)
        return Error;

    if (PowerSettings)
    {
        for (Index = 0; Index < sizeof(PowrProfSettings) / sizeof(PowrProfSettings[0]); Index++)
        {
            if (IsEqualGUID(PowrProfSettings[Index].Setting, PowerSettings) &&
                (!SubGroup || IsEqualGUID(PowrProfSettings[Index].Subgroup, SubGroup)))
                return POWRPROF_ReturnString(Description ? PowrProfSettings[Index].Description : PowrProfSettings[Index].Name, Buffer, BufferSize);
        }
        return ERROR_FILE_NOT_FOUND;
    }
    if (SubGroup)
    {
        for (Index = 0; Index < sizeof(PowrProfSubgroups) / sizeof(PowrProfSubgroups[0]); Index++)
        {
            if (IsEqualGUID(PowrProfSubgroups[Index].Subgroup, SubGroup))
                return POWRPROF_ReturnString(Description ? PowrProfSubgroups[Index].Description : PowrProfSubgroups[Index].Name, Buffer, BufferSize);
        }
        return ERROR_FILE_NOT_FOUND;
    }
    if (Scheme)
    {
        const POWRPROF_SCHEME_DEFAULTS *Defaults = POWRPROF_FindScheme(Scheme);
        if (!Defaults)
            return ERROR_FILE_NOT_FOUND;
        return POWRPROF_ReturnString(Description ? Defaults->Description : Defaults->Name, Buffer, BufferSize);
    }
    return ERROR_INVALID_PARAMETER;
}

DWORD WINAPI PowerReadFriendlyName(HKEY RootPowerKey, const GUID *Scheme,
	const GUID *SubGroup, const GUID *PowerSettings, UCHAR *Buffer,
	DWORD *BufferSize)
{
    TRACE("(%p,%s,%s,%s,%p,%p)\n", RootPowerKey, debugstr_guid(Scheme), debugstr_guid(SubGroup), debugstr_guid(PowerSettings), Buffer, BufferSize);
    return POWRPROF_ReadText(Scheme, SubGroup, PowerSettings, FALSE, Buffer, BufferSize);
}

DWORD WINAPI PowerReadDescription(HKEY RootPowerKey, const GUID *Scheme,
	const GUID *SubGroup, const GUID *PowerSettings, UCHAR *Buffer,
	DWORD *BufferSize)
{
    TRACE("(%p,%s,%s,%s,%p,%p)\n", RootPowerKey, debugstr_guid(Scheme), debugstr_guid(SubGroup), debugstr_guid(PowerSettings), Buffer, BufferSize);
    return POWRPROF_ReadText(Scheme, SubGroup, PowerSettings, TRUE, Buffer, BufferSize);
}

/* ACPI specification: byte offset of Preferred_PM_Profile in the FADT */
#define POWRPROF_FADT_PREFERRED_PROFILE 45

/* The firmware's preferred profile names the role; without one, battery devices that are not a UPS make it mobile */
POWER_PLATFORM_ROLE WINAPI PowerDeterminePlatformRoleEx(ULONG version)
{
    SYSTEM_POWER_CAPABILITIES Capabilities;
    UCHAR Profile = PlatformRoleUnspecified;
    ULONG Maximum;
    PUCHAR Fadt;
    UINT Size;

    TRACE("(%lu)\n", version);

    /* The version only bounds the roles a preferred profile may name; any other version is answered too */
    Maximum = (version == POWER_PLATFORM_ROLE_V1) ? POWER_PLATFORM_ROLE_V1_MAX : POWER_PLATFORM_ROLE_V2_MAX;

    Size = GetSystemFirmwareTable('ACPI', 'PCAF', NULL, 0);
    if (Size > POWRPROF_FADT_PREFERRED_PROFILE && (Fadt = HeapAlloc(GetProcessHeap(), 0, Size)) != NULL)
    {
        if (GetSystemFirmwareTable('ACPI', 'PCAF', Fadt, Size) == Size)
            Profile = Fadt[POWRPROF_FADT_PREFERRED_PROFILE];
        HeapFree(GetProcessHeap(), 0, Fadt);
    }
    if (Profile != PlatformRoleUnspecified && Profile < Maximum)
        return (POWER_PLATFORM_ROLE)Profile;

    /* TODO: a preferred profile beyond the roles of the version asked for is not mapped */
    if (!GetPwrCapabilities(&Capabilities))
        return PlatformRoleDesktop;
    return (Capabilities.SystemBatteriesPresent && !Capabilities.BatteriesAreShortTerm) ? PlatformRoleMobile : PlatformRoleDesktop;
}

/* The event only reports a thermal condition: the shutdown and hibernate types (0, 1) do not act on the machine */
DWORD WINAPI PowerReportThermalEvent(PTHERMAL_EVENT Event)
{
    if (!Event || !Event->Initiator)
        return ERROR_INVALID_PARAMETER;
    if (Event->Type > 1 && Event->Type != MAXULONG)
        return ERROR_INVALID_PARAMETER;

    TRACE("Thermal event %lu from %s: %lu, trip point %lu\n", Event->Type, debugstr_w(Event->Initiator),
          Event->Temperature, Event->TripPointTemperature);
    /* TODO: the event is not handed to the power manager to record (the ThermalEvent level's input layout is private) */
    return ERROR_SUCCESS;
}

static VOID
POWRPROF_FormatPossibleKey(
    WCHAR SubKey[32],
    ULONG PossibleSettingIndex);

/* A definition in the registry wins over the built-in one */
static DWORD
POWRPROF_ReadDefinitionValue(
    const GUID *Subgroup,
    const GUID *Setting,
    LPCWSTR SubKey,
    LPCWSTR ValueName,
    DWORD *Type,
    BYTE *Buffer,
    DWORD *Size)
{
    HKEY Key;
    DWORD Error;

    if (POWRPROF_OpenDefinitionKey(Subgroup, Setting, SubKey, KEY_QUERY_VALUE, FALSE, &Key) != ERROR_SUCCESS)
        return ERROR_FILE_NOT_FOUND;
    Error = RegQueryValueExW(Key, ValueName, NULL, Type, Buffer, Size);
    RegCloseKey(Key);
    return Error;
}

static const POWRPROF_SETTING_RANGE *
POWRPROF_FindRange(
    const GUID *Subgroup,
    const GUID *Setting)
{
    UINT Index;

    if (!POWRPROF_IsBuiltinDefinition(Subgroup, Setting))
        return NULL;
    for (Index = 0; Index < _countof(PowrProfRanges); Index++)
    {
        if (IsEqualGUID(PowrProfRanges[Index].Setting, Setting))
            return &PowrProfRanges[Index];
    }
    return NULL;
}

static const POWRPROF_SETTING_CHOICE *
POWRPROF_FindChoice(
    const GUID *Subgroup,
    const GUID *Setting,
    ULONG PossibleSettingIndex)
{
    UINT Index;

    if (!POWRPROF_IsBuiltinDefinition(Subgroup, Setting))
        return NULL;
    for (Index = 0; Index < _countof(PowrProfChoices); Index++)
    {
        if (IsEqualGUID(PowrProfChoices[Index].Setting, Setting) && PowrProfChoices[Index].Index == PossibleSettingIndex)
            return &PowrProfChoices[Index];
    }
    return NULL;
}

static DWORD
POWRPROF_ReadRange(
    const GUID *Subgroup,
    const GUID *Setting,
    LPCWSTR ValueName,
    LPDWORD Value)
{
    const POWRPROF_SETTING_RANGE *Range;
    DWORD Type, Size = sizeof(DWORD), Stored;

    if (!Value)
        return ERROR_INVALID_PARAMETER;
    if (!Setting)
        return ERROR_FILE_NOT_FOUND;
    if (POWRPROF_ReadDefinitionValue(Subgroup, Setting, NULL, ValueName, &Type, (BYTE *)&Stored, &Size) == ERROR_SUCCESS &&
        Type == REG_DWORD && Size == sizeof(DWORD))
    {
        *Value = Stored;
        return ERROR_SUCCESS;
    }
    Range = POWRPROF_FindRange(Subgroup, Setting);
    if (!Range)
        return ERROR_FILE_NOT_FOUND;
    if (!wcscmp(ValueName, L"ValueMin"))
        *Value = Range->Minimum;
    else if (!wcscmp(ValueName, L"ValueMax"))
        *Value = Range->Maximum;
    else
        *Value = Range->Increment;
    return ERROR_SUCCESS;
}

/* A text the registry holds is returned as stored; a built-in one is copied in */
static DWORD
POWRPROF_ReadDefinitionText(
    const GUID *Subgroup,
    const GUID *Setting,
    LPCWSTR SubKey,
    LPCWSTR ValueName,
    LPCWSTR Builtin,
    UCHAR *Buffer,
    DWORD *BufferSize)
{
    DWORD Type, Size, Error;

    if (!BufferSize)
        return ERROR_INVALID_PARAMETER;
    if (!Setting)
        return ERROR_FILE_NOT_FOUND;
    Size = Buffer ? *BufferSize : 0;
    Error = POWRPROF_ReadDefinitionValue(Subgroup, Setting, SubKey, ValueName, &Type, Buffer, &Size);
    if ((Error == ERROR_SUCCESS || Error == ERROR_MORE_DATA) && (Type == REG_SZ || Type == REG_EXPAND_SZ))
    {
        *BufferSize = Size;
        return (Error == ERROR_MORE_DATA && Buffer) ? ERROR_MORE_DATA : ERROR_SUCCESS;
    }
    if (!Builtin)
        return ERROR_FILE_NOT_FOUND;
    return POWRPROF_ReturnString(Builtin, Buffer, BufferSize);
}

DWORD WINAPI PowerReadValueMin(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, LPDWORD ValueMinimum)
{
    TRACE("(%p,%s,%s,%p)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), ValueMinimum);
    return POWRPROF_ReadRange(SubGroupOfPowerSettingsGuid, PowerSettingGuid, L"ValueMin", ValueMinimum);
}

DWORD WINAPI PowerReadValueMax(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, LPDWORD ValueMaximum)
{
    TRACE("(%p,%s,%s,%p)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), ValueMaximum);
    return POWRPROF_ReadRange(SubGroupOfPowerSettingsGuid, PowerSettingGuid, L"ValueMax", ValueMaximum);
}

DWORD WINAPI PowerReadValueIncrement(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, LPDWORD ValueIncrement)
{
    TRACE("(%p,%s,%s,%p)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), ValueIncrement);
    return POWRPROF_ReadRange(SubGroupOfPowerSettingsGuid, PowerSettingGuid, L"ValueIncrement", ValueIncrement);
}

DWORD WINAPI PowerReadValueUnitsSpecifier(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, UCHAR *Buffer, LPDWORD BufferSize)
{
    const POWRPROF_SETTING_RANGE *Range = PowerSettingGuid ? POWRPROF_FindRange(SubGroupOfPowerSettingsGuid, PowerSettingGuid) : NULL;

    TRACE("(%p,%s,%s,%p,%p)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), Buffer, BufferSize);
    return POWRPROF_ReadDefinitionText(SubGroupOfPowerSettingsGuid, PowerSettingGuid, NULL, L"ValueUnits",
                                       Range ? Range->Units : NULL, Buffer, BufferSize);
}

DWORD WINAPI PowerReadPossibleFriendlyName(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, ULONG PossibleSettingIndex, PUCHAR Buffer, LPDWORD BufferSize)
{
    const POWRPROF_SETTING_CHOICE *Choice = PowerSettingGuid ? POWRPROF_FindChoice(SubGroupOfPowerSettingsGuid, PowerSettingGuid, PossibleSettingIndex) : NULL;
    WCHAR SubKey[32];

    TRACE("(%p,%s,%s,%lu,%p,%p)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), PossibleSettingIndex, Buffer, BufferSize);
    POWRPROF_FormatPossibleKey(SubKey, PossibleSettingIndex);
    return POWRPROF_ReadDefinitionText(SubGroupOfPowerSettingsGuid, PowerSettingGuid, SubKey, szFriendlyName,
                                       Choice ? Choice->Name : NULL, Buffer, BufferSize);
}

DWORD WINAPI PowerReadPossibleDescription(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, ULONG PossibleSettingIndex, PUCHAR Buffer, LPDWORD BufferSize)
{
    const POWRPROF_SETTING_CHOICE *Choice = PowerSettingGuid ? POWRPROF_FindChoice(SubGroupOfPowerSettingsGuid, PowerSettingGuid, PossibleSettingIndex) : NULL;
    WCHAR SubKey[32];

    TRACE("(%p,%s,%s,%lu,%p,%p)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), PossibleSettingIndex, Buffer, BufferSize);
    POWRPROF_FormatPossibleKey(SubKey, PossibleSettingIndex);
    return POWRPROF_ReadDefinitionText(SubGroupOfPowerSettingsGuid, PowerSettingGuid, SubKey, szSettingDescription,
                                       Choice ? Choice->Description : NULL, Buffer, BufferSize);
}

DWORD WINAPI PowerReadPossibleValue(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, PULONG Type, ULONG PossibleSettingIndex, PUCHAR Buffer, LPDWORD BufferSize)
{
    const POWRPROF_SETTING_CHOICE *Choice;
    WCHAR SubKey[32];
    DWORD StoredType, Size, Error;

    TRACE("(%p,%s,%s,%p,%lu,%p,%p)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), Type, PossibleSettingIndex, Buffer, BufferSize);

    if (!BufferSize)
        return ERROR_INVALID_PARAMETER;
    if (!PowerSettingGuid)
        return ERROR_FILE_NOT_FOUND;
    POWRPROF_FormatPossibleKey(SubKey, PossibleSettingIndex);
    Size = Buffer ? *BufferSize : 0;
    Error = POWRPROF_ReadDefinitionValue(SubGroupOfPowerSettingsGuid, PowerSettingGuid, SubKey, L"SettingValue", &StoredType, Buffer, &Size);
    if (Error == ERROR_SUCCESS || Error == ERROR_MORE_DATA)
    {
        if (Type)
            *Type = StoredType;
        *BufferSize = Size;
        return (Error == ERROR_MORE_DATA && Buffer) ? ERROR_MORE_DATA : ERROR_SUCCESS;
    }

    Choice = POWRPROF_FindChoice(SubGroupOfPowerSettingsGuid, PowerSettingGuid, PossibleSettingIndex);
    if (!Choice)
        return ERROR_FILE_NOT_FOUND;
    if (Type)
        *Type = REG_DWORD;
    if (Buffer && *BufferSize < sizeof(DWORD))
    {
        *BufferSize = sizeof(DWORD);
        return ERROR_MORE_DATA;
    }
    if (Buffer)
        memcpy(Buffer, &Choice->Value, sizeof(DWORD));
    *BufferSize = sizeof(DWORD);
    return ERROR_SUCCESS;
}

POWER_PLATFORM_ROLE WINAPI PowerDeterminePlatformRole(void)
{
    TRACE("()\n");

    return PowerDeterminePlatformRoleEx(POWER_PLATFORM_ROLE_V1);
}

static DWORD
POWRPROF_ReturnGuid(
    const GUID *Guid,
    UCHAR *buffer,
    DWORD *buffer_size)
{
    if (!buffer_size)
        return ERROR_INVALID_PARAMETER;
    if (!buffer || *buffer_size < sizeof(GUID))
    {
        *buffer_size = sizeof(GUID);
        return buffer ? ERROR_MORE_DATA : ERROR_SUCCESS;
    }
    memcpy(buffer, Guid, sizeof(GUID));
    *buffer_size = sizeof(GUID);
    return ERROR_SUCCESS;
}

static DWORD
POWRPROF_EnumerateCustomScheme(
    ULONG Index,
    UCHAR *Buffer,
    DWORD *BufferSize)
{
    WCHAR Name[40];
    UNICODE_STRING String;
    GUID Scheme;
    HKEY Key;
    DWORD Length, Error;
    ULONG Found = 0, KeyIndex;

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, szModernPowerSchemes, 0, KEY_ENUMERATE_SUB_KEYS, &Key);
    if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND)
        return ERROR_NO_MORE_ITEMS;
    if (Error != ERROR_SUCCESS)
        return Error;
    for (KeyIndex = 0;; KeyIndex++)
    {
        Length = _countof(Name);
        Error = RegEnumKeyExW(Key, KeyIndex, Name, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_MORE_DATA)
            continue;
        if (Error != ERROR_SUCCESS)
            break;
        RtlInitUnicodeString(&String, Name);
        if (!NT_SUCCESS(RtlGUIDFromString(&String, &Scheme)))
            continue;
        if (POWRPROF_FindBuiltinScheme(&Scheme) || !POWRPROF_FindScheme(&Scheme))
            continue;
        if (Found++ == Index)
        {
            RegCloseKey(Key);
            return POWRPROF_ReturnGuid(&Scheme, Buffer, BufferSize);
        }
    }
    RegCloseKey(Key);
    return Error == ERROR_NO_MORE_ITEMS ? ERROR_NO_MORE_ITEMS : Error;
}

DWORD WINAPI PowerEnumerate(HKEY key, const GUID *scheme, const GUID *subgroup, POWER_DATA_ACCESSOR flags,
                        ULONG index, UCHAR *buffer, DWORD *buffer_size)
{
    ULONG Found = 0, Count;

    TRACE("(%p,%s,%s,%d,%ld,%p,%p)\n", key, debugstr_guid(scheme), debugstr_guid(subgroup),
          flags, index, buffer, buffer_size);

    switch (flags)
    {
        case ACCESS_SCHEME:
            for (Count = 0; Count < sizeof(PowrProfSchemes) / sizeof(PowrProfSchemes[0]); Count++)
            {
                if (POWRPROF_FindScheme(PowrProfSchemes[Count].Guid) && Found++ == index)
                    return POWRPROF_ReturnGuid(PowrProfSchemes[Count].Guid, buffer, buffer_size);
            }
            return POWRPROF_EnumerateCustomScheme(index - Found, buffer, buffer_size);

        case ACCESS_SUBGROUP:
            if (scheme && !POWRPROF_FindScheme(scheme))
                return ERROR_FILE_NOT_FOUND;
            Count = sizeof(PowrProfSubgroups) / sizeof(PowrProfSubgroups[0]);
            if (index >= Count)
                return ERROR_NO_MORE_ITEMS;
            return POWRPROF_ReturnGuid(PowrProfSubgroups[index].Subgroup, buffer, buffer_size);

        case ACCESS_INDIVIDUAL_SETTING:
            if (scheme && !POWRPROF_FindScheme(scheme))
                return ERROR_FILE_NOT_FOUND;
            for (Count = 0; Count < sizeof(PowrProfSettings) / sizeof(PowrProfSettings[0]); Count++)
            {
                if (subgroup && !IsEqualGUID(PowrProfSettings[Count].Subgroup, subgroup))
                    continue;
                if (Found++ == index)
                    return POWRPROF_ReturnGuid(PowrProfSettings[Count].Setting, buffer, buffer_size);
            }
            return ERROR_NO_MORE_ITEMS;

        default:
            FIXME("accessor %d not supported\n", flags);
            return ERROR_INVALID_PARAMETER;
    }
}

typedef struct _POWRPROF_NOTIFY_REGISTRATION
{
    LIST_ENTRY Entry;
    GUID Setting;
    BOOL SuspendResume;
    PDEVICE_NOTIFY_CALLBACK_ROUTINE Callback;
    PVOID Context;
    PTP_WORK Work;
    HPOWERNOTIFY UserNotify;
    DWORD LastLength;
    BYTE Last[sizeof(GUID)];
    BOOL HasLast;
    DWORD PendingLength;
    BYTE Pending[sizeof(GUID)];
    BOOL HasPending;
} POWRPROF_NOTIFY_REGISTRATION, *PPOWRPROF_NOTIFY_REGISTRATION;

static SRWLOCK PowrProfNotifyLock = SRWLOCK_INIT;
static LIST_ENTRY PowrProfNotifyList = {&PowrProfNotifyList, &PowrProfNotifyList};

static BOOL
POWRPROF_CurrentSettingValue(
    const GUID *Setting,
    BYTE Data[sizeof(GUID)],
    DWORD *Length)
{
    const POWRPROF_SCHEME_DEFAULTS *Defaults;
    SYSTEM_POWER_STATUS PowerStatus;
    GUID Scheme;
    DWORD Value, Error;
    BOOL Ac = TRUE;
    UINT Index;

    if (GetSystemPowerStatus(&PowerStatus) && PowerStatus.ACLineStatus == 0)
        Ac = FALSE;
    if (IsEqualGUID(Setting, &PowrProfAcDcPowerSource))
    {
        Value = Ac ? PoAc : PoDc;
        RtlCopyMemory(Data, &Value, sizeof(Value));
        *Length = sizeof(Value);
        return TRUE;
    }

    if (AcquirePwrProfSemaphoreError() != ERROR_SUCCESS)
        return FALSE;
    Error = POWRPROF_ReadActiveScheme(&Scheme, NULL);
    if (Error == ERROR_SUCCESS && IsEqualGUID(Setting, &GUID_POWERSCHEME_PERSONALITY))
    {
        Defaults = POWRPROF_FindScheme(&Scheme);
        ReleaseSemaphore(PPRegSemaphore, 1, NULL);
        if (!Defaults)
            return FALSE;
        RtlCopyMemory(Data, Defaults->Guid, sizeof(GUID));
        *Length = sizeof(GUID);
        return TRUE;
    }
    for (Index = 0; Error == ERROR_SUCCESS && Index < sizeof(PowrProfSettings) / sizeof(PowrProfSettings[0]); Index++)
    {
        if (!IsEqualGUID(PowrProfSettings[Index].Setting, Setting))
            continue;
        Error = POWRPROF_ReadValueIndex(&Scheme, PowrProfSettings[Index].Subgroup, Setting, Ac, &Value);
        ReleaseSemaphore(PPRegSemaphore, 1, NULL);
        if (Error != ERROR_SUCCESS)
            return FALSE;
        Value = POWRPROF_SettingValueFromIndex(Setting, Value);
        RtlCopyMemory(Data, &Value, sizeof(Value));
        *Length = sizeof(Value);
        return TRUE;
    }
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return FALSE;
}

/* Later changes come through a message window registered with user32, which hears them from the kernel */
static INIT_ONCE PowrProfWindowOnce = INIT_ONCE_STATIC_INIT;
static HWND PowrProfWindow;

/* The last value the window heard for each setting: a later registration of the same setting starts from it */
typedef struct _POWRPROF_HEARD_SETTING
{
    GUID Setting;
    DWORD Length;
    BYTE Value[sizeof(GUID)];
} POWRPROF_HEARD_SETTING;

static POWRPROF_HEARD_SETTING PowrProfHeard[32];
static ULONG PowrProfHeardCount;

static POWRPROF_HEARD_SETTING *
POWRPROF_FindHeardLocked(
    const GUID *Setting,
    BOOL Add)
{
    ULONG Index;

    for (Index = 0; Index < PowrProfHeardCount; Index++)
    {
        if (IsEqualGUID(&PowrProfHeard[Index].Setting, Setting))
            return &PowrProfHeard[Index];
    }
    if (!Add || PowrProfHeardCount == _countof(PowrProfHeard))
        return NULL;
    PowrProfHeard[PowrProfHeardCount].Setting = *Setting;
    return &PowrProfHeard[PowrProfHeardCount++];
}

static LRESULT CALLBACK
POWRPROF_NotifyWindowProc(
    HWND Window,
    UINT Message,
    WPARAM WParam,
    LPARAM LParam)
{
    const POWERBROADCAST_SETTING *Setting = (const POWERBROADCAST_SETTING *)LParam;
    PPOWRPROF_NOTIFY_REGISTRATION Registration;
    PLIST_ENTRY Entry;

    if (Message == WM_POWERBROADCAST && WParam == PBT_POWERSETTINGCHANGE && Setting &&
        Setting->DataLength <= sizeof(Registration->Pending))
    {
        POWRPROF_HEARD_SETTING *Heard;

        /* Each registration's own work delivers the change, so unregistering waits for it */
        AcquireSRWLockExclusive(&PowrProfNotifyLock);
        Heard = POWRPROF_FindHeardLocked(&Setting->PowerSetting, TRUE);
        if (Heard)
        {
            Heard->Length = Setting->DataLength;
            memcpy(Heard->Value, Setting->Data, Setting->DataLength);
        }
        for (Entry = PowrProfNotifyList.Flink; Entry != &PowrProfNotifyList; Entry = Entry->Flink)
        {
            Registration = CONTAINING_RECORD(Entry, POWRPROF_NOTIFY_REGISTRATION, Entry);
            if (Registration->SuspendResume || !Registration->Work || !IsEqualGUID(&Registration->Setting, &Setting->PowerSetting))
                continue;
            Registration->HasPending = TRUE;
            Registration->PendingLength = Setting->DataLength;
            memcpy(Registration->Pending, Setting->Data, Setting->DataLength);
            SubmitThreadpoolWork(Registration->Work);
        }
        ReleaseSRWLockExclusive(&PowrProfNotifyLock);
        return TRUE;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static DWORD WINAPI
POWRPROF_NotifyWindowThread(
    LPVOID Context)
{
    WNDCLASSW Class = {0};
    HANDLE Ready = Context;
    MSG Message;

    Class.lpfnWndProc = POWRPROF_NotifyWindowProc;
    Class.hInstance = GetModuleHandleW(L"powrprof.dll");
    Class.lpszClassName = L"PowrProfSettingNotify";
    RegisterClassW(&Class);
    PowrProfWindow = CreateWindowExW(0, Class.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, Class.hInstance, NULL);
    SetEvent(Ready);
    if (!PowrProfWindow)
        return 0;
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return 0;
}

static BOOL CALLBACK
POWRPROF_StartNotifyWindow(
    PINIT_ONCE InitOnce,
    PVOID Parameter,
    PVOID *Context)
{
    HMODULE Module;
    HANDLE Ready, Thread;

    UNREFERENCED_PARAMETER(InitOnce);
    UNREFERENCED_PARAMETER(Parameter);
    UNREFERENCED_PARAMETER(Context);

    /* The window's thread runs this module's code for as long as the process lives */
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            (LPCWSTR)POWRPROF_NotifyWindowProc, &Module))
    {
        return TRUE;
    }
    Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Ready)
        return TRUE;
    Thread = CreateThread(NULL, 0, POWRPROF_NotifyWindowThread, Ready, 0, NULL);
    if (Thread)
    {
        WaitForSingleObject(Ready, 5000);
        CloseHandle(Thread);
    }
    CloseHandle(Ready);
    return TRUE;
}

static VOID CALLBACK
POWRPROF_SettingNotifyWork(
    PTP_CALLBACK_INSTANCE Instance,
    PVOID Context,
    PTP_WORK Work)
{
    PPOWRPROF_NOTIFY_REGISTRATION Registration = Context;
    PDEVICE_NOTIFY_CALLBACK_ROUTINE Callback = Registration->Callback;
    PVOID CallbackContext = Registration->Context;
    union
    {
        POWERBROADCAST_SETTING Setting;
        BYTE Buffer[FIELD_OFFSET(POWERBROADCAST_SETTING, Data) + sizeof(GUID)];
    } Broadcast;
    DWORD Length;

    UNREFERENCED_PARAMETER(Work);

    BOOL Pending, Repeat;

    if (!Callback)
        return;
    AcquireSRWLockExclusive(&PowrProfNotifyLock);
    Pending = Registration->HasPending;
    if (Pending)
    {
        Length = Registration->PendingLength;
        memcpy(Broadcast.Setting.Data, Registration->Pending, Length);
        Registration->HasPending = FALSE;
    }
    ReleaseSRWLockExclusive(&PowrProfNotifyLock);
    if (!Pending && !POWRPROF_CurrentSettingValue(&Registration->Setting, Broadcast.Setting.Data, &Length))
        return;
    if (Length > sizeof(Registration->Last))
        return;

    /* A registration is told a value once: the first report and each change reach its callback, a repeat does not */
    AcquireSRWLockExclusive(&PowrProfNotifyLock);
    Repeat = Registration->HasLast && Registration->LastLength == Length && !memcmp(Registration->Last, Broadcast.Setting.Data, Length);
    if (!Repeat)
    {
        Registration->HasLast = TRUE;
        Registration->LastLength = Length;
        memcpy(Registration->Last, Broadcast.Setting.Data, Length);
    }
    ReleaseSRWLockExclusive(&PowrProfNotifyLock);
    if (Repeat)
        return;

    Broadcast.Setting.PowerSetting = Registration->Setting;
    Broadcast.Setting.DataLength = Length;
    /* The callback may unregister this registration, which waits for the callbacks of its work */
    DisassociateCurrentThreadFromCallback(Instance);
    Callback(CallbackContext, PBT_POWERSETTINGCHANGE, &Broadcast.Setting);
}

static DWORD
POWRPROF_RegisterNotification(
    const GUID *Setting,
    BOOL SuspendResume,
    DWORD Flags,
    HANDLE Recipient,
    PHPOWERNOTIFY RegistrationHandle)
{
    PDEVICE_NOTIFY_SUBSCRIBE_PARAMETERS Parameters = Recipient;
    PPOWRPROF_NOTIFY_REGISTRATION Registration;
    DWORD Error;

    if (Flags != DEVICE_NOTIFY_CALLBACK || !Parameters || !RegistrationHandle || (!SuspendResume && !Setting))
        return ERROR_INVALID_PARAMETER;

    Registration = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Registration));
    if (!Registration)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (Setting)
        Registration->Setting = *Setting;
    Registration->SuspendResume = SuspendResume;
    Registration->Callback = Parameters->Callback;
    Registration->Context = Parameters->Context;
    if (!SuspendResume)
    {
        Registration->Work = CreateThreadpoolWork(POWRPROF_SettingNotifyWork, Registration, NULL);
        if (!Registration->Work)
        {
            Error = GetLastError();
            HeapFree(GetProcessHeap(), 0, Registration);
            return Error;
        }
    }

    AcquireSRWLockExclusive(&PowrProfNotifyLock);
    InsertTailList(&PowrProfNotifyList, &Registration->Entry);
    ReleaseSRWLockExclusive(&PowrProfNotifyLock);

    if (!SuspendResume && InitOnceExecuteOnce(&PowrProfWindowOnce, POWRPROF_StartNotifyWindow, NULL, NULL) && PowrProfWindow)
    {
        POWRPROF_HEARD_SETTING *Heard;

        AcquireSRWLockExclusive(&PowrProfNotifyLock);
        Heard = POWRPROF_FindHeardLocked(&Registration->Setting, FALSE);
        if (Heard && Heard->Length <= sizeof(Registration->Pending))
        {
            Registration->HasPending = TRUE;
            Registration->PendingLength = Heard->Length;
            memcpy(Registration->Pending, Heard->Value, Heard->Length);
        }
        ReleaseSRWLockExclusive(&PowrProfNotifyLock);
        Registration->UserNotify = RegisterPowerSettingNotification(PowrProfWindow, &Registration->Setting, DEVICE_NOTIFY_WINDOW_HANDLE);
    }

    *RegistrationHandle = Registration;
    if (Registration->Work)
        SubmitThreadpoolWork(Registration->Work);
    return ERROR_SUCCESS;
}

static DWORD
POWRPROF_UnregisterNotification(
    HPOWERNOTIFY RegistrationHandle,
    BOOL SuspendResume)
{
    PPOWRPROF_NOTIFY_REGISTRATION Registration = NULL;
    PLIST_ENTRY Entry;

    AcquireSRWLockExclusive(&PowrProfNotifyLock);
    for (Entry = PowrProfNotifyList.Flink; Entry != &PowrProfNotifyList; Entry = Entry->Flink)
    {
        PPOWRPROF_NOTIFY_REGISTRATION Candidate = CONTAINING_RECORD(Entry, POWRPROF_NOTIFY_REGISTRATION, Entry);

        if (Candidate == RegistrationHandle && Candidate->SuspendResume == SuspendResume)
        {
            RemoveEntryList(&Candidate->Entry);
            Registration = Candidate;
            break;
        }
    }
    ReleaseSRWLockExclusive(&PowrProfNotifyLock);

    if (!Registration)
        return ERROR_INVALID_PARAMETER;
    if (Registration->UserNotify)
        UnregisterPowerSettingNotification(Registration->UserNotify);
    if (Registration->Work)
    {
        WaitForThreadpoolWorkCallbacks(Registration->Work, TRUE);
        CloseThreadpoolWork(Registration->Work);
    }
    HeapFree(GetProcessHeap(), 0, Registration);
    return ERROR_SUCCESS;
}

DWORD WINAPI PowerRegisterSuspendResumeNotification(DWORD flags, HANDLE recipient, PHPOWERNOTIFY handle)
{
    TRACE("(0x%08lx,%p,%p)\n", flags, recipient, handle);

    /* TODO: suspend and resume events need a notification from the kernel; none is delivered yet */
    return POWRPROF_RegisterNotification(NULL, TRUE, flags, recipient, handle);
}

DWORD WINAPI PowerUnregisterSuspendResumeNotification(HPOWERNOTIFY handle)
{
    TRACE("(%p)\n", handle);

    return POWRPROF_UnregisterNotification(handle, TRUE);
}

DWORD WINAPI PowerSettingRegisterNotification(const GUID *setting, DWORD flags, HANDLE recipient, PHPOWERNOTIFY handle)
{
    TRACE("(%s,0x%08lx,%p,%p)\n", debugstr_guid(setting), flags, recipient, handle);

    return POWRPROF_RegisterNotification(setting, FALSE, flags, recipient, handle);
}

DWORD WINAPI PowerSettingUnregisterNotification(HPOWERNOTIFY handle)
{
    TRACE("(%p)\n", handle);

    return POWRPROF_UnregisterNotification(handle, FALSE);
}

DWORD WINAPI PowerWriteACValueIndex(HKEY key, const GUID *scheme, const GUID *subgroup, const GUID *setting, DWORD index)
{
#ifdef __LIBERNT__
    DWORD Error;

    UNREFERENCED_PARAMETER(key);
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_WriteValueIndex(scheme, subgroup, setting, TRUE, index);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
#else
   FIXME("(%p,%s,%s,%s,0x%08lx) stub!\n", key, debugstr_guid(scheme), debugstr_guid(subgroup), debugstr_guid(setting), index);
   return ERROR_SUCCESS;
#endif
}

static const WCHAR szPowerSchemesKey[] = L"SYSTEM\\CurrentControlSet\\Control\\Power\\User\\PowerSchemes";
static const WCHAR szActiveOverlayAc[] = L"ActiveOverlayAcPowerScheme";
static const WCHAR szActiveOverlayDc[] = L"ActiveOverlayDcPowerScheme";

static BOOL
POWRPROF_IsPowerMode(
    const GUID *Overlay)
{
    return IsEqualGUID(Overlay, &GUID_POWER_MODE_NONE) ||
           IsEqualGUID(Overlay, &GUID_POWER_MODE_BEST_EFFICIENCY) ||
           IsEqualGUID(Overlay, &GUID_POWER_MODE_PERFORMANCE) ||
           IsEqualGUID(Overlay, &GUID_POWER_MODE_BEST_PERFORMANCE);
}

/* The power mode is kept for each power source; the one in use is the source the machine runs on now */
static BOOL
POWRPROF_OnAcPower(VOID)
{
    SYSTEM_BATTERY_STATE State;

    return !NT_SUCCESS(CallNtPowerInformation(SystemBatteryState, NULL, 0, &State, sizeof(State))) || State.AcOnLine;
}

static DWORD
POWRPROF_ReadPowerMode(
    BOOL AcValue,
    GUID *Overlay)
{
    WCHAR Text[40];
    DWORD Type, Size = sizeof(Text) - sizeof(WCHAR);
    HKEY Key;
    LONG Error;

    *Overlay = GUID_POWER_MODE_NONE;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, szPowerSchemesKey, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return ERROR_SUCCESS;
    Error = RegQueryValueExW(Key, AcValue ? szActiveOverlayAc : szActiveOverlayDc, NULL, &Type, (BYTE *)Text, &Size);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS || Type != REG_SZ)
        return ERROR_SUCCESS;
    Text[Size / sizeof(WCHAR)] = UNICODE_NULL;
    if (UuidFromStringW(Text, Overlay) != RPC_S_OK || !POWRPROF_IsPowerMode(Overlay))
        *Overlay = GUID_POWER_MODE_NONE;
    return ERROR_SUCCESS;
}

static DWORD
POWRPROF_WritePowerMode(
    BOOL AcValue,
    const GUID *Overlay)
{
    WCHAR Text[37];
    HKEY Key;
    LONG Error;

    POWRPROF_FormatKeyGuid(Text, Overlay);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, szPowerSchemesKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, AcValue ? szActiveOverlayAc : szActiveOverlayDc, 0, REG_SZ, (const BYTE *)Text,
                           (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR));
    RegCloseKey(Key);
    return Error;
}

DWORD WINAPI PowerGetActualOverlayScheme(GUID *ActualOverlayGuid)
{
    TRACE("(%p)\n", ActualOverlayGuid);

    if (!ActualOverlayGuid)
        return ERROR_INVALID_PARAMETER;
    return POWRPROF_ReadPowerMode(POWRPROF_OnAcPower(), ActualOverlayGuid);
}

DWORD WINAPI PowerGetEffectiveOverlayScheme(GUID *EffectiveOverlayGuid)
{
    TRACE("(%p)\n", EffectiveOverlayGuid);

    if (!EffectiveOverlayGuid)
        return ERROR_INVALID_PARAMETER;
    /* TODO: energy saver does not make best efficiency the effective power mode */
    return POWRPROF_ReadPowerMode(POWRPROF_OnAcPower(), EffectiveOverlayGuid);
}

DWORD WINAPI PowerSetActiveOverlayScheme(GUID OverlaySchemeGuid)
{
    DWORD Error;

    TRACE("(%s)\n", debugstr_guid(&OverlaySchemeGuid));

    if (!POWRPROF_IsPowerMode(&OverlaySchemeGuid))
        return ERROR_INVALID_PARAMETER;
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_WritePowerMode(POWRPROF_OnAcPower(), &OverlaySchemeGuid);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
}

/* TODO: PowerGetOverlaySchemes and PowerGet/SetUserConfiguredOverlayScheme are not provided */

typedef struct _POWRPROF_EFFECTIVE_MODE_REGISTRATION
{
    EFFECTIVE_POWER_MODE_CALLBACK *Callback;
    PVOID Context;
    HANDLE Thread;
    HANDLE Stop;
    HANDLE Wake;
    volatile LONG Saver;
    volatile LONG FreeOnExit;
} POWRPROF_EFFECTIVE_MODE_REGISTRATION;

/* While energy saver is on, its level is the effective power mode */
static EFFECTIVE_POWER_MODE
POWRPROF_GetEffectivePowerMode(
    LONG Saver)
{
    EFFECTIVE_POWER_MODE Mode = EffectivePowerModeBalanced;
    GUID *Scheme, Overlay;

    if (Saver == ENERGY_SAVER_HIGH_SAVINGS)
        return EffectivePowerModeEnergySaverHighSavings;
    if (Saver == ENERGY_SAVER_STANDARD)
        return EffectivePowerModeEnergySaverStandard;
    if (PowerGetActiveScheme(NULL, &Scheme) == ERROR_SUCCESS)
    {
        if (IsEqualGUID(Scheme, &GUID_MAX_POWER_SAVINGS))
            Mode = EffectivePowerModeBetterBattery;
        else if (IsEqualGUID(Scheme, &GUID_MIN_POWER_SAVINGS))
            Mode = EffectivePowerModeHighPerformance;
        else if (IsEqualGUID(Scheme, &GUID_TYPICAL_POWER_SAVINGS) &&
                 POWRPROF_ReadPowerMode(POWRPROF_OnAcPower(), &Overlay) == ERROR_SUCCESS)
        {
            if (IsEqualGUID(&Overlay, &GUID_POWER_MODE_BEST_EFFICIENCY))
                Mode = EffectivePowerModeBetterBattery;
            else if (IsEqualGUID(&Overlay, &GUID_POWER_MODE_PERFORMANCE))
                Mode = EffectivePowerModeHighPerformance;
            else if (IsEqualGUID(&Overlay, &GUID_POWER_MODE_BEST_PERFORMANCE))
                Mode = EffectivePowerModeMaxPerformance;
        }
        /* TODO: a power mode chosen while a plan other than Balanced is active is not reported */
        LocalFree(Scheme);
    }
    return Mode;
}

/* Each registration is told the mode at once, then again whenever the plan or the power mode changes it */
static ULONG CALLBACK
POWRPROF_EnergySaverChanged(
    PVOID Context,
    ULONG Type,
    PVOID Setting)
{
    POWRPROF_EFFECTIVE_MODE_REGISTRATION *Registration = Context;
    const POWERBROADCAST_SETTING *Value = Setting;

    if (Type == PBT_POWERSETTINGCHANGE && Value && Value->DataLength == sizeof(DWORD))
    {
        InterlockedExchange(&Registration->Saver, *(const LONG *)Value->Data);
        SetEvent(Registration->Wake);
    }
    return 0;
}

static DWORD WINAPI
POWRPROF_EffectivePowerModeThread(
    LPVOID Context)
{
    POWRPROF_EFFECTIVE_MODE_REGISTRATION *Registration = Context;
    EFFECTIVE_POWER_MODE Mode, Last;
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS Saver = { POWRPROF_EnergySaverChanged, Registration };
    HPOWERNOTIFY SaverNotify = NULL;
    HKEY Keys[2] = { NULL, NULL };
    HANDLE Events[2];
    DWORD Index;

    Events[0] = Registration->Stop;
    Events[1] = Registration->Wake;
    if (Events[1])
        PowerSettingRegisterNotification(&GUID_ENERGY_SAVER_STATUS, DEVICE_NOTIFY_CALLBACK, &Saver, &SaverNotify);
    RegCreateKeyExW(HKEY_LOCAL_MACHINE, szPowerSchemesKey, 0, NULL, 0, KEY_NOTIFY, NULL, &Keys[0], NULL);
    RegCreateKeyExW(HKEY_CURRENT_USER, szUserPowerConfigSubKey, 0, NULL, 0, KEY_NOTIFY, NULL, &Keys[1], NULL);

    Last = POWRPROF_GetEffectivePowerMode(Registration->Saver);
    Registration->Callback(Last, Registration->Context);
    while (Events[1])
    {
        for (Index = 0; Index < _countof(Keys); Index++)
        {
            if (Keys[Index])
                RegNotifyChangeKeyValue(Keys[Index], FALSE, REG_NOTIFY_CHANGE_LAST_SET, Events[1], TRUE);
        }
        if (WaitForMultipleObjects(_countof(Events), Events, FALSE, INFINITE) != WAIT_OBJECT_0 + 1)
            break;
        Mode = POWRPROF_GetEffectivePowerMode(Registration->Saver);
        if (Mode != Last)
        {
            Last = Mode;
            Registration->Callback(Mode, Registration->Context);
        }
    }

    if (SaverNotify)
        PowerSettingUnregisterNotification(SaverNotify);
    for (Index = 0; Index < _countof(Keys); Index++)
    {
        if (Keys[Index])
            RegCloseKey(Keys[Index]);
    }
    if (Registration->FreeOnExit)
    {
        CloseHandle(Registration->Thread);
        CloseHandle(Registration->Stop);
        CloseHandle(Registration->Wake);
        HeapFree(GetProcessHeap(), 0, Registration);
    }
    return 0;
}

HRESULT WINAPI PowerRegisterForEffectivePowerModeNotifications(ULONG version, EFFECTIVE_POWER_MODE_CALLBACK *callback, void *context, void **handle)
{
    POWRPROF_EFFECTIVE_MODE_REGISTRATION *Registration;
    HRESULT hr;

    TRACE("(%lu,%p,%p,%p)\n", version, callback, context, handle);

    if ((version != EFFECTIVE_POWER_MODE_V1 && version != EFFECTIVE_POWER_MODE_V2) || !callback || !handle)
        return E_INVALIDARG;

    Registration = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Registration));
    if (!Registration)
        return E_OUTOFMEMORY;
    Registration->Callback = callback;
    Registration->Context = context;
    Registration->Saver = ENERGY_SAVER_OFF;
    Registration->Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    Registration->Wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (Registration->Stop && Registration->Wake)
        Registration->Thread = CreateThread(NULL, 0, POWRPROF_EffectivePowerModeThread, Registration, 0, NULL);
    if (!Registration->Thread)
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        if (Registration->Stop)
            CloseHandle(Registration->Stop);
        if (Registration->Wake)
            CloseHandle(Registration->Wake);
        HeapFree(GetProcessHeap(), 0, Registration);
        return hr;
    }
    *handle = Registration;
    return S_OK;
}

HRESULT WINAPI PowerUnregisterFromEffectivePowerModeNotifications(void *handle)
{
    POWRPROF_EFFECTIVE_MODE_REGISTRATION *Registration = handle;

    TRACE("(%p)\n", handle);

    if (!Registration)
        return E_INVALIDARG;
    /* A callback that unregisters itself leaves the freeing to its own thread */
    if (GetThreadId(Registration->Thread) == GetCurrentThreadId())
    {
        InterlockedExchange(&Registration->FreeOnExit, TRUE);
        SetEvent(Registration->Stop);
        return S_OK;
    }
    SetEvent(Registration->Stop);
    WaitForSingleObject(Registration->Thread, INFINITE);
    CloseHandle(Registration->Thread);
    CloseHandle(Registration->Stop);
    CloseHandle(Registration->Wake);
    HeapFree(GetProcessHeap(), 0, Registration);
    return S_OK;
}

static BOOL
POWRPROF_IsBuiltinDefinition(
    const GUID *Subgroup,
    const GUID *Setting)
{
    UINT Index;

    if (!Setting)
    {
        for (Index = 0; Index < sizeof(PowrProfSubgroups) / sizeof(PowrProfSubgroups[0]); Index++)
        {
            if (Subgroup && IsEqualGUID(PowrProfSubgroups[Index].Subgroup, Subgroup))
                return TRUE;
        }
        return FALSE;
    }
    for (Index = 0; Index < sizeof(PowrProfSettings) / sizeof(PowrProfSettings[0]); Index++)
    {
        if (IsEqualGUID(PowrProfSettings[Index].Setting, Setting) &&
            (!Subgroup || IsEqualGUID(PowrProfSettings[Index].Subgroup, Subgroup)))
            return TRUE;
    }
    return FALSE;
}

static DWORD
POWRPROF_WriteDefinition(
    const GUID *Subgroup,
    const GUID *Setting,
    LPCWSTR SubKey,
    BOOL CreateSubKey,
    LPCWSTR ValueName,
    DWORD Type,
    const BYTE *Data,
    DWORD Size)
{
    HKEY Key;
    DWORD Error;

    if (!Subgroup && !Setting)
        return ERROR_INVALID_PARAMETER;
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_OpenDefinitionKey(Subgroup, Setting, NULL, KEY_QUERY_VALUE, FALSE, &Key);
    if (Error == ERROR_SUCCESS)
    {
        RegCloseKey(Key);
    }
    else if (Error == ERROR_FILE_NOT_FOUND && POWRPROF_IsBuiltinDefinition(Subgroup, Setting))
    {
        CreateSubKey = TRUE;
        Error = ERROR_SUCCESS;
    }
    if (Error == ERROR_SUCCESS)
        Error = POWRPROF_OpenDefinitionKey(Subgroup, Setting, SubKey, KEY_SET_VALUE, CreateSubKey, &Key);
    if (Error == ERROR_SUCCESS)
    {
        if (ValueName)
            Error = RegSetValueExW(Key, ValueName, 0, Type, Data, Size);
        RegCloseKey(Key);
    }
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
}

static DWORD
POWRPROF_WriteDefinitionDword(
    const GUID *Subgroup,
    const GUID *Setting,
    LPCWSTR SubKey,
    LPCWSTR ValueName,
    DWORD Value)
{
    return POWRPROF_WriteDefinition(Subgroup, Setting, SubKey, TRUE, ValueName, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
}

static DWORD
POWRPROF_WriteDefinitionText(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting,
    LPCWSTR ValueName,
    const UCHAR *Buffer,
    DWORD BufferSize)
{
    HKEY Key;
    DWORD Error;

    if (!Buffer || !BufferSize)
        return ERROR_INVALID_PARAMETER;
    if (Subgroup || Setting)
        return POWRPROF_WriteDefinition(Subgroup, Setting, NULL, TRUE, ValueName, REG_SZ, Buffer, BufferSize);
    if (!Scheme || !POWRPROF_FindScheme(Scheme))
        return Scheme ? ERROR_FILE_NOT_FOUND : ERROR_INVALID_PARAMETER;
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_OpenSchemeKey(Scheme, KEY_SET_VALUE, TRUE, &Key);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(Key, ValueName, 0, REG_SZ, Buffer, BufferSize);
        RegCloseKey(Key);
    }
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
}

static VOID
POWRPROF_FormatPossibleKey(
    WCHAR SubKey[32],
    ULONG PossibleSettingIndex)
{
    swprintf(SubKey, L"%lu", PossibleSettingIndex);
}

static VOID
POWRPROF_FormatDefaultKey(
    WCHAR SubKey[64],
    const GUID *SchemePersonality)
{
    wcscpy(SubKey, szDefaultPowerSchemeValues);
    wcscat(SubKey, L"\\");
    POWRPROF_FormatKeyGuid(SubKey + wcslen(SubKey), SchemePersonality);
}

DWORD WINAPI PowerCreateSetting(HKEY RootSystemPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid)
{
    HKEY Key;
    DWORD Error;

    TRACE("(%p,%s,%s)\n", RootSystemPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid));

    if (!SubGroupOfPowerSettingsGuid || !PowerSettingGuid)
        return ERROR_INVALID_PARAMETER;
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_OpenDefinitionKey(SubGroupOfPowerSettingsGuid, PowerSettingGuid, NULL, KEY_QUERY_VALUE, TRUE, &Key);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Key);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
}

DWORD WINAPI PowerCreatePossibleSetting(HKEY RootSystemPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, ULONG PossibleSettingIndex)
{
    WCHAR SubKey[32];

    TRACE("(%p,%s,%s,%lu)\n", RootSystemPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), PossibleSettingIndex);

    if (!PowerSettingGuid)
        return ERROR_INVALID_PARAMETER;
    POWRPROF_FormatPossibleKey(SubKey, PossibleSettingIndex);
    return POWRPROF_WriteDefinition(SubGroupOfPowerSettingsGuid, PowerSettingGuid, SubKey, TRUE, NULL, REG_NONE, NULL, 0);
}

DWORD WINAPI PowerRemovePowerSetting(const GUID *PowerSettingSubKeyGuid, const GUID *PowerSettingGuid)
{
    WCHAR SettingString[37];
    HKEY Key;
    DWORD Error;

    TRACE("(%s,%s)\n", debugstr_guid(PowerSettingSubKeyGuid), debugstr_guid(PowerSettingGuid));

    if (!PowerSettingSubKeyGuid || !PowerSettingGuid)
        return ERROR_INVALID_PARAMETER;
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_OpenDefinitionKey(PowerSettingSubKeyGuid, NULL, NULL, KEY_ALL_ACCESS, FALSE, &Key);
    if (Error == ERROR_SUCCESS)
    {
        POWRPROF_FormatKeyGuid(SettingString, PowerSettingGuid);
        Error = RegDeleteTreeW(Key, SettingString);
        RegCloseKey(Key);
    }
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
}

DWORD WINAPI PowerReadACDefaultIndex(HKEY RootPowerKey, const GUID *SchemePersonalityGuid, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, LPDWORD AcDefaultIndex)
{
    DWORD Ignored;

    TRACE("(%p,%s,%s,%s,%p)\n", RootPowerKey, debugstr_guid(SchemePersonalityGuid), debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), AcDefaultIndex);

    if (!SchemePersonalityGuid || !PowerSettingGuid)
        return ERROR_INVALID_PARAMETER;
    return POWRPROF_GetSettingDefaults(SchemePersonalityGuid, SubGroupOfPowerSettingsGuid, PowerSettingGuid, TRUE,
                                       AcDefaultIndex ? AcDefaultIndex : &Ignored);
}

DWORD WINAPI PowerReadDCDefaultIndex(HKEY RootPowerKey, const GUID *SchemePersonalityGuid, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, LPDWORD DcDefaultIndex)
{
    DWORD Ignored;

    TRACE("(%p,%s,%s,%s,%p)\n", RootPowerKey, debugstr_guid(SchemePersonalityGuid), debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), DcDefaultIndex);

    if (!SchemePersonalityGuid || !PowerSettingGuid)
        return ERROR_INVALID_PARAMETER;
    return POWRPROF_GetSettingDefaults(SchemePersonalityGuid, SubGroupOfPowerSettingsGuid, PowerSettingGuid, FALSE,
                                       DcDefaultIndex ? DcDefaultIndex : &Ignored);
}

DWORD WINAPI PowerWriteACDefaultIndex(HKEY RootSystemPowerKey, const GUID *SchemePersonalityGuid, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, DWORD DefaultAcIndex)
{
    WCHAR SubKey[64];

    TRACE("(%p,%s,%s,%s,%lu)\n", RootSystemPowerKey, debugstr_guid(SchemePersonalityGuid), debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), DefaultAcIndex);

    if (!SchemePersonalityGuid || !PowerSettingGuid)
        return ERROR_INVALID_PARAMETER;
    POWRPROF_FormatDefaultKey(SubKey, SchemePersonalityGuid);
    return POWRPROF_WriteDefinitionDword(SubGroupOfPowerSettingsGuid, PowerSettingGuid, SubKey, szAcSettingIndex, DefaultAcIndex);
}

DWORD WINAPI PowerWriteDCDefaultIndex(HKEY RootSystemPowerKey, const GUID *SchemePersonalityGuid, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, DWORD DefaultDcIndex)
{
    WCHAR SubKey[64];

    TRACE("(%p,%s,%s,%s,%lu)\n", RootSystemPowerKey, debugstr_guid(SchemePersonalityGuid), debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), DefaultDcIndex);

    if (!SchemePersonalityGuid || !PowerSettingGuid)
        return ERROR_INVALID_PARAMETER;
    POWRPROF_FormatDefaultKey(SubKey, SchemePersonalityGuid);
    return POWRPROF_WriteDefinitionDword(SubGroupOfPowerSettingsGuid, PowerSettingGuid, SubKey, szDcSettingIndex, DefaultDcIndex);
}

DWORD WINAPI PowerWriteFriendlyName(HKEY RootPowerKey, const GUID *SchemeGuid, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, UCHAR *Buffer, DWORD BufferSize)
{
    TRACE("(%p,%s,%s,%s,%p,%lu)\n", RootPowerKey, debugstr_guid(SchemeGuid), debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), Buffer, BufferSize);
    return POWRPROF_WriteDefinitionText(SchemeGuid, SubGroupOfPowerSettingsGuid, PowerSettingGuid, szFriendlyName, Buffer, BufferSize);
}

DWORD WINAPI PowerWriteDescription(HKEY RootPowerKey, const GUID *SchemeGuid, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, UCHAR *Buffer, DWORD BufferSize)
{
    TRACE("(%p,%s,%s,%s,%p,%lu)\n", RootPowerKey, debugstr_guid(SchemeGuid), debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), Buffer, BufferSize);
    return POWRPROF_WriteDefinitionText(SchemeGuid, SubGroupOfPowerSettingsGuid, PowerSettingGuid, szSettingDescription, Buffer, BufferSize);
}

DWORD WINAPI PowerWritePossibleFriendlyName(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, ULONG PossibleSettingIndex, UCHAR *Buffer, DWORD BufferSize)
{
    WCHAR SubKey[32];

    TRACE("(%p,%s,%s,%lu,%p,%lu)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), PossibleSettingIndex, Buffer, BufferSize);

    if (!PowerSettingGuid || !Buffer || !BufferSize)
        return ERROR_INVALID_PARAMETER;
    POWRPROF_FormatPossibleKey(SubKey, PossibleSettingIndex);
    return POWRPROF_WriteDefinition(SubGroupOfPowerSettingsGuid, PowerSettingGuid, SubKey, FALSE, szFriendlyName, REG_SZ, Buffer, BufferSize);
}

DWORD WINAPI PowerWritePossibleDescription(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, ULONG PossibleSettingIndex, UCHAR *Buffer, DWORD BufferSize)
{
    WCHAR SubKey[32];

    TRACE("(%p,%s,%s,%lu,%p,%lu)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), PossibleSettingIndex, Buffer, BufferSize);

    if (!PowerSettingGuid || !Buffer || !BufferSize)
        return ERROR_INVALID_PARAMETER;
    POWRPROF_FormatPossibleKey(SubKey, PossibleSettingIndex);
    return POWRPROF_WriteDefinition(SubGroupOfPowerSettingsGuid, PowerSettingGuid, SubKey, FALSE, szSettingDescription, REG_SZ, Buffer, BufferSize);
}

DWORD WINAPI PowerWritePossibleValue(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, ULONG Type, ULONG PossibleSettingIndex, UCHAR *Buffer, DWORD BufferSize)
{
    WCHAR SubKey[32];

    TRACE("(%p,%s,%s,%lu,%lu,%p,%lu)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), Type, PossibleSettingIndex, Buffer, BufferSize);

    if (!PowerSettingGuid || !Buffer || !BufferSize)
        return ERROR_INVALID_PARAMETER;
    POWRPROF_FormatPossibleKey(SubKey, PossibleSettingIndex);
    return POWRPROF_WriteDefinition(SubGroupOfPowerSettingsGuid, PowerSettingGuid, SubKey, FALSE, L"SettingValue", Type, Buffer, BufferSize);
}

DWORD WINAPI PowerWriteSettingAttributes(const GUID *SubGroupGuid, const GUID *PowerSettingGuid, DWORD Attributes)
{
    HKEY Key;
    DWORD Error;

    TRACE("(%s,%s,0x%lx)\n", debugstr_guid(SubGroupGuid), debugstr_guid(PowerSettingGuid), Attributes);

    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_OpenDefinitionKey(SubGroupGuid, PowerSettingGuid, NULL, KEY_SET_VALUE, TRUE, &Key);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(Key, szAttributes, 0, REG_DWORD, (const BYTE *)&Attributes, sizeof(Attributes));
        RegCloseKey(Key);
    }
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
}

static BOOL
POWRPROF_GetBuiltinAttributes(
    const GUID *Subgroup,
    const GUID *Setting,
    DWORD *Attributes)
{
    UINT Index;

    if (!Setting)
    {
        for (Index = 0; Index < sizeof(PowrProfSubgroups) / sizeof(PowrProfSubgroups[0]); Index++)
        {
            if (IsEqualGUID(PowrProfSubgroups[Index].Subgroup, Subgroup))
            {
                *Attributes = PowrProfSubgroups[Index].Attributes;
                return TRUE;
            }
        }
        return FALSE;
    }
    for (Index = 0; Index < sizeof(PowrProfSettings) / sizeof(PowrProfSettings[0]); Index++)
    {
        if (IsEqualGUID(PowrProfSettings[Index].Setting, Setting))
        {
            *Attributes = PowrProfSettings[Index].Attributes;
            return TRUE;
        }
    }
    return FALSE;
}

static DWORD
POWRPROF_QueryAttributes(
    HKEY Key)
{
    DWORD Value, Type, Size = sizeof(Value);

    if (RegQueryValueExW(Key, szAttributes, NULL, &Type, (BYTE *)&Value, &Size) != ERROR_SUCCESS ||
        Type != REG_DWORD || Size != sizeof(Value))
        return 0;
    return Value;
}

static BOOL
POWRPROF_FindSettingDefinition(
    const GUID *Setting,
    HKEY *Key)
{
    WCHAR SettingString[37], Name[256 + 37];
    HKEY Settings;
    DWORD Index, Length;
    BOOL Found = FALSE;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, szPowerSettings, 0, KEY_ENUMERATE_SUB_KEYS, &Settings) != ERROR_SUCCESS)
        return FALSE;
    POWRPROF_FormatKeyGuid(SettingString, Setting);
    for (Index = 0; !Found; Index++)
    {
        Length = 256;
        if (RegEnumKeyExW(Settings, Index, Name, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (_wcsicmp(Name, SettingString) != 0)
        {
            wcscat(Name, L"\\");
            wcscat(Name, SettingString);
        }
        Found = RegOpenKeyExW(Settings, Name, 0, KEY_QUERY_VALUE, Key) == ERROR_SUCCESS;
    }
    RegCloseKey(Settings);
    return Found;
}

DWORD WINAPI PowerReadSettingAttributes(const GUID *SubGroupGuid, const GUID *PowerSettingGuid)
{
    HKEY Key;
    DWORD Attributes = 0, Value;

    TRACE("(%s,%s)\n", debugstr_guid(SubGroupGuid), debugstr_guid(PowerSettingGuid));

    if (SubGroupGuid)
    {
        if (POWRPROF_OpenDefinitionKey(SubGroupGuid, NULL, NULL, KEY_QUERY_VALUE, FALSE, &Key) == ERROR_SUCCESS)
        {
            Attributes = POWRPROF_QueryAttributes(Key);
            RegCloseKey(Key);
        }
        else if (POWRPROF_GetBuiltinAttributes(SubGroupGuid, NULL, &Value))
        {
            Attributes = Value;
        }
        else
        {
            return 0;
        }
    }
    if (PowerSettingGuid)
    {
        if (POWRPROF_FindSettingDefinition(PowerSettingGuid, &Key))
        {
            Attributes |= POWRPROF_QueryAttributes(Key);
            RegCloseKey(Key);
        }
        else if (POWRPROF_GetBuiltinAttributes(NULL, PowerSettingGuid, &Value))
        {
            Attributes |= Value;
        }
        else
        {
            return 0;
        }
    }
    return Attributes;
}

DWORD WINAPI PowerWriteValueIncrement(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, DWORD ValueIncrement)
{
    TRACE("(%p,%s,%s,%lu)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), ValueIncrement);

    if (!PowerSettingGuid)
        return ERROR_INVALID_PARAMETER;
    return POWRPROF_WriteDefinitionDword(SubGroupOfPowerSettingsGuid, PowerSettingGuid, NULL, L"ValueIncrement", ValueIncrement);
}

DWORD WINAPI PowerWriteValueMax(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, DWORD ValueMaximum)
{
    TRACE("(%p,%s,%s,%lu)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), ValueMaximum);

    if (!PowerSettingGuid)
        return ERROR_INVALID_PARAMETER;
    return POWRPROF_WriteDefinitionDword(SubGroupOfPowerSettingsGuid, PowerSettingGuid, NULL, L"ValueMax", ValueMaximum);
}

DWORD WINAPI PowerWriteValueMin(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, DWORD ValueMinimum)
{
    TRACE("(%p,%s,%s,%lu)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), ValueMinimum);

    if (!PowerSettingGuid)
        return ERROR_INVALID_PARAMETER;
    return POWRPROF_WriteDefinitionDword(SubGroupOfPowerSettingsGuid, PowerSettingGuid, NULL, L"ValueMin", ValueMinimum);
}

DWORD WINAPI PowerWriteValueUnitsSpecifier(HKEY RootPowerKey, const GUID *SubGroupOfPowerSettingsGuid, const GUID *PowerSettingGuid, UCHAR *Buffer, DWORD BufferSize)
{
    TRACE("(%p,%s,%s,%p,%lu)\n", RootPowerKey, debugstr_guid(SubGroupOfPowerSettingsGuid), debugstr_guid(PowerSettingGuid), Buffer, BufferSize);

    if (!PowerSettingGuid || !Buffer || !BufferSize)
        return ERROR_INVALID_PARAMETER;
    return POWRPROF_WriteDefinition(SubGroupOfPowerSettingsGuid, PowerSettingGuid, NULL, TRUE, L"ValueUnits", REG_SZ, Buffer, BufferSize);
}

DWORD WINAPI PowerWriteDCValueIndex(
   HKEY       key,
   const GUID *scheme,
   const GUID *subgroup,
   const GUID *setting,
   DWORD      index
)
{
#ifdef __LIBERNT__
    DWORD Error;

    UNREFERENCED_PARAMETER(key);
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_WriteValueIndex(scheme, subgroup, setting, FALSE, index);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
#else
   FIXME("(%p,%s,%s,%s,0x%08lx) stub!\n", key, debugstr_guid(scheme), debugstr_guid(subgroup), debugstr_guid(setting), index);
   return ERROR_SUCCESS;
#endif
}

DWORD WINAPI PowerReadACValueIndex(
   HKEY       key,
   const GUID *scheme,
   const GUID *subgroup,
   const GUID *setting,
   LPDWORD    AcValueIndex
)
{
#ifdef __LIBERNT__
    DWORD Error;

    UNREFERENCED_PARAMETER(key);
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_ReadValueIndex(scheme, subgroup, setting, TRUE, AcValueIndex);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
#else
    FIXME("(%p,%s,%s,%s,0x%08lx) stub!\n", key, debugstr_guid(scheme), debugstr_guid(subgroup), debugstr_guid(setting));
    return ERROR_SUCCESS;
#endif
}

DWORD WINAPI PowerReadDCValueIndex(
    HKEY       key,
    const GUID *scheme,
    const GUID *subgroup,
    const GUID *setting,
    LPDWORD    DcValuetIndex
)
{
#ifdef __LIBERNT__
    DWORD Error;

    UNREFERENCED_PARAMETER(key);
    Error = AcquirePwrProfSemaphoreError();
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = POWRPROF_ReadValueIndex(scheme, subgroup, setting, FALSE, DcValuetIndex);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);
    return Error;
#else
    FIXME("(%p,%s,%s,%s,0x%08lx) stub!\n", key, debugstr_guid(scheme), debugstr_guid(subgroup), debugstr_guid(setting));
    return ERROR_SUCCESS;
#endif
}

DWORD WINAPI
PowerReadACValue(HKEY RootPowerKey, const GUID *Scheme, const GUID *SubGroup, const GUID *PowerSettings, PULONG Type, PUCHAR Buffer, DWORD *BufferSize)
{
    TRACE("(%p,%s,%s,%s,%p,%p,%p)\n", RootPowerKey, debugstr_guid(Scheme), debugstr_guid(SubGroup), debugstr_guid(PowerSettings), Type, Buffer, BufferSize);
    return POWRPROF_ReadValue(Scheme, SubGroup, PowerSettings, TRUE, Type, Buffer, BufferSize);
}

BOOLEAN WINAPI
ReadGlobalPwrPolicy(PGLOBAL_POWER_POLICY pGlobalPowerPolicy)
{
    GLOBAL_MACHINE_POWER_POLICY glMachPwrPolicy;
    GLOBAL_USER_POWER_POLICY glUserPwrPolicy;
    HKEY hKey = NULL;
    DWORD dwSize;
    LONG Err;
    BOOL bRet = FALSE;

    if (!AcquirePwrProfSemaphore())
        return FALSE;

    // Getting user global power policy
    Err = RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\PowerCfg\\GlobalPowerPolicy", 0, KEY_READ, &hKey);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegOpenKeyW failed: %d\n", Err);
        SetLastError(Err);
        goto cleanup;
    }

    dwSize = sizeof(glUserPwrPolicy);
    Err = RegQueryValueExW(hKey, L"Policies", NULL, NULL, (LPBYTE)&glUserPwrPolicy, &dwSize);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegQueryValueExW failed: %d\n", Err);
        SetLastError(Err);
        goto cleanup;
    }

    RegCloseKey(hKey);

    // Getting machine global power policy
    Err = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Controls Folder\\PowerCfg\\GlobalPowerPolicy", 0, KEY_READ, &hKey);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegOpenKeyW failed: %d\n", Err);
        SetLastError(Err);
        goto cleanup;
    }

    dwSize = sizeof(glMachPwrPolicy);
    Err = RegQueryValueExW(hKey, L"Policies", NULL, NULL, (LPBYTE)&glMachPwrPolicy, &dwSize);
    if (Err != ERROR_SUCCESS)
    {
        ERR("RegQueryValueExW failed: %d\n", Err);
        SetLastError(Err);
        goto cleanup;
    }

    memcpy(&pGlobalPowerPolicy->user, &glUserPwrPolicy, sizeof(GLOBAL_USER_POWER_POLICY));
    memcpy(&pGlobalPowerPolicy->mach, &glMachPwrPolicy, sizeof(GLOBAL_MACHINE_POWER_POLICY));
    bRet = TRUE;

cleanup:
    if(hKey)
        RegCloseKey(hKey);
    ReleaseSemaphore(PPRegSemaphore, 1, NULL);

    return bRet;
}


BOOLEAN WINAPI
ReadProcessorPwrScheme(UINT uiID,
                       PMACHINE_PROCESSOR_POWER_POLICY pMachineProcessorPowerPolicy)
{
    HKEY hKey;
    WCHAR szPath[MAX_PATH];
    DWORD dwSize = sizeof(MACHINE_PROCESSOR_POWER_POLICY);

    swprintf(szPath, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Controls Folder\\PowerCfg\\ProcessorPolicies\\%u", uiID);
    if (RegOpenKeyEx(HKEY_LOCAL_MACHINE, szPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;

    if (RegQueryValueExW(hKey, szPolicies, NULL, 0, (LPBYTE)pMachineProcessorPowerPolicy, &dwSize) == ERROR_SUCCESS)
    {
        RegCloseKey(hKey);
        return TRUE;
    }

    RegCloseKey(hKey);
    if (uiID != 0)
        return ReadProcessorPwrScheme(0, pMachineProcessorPowerPolicy);

    return FALSE;
}


BOOLEAN WINAPI
ReadPwrScheme(UINT uiID,
    PPOWER_POLICY pPowerPolicy)
{
    USER_POWER_POLICY userPwrPolicy;
    MACHINE_POWER_POLICY machinePwrPolicy;
    WCHAR szNum[16]; // max number - 999

    if (!AcquirePwrProfSemaphore())
        return FALSE;

    swprintf(szNum, L"%u", uiID);

    if (!POWRPROF_GetUserPowerPolicy(szNum, &userPwrPolicy, 0, NULL, 0, NULL))
    {
        ReleaseSemaphore(PPRegSemaphore, 1, NULL);
        return FALSE;
    }

    if (!POWRPROF_GetMachinePowerPolicy(szNum, &machinePwrPolicy))
    {
        ReleaseSemaphore(PPRegSemaphore, 1, NULL);
        return FALSE;
    }

    memcpy(&pPowerPolicy->user, &userPwrPolicy, sizeof(userPwrPolicy));
    memcpy(&pPowerPolicy->mach, &machinePwrPolicy, sizeof(machinePwrPolicy));

    ReleaseSemaphore(PPRegSemaphore, 1, NULL);

    return TRUE;
}

BOOLEAN WINAPI
SetActivePwrScheme(UINT uiID,
                   PGLOBAL_POWER_POLICY lpGlobalPowerPolicy,
                   PPOWER_POLICY lpPowerPolicy)
{
    POWER_POLICY tmp;
    HKEY hKey;
    WCHAR Buf[16];
#ifdef __LIBERNT__
    GUID OldScheme;
    DWORD Error;
#endif

    if (!ReadPwrScheme(uiID, &tmp))
        return FALSE;

    if (lpGlobalPowerPolicy != NULL || lpPowerPolicy != NULL)
    {
        if (!ValidatePowerPolicies(lpGlobalPowerPolicy, lpPowerPolicy))
            return FALSE;

        if (lpGlobalPowerPolicy != NULL && !WriteGlobalPwrPolicy(lpGlobalPowerPolicy))
            return FALSE;

        if (lpPowerPolicy != NULL && !WritePwrPolicy(&uiID,lpPowerPolicy))
            return FALSE;
    }

#ifdef __LIBERNT__
    Error = POWRPROF_ReadActiveScheme(&OldScheme, NULL);
    if (Error != ERROR_SUCCESS)
    {
        SetLastError(Error);
        return FALSE;
    }
    if (lpPowerPolicy != NULL)
    {
        Error = POWRPROF_WriteLegacyPolicy(POWRPROF_MapLegacyScheme(uiID), lpPowerPolicy);
        if (Error != ERROR_SUCCESS)
        {
            SetLastError(Error);
            return FALSE;
        }
    }
    Error = POWRPROF_ApplyScheme(POWRPROF_MapLegacyScheme(uiID), FALSE);
    if (Error != ERROR_SUCCESS)
    {
        SetLastError(Error);
        return FALSE;
    }
#endif

    if (RegOpenKeyEx(HKEY_CURRENT_USER, szUserPowerConfigSubKey, 0, KEY_WRITE, &hKey) != ERROR_SUCCESS)
    {
#ifdef __LIBERNT__
        (void)POWRPROF_ApplyScheme(&OldScheme, FALSE);
#endif
        return FALSE;
    }

    swprintf(Buf, L"%u", uiID);
    if (RegSetValueExW(hKey, szCurrentPowerPolicies, 0, REG_SZ, (PBYTE)Buf, (strlenW(Buf) + 1) * sizeof(WCHAR)) != ERROR_SUCCESS)
    {
        RegCloseKey(hKey);
#ifdef __LIBERNT__
        (void)POWRPROF_ApplyScheme(&OldScheme, FALSE);
#endif
        return FALSE;
    }
    RegCloseKey(hKey);

    return TRUE;
}

BOOLEAN WINAPI
SetSuspendState(BOOLEAN Hibernate,
                BOOLEAN ForceCritical,
                BOOLEAN DisableWakeEvent)
{
    ULONG Flags = POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_UI_ALLOWED;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(ForceCritical);

    if (DisableWakeEvent)
        Flags |= POWER_ACTION_DISABLE_WAKES;

    Status = NtInitiatePowerAction(Hibernate ? PowerActionHibernate : PowerActionSleep,
                                   Hibernate ? PowerSystemHibernate : PowerSystemSleeping1,
                                   Flags,
                                   FALSE);
    if (!NT_SUCCESS(Status))
    {
        SetLastError(RtlNtStatusToDosError(Status));
        return FALSE;
    }

    return TRUE;
}

BOOLEAN WINAPI
WriteGlobalPwrPolicy(PGLOBAL_POWER_POLICY pGlobalPowerPolicy)
{
    HKEY hKey;
    GLOBAL_USER_POWER_POLICY gupp;
    GLOBAL_MACHINE_POWER_POLICY gmpp;

    gupp = pGlobalPowerPolicy->user;
    gmpp = pGlobalPowerPolicy->mach;

    if (RegOpenKeyEx(HKEY_CURRENT_USER,
                    L"Control Panel\\PowerCfg\\GlobalPowerPolicy",
                    0,
                    KEY_WRITE,
                    &hKey) != ERROR_SUCCESS)
        return FALSE;

    if (RegSetValueExW(hKey, szPolicies, 0, REG_BINARY, (PBYTE)&gupp, sizeof(gupp)) != ERROR_SUCCESS)
    {
        RegCloseKey(hKey);
        return FALSE;
    }

    RegCloseKey(hKey);

    if (RegOpenKeyEx(HKEY_LOCAL_MACHINE,
                     L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Controls Folder\\PowerCfg\\GlobalPowerPolicy",
                     0,
                     KEY_ALL_ACCESS,
                     &hKey))
        return FALSE;

    if (RegSetValueExW(hKey,szPolicies, 0, REG_BINARY, (PBYTE)&gmpp, sizeof(gmpp)) != ERROR_SUCCESS)
    {
        RegCloseKey(hKey);
        return FALSE;
    }

    RegCloseKey(hKey);
    return TRUE;
}

BOOLEAN WINAPI
WriteProcessorPwrScheme(UINT ID,
                        PMACHINE_PROCESSOR_POWER_POLICY pMachineProcessorPowerPolicy)
{
    WCHAR Buf[MAX_PATH];
    HKEY hKey;

    swprintf(Buf, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Controls Folder\\PowerCfg\\ProcessorPolicies\\%u", ID);

    if (RegCreateKey(HKEY_LOCAL_MACHINE, Buf, &hKey) != ERROR_SUCCESS)
        return FALSE;

    RegSetValueExW(hKey, szPolicies, 0, REG_BINARY, (PBYTE)pMachineProcessorPowerPolicy, sizeof(MACHINE_PROCESSOR_POWER_POLICY));
    RegCloseKey(hKey);
    return TRUE;
}

static VOID
SetLastID(VOID)
{
    WCHAR Buf[16];
    HKEY hKey;

    if (RegOpenKeyEx(HKEY_LOCAL_MACHINE,
                    szPowerCfgSubKey,
                    0,
                    KEY_WRITE,
                    &hKey) != ERROR_SUCCESS)
        return;
    swprintf(Buf, L"%u", g_LastID);
    RegSetValueExW(hKey, szLastID, 0, REG_SZ, (PBYTE)Buf, strlenW(Buf)*sizeof(WCHAR));
    RegCloseKey(hKey);
}

BOOLEAN WINAPI
WritePwrScheme(PUINT puiID,
               LPWSTR lpszName,
               LPWSTR lpszDescription,
               PPOWER_POLICY pPowerPolicy)
{
    WCHAR Buf[MAX_PATH];
    HKEY hKey;

    if (*puiID == -1)
    {
        g_LastID++;
        *puiID = g_LastID;
        SetLastID();
    }

    swprintf(Buf, L"Control Panel\\PowerCfg\\PowerPolicies\\%u", *puiID);

    if (RegCreateKey(HKEY_CURRENT_USER, Buf, &hKey) != ERROR_SUCCESS)
        return FALSE;

    RegSetValueExW(hKey, szName, 0, REG_SZ, (PBYTE)lpszName, strlenW(lpszName)*sizeof(WCHAR));
    RegSetValueExW(hKey, szDescription, 0, REG_SZ, (PBYTE)lpszDescription, strlenW(lpszDescription)*sizeof(WCHAR));
    RegCloseKey(hKey);
    return WritePwrPolicy(puiID, pPowerPolicy);
}

static BOOLEAN
CheckPowerActionPolicy(PPOWER_ACTION_POLICY pPAP, SYSTEM_POWER_CAPABILITIES PowerCaps)
{
/*
   Lohnegrim: this is an Helper function, it checks if the POWERACTIONPOLICY is valid
   Also, if the System doesn't support Hibernation, then change the PowerAction
*/
    switch (pPAP->Action)
    {
    case PowerActionNone:
        return TRUE;
    case PowerActionReserved:
        if (PowerCaps.SystemS1 || PowerCaps.SystemS2 || PowerCaps.SystemS3)
            pPAP->Action = PowerActionSleep;
        else
            pPAP->Action = PowerActionReserved;
    case PowerActionSleep:
        return TRUE;
    case PowerActionHibernate:
        if (!(PowerCaps.SystemS4 && PowerCaps.HiberFilePresent))
        {
            if (PowerCaps.SystemS1 || PowerCaps.SystemS2 || PowerCaps.SystemS3)
                pPAP->Action = PowerActionSleep;
            else
                pPAP->Action = PowerActionReserved;
        }
    case PowerActionShutdown:
    case PowerActionShutdownReset:
    case PowerActionShutdownOff:
    case PowerActionWarmEject:
        return TRUE;
    default:
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    };
}

static VOID
FixSystemPowerState(PSYSTEM_POWER_STATE Psps, SYSTEM_POWER_CAPABILITIES PowerCaps)
{
	//Lohnegrim: If the System doesn't support the Powerstates, then we have to change them
    if (!PowerCaps.SystemS1 && *Psps == PowerSystemSleeping1)
        *Psps = PowerSystemSleeping2;
    if (!PowerCaps.SystemS2 && *Psps == PowerSystemSleeping2)
        *Psps = PowerSystemSleeping3;
    if (!PowerCaps.SystemS3 && *Psps == PowerSystemSleeping3)
        *Psps = PowerSystemHibernate;
    if (!(PowerCaps.SystemS4 && PowerCaps.HiberFilePresent) && *Psps == PowerSystemHibernate)
        *Psps = PowerSystemSleeping2;
    if (!PowerCaps.SystemS1 && *Psps == PowerSystemSleeping1)
        *Psps = PowerSystemSleeping2;
    if (!PowerCaps.SystemS2 && *Psps == PowerSystemSleeping2)
        *Psps = PowerSystemSleeping3;
    if (!PowerCaps.SystemS3 && *Psps == PowerSystemSleeping3)
        *Psps = PowerSystemShutdown;

}

BOOLEAN WINAPI
ValidatePowerPolicies(PGLOBAL_POWER_POLICY pGPP, PPOWER_POLICY pPP)
{
    SYSTEM_POWER_CAPABILITIES PowerCaps;
    NTSTATUS ret;
    BOOLEAN old;

    RtlAdjustPrivilege(SE_SHUTDOWN_PRIVILEGE, TRUE, FALSE, &old);
    ret = NtPowerInformation(SystemPowerCapabilities, NULL, 0, &PowerCaps, sizeof(PowerCaps));
    if (ret != STATUS_SUCCESS)
    {
        SetLastError(RtlNtStatusToDosError(ret));
        return FALSE;
    }

    if (pGPP)
    {
        if (pGPP->user.Revision != 1 || pGPP->mach.Revision != 1)
        {
            SetLastError(ERROR_REVISION_MISMATCH);
            return FALSE;
        }
        if (pGPP->mach.LidOpenWakeAc == PowerSystemUnspecified)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
        if ((int)pGPP->mach.LidOpenWakeAc > PowerSystemShutdown)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
        if (pGPP->mach.LidOpenWakeDc < PowerSystemWorking)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
        if ((int)pGPP->mach.LidOpenWakeDc > PowerSystemShutdown)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
		//Lohnegrim: unneeded
        /*if ((pGPP->mach.LidOpenWakeDc < PowerSystemWorking) || (pGPP->mach.LidOpenWakeDc >= PowerSystemMaximum))
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }*/
        if (!CheckPowerActionPolicy(&pGPP->user.LidCloseAc,PowerCaps))
        {
            return FALSE;
        }
        if (!CheckPowerActionPolicy(&pGPP->user.LidCloseDc,PowerCaps))
        {
            return FALSE;
        }
        if (!CheckPowerActionPolicy(&pGPP->user.PowerButtonAc,PowerCaps))
        {
            return FALSE;
        }
        if (!CheckPowerActionPolicy(&pGPP->user.PowerButtonDc,PowerCaps))
        {
            return FALSE;
        }
        if (!CheckPowerActionPolicy(&pGPP->user.SleepButtonAc,PowerCaps))
        {
            return FALSE;
        }
        if (!CheckPowerActionPolicy(&pGPP->user.SleepButtonDc,PowerCaps))
        {
            return FALSE;
        }
        //Lohnegrim: The BroadcastCapacityResolution presents the Powerlevel in Percent, if invalid set th 100 == FULL
        if (pGPP->mach.BroadcastCapacityResolution > 100)
            pGPP->mach.BroadcastCapacityResolution = 100;

		//Lohnegrim: I have no idea, if they are really needed, or if they are specific for my System, or what they mean, so I removed them
        //pGPP->user.DischargePolicy[1].PowerPolicy.EventCode = pGPP->user.DischargePolicy[1].PowerPolicy.EventCode | 0x010000;
        //pGPP->user.DischargePolicy[2].PowerPolicy.EventCode = pGPP->user.DischargePolicy[2].PowerPolicy.EventCode | 0x020000;
        //pGPP->user.DischargePolicy[3].PowerPolicy.EventCode = pGPP->user.DischargePolicy[3].PowerPolicy.EventCode | 0x030000;

        FixSystemPowerState(&pGPP->mach.LidOpenWakeAc,PowerCaps);
        FixSystemPowerState(&pGPP->mach.LidOpenWakeDc,PowerCaps);

    }

    if (pPP)
    {
        if (pPP->user.Revision != 1 || pPP->mach.Revision != 1)
        {
            SetLastError(ERROR_REVISION_MISMATCH);
            return FALSE;
        }

		//Lohnegrim: unneeded
        //if (pPP->mach.MinSleepAc < PowerSystemWorking)
        //{
        //    SetLastError(ERROR_GEN_FAILURE);
        //    return FALSE;
        //}
        if ((int)pPP->mach.MinSleepAc >= PowerSystemShutdown)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
		//Lohnegrim: unneeded
        //if (pPP->mach.MinSleepDc < PowerSystemWorking)
        //{
        //    SetLastError(ERROR_GEN_FAILURE);
        //    return FALSE;
        //}
        if ((int)pPP->mach.MinSleepDc >= PowerSystemShutdown)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
        if ((int)pPP->mach.ReducedLatencySleepAc == PowerSystemUnspecified)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
        if ((int)pPP->mach.ReducedLatencySleepAc > PowerSystemShutdown)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
        if ((int)pPP->mach.ReducedLatencySleepDc < PowerSystemWorking)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
        if ((int)pPP->mach.ReducedLatencySleepDc > PowerSystemShutdown)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }

        if (!CheckPowerActionPolicy(&pPP->mach.OverThrottledAc,PowerCaps))
        {
            return FALSE;
        }
        if (!CheckPowerActionPolicy(&pPP->mach.OverThrottledDc,PowerCaps))
        {
            return FALSE;
        }
        if (!CheckPowerActionPolicy(&pPP->user.IdleAc,PowerCaps))
        {
            return FALSE;
        }
        if (!CheckPowerActionPolicy(&pPP->user.IdleDc,PowerCaps))
        {
            return FALSE;
        }
        if (pPP->user.MaxSleepAc < PowerSystemWorking)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
		//Lohnegrim: unneeded
        /*if ((int)pPP->user.MaxSleepAc > PowerSystemShutdown)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }*/
        if (pPP->user.MaxSleepDc < PowerSystemWorking)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
		//Lohnegrim: unneeded
        /*if ((int)pPP->user.MaxSleepDc >= PowerSystemShutdown)
        {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }*/
        if (PowerCaps.SystemS1)
        {
            pPP->mach.MinSleepAc=PowerSystemSleeping1;
            pPP->mach.MinSleepDc=PowerSystemSleeping1;
        }
        else if (PowerCaps.SystemS2)
        {
            pPP->mach.MinSleepAc=PowerSystemSleeping2;
            pPP->mach.MinSleepDc=PowerSystemSleeping2;
        }
        else if (PowerCaps.SystemS3)
        {
            pPP->mach.MinSleepAc=PowerSystemSleeping3;
            pPP->mach.MinSleepDc=PowerSystemSleeping3;
        }

        if (PowerCaps.SystemS4)
        {
            pPP->user.MaxSleepAc=PowerSystemSleeping3;
            pPP->user.MaxSleepDc=PowerSystemSleeping3;
        }
        else if (PowerCaps.SystemS3)
        {
            pPP->user.MaxSleepAc=PowerSystemSleeping2;
            pPP->user.MaxSleepDc=PowerSystemSleeping2;
        }
        else if (PowerCaps.SystemS1)
        {
            pPP->user.MaxSleepAc=PowerSystemSleeping1;
            pPP->user.MaxSleepDc=PowerSystemSleeping1;
        }
		//Lohnegrim: I don't know where to get this info from, so I removed it
        //pPP->user.OptimizeForPowerAc=TRUE;
        //pPP->user.OptimizeForPowerDc=TRUE;

        FixSystemPowerState(&pPP->mach.ReducedLatencySleepAc,PowerCaps);
        FixSystemPowerState(&pPP->mach.ReducedLatencySleepDc,PowerCaps);
    }

    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

BOOLEAN WINAPI WritePwrPolicy(PUINT puiID, PPOWER_POLICY pPowerPolicy)
{
    WCHAR Buf[MAX_PATH];
    HKEY hKey;

    swprintf(Buf, L"Control Panel\\PowerCfg\\PowerPolicies\\%u", *puiID);

    if (RegCreateKey(HKEY_CURRENT_USER, Buf, &hKey) != ERROR_SUCCESS)
        return FALSE;

    RegSetValueExW(hKey, szPolicies, 0, REG_BINARY, (const unsigned char *)&pPowerPolicy->user, sizeof(USER_POWER_POLICY));
    RegCloseKey(hKey);

    swprintf(Buf, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Controls Folder\\PowerCfg\\PowerPolicies\\%u", *puiID);

    if (RegCreateKey(HKEY_LOCAL_MACHINE, Buf, &hKey) != ERROR_SUCCESS)
        return FALSE;

    RegSetValueExW(hKey, szPolicies, 0, REG_BINARY, (const unsigned char *)&pPowerPolicy->mach, sizeof(MACHINE_POWER_POLICY));
    RegCloseKey(hKey);

    return TRUE;
}

BOOL WINAPI
DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
    switch(fdwReason)
    {
        case DLL_PROCESS_ATTACH:
        {
            HKEY hKey;
            LONG Err;

            DisableThreadLibraryCalls(hinstDLL);

            Err = RegOpenKeyExW(HKEY_LOCAL_MACHINE, szPowerCfgSubKey, 0, KEY_READ, &hKey);

            if (Err != ERROR_SUCCESS)
            {
                TRACE("Couldn't open registry key HKLM\\%s, using some sane(?) defaults\n", debugstr_w(szPowerCfgSubKey));
            }
            else
            {
                WCHAR lpValue[MAX_PATH];
                DWORD cbValue = sizeof(lpValue);

                Err = RegQueryValueExW(hKey, szLastID, 0, 0, (BYTE*)lpValue, &cbValue);
                if (Err == ERROR_SUCCESS)
                {
                    g_LastID = _wtoi(lpValue);
                }
                else
                {
                    TRACE("Couldn't open registry entry HKLM\\%s\\LastID, using some sane(?) defaults\n", debugstr_w(szPowerCfgSubKey));
                }
                RegCloseKey(hKey);
            }

            break;
        }
        case DLL_PROCESS_DETACH:
            if (lpvReserved) break;
            CloseHandle(PPRegSemaphore);
            break;
    }
    return TRUE;
}
