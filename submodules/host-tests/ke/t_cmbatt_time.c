/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Missing ACPI measurements give an unknown battery time
 */

#include "drivers/acpi/cmbatt/cmbatt.c"
#include <hostrt.h>

#define TAG 1

static ACPI_BST_DATA Measured;
static NTSTATUS ReadStatus;

NTSTATUS CmBattGetBstData(PCMBATT_DEVICE_EXTENSION DeviceExtension, PACPI_BST_DATA BstData)
{
    if (NT_SUCCESS(ReadStatus))
        *BstData = Measured;
    return ReadStatus;
}

static CMBATT_DEVICE_EXTENSION Battery;

static void Insert(void)
{
    RtlZeroMemory(&Battery, sizeof(Battery));
    KeInitializeMutex(&Battery.StaticInfoMutex, 0);
    Battery.FdoType = CmBattBattery;
    Battery.Tag = Battery.CachedInfoTag = TAG;
    Battery.BattInfo.BifData.PowerUnit = ACPI_BATT_POWER_UNIT_WATTS;
    Battery.BattInfo.BifData.DesignVoltage = BATTERY_UNKNOWN_VOLTAGE;
}

static void Query(LONG AtRate, ULONG BufferLength, NTSTATUS ExpectedStatus, ULONG ExpectedLength, ULONG Expected, const char *What)
{
    ULONG Value = 42, Length = 7;
    NTSTATUS Status;

    Status = CmBattQueryInformation(&Battery, TAG, BatteryEstimatedTime, AtRate, &Value, BufferLength, &Length);
    HOST_CHECK_MSG(Status == ExpectedStatus, "%s: status %08x", What, (unsigned)Status);
    HOST_CHECK_MSG(Length == ExpectedLength, "%s: length %u", What, (unsigned)Length);
    HOST_CHECK_MSG(Value == Expected, "%s: time %u, expected %u", What, (unsigned)Value, (unsigned)Expected);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    static const struct
    {
        const char *What;
        ULONG State, Rate;
        LONG AtRate;
        ULONG Capacity, Expected;
    } Cases[] =
    {
        { "unknown rate", ACPI_BATT_STAT_DISCHARG, CM_UNKNOWN_VALUE, 0, 5000, BATTERY_UNKNOWN_TIME },
        { "unknown capacity", ACPI_BATT_STAT_DISCHARG, 2500, 0, CM_UNKNOWN_VALUE, BATTERY_UNKNOWN_TIME },
        { "unknown rate, caller's rate", ACPI_BATT_STAT_DISCHARG, CM_UNKNOWN_VALUE, -2500, 5000, 7200 },
        { "discharging", ACPI_BATT_STAT_DISCHARG, 2500, 0, 5000, 7200 },
        { "discharging at no rate", ACPI_BATT_STAT_DISCHARG, 0, 0, 5000, BATTERY_UNKNOWN_TIME },
        { "charging", ACPI_BATT_STAT_CHARGING, 2500, 0, 5000, BATTERY_UNKNOWN_TIME },
        { "caller's rate unknown", ACPI_BATT_STAT_DISCHARG, 2500, (LONG)BATTERY_UNKNOWN_RATE, 5000, BATTERY_UNKNOWN_TIME },
        { "largest capacity", ACPI_BATT_STAT_DISCHARG, 1, 0, CMBATT_CAPACITY_BOGUS, CMBATT_CAPACITY_BOGUS * 3600U },
        { "capacity too large", ACPI_BATT_STAT_DISCHARG, 1, 0, CMBATT_CAPACITY_BOGUS + 1, BATTERY_UNKNOWN_TIME },
        { "empty", ACPI_BATT_STAT_DISCHARG, 2500, 0, 0, 0 },
    };

    CmBattDebug = 0;
    HostSetInterruptTime(CMBATT_DISCHARGE_TIME + 1);
    for (ULONG i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Insert();
        Measured.State = Cases[i].State;
        Measured.PresentRate = Cases[i].Rate;
        Measured.RemainingCapacity = Cases[i].Capacity;
        Query(Cases[i].AtRate, sizeof(ULONG), STATUS_SUCCESS, sizeof(ULONG), Cases[i].Expected, Cases[i].What);
    }

    Query(0, sizeof(ULONG) - 1, STATUS_BUFFER_TOO_SMALL, sizeof(ULONG), 42, "short buffer");

    Measured.RemainingCapacity = 5000;
    Insert();
    ReadStatus = STATUS_INVALID_DEVICE_REQUEST;
    Query(0, sizeof(ULONG), STATUS_INVALID_DEVICE_REQUEST, 0, 42, "failed refresh");
    ReadStatus = STATUS_SUCCESS;

    Query(0, sizeof(ULONG), STATUS_SUCCESS, sizeof(ULONG), 7200, "discharging starts");
    Query(0, sizeof(ULONG), STATUS_SUCCESS, sizeof(ULONG), BATTERY_UNKNOWN_TIME, "just started discharging");
    HostSetInterruptTime(2 * (CMBATT_DISCHARGE_TIME + 1ULL));
    Query(0, sizeof(ULONG), STATUS_SUCCESS, sizeof(ULONG), 7200, "discharging for long enough");
    return HOST_CHECK_DONE();
}
