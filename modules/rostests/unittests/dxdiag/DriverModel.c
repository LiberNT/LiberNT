/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the feature levels and driver model shown by the DirectX Diagnostic Tool
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include "precomp.h"

static void CheckLevels(UINT MaxLevel, BOOL Expected, PCWSTR Text)
{
    WCHAR Buffer[64];

    ok(FormatFeatureLevels(MaxLevel, Buffer, ARRAYSIZE(Buffer)) == Expected, "%x: result\n", MaxLevel);
    ok(!wcscmp(Buffer, Text), "%x: %S, expected %S\n", MaxLevel, Buffer, Text);
}

static void CheckModel(UINT Version, BOOL Expected, PCWSTR Text)
{
    WCHAR Buffer[16];

    ok(FormatDriverModel(Version, Buffer, ARRAYSIZE(Buffer)) == Expected, "%u: result\n", Version);
    ok(!wcscmp(Buffer, Text), "%u: %S, expected %S\n", Version, Buffer, Text);
}

START_TEST(DriverModel)
{
    DISPLAY_DEVICEW Device;
    WCHAR Small[8];
    UINT Value;
    DWORD i;

    CheckLevels(0xc200, TRUE, L"12_2,12_1,12_0,11_1,11_0,10_1,10_0,9_3,9_2,9_1");
    CheckLevels(0xc100, TRUE, L"12_1,12_0,11_1,11_0,10_1,10_0,9_3,9_2,9_1");
    CheckLevels(0xb000, TRUE, L"11_0,10_1,10_0,9_3,9_2,9_1");
    CheckLevels(0x9100, TRUE, L"9_1");
    CheckLevels(0x1000, FALSE, L"");
    wcscpy(Small, L"x");
    ok(!FormatFeatureLevels(0xb000, Small, ARRAYSIZE(Small)), "a short buffer formats\n");
    ok(Small[0] == UNICODE_NULL, "a short buffer keeps %S\n", Small);

    CheckModel(1000, TRUE, L"WDDM 1.0");
    CheckModel(1105, TRUE, L"WDDM 1.1");
    CheckModel(2700, TRUE, L"WDDM 2.7");
    CheckModel(3100, TRUE, L"WDDM 3.1");
    CheckModel(999, FALSE, L"");
    CheckModel(0, FALSE, L"");

    ok(!QueryDisplayDriverModel(L"\\\\.\\NOSUCHDISPLAY", &Value), "a missing display has a driver model\n");
    ok(Value == 0, "missing display model %u\n", Value);
    ok(!QueryDisplayFeatureLevel(L"\\\\.\\NOSUCHDISPLAY", &Value), "a missing display has a feature level\n");
    ok(Value == 0, "missing display level %x\n", Value);

    for (i = 0; ; i++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, i, &Device, 0))
        {
            skip("no display attached to the desktop\n");
            return;
        }
        if ((Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && !(Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER))
            break;
    }
    ok(QueryDisplayDriverModel(Device.DeviceName, &Value), "%S: no driver model\n", Device.DeviceName);
    ok(Value >= 1000, "%S: driver model %u\n", Device.DeviceName, Value);
    ok(QueryDisplayFeatureLevel(Device.DeviceName, &Value), "%S: no feature level\n", Device.DeviceName);
    ok(Value >= 0x9100, "%S: feature level %x\n", Device.DeviceName, Value);
}
