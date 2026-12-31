/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NT calendar, elapsed time and time zone conversions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

#define RTL_TICKS_PER_MS 10000LL
#define RTL_TICKS_PER_SECOND (1000 * RTL_TICKS_PER_MS)
#define RTL_MS_PER_DAY 86400000
#define RTL_EPOCH_1970 (11644473600LL * RTL_TICKS_PER_SECOND)
#define RTL_EPOCH_1980 (11960006400LL * RTL_TICKS_PER_SECOND)

static const USHORT RtlpMonthStart[2][13] =
{
    {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365},
    {0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335, 366}
};

static const USHORT *
RtlpCalendar(ULONG Year)
{
    BOOLEAN Leap = Year % 4 == 0 && (Year % 100 != 0 || Year % 400 == 0);
    return RtlpMonthStart[Leap];
}

BOOLEAN
NTAPI
RtlTimeFieldsToTime(PTIME_FIELDS Fields, PLARGE_INTEGER Time)
{
    const USHORT *Start;
    ULONG Years, Days, Clock;

    ASSERT(Fields != NULL);
    ASSERT(Time != NULL);

    /* The encoder accepts complete years only, even though some of 30828 fits. */
    if (Fields->Year < 1601 || Fields->Year > 30827 ||
        Fields->Month < 1 || Fields->Month > 12 ||
        Fields->Hour < 0 || Fields->Hour >= 24 ||
        Fields->Minute < 0 || Fields->Minute >= 60 ||
        Fields->Second < 0 || Fields->Second >= 60 ||
        Fields->Milliseconds < 0 || Fields->Milliseconds >= 1000)
    {
        return FALSE;
    }

    Start = RtlpCalendar(Fields->Year);
    if (Fields->Day < 1 || Fields->Day > Start[Fields->Month] - Start[Fields->Month - 1])
        return FALSE;

    Years = Fields->Year - 1601;
    Days = 365 * Years + Years / 4 - Years / 100 + Years / 400;
    Days += Start[Fields->Month - 1] + Fields->Day - 1;
    Clock = ((Fields->Hour * 60 + Fields->Minute) * 60 + Fields->Second) * 1000 + Fields->Milliseconds;
    ASSERT(Clock < RTL_MS_PER_DAY);
    Time->QuadPart = ((LONGLONG)Days * RTL_MS_PER_DAY + Clock) * RTL_TICKS_PER_MS;
    return TRUE;
}

static ULONG
RtlpSplitTime(LONGLONG Ticks, PTIME_FIELDS Fields)
{
    /* Windows divides signed milliseconds, then interprets both parts as ULONG. */
    LONGLONG Milliseconds = Ticks / RTL_TICKS_PER_MS;
    ULONG Clock = (ULONG)(Milliseconds % RTL_MS_PER_DAY);

    Fields->Milliseconds = (SHORT)(Clock % 1000);
    Clock /= 1000;
    Fields->Second = (SHORT)(Clock % 60);
    Clock /= 60;
    Fields->Minute = (SHORT)(Clock % 60);
    Fields->Hour = (SHORT)(Clock / 60);
    return (ULONG)(Milliseconds / RTL_MS_PER_DAY);
}

VOID
NTAPI
RtlTimeToElapsedTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS Fields)
{
    ASSERT(Time != NULL);
    ASSERT(Fields != NULL);
    Fields->Day = (SHORT)RtlpSplitTime(Time->QuadPart, Fields);
    Fields->Year = 0;
    Fields->Month = 0;
    /* Weekday has no meaning for a duration and is left untouched. */
}

VOID
NTAPI
RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS Fields)
{
    const USHORT *Start;
    ULONG Days, Year, Part, Month;

    ASSERT(Time != NULL);
    ASSERT(Fields != NULL);
    Days = RtlpSplitTime(Time->QuadPart, Fields);
    Fields->Weekday = (SHORT)((Days + 1U) % 7);

    /* Do not advance to the next century or year on the final leap day. */
    Year = 1601 + 400 * (Days / 146097);
    Days %= 146097;
    Part = min(Days / 36524, 3U);
    Year += 100 * Part;
    Days -= 36524 * Part;
    Year += 4 * (Days / 1461);
    Days %= 1461;
    Part = min(Days / 365, 3U);
    Year += Part;
    Days -= 365 * Part;

    Start = RtlpCalendar(Year);
    ASSERT(Days < Start[12]);
    Month = 1;
    while (Days >= Start[Month])
        ++Month;
    Fields->Year = (SHORT)Year;
    Fields->Month = (SHORT)Month;
    Fields->Day = (SHORT)(Days - Start[Month - 1] + 1);
}

