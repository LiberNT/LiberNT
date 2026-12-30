/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SystemBatteriesPresent follows the battery devices, with or without a battery in them
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <powrprof.h>
#include <setupapi.h>
#include <initguid.h>
#include <batclass.h>

START_TEST(BatteriesPresent)
{
    SYSTEM_POWER_CAPABILITIES Capabilities;
    SP_DEVICE_INTERFACE_DATA Interface;
    SYSTEM_POWER_STATUS Status;
    HDEVINFO Devices;
    BOOL Found;

    ZeroMemory(&Capabilities, sizeof(Capabilities));
    ok(GetPwrCapabilities(&Capabilities), "GetPwrCapabilities failed: %lu\n", GetLastError());

    Devices = SetupDiGetClassDevsW(&GUID_DEVICE_BATTERY, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;

    Interface.cbSize = sizeof(Interface);
    Found = SetupDiEnumDeviceInterfaces(Devices, NULL, &GUID_DEVICE_BATTERY, 0, &Interface);
    SetupDiDestroyDeviceInfoList(Devices);

    ok(Capabilities.SystemBatteriesPresent == (Found != FALSE),
       "SystemBatteriesPresent %u with battery devices %u\n", Capabilities.SystemBatteriesPresent, Found);
    ok(!Capabilities.BatteriesAreShortTerm, "BatteriesAreShortTerm %u\n", Capabilities.BatteriesAreShortTerm);

    ok(GetSystemPowerStatus(&Status), "GetSystemPowerStatus failed: %lu\n", GetLastError());
    if (Found && (Status.BatteryFlag & BATTERY_FLAG_NO_BATTERY))
    {
        ok(Status.BatteryLifePercent == BATTERY_PERCENTAGE_UNKNOWN,
           "an empty battery bay reports %u percent\n", Status.BatteryLifePercent);
    }
    trace("battery devices %u, BatteryFlag %u, ACLineStatus %u\n", Found, Status.BatteryFlag, Status.ACLineStatus);
}
