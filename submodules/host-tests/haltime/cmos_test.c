/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the HAL real-time clock routines give up on an absent or stuck CMOS RTC, and that its alarm
 *              wakes the system
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifdef WAKE_ALARM_TEST

#include <ntifs.h>
#include <libernt/drivers/acpi/acpi.h>
#include <hostrt.h>
#include <hostcheck.h>

#define EVENT_STATUS 0x600
#define EVENT_ENABLE 0x602
#define EVENT_CONTROL 0x604
#define SLEEP_ENABLE 0x2000

#define RTC_REGISTER_A 0x0A
#define RTC_REGISTER_B 0x0B
#define RTC_REGISTER_C 0x0C
#define RTC_REG_A_UIP 0x80
#define INT_BCD(v) ((((v) / 10) << 4) | ((v) % 10))

static UCHAR AlarmCmos[128];
static USHORT AlarmEnable, Control;
static ULONG Writes, Flushes;
static BOOLEAN Locked, RefuseEnable;
static TIME_FIELDS Today = { 2026, 12, 12, 23, 59, 58, 0, 0 };
static FADT HalpFixedAcpiDescTable;

static BOOLEAN HalpIsCmosRtcPresent(VOID) { return !(HalpFixedAcpiDescTable.boot_arch & CMOS_RTC_NOT_PRESENT); }
static VOID HalpAcquireCmosSpinLock(VOID) { HOST_CHECK(!Locked); Locked = TRUE; }
static VOID HalpReleaseCmosSpinLock(VOID) { HOST_CHECK(Locked); Locked = FALSE; }
static UCHAR HalpReadCmos(UCHAR Reg) { HOST_CHECK(Locked); return AlarmCmos[Reg]; }
static VOID HalpWriteCmos(UCHAR Reg, UCHAR Value) { HOST_CHECK(Locked); AlarmCmos[Reg] = Value; }

BOOLEAN NTAPI HalQueryRealTimeClock(PTIME_FIELDS Fields)
{
    *Fields = Today;
    return TRUE;
}

BOOLEAN NTAPI RtlTimeFieldsToTime(PTIME_FIELDS Fields, PLARGE_INTEGER Time)
{
    Time->QuadPart = (((Fields->Day * 24LL + Fields->Hour) * 60 + Fields->Minute) * 60 + Fields->Second) * 10000000;
    return TRUE;
}

VOID NTAPI RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS Fields)
{
    ULONGLONG Seconds = Time->QuadPart / 10000000;

    *Fields = Today;
    Fields->Second = Seconds % 60;
    Fields->Minute = Seconds / 60 % 60;
    Fields->Hour = Seconds / 3600 % 24;
    Fields->Day = Seconds / 86400;
}

static ULONG
ReadPort(ULONG_PTR Port)
{
    if (Port == EVENT_ENABLE)
        return AlarmEnable;
    if (Port == EVENT_STATUS)
        return 0;
    HOST_CHECK(Port == EVENT_CONTROL);
    return Control;
}

static VOID
WritePort(ULONG_PTR Port, ULONG Value)
{
    ++Writes;
    if (Port == EVENT_ENABLE)
        AlarmEnable = (USHORT)(RefuseEnable ? Value & ~0x400 : Value);
    else if (Port == EVENT_CONTROL)
        Control = (USHORT)Value;
    else
        HOST_CHECK(Port == EVENT_STATUS);
}

#undef READ_PORT_USHORT
#undef WRITE_PORT_USHORT
#undef __wbinvd
#define READ_PORT_USHORT(p) ReadPort((ULONG_PTR)(p))
#define WRITE_PORT_USHORT(p, v) WritePort((ULONG_PTR)(p), v)
#define __wbinvd() (++Flushes)

#include "wake_alarm.h"

static VOID
Begin(ULONGLONG Due)
{
    Writes = Flushes = 0;
    Control = 3;
    HalpSetWakeAlarm(Due, Due);
    HalpSetWakeEnable(TRUE);
}

static VOID
End(VOID)
{
    HalpSetWakeEnable(FALSE);
    HOST_CHECK(AlarmEnable == 0x120);
    HOST_CHECK(AlarmCmos[RTC_REGISTER_B] == 0x52);
    HOST_CHECK(!Locked);
}

static BOOLEAN
Entered(VOID)
{
    return Flushes == 1 && (Control & SLEEP_ENABLE) != 0;
}

