/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The thermal control capability follows the thermal zone devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <poclass.h>
#include <powrprof.h>

START_TEST(ThermalControl)
{
    SP_DEVICE_INTERFACE_DATA Interface;
    SYSTEM_POWER_CAPABILITIES Capabilities;
    HDEVINFO Devices;
    BOOLEAN Zones;

    Devices = SetupDiGetClassDevsW(&GUID_DEVICE_THERMAL_ZONE, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;
    Interface.cbSize = sizeof(Interface);
    Zones = SetupDiEnumDeviceInterfaces(Devices, NULL, &GUID_DEVICE_THERMAL_ZONE, 0, &Interface);
    SetupDiDestroyDeviceInfoList(Devices);

    ok(GetPwrCapabilities(&Capabilities), "GetPwrCapabilities failed: %lu\n", GetLastError());
    trace("thermal zone devices %u, ThermalControl %u\n", Zones, Capabilities.ThermalControl);
    ok_long(Capabilities.ThermalControl, Zones);
}
