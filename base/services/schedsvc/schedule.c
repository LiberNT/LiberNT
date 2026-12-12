/*
 * PROJECT:     LiberNT Task Scheduler service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compute the scheduled run times of a registered task
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#define COBJMACROS

#include <assert.h>
#include <limits.h>
#include <windows.h>
#include <ole2.h>
#include <xmllite.h>
#include <rpc.h>
#include <rpcndr.h>
#include "taskschd.h"
#include "schedule.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(schedsvc);

#define SCHEDULE_MAX_DEPTH 10
#define SCHEDULE_TICKS_PER_SECOND 10000000ULL
#define SCHEDULE_TICKS_PER_DAY (86400ULL * SCHEDULE_TICKS_PER_SECOND)
#define SCHEDULE_NO_TIME MAXULONGLONG
#define SCHEDULE_DAY_HORIZON (366 * 8)
#define SCHEDULE_MAX_REPEATED_BASES 512

typedef enum _SCHEDULE_KIND
{
    ScheduleOther,
    ScheduleTime,
    ScheduleDaily,
    ScheduleWeekly,
    ScheduleMonthly,
    ScheduleMonthlyDayOfWeek
} SCHEDULE_KIND;

typedef struct _SCHEDULE_TRIGGER
{
    SCHEDULE_KIND Kind;
    BOOL HasSchedule;
    ULONGLONG Start;
    ULONGLONG End;
    ULONG DaysInterval;
    ULONG WeeksInterval;
    ULONG DaysOfWeek;
    ULONG Months;
    ULONG DaysOfMonth;
    BOOL LastDayOfMonth;
    ULONG Weeks;
    ULONGLONG RepetitionInterval;
    ULONGLONG RepetitionDuration;
} SCHEDULE_TRIGGER;

typedef struct _SCHEDULE
{
    SCHEDULE_TRIGGER *Triggers;
    UINT Count;
} SCHEDULE;

static const WCHAR *ScheduleDayNames[] =
{
    L"Sunday", L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday"
};

static const WCHAR *ScheduleMonthNames[] =
{
    L"January", L"February", L"March", L"April", L"May", L"June",
    L"July", L"August", L"September", L"October", L"November", L"December"
};

static BOOL ScheduleIsPath(const WCHAR **Stack, UINT Depth, const WCHAR *Parent, const WCHAR *Leaf)
{
    return Depth >= 2 && !wcscmp(Stack[Depth - 2], Parent) && !wcscmp(Stack[Depth - 1], Leaf);
}

static ULONGLONG ScheduleTicksFromSystemTime(const SYSTEMTIME *Time)
{
    ULARGE_INTEGER Value;
    FILETIME FileTime;

    if (!SystemTimeToFileTime(Time, &FileTime))
        return SCHEDULE_NO_TIME;
    Value.LowPart = FileTime.dwLowDateTime;
    Value.HighPart = FileTime.dwHighDateTime;
    return Value.QuadPart;
}

static BOOL ScheduleSystemTimeFromTicks(ULONGLONG Ticks, SYSTEMTIME *Time)
{
    ULARGE_INTEGER Value;
    FILETIME FileTime;

    Value.QuadPart = Ticks;
    FileTime.dwLowDateTime = Value.LowPart;
    FileTime.dwHighDateTime = Value.HighPart;
    return FileTimeToSystemTime(&FileTime, Time);
}

static ULONG ScheduleParseNumber(const WCHAR **Text, UINT Digits)
{
    ULONG Number = 0;
    UINT Index;

    for (Index = 0; Index < Digits; Index++)
    {
        if (!iswdigit(**Text))
            return ULONG_MAX;
        Number = Number * 10 + (*(*Text)++ - '0');
    }
    return Number;
}

static ULONGLONG ScheduleParseBoundary(const WCHAR *Text)
{
    SYSTEMTIME Time = { 0 }, Local;
    ULONG Values[6], OffsetHours, OffsetMinutes;
    BOOL Ahead;
    static const WCHAR Separators[] = L"--T::";
    ULONGLONG Ticks;
    UINT Index;

    for (Index = 0; Index < 6; Index++)
    {
        Values[Index] = ScheduleParseNumber(&Text, Index ? 2 : 4);
        if (Values[Index] == ULONG_MAX)
            return SCHEDULE_NO_TIME;
        if (Index < 5 && *Text++ != Separators[Index])
            return SCHEDULE_NO_TIME;
    }
    if (*Text == '.')
    {
        for (Text++; iswdigit(*Text); Text++);
    }

    Time.wYear = (WORD)Values[0];
    Time.wMonth = (WORD)Values[1];
    Time.wDay = (WORD)Values[2];
    Time.wHour = (WORD)Values[3];
    Time.wMinute = (WORD)Values[4];
    Time.wSecond = (WORD)Values[5];
    Ticks = ScheduleTicksFromSystemTime(&Time);
    if (Ticks == SCHEDULE_NO_TIME || *Text == 0)
        return Ticks;

    if (*Text == '+' || *Text == '-')
    {
        if (wcslen(Text) != 6 || Text[3] != ':')
            return SCHEDULE_NO_TIME;
        Ahead = *Text++ == '+';
        OffsetHours = ScheduleParseNumber(&Text, 2);
        Text++;
        OffsetMinutes = ScheduleParseNumber(&Text, 2);
        if (OffsetHours > 23 || OffsetMinutes > 59)
            return SCHEDULE_NO_TIME;
        if (Ahead)
            Ticks -= (OffsetHours * 60ULL + OffsetMinutes) * 60 * SCHEDULE_TICKS_PER_SECOND;
        else
            Ticks += (OffsetHours * 60ULL + OffsetMinutes) * 60 * SCHEDULE_TICKS_PER_SECOND;
    }
    else if (*Text != 'Z' || Text[1])
        return SCHEDULE_NO_TIME;

    if (!ScheduleSystemTimeFromTicks(Ticks, &Time) || !SystemTimeToTzSpecificLocalTime(NULL, &Time, &Local))
        return SCHEDULE_NO_TIME;
    return ScheduleTicksFromSystemTime(&Local);
}

static ULONGLONG ScheduleParseDuration(const WCHAR *Text)
{
    ULONGLONG Total = 0, Number = 0;
    BOOL Time = FALSE, Digits = FALSE;

    if (*Text++ != 'P')
        return 0;
    for (; *Text; Text++)
    {
        if (iswdigit(*Text))
        {
            Number = Number * 10 + (*Text - '0');
            Digits = TRUE;
            continue;
        }
        if (*Text == 'T' && !Time)
        {
            Time = TRUE;
            continue;
        }
        if (!Digits)
            return 0;
        if (*Text == 'W' && !Time)
            Total += Number * 7 * SCHEDULE_TICKS_PER_DAY;
        else if (*Text == 'D' && !Time)
            Total += Number * SCHEDULE_TICKS_PER_DAY;
        else if (*Text == 'H' && Time)
            Total += Number * 3600 * SCHEDULE_TICKS_PER_SECOND;
        else if (*Text == 'M' && Time)
            Total += Number * 60 * SCHEDULE_TICKS_PER_SECOND;
        else if (*Text == 'S' && Time)
            Total += Number * SCHEDULE_TICKS_PER_SECOND;
        else
        {
            /* FIXME: year and month durations are not supported */
            FIXME("unsupported duration %s\n", debugstr_w(Text));
            return 0;
        }
        Number = 0;
        Digits = FALSE;
    }
    return Total;
}