static BOOLEAN
RtlpSecondsFromEpoch(PLARGE_INTEGER Time, LONGLONG Epoch, PULONG Seconds)
{
    LONGLONG Ticks;
    ULONGLONG Whole;

    ASSERT(Time != NULL);
    ASSERT(Seconds != NULL);
    Ticks = Time->QuadPart;
    if (Ticks < Epoch)
        return FALSE;

    Whole = (ULONGLONG)(Ticks - Epoch) / RTL_TICKS_PER_SECOND;
    if (Whole > MAXULONG)
        return FALSE;

    *Seconds = (ULONG)Whole;
    return TRUE;
}

BOOLEAN
NTAPI
RtlTimeToSecondsSince1970(PLARGE_INTEGER Time, PULONG Seconds)
{
    return RtlpSecondsFromEpoch(Time, RTL_EPOCH_1970, Seconds);
}

BOOLEAN
NTAPI
RtlTimeToSecondsSince1980(PLARGE_INTEGER Time, PULONG Seconds)
{
    return RtlpSecondsFromEpoch(Time, RTL_EPOCH_1980, Seconds);
}

VOID
NTAPI
RtlSecondsSince1970ToTime(ULONG Seconds, PLARGE_INTEGER Time)
{
    ASSERT(Time != NULL);
    Time->QuadPart = RTL_EPOCH_1970 + Seconds * RTL_TICKS_PER_SECOND;
}

VOID
NTAPI
RtlSecondsSince1980ToTime(ULONG Seconds, PLARGE_INTEGER Time)
{
    ASSERT(Time != NULL);
    Time->QuadPart = RTL_EPOCH_1980 + Seconds * RTL_TICKS_PER_SECOND;
}

static BOOLEAN
RtlpRelativeCutover(const TIME_FIELDS *Rule, SHORT Year, PLARGE_INTEGER Result)
{
    TIME_FIELDS First = *Rule;
    LARGE_INTEGER Time;
    LONG Offset;

    ASSERT(Rule->Day >= 1 && Rule->Day <= 5);
    First.Year = Year;
    First.Day = 1;
    if (!RtlTimeFieldsToTime(&First, &Time))
        return FALSE;

    RtlTimeToTimeFields(&Time, &First);
    Offset = (Rule->Weekday - First.Weekday + 7) % 7;
    First.Day = (SHORT)(1 + Offset + 7 * (Rule->Day - 1));
    if (Rule->Day == 5)
    {
        /* A fifth occurrence denotes the last, including four-week months. */
        const USHORT *Start = RtlpCalendar(Year);
        if (First.Day > Start[First.Month] - Start[First.Month - 1])
            First.Day -= 7;
    }
    return RtlTimeFieldsToTime(&First, Result);
}

BOOLEAN
NTAPI
RtlCutoverTimeToSystemTime(PTIME_FIELDS Rule,
                           PLARGE_INTEGER Result,
                           PLARGE_INTEGER Current,
                           BOOLEAN ThisYearsCutoverOnly)
{
    TIME_FIELDS Today;
    LONGLONG Now;

    ASSERT(Rule != NULL);
    ASSERT(Result != NULL);
    ASSERT(Current != NULL);
    Now = Current->QuadPart;
    if (Rule->Year != 0)
    {
        if (!RtlTimeFieldsToTime(Rule, Result))
            return FALSE;

        return ThisYearsCutoverOnly || Result->QuadPart >= Now;
    }

    if (Rule->Day < 1 || Rule->Day > 5)
        return FALSE;

    RtlTimeToTimeFields(Current, &Today);
    if (!RtlpRelativeCutover(Rule, Today.Year, Result))
        return FALSE;

    if (ThisYearsCutoverOnly || Result->QuadPart >= Now)
        return TRUE;

    return RtlpRelativeCutover(Rule, Today.Year + 1, Result);
}

#ifndef _BLDR_
static NTSTATUS
RtlpApplyTimeZoneBias(PLARGE_INTEGER Input, PLARGE_INTEGER Output, BOOLEAN ToLocal)
{
    SYSTEM_TIMEOFDAY_INFORMATION Info;
    NTSTATUS Status;
    ULONGLONG Ticks, Bias;

    ASSERT(Input != NULL);
    ASSERT(Output != NULL);
    Status = ZwQuerySystemInformation(SystemTimeOfDayInformation, &Info, sizeof(Info), NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Ticks = Input->QuadPart;
    Bias = Info.TimeZoneBias.QuadPart;
    Output->QuadPart = ToLocal ? Ticks - Bias : Ticks + Bias;
    return Status;
}

NTSTATUS
NTAPI
RtlSystemTimeToLocalTime(PLARGE_INTEGER SystemTime, PLARGE_INTEGER LocalTime)
{
    return RtlpApplyTimeZoneBias(SystemTime, LocalTime, TRUE);
}

NTSTATUS
NTAPI
RtlLocalTimeToSystemTime(PLARGE_INTEGER LocalTime, PLARGE_INTEGER SystemTime)
{
    return RtlpApplyTimeZoneBias(LocalTime, SystemTime, FALSE);
}
#endif
