/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that the ARM HAL reports the time of a registered platform clock before the soft clock baseline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>
typedef unsigned char BOOLEAN, *PUCHAR;
typedef short CSHORT;
typedef unsigned long ULONG, *PULONG;
typedef long LONG;
typedef int NTSTATUS;
typedef long long LONGLONG;
typedef const char *PCSTR;
typedef void VOID, *PVOID;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct { CSHORT Year, Month, Day, Hour, Minute, Second, Milliseconds, Weekday; } TIME_FIELDS, *PTIME_FIELDS;
typedef struct { LONGLONG QuadPart; } PHYSICAL_ADDRESS, *PPHYSICAL_ADDRESS;
#define NTAPI
#define _In_
#define _Out_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001u)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000Du)
#define MAXULONG 0xffffffffUL
#define PAGE_SIZE 4096
#define STATUS_TOO_LATE ((NTSTATUS)0xC0000189u)
#define MmNonCached 0
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); Failures++; } } while (0)
#define ASSERT(x) CHECK(x)
#define HAL_ARM64_RTC_EARLIEST_SECONDS 1767225600UL
#define HAL_ARM64_PL031_RTCLR 0x008

static int Failures;
#include "real_time_clock_types.h"

typedef struct { int Unused; } EX_RUNDOWN_REF;
static const HAL_ARM64_REAL_TIME_CLOCK *volatile HalpArm64RealTimeClock;
static EX_RUNDOWN_REF HalpArm64RealTimeClockRundown;
static LONG Held;
static BOOLEAN ExfAcquireRundownProtection(EX_RUNDOWN_REF *Ref) { Held++; return TRUE; }
static VOID ExfReleaseRundownProtection(EX_RUNDOWN_REF *Ref) { Held--; }
#define ReadPointerAcquire(p) (*(p))
static ULONG SoftClockCalls;
static ULONG EfiCalls;
static BOOLEAN EfiWorks;

static NTSTATUS HalpEfiQueryTime(PTIME_FIELDS TimeFields)
{
    EfiCalls++;
    if (!EfiWorks)
        return STATUS_UNSUCCESSFUL;
    memset(TimeFields, 0, sizeof(*TimeFields));
    TimeFields->Year = 2030;
    TimeFields->Month = 1;
    TimeFields->Day = 1;
    return STATUS_SUCCESS;
}

static ULONG EfiSetCalls;
static ULONG SoftSetCalls;
static NTSTATUS HalpEfiSetTime(PTIME_FIELDS TimeFields)
{
    EfiSetCalls++;
    return STATUS_UNSUCCESSFUL;
}
static BOOLEAN RtlTimeFieldsToTime(PTIME_FIELDS Fields, PLARGE_INTEGER Time) { Time->QuadPart = Fields->Year; return TRUE; }
static BOOLEAN RtlTimeToSecondsSince1970(PLARGE_INTEGER Time, PULONG Seconds) { *Seconds = 0; return TRUE; }
static VOID WRITE_REGISTER_ULONG(PULONG Address, ULONG Value) {}
static VOID HalpArm64SetSoftClock(PLARGE_INTEGER Time) { SoftSetCalls++; }
static BOOLEAN HalpArm64FindPl031(PPHYSICAL_ADDRESS Address) { return FALSE; }
static PVOID MmMapIoSpace(PHYSICAL_ADDRESS Address, ULONG Size, int Cache) { return NULL; }
static VOID MmUnmapIoSpace(PVOID Address, ULONG Size) {}
static ULONG READ_REGISTER_ULONG(PULONG Address) { return 0; }
static VOID RtlSecondsSince1970ToTime(ULONG Seconds, PLARGE_INTEGER Time) { Time->QuadPart = Seconds; }
static VOID RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS Fields)
{
    memset(Fields, 0, sizeof(*Fields));
    Fields->Year = 2026;
    Fields->Month = 1;
    Fields->Day = 1;
}
static VOID HalpArm64QuerySoftClock(PLARGE_INTEGER Time)
{
    SoftClockCalls++;
    Time->QuadPart = HAL_ARM64_RTC_EARLIEST_SECONDS;
}

#include "real_time_clock_code.h"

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
    CHECK(HalQueryRealTimeClock(&Time));
    CHECK(Time.Year == 2026);
    CHECK(SoftClockCalls == 1);

    /* The Surface RT: EFI GetTime fails, the ACPI time and alarm device answers. */
    HalpArm64RealTimeClock = &Pmic;
    memset(&Time, 0, sizeof(Time));
    SoftClockCalls = 0;
    CHECK(HalQueryRealTimeClock(&Time));
    CHECK(Time.Year == 2013);
    CHECK(Time.Month == 8);
    CHECK(Time.Day == 17);
    CHECK(Time.Hour == 16);
    CHECK(Time.Minute == 22);
    CHECK(Time.Second == 14);
    CHECK(SoftClockCalls == 0);

    /* A clock that fails falls through to the other sources. */
    HalpArm64RealTimeClock = &Broken;
    memset(&Time, 0, sizeof(Time));
    CHECK(HalQueryRealTimeClock(&Time));
    CHECK(Time.Year == 2026);
    EfiWorks = TRUE;
    memset(&Time, 0, sizeof(Time));
    CHECK(HalQueryRealTimeClock(&Time));
    CHECK(Time.Year == 2030);

    /* Setting the time goes to the registered clock before the other sinks. */
    memset(&Time, 0, sizeof(Time));
    Time.Year = 2026;
    Time.Month = 12;
    Time.Day = 19;
    HalpArm64RealTimeClock = &Pmic;
    CHECK(HalSetRealTimeClock(&Time));
    CHECK(SetCalls == 1);
    CHECK(SetSeen.Year == 2026);
    CHECK(SetSeen.Month == 12);
    CHECK(SetSeen.Day == 19);
    CHECK(EfiSetCalls == 0);
    CHECK(SoftSetCalls == 0);

    /* No Set, or a failing Set: the other sinks still take the time. */
    HalpArm64RealTimeClock = &PmicReadOnly;
    CHECK(HalSetRealTimeClock(&Time));
    CHECK(SoftSetCalls == 1);
    HalpArm64RealTimeClock = &BrokenWriter;
    SetCalls = 0;
    CHECK(HalSetRealTimeClock(&Time));
    CHECK(SetCalls == 1);
    CHECK(SoftSetCalls == 2);

    CHECK(Held == 0);

    if (!Failures)
        printf("real time clock: a registered platform clock is reported before the soft clock baseline\n");
    return Failures != 0;
}