static UINT ScheduleNameIndex(const WCHAR **Names, UINT Count, const WCHAR *Name)
{
    UINT Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (!wcscmp(Names[Index], Name))
            return Index;
    }
    return Count;
}

static HRESULT ScheduleAddTrigger(SCHEDULE *Schedule, SCHEDULE_KIND Kind)
{
    SCHEDULE_TRIGGER *Triggers, *Trigger;

    Triggers = realloc(Schedule->Triggers, (Schedule->Count + 1) * sizeof(*Triggers));
    if (!Triggers)
        return E_OUTOFMEMORY;
    Schedule->Triggers = Triggers;
    Trigger = &Triggers[Schedule->Count++];
    ZeroMemory(Trigger, sizeof(*Trigger));
    Trigger->Kind = Kind;
    Trigger->HasSchedule = Kind == ScheduleTime;
    Trigger->Start = SCHEDULE_NO_TIME;
    Trigger->End = SCHEDULE_NO_TIME;
    Trigger->DaysInterval = 1;
    Trigger->WeeksInterval = 1;
    return S_OK;
}

static void ScheduleStoreElement(SCHEDULE_TRIGGER *Trigger, const WCHAR **Stack, UINT Depth, const WCHAR *Name)
{
    UINT Index;

    if (!Trigger->HasSchedule || Depth == 0)
        return;

    if (!wcscmp(Stack[Depth - 1], L"CalendarTrigger"))
    {
        if (!wcscmp(Name, L"ScheduleByDay"))
            Trigger->Kind = ScheduleDaily;
        else if (!wcscmp(Name, L"ScheduleByWeek"))
            Trigger->Kind = ScheduleWeekly;
        else if (!wcscmp(Name, L"ScheduleByMonth"))
            Trigger->Kind = ScheduleMonthly;
        else if (!wcscmp(Name, L"ScheduleByMonthDayOfWeek"))
            Trigger->Kind = ScheduleMonthlyDayOfWeek;
    }
    else if (!wcscmp(Stack[Depth - 1], L"DaysOfWeek"))
    {
        Index = ScheduleNameIndex(ScheduleDayNames, ARRAYSIZE(ScheduleDayNames), Name);
        if (Index < ARRAYSIZE(ScheduleDayNames))
            Trigger->DaysOfWeek |= 1 << Index;
    }
    else if (!wcscmp(Stack[Depth - 1], L"Months"))
    {
        Index = ScheduleNameIndex(ScheduleMonthNames, ARRAYSIZE(ScheduleMonthNames), Name);
        if (Index < ARRAYSIZE(ScheduleMonthNames))
            Trigger->Months |= 1 << Index;
    }
}

