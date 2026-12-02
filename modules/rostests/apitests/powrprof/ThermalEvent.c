/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thermal event reported from user mode is checked and only reported
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <powrprof.h>

static THERMAL_EVENT Event(ULONG Type)
{
    THERMAL_EVENT Value;

    Value.Version = THERMAL_EVENT_VERSION;
    Value.Size = sizeof(Value);
    Value.Type = Type;
    Value.Temperature = 3732;
    Value.TripPointTemperature = 3700;
    Value.Initiator = L"PowerReportThermalEvent test";
    return Value;
}

START_TEST(ThermalEvent)
{
    THERMAL_EVENT Value;

    Value = Event(0xFFFFFFFF);
    ok_long(PowerReportThermalEvent(&Value), ERROR_SUCCESS);

    Value = Event(0xFFFFFFFF);
    Value.Initiator = NULL;
    ok_long(PowerReportThermalEvent(&Value), ERROR_INVALID_PARAMETER);

    Value = Event(0xFFFFFFFF);
    Value.Version = 0;
    ok_long(PowerReportThermalEvent(&Value), ERROR_SUCCESS);
    Value = Event(0xFFFFFFFF);
    Value.Version = 2;
    ok_long(PowerReportThermalEvent(&Value), ERROR_SUCCESS);
    Value = Event(0xFFFFFFFF);
    Value.Size = sizeof(Value) - 1;
    ok_long(PowerReportThermalEvent(&Value), ERROR_SUCCESS);
    Value = Event(0xFFFFFFFF);
    Value.Size = sizeof(Value) + 8;
    ok_long(PowerReportThermalEvent(&Value), ERROR_SUCCESS);

    Value = Event(2);
    ok_long(PowerReportThermalEvent(&Value), ERROR_INVALID_PARAMETER);
    Value = Event(7);
    ok_long(PowerReportThermalEvent(&Value), ERROR_INVALID_PARAMETER);

    /* The hibernate (1) and shutdown (0) types are reported, not carried out */
    Value = Event(1);
    ok_long(PowerReportThermalEvent(&Value), ERROR_SUCCESS);
    Value = Event(0);
    ok_long(PowerReportThermalEvent(&Value), ERROR_SUCCESS);
    Sleep(2000);
    ok(TRUE, "The system kept running after the shutdown type was reported\n");
}