int
main(void)
{
    HALP_SLEEP_STATE State = { .SystemState = PowerSystemSleeping3, .SleepTypeA = 2 };
    PFADT Fadt = &HalpFixedAcpiDescTable;

    HalpPm1aStatus.SpaceId = HalpPm1aControl.SpaceId = ACPI_GAS_SYSTEM_IO;
    HalpPm1aStatus.Width = HalpPm1aControl.Width = 2;
    HalpPm1aStatus.Address = EVENT_STATUS;
    HalpPm1aControl.Address = EVENT_CONTROL;
    Fadt->pm1_evt_len = 4;
    AlarmCmos[RTC_REGISTER_B] = 0x52;
    AlarmEnable = 0x120;
    HostSetInterruptTime(10000000);

    /* What the firmware says the clock can wake */
    HOST_CHECK(HalpRtcWakeSupported(PowerSystemSleeping1));
    HOST_CHECK(HalpRtcWakeSupported(PowerSystemSleeping3));
    HOST_CHECK(!HalpRtcWakeSupported(PowerSystemHibernate));
    Fadt->flags = 1u << 7;
    HOST_CHECK(HalpRtcWakeSupported(PowerSystemHibernate));
    Fadt->flags = 1u << 6;
    HOST_CHECK(!HalpRtcWakeSupported(PowerSystemSleeping3));
    Fadt->flags = 0;
    Fadt->boot_arch = CMOS_RTC_NOT_PRESENT;
    HOST_CHECK(!HalpRtcWakeSupported(PowerSystemSleeping3));
    Fadt->boot_arch = 0;

    /* 2.9 seconds ahead of 23:59:58 is 00:00:01, never earlier than the timer */
    Begin(39000000);
    HOST_CHECK(HalpSleepEnterState(&State) == STATUS_SUCCESS);
    HOST_CHECK(Entered());
    HOST_CHECK(AlarmCmos[1] == 1 && AlarmCmos[3] == 0 && AlarmCmos[5] == 0);
    HOST_CHECK(AlarmCmos[RTC_REGISTER_B] == 0x22);
    HOST_CHECK(AlarmEnable == 0x520);
    End();

    /* Without a wake timer the alarm stays as it was */
    Writes = Flushes = 0;
    Control = 3;
    HOST_CHECK(HalpSleepEnterState(&State) == STATUS_SUCCESS);
    HOST_CHECK(Entered());
    HOST_CHECK(AlarmEnable == 0x120 && AlarmCmos[RTC_REGISTER_B] == 0x52);

    /* A day and more needs a day register */
    Begin(900000000000ULL);
    HOST_CHECK(HalpSleepEnterState(&State) == STATUS_CANCELLED);
    HOST_CHECK(!Entered());
    End();

    /* The event does not stay enabled */
    Begin(39000000);
    RefuseEnable = TRUE;
    HOST_CHECK(HalpSleepEnterState(&State) == STATUS_CANCELLED);
    HOST_CHECK(!Entered());
    RefuseEnable = FALSE;
    End();

    /* The timer expires on the way down */
    Begin(39000000);
    ++Today.Day;
    HOST_CHECK(HalpSleepEnterState(&State) == STATUS_CANCELLED);
    HOST_CHECK(!Entered() && !Writes);
    --Today.Day;
    End();

    Fadt->day_alarm_index = 0x0D;
    AlarmCmos[0x0D] = 0xC0;
    Begin(864040000000ULL);
    HOST_CHECK(HalpSleepEnterState(&State) == STATUS_SUCCESS);
    HOST_CHECK(Entered());
    HOST_CHECK(AlarmCmos[0x0D] == 0xD4 && AlarmCmos[1] == 1);
    End();
    HOST_CHECK(AlarmCmos[0x0D] == 0xC0);

    Begin(29ULL * 864000000000);
    HOST_CHECK(HalpSleepEnterState(&State) == STATUS_CANCELLED);
    HOST_CHECK(!Entered() && !Writes);
    End();

    Fadt->month_alarm_index = 0x0E;
    Begin(39000000);
    HOST_CHECK(HalpSleepEnterState(&State) == STATUS_SUCCESS);
    HOST_CHECK(Entered());
    HOST_CHECK(AlarmCmos[0x0E] == 0x12);
    End();
    HOST_CHECK(!AlarmCmos[0x0E]);
    return HOST_CHECK_DONE();
}

#else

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

#endif