static void ScheduleStoreText(SCHEDULE_TRIGGER *Trigger, const WCHAR **Stack, UINT Depth, const WCHAR *Value)
{
    ULONG Number;

    if (!Trigger->HasSchedule || Depth < 2)
        return;

    if (!wcscmp(Stack[Depth - 1], L"StartBoundary") &&
        (!wcscmp(Stack[Depth - 2], L"TimeTrigger") || !wcscmp(Stack[Depth - 2], L"CalendarTrigger")))
        Trigger->Start = ScheduleParseBoundary(Value);
    else if (!wcscmp(Stack[Depth - 1], L"EndBoundary") &&
             (!wcscmp(Stack[Depth - 2], L"TimeTrigger") || !wcscmp(Stack[Depth - 2], L"CalendarTrigger")))
        Trigger->End = ScheduleParseBoundary(Value);
    else if (ScheduleIsPath(Stack, Depth, L"ScheduleByDay", L"DaysInterval"))
        Trigger->DaysInterval = wcstoul(Value, NULL, 10);
    else if (ScheduleIsPath(Stack, Depth, L"ScheduleByWeek", L"WeeksInterval"))
        Trigger->WeeksInterval = wcstoul(Value, NULL, 10);
    else if (ScheduleIsPath(Stack, Depth, L"DaysOfMonth", L"Day"))
    {
        if (!wcscmp(Value, L"Last"))
            Trigger->LastDayOfMonth = TRUE;
        else if ((Number = wcstoul(Value, NULL, 10)) >= 1 && Number <= 31)
            Trigger->DaysOfMonth |= 1UL << (Number - 1);
    }
    else if (ScheduleIsPath(Stack, Depth, L"Weeks", L"Week"))
    {
        if (!wcscmp(Value, L"Last"))
            Trigger->Weeks |= 1 << 4;
        else if ((Number = wcstoul(Value, NULL, 10)) >= 1 && Number <= 4)
            Trigger->Weeks |= 1 << (Number - 1);
    }
    else if (ScheduleIsPath(Stack, Depth, L"Repetition", L"Interval"))
        Trigger->RepetitionInterval = ScheduleParseDuration(Value);
    else if (ScheduleIsPath(Stack, Depth, L"Repetition", L"Duration"))
        Trigger->RepetitionDuration = ScheduleParseDuration(Value);
}

