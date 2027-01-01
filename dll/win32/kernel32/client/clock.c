/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 clocks and calendar conversions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <libernt/precisetime.h>
#include <debug.h>

/* FILETIME has DWORD alignment, including when embedded in other structures. */
static ULONGLONG
BasepFileTicks(const FILETIME *File)
{
    return ((ULONGLONG)File->dwHighDateTime << 32) | File->dwLowDateTime;
}

static VOID
BasepStoreTicks(LPFILETIME File, ULONGLONG Ticks)
{
    File->dwLowDateTime = (DWORD)Ticks;
    File->dwHighDateTime = (DWORD)(Ticks >> 32);
}

static BOOL
BasepInvalidTime(VOID)
{
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

LONG
WINAPI
CompareFileTime(const FILETIME *First, const FILETIME *Second)
{
    ULONGLONG Left = BasepFileTicks(First);
    ULONGLONG Right = BasepFileTicks(Second);
    return (Left > Right) - (Left < Right);
}

static BOOL
BasepEncodeTime(const SYSTEMTIME *Date, PLARGE_INTEGER Time)
{
    TIME_FIELDS Fields;

    Fields.Year = Date->wYear;
    Fields.Month = Date->wMonth;
    Fields.Day = Date->wDay;
    Fields.Hour = Date->wHour;
    Fields.Minute = Date->wMinute;
    Fields.Second = Date->wSecond;
    Fields.Milliseconds = Date->wMilliseconds;
    Fields.Weekday = 0;
    if (!RtlTimeFieldsToTime(&Fields, Time))
        return BasepInvalidTime();

    return TRUE;
}

BOOL
WINAPI
SystemTimeToFileTime(const SYSTEMTIME *Date, LPFILETIME File)
{
    LARGE_INTEGER Time;

    if (!BasepEncodeTime(Date, &Time))
        return FALSE;

    BasepStoreTicks(File, Time.QuadPart);
    return TRUE;
}

static VOID
BasepDecodeTime(LARGE_INTEGER Time, LPSYSTEMTIME Date)
{
    TIME_FIELDS Fields;

    RtlTimeToTimeFields(&Time, &Fields);
    Date->wYear = Fields.Year;
    Date->wMonth = Fields.Month;
    Date->wDay = Fields.Day;
    Date->wDayOfWeek = Fields.Weekday;
    Date->wHour = Fields.Hour;
    Date->wMinute = Fields.Minute;
    Date->wSecond = Fields.Second;
    Date->wMilliseconds = Fields.Milliseconds;
}

BOOL
WINAPI
FileTimeToSystemTime(const FILETIME *File, LPSYSTEMTIME Date)
{
    LARGE_INTEGER Time;

    Time.QuadPart = BasepFileTicks(File);
    if (Time.QuadPart < 0)
        return BasepInvalidTime();

    BasepDecodeTime(Time, Date);
    return TRUE;
}

BOOL
WINAPI
DosDateTimeToFileTime(WORD Date, WORD Clock, LPFILETIME File)
{
    TIME_FIELDS Fields;
    LARGE_INTEGER Time;

    Fields.Year = 1980 + (Date >> 9);
    Fields.Month = (Date >> 5) & 15;
    Fields.Day = Date & 31;
    Fields.Hour = Clock >> 11;
    Fields.Minute = (Clock >> 5) & 63;
    Fields.Second = (Clock & 31) * 2;
    Fields.Milliseconds = 0;
    Fields.Weekday = 0;
    if (!RtlTimeFieldsToTime(&Fields, &Time))
        return BasepInvalidTime();

    BasepStoreTicks(File, Time.QuadPart);
    return TRUE;
}

BOOL
WINAPI
FileTimeToDosDateTime(const FILETIME *File, LPWORD Date, LPWORD Clock)
{
    const ULONGLONG Resolution = 20000000;
    ULONGLONG Ticks = BasepFileTicks(File);
    TIME_FIELDS Fields;
    LARGE_INTEGER Time;

    /* Round up at 100 ns precision before checking the FAT year range. */
    if (Ticks > MAXLONGLONG - (Resolution - 1))
        return BasepInvalidTime();

    Time.QuadPart = ((Ticks + Resolution - 1) / Resolution) * Resolution;
    RtlTimeToTimeFields(&Time, &Fields);
    if (Fields.Year < 1980 || Fields.Year > 2107)
        return BasepInvalidTime();

    *Date = (WORD)(((Fields.Year - 1980) << 9) | (Fields.Month << 5) | Fields.Day);
    *Clock = (WORD)((Fields.Hour << 11) | (Fields.Minute << 5) | (Fields.Second / 2));
    return TRUE;
}

BOOL
WINAPI
IsTimeZoneRedirectionEnabled(VOID)
{
    return BaseStaticServerData && BaseStaticServerData->TermsrvClientTimeZoneId != TIME_ZONE_ID_INVALID;
}

BOOL
WINAPI
SetClientTimeZoneInformation(const TIME_ZONE_INFORMATION *Zone)
{
    /* TODO: Implement BasepSetTermsrvClientTimeZone in the base server. */
    UNREFERENCED_PARAMETER(Zone);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

static ULONGLONG
BasepCurrentBias(VOID)
{
    if (IsTimeZoneRedirectionEnabled())
        return KiReadSystemTime(&BaseStaticServerData->ktTermsrvClientBias).QuadPart;
    return KiReadSystemTime(&SharedUserData->TimeZoneBias).QuadPart;
}

BOOL
WINAPI
FileTimeToLocalFileTime(const FILETIME *File, LPFILETIME Local)
{
    BasepStoreTicks(Local, BasepFileTicks(File) - BasepCurrentBias());
    return TRUE;
}

BOOL
WINAPI
LocalFileTimeToFileTime(const FILETIME *Local, LPFILETIME File)
{
    BasepStoreTicks(File, BasepFileTicks(Local) + BasepCurrentBias());
    return TRUE;
}

VOID
WINAPI
GetSystemTimeAsFileTime(LPFILETIME File)
{
    BasepStoreTicks(File, KiReadSystemTime(&SharedUserData->SystemTime).QuadPart);
}

VOID
WINAPI
GetSystemTimePreciseAsFileTime(LPFILETIME File)
{
    BasepStoreTicks(File, RtlGetSystemTimePrecise());
}

VOID
WINAPI
GetSystemTime(LPSYSTEMTIME Date)
{
    BasepDecodeTime(KiReadSystemTime(&SharedUserData->SystemTime), Date);
}

VOID
WINAPI
GetLocalTime(LPSYSTEMTIME Date)
{
    LARGE_INTEGER Time = KiReadSystemTime(&SharedUserData->SystemTime);
    Time.QuadPart = (ULONGLONG)Time.QuadPart - BasepCurrentBias();
    BasepDecodeTime(Time, Date);
}

static BOOL
BasepSetClock(const SYSTEMTIME *Date, BOOL Local)
{
    ULONG Privilege = SE_SYSTEMTIME_PRIVILEGE;
    PVOID State;
    LARGE_INTEGER Time;
    NTSTATUS Status;

    if (!BasepEncodeTime(Date, &Time))
        return FALSE;
    if (Local)
        Time.QuadPart = (ULONGLONG)Time.QuadPart + BasepCurrentBias();

    Status = RtlAcquirePrivilege(&Privilege, 1, 0, &State);
    if (NT_SUCCESS(Status))
    {
        Status = NtSetSystemTime(&Time, NULL);
        RtlReleasePrivilege(State);
    }
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
SetSystemTime(const SYSTEMTIME *Date)
{
    return BasepSetClock(Date, FALSE);
}

BOOL
WINAPI
SetLocalTime(const SYSTEMTIME *Date)
{
    return BasepSetClock(Date, TRUE);
}

BOOL
WINAPI
GetSystemTimeAdjustment(PDWORD Adjustment, PDWORD Increment, PBOOL Disabled)
{
    SYSTEM_QUERY_TIME_ADJUST_INFORMATION Info;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemTimeAdjustmentInformation, &Info, sizeof(Info), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    *Adjustment = Info.TimeAdjustment;
    *Increment = Info.TimeIncrement;
    *Disabled = Info.Enable;
    return TRUE;
}

BOOL
WINAPI
SetSystemTimeAdjustment(DWORD Adjustment, BOOL Disabled)
{
    SYSTEM_SET_TIME_ADJUST_INFORMATION Info = {0};
    NTSTATUS Status;

    Info.TimeAdjustment = Adjustment;
    Info.Enable = Disabled != FALSE;
    Status = NtSetSystemInformation(SystemTimeAdjustmentInformation, &Info, sizeof(Info));
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
GetSystemTimes(PFILETIME Idle, PFILETIME Kernel, PFILETIME User)
{
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Cpu[MAXIMUM_PROC_PER_GROUP];
    ULONGLONG IdleTicks = 0, KernelTicks = 0, UserTicks = 0;
    ULONG Length, Index;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemProcessorPerformanceInformation, Cpu, sizeof(Cpu), &Length);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    ASSERT(Length <= sizeof(Cpu));
    ASSERT(Length % sizeof(Cpu[0]) == 0);
    for (Index = 0; Index < Length / sizeof(Cpu[0]); ++Index)
    {
        IdleTicks += Cpu[Index].IdleTime.QuadPart;
        KernelTicks += Cpu[Index].KernelTime.QuadPart;
        UserTicks += Cpu[Index].UserTime.QuadPart;
    }
    if (Idle)
        BasepStoreTicks(Idle, IdleTicks);
    if (Kernel)
        BasepStoreTicks(Kernel, KernelTicks);
    if (User)
        BasepStoreTicks(User, UserTicks);
    return TRUE;
}

DWORD
WINAPI
GetTickCount(VOID)
{
    return NtGetTickCount();
}

ULONGLONG
WINAPI
GetTickCount64(VOID)
{
    return KiTickCountToMs(KiReadSystemTime(&SharedUserData->TickCount));
}

VOID
WINAPI
QueryInterruptTime(PULONGLONG Time)
{
    *Time = KiReadSystemTime(&SharedUserData->InterruptTime).QuadPart;
}

BOOL
WINAPI
QueryUnbiasedInterruptTime(PULONGLONG Time)
{
    return RtlQueryUnbiasedInterruptTime(Time);
}

static ULONGLONG
BasepPreciseInterruptTime(BOOL Unbiased)
{
    LARGE_INTEGER Counter;
    ULONGLONG Ticks, Baseline, Increment, Bias;
    UCHAR Shift;
    ULONG Generation;
    volatile ULONG *Sequence = (volatile ULONG *)&SharedUserData->TimeUpdateLock;

    /* The clock interrupt publishes a new counter origin and tick together. */
    for (;;)
    {
        Generation = ReadULongAcquire(Sequence);
        if (Generation & 1)
        {
            YieldProcessor();
            continue;
        }

        Ticks = KiReadSystemTime(&SharedUserData->InterruptTime).QuadPart;
        Baseline = ReadULong64NoFence(&SharedUserData->BaselineInterruptTimeQpc);
        Increment = ReadULong64NoFence(&SharedUserData->QpcInterruptTimeIncrement);
        Shift = ReadUCharNoFence(&SharedUserData->QpcInterruptTimeIncrementShift);
        Bias = Unbiased ? ReadULong64NoFence(&SharedUserData->InterruptTimeBias) : 0;
        if (!RtlQueryPerformanceCounter(&Counter))
            Counter.QuadPart = Baseline;
        MemoryBarrier();
        if (Generation == ReadULongAcquire(Sequence))
            break;
    }

    ASSERT(Shift < 64);
    return Ticks - Bias + RtlpScaleTimeDelta(Counter.QuadPart - Baseline, Increment, Shift, NULL);
}

VOID
WINAPI
QueryInterruptTimePrecise(PULONGLONG Time)
{
    *Time = BasepPreciseInterruptTime(FALSE);
}

VOID
WINAPI
QueryUnbiasedInterruptTimePrecise(PULONGLONG Time)
{
    *Time = BasepPreciseInterruptTime(TRUE);
}
