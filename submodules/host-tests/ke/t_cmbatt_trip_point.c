/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Battery trip points that cmbatt programs for a status notification
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#define IN
#define NTAPI
#define PAGED_CODE()
#define DbgPrint(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define BATTERY_UNKNOWN_CAPACITY 0xFFFFFFFF
#define BATTERY_UNKNOWN_VOLTAGE 0xFFFFFFFF
typedef void *PVOID;
typedef uint8_t BOOLEAN;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS;
typedef struct { ULONG PowerState, LowCapacity, HighCapacity; } BATTERY_NOTIFY, *PBATTERY_NOTIFY;
#include "cmbatt_trip_point_header.h"

typedef struct {
    ACPI_BST_DATA BstData;
    BOOLEAN TripPointSet;
    ULONG TripPointValue;
    ULONG RemainingCapacity;
} CMBATT_DEVICE_EXTENSION, *PCMBATT_DEVICE_EXTENSION;
static int CmBattDebug;
static ULONG Unit, Voltage, Remaining, Programmed, Trips, Notified;
static NTSTATUS CmBattVerifyStaticInfo(PCMBATT_DEVICE_EXTENSION Battery, ULONG Tag, PVOID Unused1, PVOID Unused2, PULONG PowerUnit, PULONG DesignVoltage)
{
    *PowerUnit = Unit;
    *DesignVoltage = Voltage;
    return STATUS_SUCCESS;
}
static NTSTATUS CmBattSetTripPoint(PCMBATT_DEVICE_EXTENSION Battery, ULONG TripPoint)
{
    Programmed = TripPoint;
    Trips++;
    return STATUS_SUCCESS;
}
static NTSTATUS CmBattGetBstData(PCMBATT_DEVICE_EXTENSION Battery, PACPI_BST_DATA BstData)
{
    *BstData = Battery->BstData;
    BstData->RemainingCapacity = Remaining;
    return STATUS_SUCCESS;
}
static void CmBattNotifyHandler(PCMBATT_DEVICE_EXTENSION Battery, ULONG Value) { Notified++; }
#include "cmbatt_trip_point_code.h"

static int Cases, Failures;
static void Check(const char *What, ULONG PowerUnit, ULONG DesignVoltage, ULONG State, NTSTATUS Expected, ULONG ExpectedTrips, ULONG ExpectedTripPoint)
{
    CMBATT_DEVICE_EXTENSION Battery = {0};
    BATTERY_NOTIFY Notify = {0, 3000, 50000};
    NTSTATUS Status;

    Battery.BstData.State = State;
    Battery.TripPointSet = 1;
    Battery.TripPointValue = BATTERY_UNKNOWN_CAPACITY;
    Unit = PowerUnit;
    Voltage = DesignVoltage;
    Remaining = 40000;
    Programmed = 0;
    Trips = Notified = 0;
    Status = CmBattSetStatusNotify(&Battery, 1, &Notify);
    Cases++;
    if (Status != Expected || Trips != ExpectedTrips || (Trips && Programmed != ExpectedTripPoint) ||
        (!ExpectedTrips && Battery.TripPointValue != BATTERY_UNKNOWN_CAPACITY))
    {
        Failures++;
        printf("FAIL %s: status %08x, %u _BTP calls, _BTP %u, trip point value %08x\n",
               What, (unsigned)Status, Trips, Programmed, Battery.TripPointValue);
    }
}
int main(void)
{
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
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