static HRESULT ScheduleWalk(IXmlReader *Reader, SCHEDULE *Schedule)
{
    WCHAR *Stack[SCHEDULE_MAX_DEPTH] = { 0 };
    SCHEDULE_TRIGGER *Trigger = NULL;
    const WCHAR *Name, *Value;
    UINT Depth = 0, TriggerDepth = 0, Index;
    XmlNodeType Type;
    HRESULT hr = S_OK;

    while (SUCCEEDED(hr) && IXmlReader_Read(Reader, &Type) == S_OK)
    {
        if (Type == XmlNodeType_Element)
        {
            BOOL Empty = IXmlReader_IsEmptyElement(Reader);

            hr = IXmlReader_GetLocalName(Reader, &Name, NULL);
            if (FAILED(hr))
                continue;
            if (Depth >= 2 && !wcscmp(Stack[Depth - 1], L"Triggers") && !wcscmp(Stack[Depth - 2], L"Task"))
            {
                if (!wcscmp(Name, L"TimeTrigger"))
                    hr = ScheduleAddTrigger(Schedule, ScheduleTime);
                else if (!wcscmp(Name, L"CalendarTrigger"))
                {
                    hr = ScheduleAddTrigger(Schedule, ScheduleOther);
                    if (SUCCEEDED(hr))
                        Schedule->Triggers[Schedule->Count - 1].HasSchedule = TRUE;
                }
                else
                    hr = ScheduleAddTrigger(Schedule, ScheduleOther);
                Trigger = SUCCEEDED(hr) && !Empty ? &Schedule->Triggers[Schedule->Count - 1] : NULL;
                TriggerDepth = Depth;
            }
            else if (Trigger)
                ScheduleStoreElement(Trigger, (const WCHAR **)Stack, Depth, Name);

            if (FAILED(hr) || Empty)
                continue;
            if (Depth == SCHEDULE_MAX_DEPTH)
            {
                hr = SCHED_E_MALFORMEDXML;
                continue;
            }
            Stack[Depth] = _wcsdup(Name);
            if (!Stack[Depth])
                hr = E_OUTOFMEMORY;
            else
                Depth++;
        }
        else if (Type == XmlNodeType_EndElement && Depth != 0)
        {
            free(Stack[--Depth]);
            Stack[Depth] = NULL;
            if (Trigger && Depth == TriggerDepth)
                Trigger = NULL;
        }
        else if (Type == XmlNodeType_Text && Depth != 0 && Trigger)
        {
            hr = IXmlReader_GetValue(Reader, &Value, NULL);
            if (SUCCEEDED(hr))
                ScheduleStoreText(Trigger, (const WCHAR **)Stack, Depth, Value);
        }
    }
    for (Index = 0; Index < Depth; Index++)
        free(Stack[Index]);
    return hr;
}

static HRESULT ScheduleParse(const WCHAR *Xml, SCHEDULE *Schedule)
{
    SIZE_T Bytes = wcslen(Xml) * sizeof(WCHAR);
    IXmlReader *Reader = NULL;
    IStream *Stream = NULL;
    HGLOBAL Memory;
    HRESULT hr;

    Memory = GlobalAlloc(GMEM_MOVEABLE, Bytes ? Bytes : 1);
    if (!Memory)
        return E_OUTOFMEMORY;
    memcpy(GlobalLock(Memory), Xml, Bytes);
    GlobalUnlock(Memory);
    hr = CreateStreamOnHGlobal(Memory, TRUE, &Stream);
    if (FAILED(hr))
    {
        GlobalFree(Memory);
        return hr;
    }
    hr = CreateXmlReader(&IID_IXmlReader, (void **)&Reader, NULL);
    if (SUCCEEDED(hr))
        hr = IXmlReader_SetInput(Reader, (IUnknown *)Stream);
    if (SUCCEEDED(hr))
        hr = ScheduleWalk(Reader, Schedule);
    if (Reader)
        IXmlReader_Release(Reader);
    IStream_Release(Stream);
    return hr == E_OUTOFMEMORY ? hr : FAILED(hr) ? SCHED_E_MALFORMEDXML : S_OK;
}

static BOOL ScheduleIsTimeBased(const SCHEDULE_TRIGGER *Trigger)
{
    return Trigger->Kind != ScheduleOther && Trigger->Start != SCHEDULE_NO_TIME;
}

