/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The boot loader's NTFS volumes can be written on firmware without a working clock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdint.h>
#include <stdio.h>

#define _In_
#define _Out_
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define MARKER 0xA5A5A5A5A5A5A5A5ULL
#define VALID_TIME 0x01DC7400DEADBEEFLL

typedef int32_t NTSTATUS;
typedef unsigned char BOOLEAN;
typedef unsigned long long ULONGLONG, *PULONGLONG;
typedef struct { short Year, Month, Day, Hour, Minute, Second, Milliseconds, Weekday; } TIME_FIELDS, *PTIME_FIELDS;
typedef union { long long QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;

static BOOLEAN ClockWorks, FieldsValid;
static int Failures, Checks;

static BOOLEAN
FwGetTime(PTIME_FIELDS Time)
{
    if (!ClockWorks)
        return FALSE;
    *Time = (TIME_FIELDS){2026, FieldsValid ? 12 : 0, 23, 21, 0, 0, 0, 0};
    return TRUE;
}

static BOOLEAN
RtlTimeFieldsToTime(PTIME_FIELDS Fields, PLARGE_INTEGER Time)
{
    if (Fields->Month < 1 || Fields->Month > 12)
        return FALSE;
    Time->QuadPart = VALID_TIME;
    return TRUE;
}

#include "ntfs_no_clock.h"

static void
Check(const char *Name, BOOLEAN Works, BOOLEAN Valid, ULONGLONG Expected)
{
    ULONGLONG Time = MARKER;
    NTSTATUS Status;

    ClockWorks = Works;
    FieldsValid = Valid;
    Status = NtfsQuerySystemTime(&Time);
    Checks += 2;
    if (Status != STATUS_SUCCESS)
    {
        printf("%s: status 0x%08x, expected success\n", Name, (unsigned)Status);
        Failures++;
    }
    if (Time != Expected)
    {
        printf("%s: time 0x%llx, expected 0x%llx\n", Name, Time, Expected);
        Failures++;
    }
}

int
main(void)
{
    Check("working clock", TRUE, TRUE, VALID_TIME);
    Check("GetTime fails", FALSE, FALSE, 0);
    Check("GetTime returns an invalid date", TRUE, FALSE, 0);
    printf("ntfs_no_clock: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
