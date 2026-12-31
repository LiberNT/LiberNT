/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HAL real-time clock routines give up on an absent or stuck CMOS clock
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "hal/halx86/generic/cmos.c"
#include <setjmp.h>
#include <hostrt.h>

/* Far more reads than a bounded wait needs: past this the routine is spinning forever */
#define RUNAWAY_READS 50000000UL

ULONG HalpBusType = MACHINE_TYPE_ISA;

static UCHAR Registers[128];
static UCHAR Selected;
static BOOLEAN Absent;
static BOOLEAN FirmwareSaysAbsent;
static ULONG UipReads;
static ULONG Reads;
static ULONG TimeWrites;
static int LockDepth;
static jmp_buf Runaway;

UCHAR
NTAPI
READ_PORT_UCHAR(PUCHAR Port)
{
    HOST_CHECK(Port == CMOS_DATA_PORT);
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
NTAPI
WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value)
{
    if (Port == CMOS_CONTROL_PORT)
    {
        Selected = Value & 0x7F;
        return;
    }
    HOST_CHECK(Port == CMOS_DATA_PORT);
    if (Selected <= 9)
        TimeWrites++;
    if (!Absent)
        Registers[Selected] = Value;
}

VOID
NTAPI
HalpAcquireCmosSpinLock(VOID)
{
    HOST_CHECK(LockDepth == 0);
    LockDepth++;
}

VOID
NTAPI
HalpReleaseCmosSpinLock(VOID)
{
    HOST_CHECK(LockDepth == 1);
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
    HOST_CHECK(Query(&Time) == TRUE);
    HOST_CHECK(Time.Year == 2026 && Time.Month == 12 && Time.Day == 3);
    HOST_CHECK(Time.Hour == 12 && Time.Minute == 30 && Time.Second == 45 && Time.Weekday == 4);
    HOST_CHECK(LockDepth == 0);

    /* A working RTC in the middle of an update cycle */
    Reset(FALSE, FALSE, 500);
    HOST_CHECK(Query(&Time) == TRUE);
    HOST_CHECK(UipReads == 0);
    HOST_CHECK(Time.Second == 45);
    Reset(FALSE, FALSE, 500);
    HOST_CHECK(Set(&NewTime) == TRUE);
    HOST_CHECK(Registers[0] == 0x05 && Registers[9] == 0x27);

    /* No RTC answers: every read floats to 0xFF, so UIP never clears */
    Reset(TRUE, FALSE, 0);
    HOST_CHECK(Query(&Time) == FALSE);
    HOST_CHECK(LockDepth == 0);
    Reset(TRUE, FALSE, 0);
    HOST_CHECK(Set(&NewTime) == FALSE);
    HOST_CHECK(TimeWrites == 0);
    HOST_CHECK(LockDepth == 0);

    /* The FADT says there is no CMOS RTC: no port is touched */
    Reset(FALSE, TRUE, 0);
    HOST_CHECK(Query(&Time) == FALSE);
    HOST_CHECK(Reads == 0);
    Reset(FALSE, TRUE, 0);
    HOST_CHECK(Set(&NewTime) == FALSE);
    HOST_CHECK(Reads == 0 && TimeWrites == 0);

    return HOST_CHECK_DONE();
}