static BOOL ScheduleDayMatches(const SCHEDULE_TRIGGER *Trigger, ULONGLONG Day)
{
    ULONGLONG StartDay = Trigger->Start / SCHEDULE_TICKS_PER_DAY, StartSunday;
    SYSTEMTIME Date, Next;
    ULONG Week;

    if (!ScheduleSystemTimeFromTicks(Day * SCHEDULE_TICKS_PER_DAY, &Date))
        return FALSE;

    switch (Trigger->Kind)
    {
        case ScheduleTime:
            return Day == StartDay;

        case ScheduleDaily:
            return Trigger->DaysInterval && (Day - StartDay) % Trigger->DaysInterval == 0;

        case ScheduleWeekly:
            if (!Trigger->WeeksInterval || !(Trigger->DaysOfWeek & (1 << Date.wDayOfWeek)))
                return FALSE;
            /* FIXME: weeks are counted from the Sunday of the start week, which no Windows 11 run has checked */
            StartSunday = StartDay - (StartDay + 1) % 7;
            return ((Day - StartSunday) / 7) % Trigger->WeeksInterval == 0;

        case ScheduleMonthly:
            if (!(Trigger->Months & (1 << (Date.wMonth - 1))))
                return FALSE;
            if (Trigger->DaysOfMonth & (1UL << (Date.wDay - 1)))
                return TRUE;
            if (!Trigger->LastDayOfMonth || !ScheduleSystemTimeFromTicks((Day + 1) * SCHEDULE_TICKS_PER_DAY, &Next))
                return FALSE;
            return Next.wDay == 1;

        case ScheduleMonthlyDayOfWeek:
            if (!(Trigger->Months & (1 << (Date.wMonth - 1))) || !(Trigger->DaysOfWeek & (1 << Date.wDayOfWeek)))
                return FALSE;
            Week = (Date.wDay - 1) / 7;
            if (Week < 4 && (Trigger->Weeks & (1 << Week)))
                return TRUE;
            if (!(Trigger->Weeks & (1 << 4)) || !ScheduleSystemTimeFromTicks((Day + 7) * SCHEDULE_TICKS_PER_DAY, &Next))
                return FALSE;
            return Next.wMonth != Date.wMonth;

        default:
            return FALSE;
    }
}

static ULONGLONG ScheduleNextBase(const SCHEDULE_TRIGGER *Trigger, ULONGLONG Time)
{
    ULONGLONG TimeOfDay = Trigger->Start % SCHEDULE_TICKS_PER_DAY, Day, FirstDay, Base;

    assert(ScheduleIsTimeBased(Trigger));

    if (Time < Trigger->Start)
        Time = Trigger->Start;
    if (Trigger->Kind == ScheduleTime)
        return Time == Trigger->Start ? Trigger->Start : SCHEDULE_NO_TIME;

    FirstDay = Time / SCHEDULE_TICKS_PER_DAY;
    for (Day = FirstDay; Day < FirstDay + SCHEDULE_DAY_HORIZON; Day++)
    {
        Base = Day * SCHEDULE_TICKS_PER_DAY + TimeOfDay;
        if (Base >= Time && ScheduleDayMatches(Trigger, Day))
            return Base;
    }
    return SCHEDULE_NO_TIME;
}

static ULONGLONG ScheduleRepeatFrom(const SCHEDULE_TRIGGER *Trigger, ULONGLONG Base, ULONGLONG Time)
{
    ULONGLONG Steps, Run;

    assert(Trigger->RepetitionInterval != 0 && Base <= Time);

    Steps = (Time - Base + Trigger->RepetitionInterval - 1) / Trigger->RepetitionInterval;
    Run = Base + Steps * Trigger->RepetitionInterval;
    if (Trigger->RepetitionDuration && Run > Base + Trigger->RepetitionDuration)
        return SCHEDULE_NO_TIME;
    return Run;
}

static ULONGLONG ScheduleNextRun(const SCHEDULE_TRIGGER *Trigger, ULONGLONG Time)
{
    ULONGLONG Next, Base, Run, From;
    UINT Count;

    if (!ScheduleIsTimeBased(Trigger))
        return SCHEDULE_NO_TIME;

    Next = ScheduleNextBase(Trigger, Time);
    if (Trigger->RepetitionInterval && Time > Trigger->Start)
    {
        if (Trigger->RepetitionDuration && Time - Trigger->Start > Trigger->RepetitionDuration)
            From = Time - Trigger->RepetitionDuration;
        else if (!Trigger->RepetitionDuration && Trigger->Kind != ScheduleTime &&
                 Time - Trigger->Start > SCHEDULE_DAY_HORIZON * SCHEDULE_TICKS_PER_DAY)
            From = Time - SCHEDULE_DAY_HORIZON * SCHEDULE_TICKS_PER_DAY;
        else
            From = Trigger->Start;

        for (Count = 0, Base = ScheduleNextBase(Trigger, From);
             Base != SCHEDULE_NO_TIME && Base <= Time && Count < SCHEDULE_MAX_REPEATED_BASES;
             Count++, Base = Trigger->Kind == ScheduleTime ? SCHEDULE_NO_TIME : ScheduleNextBase(Trigger, Base + 1))
        {
            Run = ScheduleRepeatFrom(Trigger, Base, Time);
            if (Run < Next)
                Next = Run;
        }
    }

    return Next != SCHEDULE_NO_TIME && Trigger->End != SCHEDULE_NO_TIME && Next > Trigger->End ? SCHEDULE_NO_TIME : Next;
}

