/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The real-time clock's alarm wakes the system from a sleep state
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "hal/halx86/acpi/sleep.c"
#include "hal/halx86/generic/cmos.c"
#include <hostrt.h>

#define EVENT_STATUS 0x600
#define EVENT_ENABLE 0x602
#define EVENT_CONTROL 0x604
#define SLEEP_ENABLE 0x2000

/* The clock, at 23:59:58 on 12 December 2026, and the registers of the firmware's power management timer block */
static UCHAR AlarmCmos[128] = { [0] = 0x58, [2] = 0x59, [4] = 0x23, [7] = 0x12, [8] = 0x12, [9] = 0x26 };
static UCHAR Selected;
static USHORT AlarmEnable, Control;
static ULONG Writes, Flushes;
static BOOLEAN Locked, RefuseEnable;
FADT HalpFixedAcpiDescTable;
ULONG HalpBusType = MACHINE_TYPE_ISA;

BOOLEAN NTAPI HalpIsCmosRtcPresent(VOID) { return !(HalpFixedAcpiDescTable.boot_arch & CMOS_RTC_NOT_PRESENT); }
VOID NTAPI HalpAcquireCmosSpinLock(VOID) { HOST_CHECK(!Locked); Locked = TRUE; }
VOID NTAPI HalpReleaseCmosSpinLock(VOID) { HOST_CHECK(Locked); Locked = FALSE; }
void __wbinvd(void) { Flushes++; }

UCHAR NTAPI READ_PORT_UCHAR(PUCHAR Port)
{
    HOST_CHECK(Locked && Port == CMOS_DATA_PORT);
    return AlarmCmos[Selected];
}

VOID NTAPI WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value)
{
    HOST_CHECK(Locked);
    if (Port == CMOS_CONTROL_PORT)
        Selected = Value & 0x7F;
    else
        AlarmCmos[Selected] = Value;
}

BOOLEAN NTAPI RtlTimeFieldsToTime(PTIME_FIELDS Fields, PLARGE_INTEGER Time)
{
    Time->QuadPart = (((Fields->Day * 24LL + Fields->Hour) * 60 + Fields->Minute) * 60 + Fields->Second) * 10000000;
    return TRUE;
}

VOID NTAPI RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS Fields)
{
    ULONGLONG Seconds = Time->QuadPart / 10000000;

    RtlZeroMemory(Fields, sizeof(*Fields));
    Fields->Month = 12;
    Fields->Second = Seconds % 60;
    Fields->Minute = Seconds / 60 % 60;
    Fields->Hour = Seconds / 3600 % 24;
    Fields->Day = Seconds / 86400;
}

USHORT NTAPI READ_PORT_USHORT(PUSHORT Address)
{
    ULONG_PTR Port = (ULONG_PTR)Address;

    if (Port == EVENT_ENABLE)
        return AlarmEnable;
    if (Port == EVENT_STATUS)
        return 0;
    HOST_CHECK(Port == EVENT_CONTROL);
    return Control;
}

VOID NTAPI WRITE_PORT_USHORT(PUSHORT Address, USHORT Value)
{
    ULONG_PTR Port = (ULONG_PTR)Address;

    ++Writes;
    if (Port == EVENT_ENABLE)
        AlarmEnable = RefuseEnable ? Value & ~0x400 : Value;
    else if (Port == EVENT_CONTROL)
        Control = Value;
    else
        HOST_CHECK(Port == EVENT_STATUS);
}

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
    AlarmCmos[7] = 0x13;
    HOST_CHECK(HalpSleepEnterState(&State) == STATUS_CANCELLED);
    HOST_CHECK(!Entered() && !Writes);
    AlarmCmos[7] = 0x12;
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
