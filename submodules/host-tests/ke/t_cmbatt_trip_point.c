/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Battery trip points that cmbatt programs for a status notification
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/acpi/cmbatt/cmbatt.c"
#include <hostrt.h>

#define TAG 1

static ULONG Programmed, Trips, Notified;
static int ClassDevice;

NTSTATUS CmBattSetTripPoint(PCMBATT_DEVICE_EXTENSION DeviceExtension, ULONG AlarmValue)
{
    Programmed = AlarmValue;
    Trips++;
    return STATUS_SUCCESS;
}

NTSTATUS CmBattGetBstData(PCMBATT_DEVICE_EXTENSION DeviceExtension, PACPI_BST_DATA BstData)
{
    *BstData = DeviceExtension->BstData;
    BstData->RemainingCapacity = 40000;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI BatteryClassStatusNotify(PVOID ClassData)
{
    HOST_CHECK(ClassData == &ClassDevice);
    Notified++;
    return STATUS_SUCCESS;
}

static void Check(const char *What, ULONG PowerUnit, ULONG DesignVoltage, ULONG State, NTSTATUS Expected, ULONG ExpectedTrips, ULONG ExpectedTripPoint)
{
    static CMBATT_DEVICE_EXTENSION Battery;
    BATTERY_NOTIFY Notify = {0, 3000, 50000};
    NTSTATUS Status;

    RtlZeroMemory(&Battery, sizeof(Battery));
    KeInitializeMutex(&Battery.StaticInfoMutex, 0);
    Battery.FdoType = CmBattBattery;
    Battery.ClassData = &ClassDevice;
    Battery.Tag = Battery.CachedInfoTag = TAG;
    Battery.BattInfo.BifData.PowerUnit = PowerUnit;
    Battery.BattInfo.BifData.DesignVoltage = DesignVoltage;
    Battery.BstData.State = State;
    Battery.TripPointSet = TRUE;
    Battery.TripPointValue = BATTERY_UNKNOWN_CAPACITY;
    Programmed = Trips = Notified = 0;

    Status = CmBattSetStatusNotify(&Battery, TAG, &Notify);
    HOST_CHECK_MSG(Status == Expected, "%s: status %08x", What, (unsigned)Status);
    HOST_CHECK_MSG(Trips == ExpectedTrips, "%s: %u _BTP calls", What, (unsigned)Trips);
    HOST_CHECK_MSG(Programmed == ExpectedTripPoint, "%s: _BTP %u", What, (unsigned)Programmed);
    HOST_CHECK_MSG(Notified == ExpectedTrips, "%s: %u notifications", What, (unsigned)Notified);
    HOST_CHECK_MSG(Battery.TripPointValue == BATTERY_UNKNOWN_CAPACITY, "%s: trip point value %08x", What, (unsigned)Battery.TripPointValue);
}

int main(void)
{
    CmBattDebug = 0;
    Check("mWh battery, discharging", ACPI_BATT_POWER_UNIT_WATTS, BATTERY_UNKNOWN_VOLTAGE, ACPI_BATT_STAT_DISCHARG,
          STATUS_SUCCESS, 1, 2999);
    Check("mWh battery, charging", ACPI_BATT_POWER_UNIT_WATTS, BATTERY_UNKNOWN_VOLTAGE, ACPI_BATT_STAT_CHARGING,
          STATUS_SUCCESS, 1, 50001);
    Check("mAh battery at 7400 mV, discharging", ACPI_BATT_POWER_UNIT_AMPS, 7400, ACPI_BATT_STAT_DISCHARG,
          STATUS_SUCCESS, 1, 405);
    Check("mAh battery at 7400 mV, charging", ACPI_BATT_POWER_UNIT_AMPS, 7400, ACPI_BATT_STAT_CHARGING,
          STATUS_SUCCESS, 1, 6757);
    Check("mAh battery with an unknown design voltage, discharging", ACPI_BATT_POWER_UNIT_AMPS, BATTERY_UNKNOWN_VOLTAGE,
          ACPI_BATT_STAT_DISCHARG, STATUS_NOT_SUPPORTED, 0, 0);
    Check("mAh battery with an unknown design voltage, charging", ACPI_BATT_POWER_UNIT_AMPS, BATTERY_UNKNOWN_VOLTAGE,
          ACPI_BATT_STAT_CHARGING, STATUS_NOT_SUPPORTED, 0, 0);
    Check("mAh battery with a design voltage of 0", ACPI_BATT_POWER_UNIT_AMPS, 0, ACPI_BATT_STAT_DISCHARG,
          STATUS_NOT_SUPPORTED, 0, 0);
    return HOST_CHECK_DONE();
}