static ULONGLONG ScheduleLocalTicks(const SYSTEMTIME *Utc)
{
    SYSTEMTIME Local;

    if (!SystemTimeToTzSpecificLocalTime(NULL, Utc, &Local))
        return SCHEDULE_NO_TIME;
    return ScheduleTicksFromSystemTime(&Local);
}

static BOOL ScheduleUtcFromLocalTicks(ULONGLONG Ticks, SYSTEMTIME *Utc)
{
    SYSTEMTIME Local;

    return ScheduleSystemTimeFromTicks(Ticks, &Local) && TzSpecificLocalTimeToSystemTime(NULL, &Local, Utc);
}

static ULONGLONG ScheduleNext(const SCHEDULE *Schedule, ULONGLONG Time)
{
    ULONGLONG Next = SCHEDULE_NO_TIME, Run;
    UINT Index;

    for (Index = 0; Index < Schedule->Count; Index++)
    {
        Run = ScheduleNextRun(&Schedule->Triggers[Index], Time);
        if (Run < Next)
            Next = Run;
    }
    return Next;
}

#define SCHEDULE_MAX_RUNTIMES (65536 / sizeof(SYSTEMTIME))

HRESULT ScheduleRuntimes(const WCHAR *Xml, const SYSTEMTIME *Start, const SYSTEMTIME *End, DWORD Requested,
                         DWORD *Count, SYSTEMTIME **Runtimes)
{
    ULONGLONG Time = 0, Last = SCHEDULE_NO_TIME, Run, Next;
    SCHEDULE Schedule = { NULL, 0 };
    DWORD Total;
    SYSTEMTIME *Times = NULL;
    BOOL TimeBased = FALSE;
    HRESULT hr;
    UINT Index;

    assert(Xml && Count && Runtimes);

    *Count = 0;
    *Runtimes = NULL;
    if (Start && (Time = ScheduleLocalTicks(Start)) == SCHEDULE_NO_TIME)
        return E_INVALIDARG;
    if (End && (Last = ScheduleLocalTicks(End)) == SCHEDULE_NO_TIME)
        return E_INVALIDARG;

    hr = ScheduleParse(Xml, &Schedule);
    if (FAILED(hr))
    {
        free(Schedule.Triggers);
        return hr;
    }
    for (Index = 0; Index < Schedule.Count; Index++)
        TimeBased |= ScheduleIsTimeBased(&Schedule.Triggers[Index]);
    if (!TimeBased)
    {
        free(Schedule.Triggers);
        return SCHED_S_TASK_NOT_SCHEDULED;
    }

    if (Requested > SCHEDULE_MAX_RUNTIMES)
        Requested = SCHEDULE_MAX_RUNTIMES;
    hr = S_OK;
    Total = 0;
    for (Next = Time; Total < Requested; Total++, Next = Run + 1)
    {
        Run = ScheduleNext(&Schedule, Next);
        if (Run == SCHEDULE_NO_TIME || Run > Last)
            break;
    }
    if (Total == Requested)
    {
        Run = ScheduleNext(&Schedule, Next);
        if (Run != SCHEDULE_NO_TIME && Run <= Last)
            hr = S_FALSE;
    }
    if (!Total)
    {
        free(Schedule.Triggers);
        return hr == S_FALSE ? S_FALSE : SCHED_S_TASK_NO_MORE_RUNS;
    }

    assert(Total <= SCHEDULE_MAX_RUNTIMES);
    Times = MIDL_user_allocate(Total * sizeof(*Times));
    if (!Times)
    {
        free(Schedule.Triggers);
        return E_OUTOFMEMORY;
    }
    for (Next = Time; *Count < Total; (*Count)++, Next = Run + 1)
    {
        Run = ScheduleNext(&Schedule, Next);
        assert(Run != SCHEDULE_NO_TIME && Run <= Last);
        if (!ScheduleUtcFromLocalTicks(Run, &Times[*Count]))
        {
            hr = E_FAIL;
            break;
        }
    }
    free(Schedule.Triggers);

    if (FAILED(hr))
    {
        MIDL_user_free(Times);
        *Count = 0;
        return hr;
    }
    *Runtimes = Times;
    return hr;
}
