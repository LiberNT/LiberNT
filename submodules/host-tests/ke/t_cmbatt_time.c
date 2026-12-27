/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Missing ACPI measurements give an unknown battery time
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cmbatt_time_constants.h"
#include "cmbatt_time_limits.h"

typedef int32_t NTSTATUS, LONG;
typedef uint32_t ULONG;
typedef struct
{
    uint64_t InterruptTime;
    ULONG Tag;
    ULONG Rate;
    ULONG RemainingCapacity;
    struct { ULONG State; } BstData;
} BATTERY;

#define STATUS_SUCCESS 0
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xc0000010)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xc0000023)
#define NT_SUCCESS(Status) ((Status) >= 0)
#define ExFreePoolWithTag(Pool, Tag) ((void)0)
#define RtlCopyMemory memcpy
#define DbgPrint(...) ((void)0)
#define CmBattDebug 0
#define C_ASSERT(Condition) _Static_assert(Condition, #Condition)
#define MAXULONG UINT32_MAX
#define KeQueryInterruptTime() (CMBATT_DISCHARGE_TIME + 1ULL)
static NTSTATUS ReadStatus;
static NTSTATUS CmBattGetBatteryStatus(BATTERY *Device, ULONG Tag)
{
    return Device->Tag == Tag ? ReadStatus : STATUS_INVALID_DEVICE_REQUEST;
}

static NTSTATUS Query(BATTERY *FdoExtension, LONG AtRate, ULONG *Buffer, ULONG BufferLength, ULONG *ReturnedLength)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG RemainingTime, RemainingCapacity, QueryLength = 0;
    LONG Rate;
    void *QueryData = NULL;
    enum { BatteryEstimatedTime };
    const ULONG Tag = FdoExtension->Tag;

    switch (BatteryEstimatedTime)
    {
#include "cmbatt_time_query.h"
    }
#include "cmbatt_time_return.h"
}

int main(void)
{
    BATTERY Battery = { 0, 1, 0, 0, { ACPI_BATT_STAT_DISCHARG } };
    static const struct
    {
        LONG Rate, AtRate;
        ULONG Capacity, Expected;
    } Cases[] = {
        { (LONG)BATTERY_UNKNOWN_RATE, 0, 5000, BATTERY_UNKNOWN_TIME },
        { -2500, 0, BATTERY_UNKNOWN_CAPACITY, BATTERY_UNKNOWN_TIME },
        { (LONG)BATTERY_UNKNOWN_RATE, -2500, 5000, 7200 },
        { -2500, 0, 5000, 7200 },
        { 0, 0, 5000, BATTERY_UNKNOWN_TIME },
        { 2500, 0, 5000, BATTERY_UNKNOWN_TIME },
        { -2500, (LONG)BATTERY_UNKNOWN_RATE, 5000, BATTERY_UNKNOWN_TIME },
        { -1, 0, CMBATT_CAPACITY_BOGUS, CMBATT_CAPACITY_BOGUS * 3600U },
        { -1, 0, CMBATT_CAPACITY_BOGUS + 1, BATTERY_UNKNOWN_TIME },
        { -2500, 0, 0, 0 }
    };
    ULONG Value, Length;
    NTSTATUS Status;
    unsigned Failures = 0;
    for (unsigned i = 0; i < sizeof(Cases) / sizeof(Cases[0]); ++i)
    {
        Battery.Rate = Cases[i].Rate;
        Battery.RemainingCapacity = Cases[i].Capacity;
        Value = 42;
        Length = 0;
        Status = Query(&Battery, Cases[i].AtRate, &Value, sizeof(Value), &Length);
        if (Status != STATUS_SUCCESS || Length != sizeof(Value) || Value != Cases[i].Expected)
        {
            printf("Case %u: status %08x, length %u, time %u, expected %u\n",
                   i, (unsigned)Status, Length, Value, Cases[i].Expected);
            ++Failures;
        }
    }
    Value = 42;
    Status = Query(&Battery, 0, &Value, sizeof(Value) - 1, &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL || Length != sizeof(Value) || Value != 42)
        ++Failures;
    Battery.RemainingCapacity = 5000;
    ReadStatus = STATUS_INVALID_DEVICE_REQUEST;
    Status = Query(&Battery, 0, &Value, sizeof(Value), &Length);
    if (Status != ReadStatus || Length != 0 || Value != 42)
    {
        printf("Failed refresh: status %08x, length %u, time %u\n", (unsigned)Status, Length, Value);
        ++Failures;
    }
    return Failures != 0;
}
