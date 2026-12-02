/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The current value of a power setting read through NtPowerInformation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <powrprof.h>

#define GET_POWER_SETTING_VALUE 59
#define STATUS_INVALID_PARAMETER_ ((LONG)0xC000000D)
#define STATUS_BUFFER_TOO_SMALL_ ((LONG)0xC0000023)

typedef LONG (NTAPI *PNT_POWER_INFORMATION)(ULONG, PVOID, ULONG, PVOID, ULONG);

static const GUID AcDc = {0x5d3e9a59, 0xe9d5, 0x4b00, {0xa6, 0xbd, 0xff, 0x34, 0xff, 0x51, 0x65, 0x48}};
static const GUID SaverStatus = {0x550e8400, 0xe29b, 0x41d4, {0xa7, 0x16, 0x44, 0x66, 0x55, 0x44, 0x00, 0x00}};
static const GUID UnknownSetting = {0x11111111, 0x2222, 0x3333, {0x44, 0x44, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55}};

START_TEST(SettingValueLevels)
{
    PNT_POWER_INFORMATION Power = (PNT_POWER_INFORMATION)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtPowerInformation");
    SYSTEM_POWER_STATUS PowerStatus;
    ULONG Record[64];

    ok(Power != NULL, "NtPowerInformation not found\n");
    if (!Power)
        return;
    ok(GetSystemPowerStatus(&PowerStatus), "GetSystemPowerStatus failed: %lu\n", GetLastError());

    /* The data length is at offset 8 and the data at offset 12 */
    memset(Record, 0xcc, sizeof(Record));
    ok_long(Power(GET_POWER_SETTING_VALUE, (PVOID)&AcDc, sizeof(GUID), Record, sizeof(Record)), 0);
    ok_long(Record[2], sizeof(ULONG));
    ok_long(Record[3], PowerStatus.ACLineStatus == AC_LINE_OFFLINE ? PoDc : PoAc);

    memset(Record, 0xcc, sizeof(Record));
    ok_long(Power(GET_POWER_SETTING_VALUE, (PVOID)&SaverStatus, sizeof(GUID), Record, sizeof(Record)), 0);
    ok_long(Record[2], sizeof(ULONG));
    ok(Record[3] <= 2, "energy saver status %lu\n", Record[3]);

    ok_long(Power(GET_POWER_SETTING_VALUE, (PVOID)&AcDc, sizeof(GUID), Record, 2), STATUS_BUFFER_TOO_SMALL_);
    ok_long(Power(GET_POWER_SETTING_VALUE, (PVOID)&AcDc, sizeof(GUID), NULL, 0), STATUS_INVALID_PARAMETER_);
    ok_long(Power(GET_POWER_SETTING_VALUE, (PVOID)&AcDc, 8, Record, sizeof(Record)), STATUS_BUFFER_TOO_SMALL_);
    ok_long(Power(GET_POWER_SETTING_VALUE, (PVOID)&UnknownSetting, sizeof(GUID), Record, sizeof(Record)), STATUS_INVALID_PARAMETER_);
    /* TODO: PowerSettingNotificationName (58), the name a setting's changes are published under, is not provided */
}
