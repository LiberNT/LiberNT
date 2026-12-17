/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the HAL real-time clock routines give up on an absent or stuck CMOS RTC
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "cmos/hal.h"
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

BOOLEAN NTAPI HalQueryRealTimeClock(PTIME_FIELDS Time);
BOOLEAN NTAPI HalSetRealTimeClock(PTIME_FIELDS Time);

/* Far more reads than a bounded wait needs: past this the routine is spinning forever */
#define RUNAWAY_READS 50000000UL

ULONG HalpBusType = MACHINE_TYPE_ISA;

static int Failures;
static UCHAR Registers[128];
static UCHAR Selected;
static BOOLEAN Absent;
static BOOLEAN FirmwareSaysAbsent;
static ULONG UipReads;
static ULONG Reads;
static ULONG TimeWrites;
static int LockDepth;
static jmp_buf Runaway;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            Failures++; \
        } \
    } while (0)

UCHAR
READ_PORT_UCHAR(PUCHAR Port)
{
    assert(Port == CMOS_DATA_PORT);
    if (++Reads > RUNAWAY_READS)
        longjmp(Runaway, 1);
    if (Absent)
        return 0xFF;
    if (Selected == RTC_REGISTER_A && UipReads != 0)
    {
        UipReads--;
        return Registers[RTC_REGISTER_A] | RTC_REG_A_UIP;
    }
    return Registers[Selected];
}

VOID
WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value)
{
    if (Port == CMOS_CONTROL_PORT)
    {
        Selected = Value & 0x7F;
        return;
    }
    assert(Port == CMOS_DATA_PORT);
    if (Selected <= 9)
        TimeWrites++;
    if (!Absent)
        Registers[Selected] = Value;
}

VOID
HalpAcquireCmosSpinLock(VOID)
{
    assert(LockDepth == 0);
    LockDepth++;
}

VOID
HalpReleaseCmosSpinLock(VOID)
{
    assert(LockDepth == 1);
    LockDepth--;
}

BOOLEAN
NTAPI
HalpIsCmosRtcPresent(VOID)
{
    return !FirmwareSaysAbsent;
}

static void
Reset(BOOLEAN NoRtc, BOOLEAN NoRtcInFirmware, ULONG StuckReads)
{
    memset(Registers, 0, sizeof(Registers));
    Registers[0] = 0x45;
    Registers[2] = 0x30;
    Registers[4] = 0x12;
    Registers[6] = 0x04;
    Registers[7] = 0x03;
    Registers[8] = 0x12;
    Registers[9] = 0x26;
    Registers[RTC_REGISTER_A] = 0x26;
    Absent = NoRtc;
    FirmwareSaysAbsent = NoRtcInFirmware;
    UipReads = StuckReads;
    Reads = 0;
    TimeWrites = 0;
    LockDepth = 0;
}

/* The result of the call, or -1 when it never returned */
static int
Query(PTIME_FIELDS Time)
{
    if (setjmp(Runaway))
    {
        LockDepth = 0;
        return -1;
    }
    return HalQueryRealTimeClock(Time);
}

static int
Set(PTIME_FIELDS Time)
{
    if (setjmp(Runaway))
    {
        LockDepth = 0;
        return -1;
    }
    return HalSetRealTimeClock(Time);
}

int
main(void)
{
    TIME_FIELDS Time;
    TIME_FIELDS NewTime = { 2027, 1, 2, 3, 4, 5, 0, 6 };

    /* A working RTC between updates */
    Reset(FALSE, FALSE, 0);
    memset(&Time, 0, sizeof(Time));
    CHECK(Query(&Time) == TRUE);
    CHECK(Time.Year == 2026 && Time.Month == 12 && Time.Day == 3);
    CHECK(Time.Hour == 12 && Time.Minute == 30 && Time.Second == 45 && Time.Weekday == 4);
    CHECK(LockDepth == 0);

    /* A working RTC in the middle of an update cycle */
    Reset(FALSE, FALSE, 500);
    CHECK(Query(&Time) == TRUE);
    CHECK(UipReads == 0);
    CHECK(Time.Second == 45);
    Reset(FALSE, FALSE, 500);
    CHECK(Set(&NewTime) == TRUE);
    CHECK(Registers[0] == 0x05 && Registers[9] == 0x27);

    /* No RTC answers: every read floats to 0xFF, so UIP never clears */
    Reset(TRUE, FALSE, 0);
    CHECK(Query(&Time) == FALSE);
    CHECK(LockDepth == 0);
    Reset(TRUE, FALSE, 0);
    CHECK(Set(&NewTime) == FALSE);
    CHECK(TimeWrites == 0);
    CHECK(LockDepth == 0);

    /* The FADT says there is no CMOS RTC: no port is touched */
    Reset(FALSE, TRUE, 0);
    CHECK(Query(&Time) == FALSE);
    CHECK(Reads == 0);
    Reset(FALSE, TRUE, 0);
    CHECK(Set(&NewTime) == FALSE);
    CHECK(Reads == 0 && TimeWrites == 0);

    if (Failures)
    {
        printf("haltime_cmos: %d failure(s)\n", Failures);
        return 1;
    }
    printf("haltime_cmos: all checks passed\n");
    return 0;
}
