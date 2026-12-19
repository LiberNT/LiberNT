/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Boot reads a local-time hardware clock; only a later change of bias rewrites it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/ex/extime.c"
#include <hostrt.h>

#define MINUTE 600000000LL

BOOLEAN ExpRealTimeIsUniversal;
PKUSER_SHARED_DATA MmWriteableSharedUserData = (PKUSER_SHARED_DATA)KI_USER_SHARED_DATA;
static RTL_TIME_ZONE_INFORMATION Registry;
static LONGLONG Clock;
static ULONG ClockWrites;

/* Time fields stand for one moment each: they carry the time they were made from */
VOID NTAPI RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS TimeFields)
{
    C_ASSERT(sizeof(TIME_FIELDS) >= sizeof(LONGLONG));
    RtlZeroMemory(TimeFields, sizeof(*TimeFields));
    RtlCopyMemory(TimeFields, &Time->QuadPart, sizeof(LONGLONG));
}

BOOLEAN NTAPI RtlTimeFieldsToTime(PTIME_FIELDS TimeFields, PLARGE_INTEGER Time)
{
    RtlCopyMemory(&Time->QuadPart, TimeFields, sizeof(LONGLONG));
    return TRUE;
}

NTSTATUS NTAPI RtlQueryTimeZoneInformation(PRTL_TIME_ZONE_INFORMATION TimeZoneInformation)
{
    *TimeZoneInformation = Registry;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI HalQueryRealTimeClock(PTIME_FIELDS TimeFields)
{
    LARGE_INTEGER Time;

    Time.QuadPart = Clock;
    RtlTimeToTimeFields(&Time, TimeFields);
    return TRUE;
}

BOOLEAN NTAPI HalSetRealTimeClock(PTIME_FIELDS TimeFields)
{
    LARGE_INTEGER Time;

    RtlTimeFieldsToTime(TimeFields, &Time);
    Clock = Time.QuadPart;
    ClockWrites++;
    return TRUE;
}

VOID NTAPI KeSetSystemTime(PLARGE_INTEGER NewSystemTime, PLARGE_INTEGER OldSystemTime, BOOLEAN FixInterruptTime, PLARGE_INTEGER HalTime)
{
    (void)FixInterruptTime; (void)HalTime;
    KeQuerySystemTime(OldSystemTime);
    HostSetSystemTime((ULONG64)NewSystemTime->QuadPart);
}

VOID NTAPI PoNotifySystemTimeSet(VOID) { }

static LONGLONG Now(VOID)
{
    LARGE_INTEGER Time;

    KeQuerySystemTime(&Time);
    return Time.QuadPart;
}

int main(void)
{
    LARGE_INTEGER BootTime;
    LONGLONG Local = 133700000000000000LL, Utc;

    /* What boot does: load the zone, then take the time from the clock, which keeps local time */
    BootTime.QuadPart = 10000000;
    Clock = Local;
    HostSetSystemTime((ULONG64)BootTime.QuadPart);
    Registry.Bias = -60;
    HOST_CHECK(ExRefreshTimeZoneInformation(&BootTime));
    HOST_CHECK_MSG(ClockWrites == 0 && Clock == Local, "boot wrote the hardware clock");
    ExUpdateSystemTimeFromCmos(FALSE, 0);
    Utc = Local - 60 * MINUTE;
    HOST_CHECK_MSG(Now() == Utc, "boot took %lld from a local clock of %lld", (long long)Now(), (long long)Local);
    HOST_CHECK(SharedUserData->TimeZoneBias.LowPart == (ULONG)(-60 * MINUTE) && SharedUserData->TimeZoneId == TIME_ZONE_ID_UNKNOWN);

    /* A zone with the same bias leaves the clock alone */
    HOST_CHECK(ExpSetTimeZoneInformation(&Registry) == STATUS_SUCCESS);
    HOST_CHECK(ClockWrites == 0 && Now() == Utc);

    /* A zone with another bias keeps the moment and rewrites the clock in the new local time */
    Registry.Bias = 300;
    HOST_CHECK(ExpSetTimeZoneInformation(&Registry) == STATUS_SUCCESS);
    HOST_CHECK(Now() == Utc);
    HOST_CHECK_MSG(ClockWrites == 1 && Clock == Utc - 300 * MINUTE, "%u clock writes, clock %lld", ClockWrites, (long long)Clock);
    return HOST_CHECK_DONE();
}
