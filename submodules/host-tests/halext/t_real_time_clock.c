/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that the ARM HAL reports the time of a registered platform clock before the soft clock baseline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/hal/armcommon/halarm64.c"
#include <hostrt.h>

/* The system counter behind the soft clock; the board has neither the emulator's tables nor a device tree */
static ULONG TimerReads;
static ULONG64 Frequency(VOID) { return 1000000; }
static ULONG64 Counter(VOID) { TimerReads++; return 0; }
static const HAL_ARM64_TIMER Timer = { "timer", Frequency, Counter };
const HAL_ARM64_TIMER *HalArm64GetTimer(VOID) { return &Timer; }
PVOID NTAPI HaliGetCachedAcpiTable(ULONG Signature, PCSTR OemId, PCSTR OemTableId) { return NULL; }
BOOLEAN HalpArm64GetDeviceTree(const VOID **Blob, PULONG Size) { return FALSE; }

static ULONG EfiCalls, EfiSetCalls;
static BOOLEAN EfiWorks;
NTSTATUS NTAPI HalpEfiQueryTime(PTIME_FIELDS TimeFields)
{
    EfiCalls++;
    if (!EfiWorks)
        return STATUS_UNSUCCESSFUL;
    RtlZeroMemory(TimeFields, sizeof(*TimeFields));
    TimeFields->Year = 2030;
    TimeFields->Month = 1;
    TimeFields->Day = 1;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI HalpEfiSetTime(PTIME_FIELDS TimeFields)
{
    EfiSetCalls++;
    return STATUS_UNSUCCESSFUL;
}

static NTSTATUS NTAPI PmicQuery(PTIME_FIELDS TimeFields)
{
    memset(TimeFields, 0, sizeof(*TimeFields));
    TimeFields->Year = 2013;
    TimeFields->Month = 8;
    TimeFields->Day = 17;
    TimeFields->Hour = 16;
    TimeFields->Minute = 22;
    TimeFields->Second = 14;
    return STATUS_SUCCESS;
}

static TIME_FIELDS SetSeen;
static ULONG SetCalls;
static NTSTATUS NTAPI PmicSet(PTIME_FIELDS TimeFields)
{
    SetCalls++;
    SetSeen = *TimeFields;
    return STATUS_SUCCESS;
}
static NTSTATUS NTAPI BrokenSet(PTIME_FIELDS TimeFields)
{
    SetCalls++;
    return STATUS_UNSUCCESSFUL;
}

static NTSTATUS NTAPI BrokenQuery(PTIME_FIELDS TimeFields) { return STATUS_UNSUCCESSFUL; }

static const HAL_ARM64_REAL_TIME_CLOCK Pmic = { "pmic", PmicQuery, PmicSet };
static const HAL_ARM64_REAL_TIME_CLOCK PmicReadOnly = { "ro", PmicQuery, NULL };
static const HAL_ARM64_REAL_TIME_CLOCK BrokenWriter = { "bw", PmicQuery, BrokenSet };
static const HAL_ARM64_REAL_TIME_CLOCK Broken = { "broken", BrokenQuery, NULL };

int main(void)
{
    TIME_FIELDS Time;

    /* No clock registered, no EFI: the baseline. */
    memset(&Time, 0, sizeof(Time));
    HOST_CHECK(HalQueryRealTimeClock(&Time));
    HOST_CHECK(Time.Year == 2026);
    HOST_CHECK(TimerReads == 1);

    /* The Surface RT: EFI GetTime fails, the ACPI time and alarm device answers. */
    HalpArm64RealTimeClock = &Pmic;
    memset(&Time, 0, sizeof(Time));
    TimerReads = 0;
    HOST_CHECK(HalQueryRealTimeClock(&Time));
    HOST_CHECK(Time.Year == 2013);
    HOST_CHECK(Time.Month == 8);
    HOST_CHECK(Time.Day == 17);
    HOST_CHECK(Time.Hour == 16);
    HOST_CHECK(Time.Minute == 22);
    HOST_CHECK(Time.Second == 14);
    HOST_CHECK(TimerReads == 0);

    /* A clock that fails falls through to the other sources. */
    HalpArm64RealTimeClock = &Broken;
    memset(&Time, 0, sizeof(Time));
    HOST_CHECK(HalQueryRealTimeClock(&Time));
    HOST_CHECK(Time.Year == 2026);
    EfiWorks = TRUE;
    memset(&Time, 0, sizeof(Time));
    HOST_CHECK(HalQueryRealTimeClock(&Time));
    HOST_CHECK(Time.Year == 2030);

    /* Setting the time goes to the registered clock before the other sinks. */
    memset(&Time, 0, sizeof(Time));
    Time.Year = 2026;
    Time.Month = 12;
    Time.Day = 19;
    HalpArm64RealTimeClock = &Pmic;
    HOST_CHECK(HalSetRealTimeClock(&Time));
    HOST_CHECK(SetCalls == 1);
    HOST_CHECK(SetSeen.Year == 2026);
    HOST_CHECK(SetSeen.Month == 12);
    HOST_CHECK(SetSeen.Day == 19);
    HOST_CHECK(EfiSetCalls == 0);
    HOST_CHECK(!HalpArm64SoftClockSet);

    /* No Set, or a failing Set: the other sinks still take the time. */
    HalpArm64RealTimeClock = &PmicReadOnly;
    HOST_CHECK(HalSetRealTimeClock(&Time));
    HOST_CHECK(HalpArm64SoftClockSet);
    HalpArm64SoftClockSet = FALSE;
    HalpArm64RealTimeClock = &BrokenWriter;
    SetCalls = 0;
    HOST_CHECK(HalSetRealTimeClock(&Time));
    HOST_CHECK(SetCalls == 1);
    HOST_CHECK(HalpArm64SoftClockSet);

    HOST_CHECK(!HalpArm64RealTimeClockRundown.Count);

    return HOST_CHECK_DONE();
}
