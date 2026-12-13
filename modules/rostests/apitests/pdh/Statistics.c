/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for PdhComputeCounterStatistics
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <math.h>
#include <pdh.h>
#include <pdhmsg.h>

static PDH_RAW_COUNTER Raw[6];

static VOID SetRaw(DWORD Index, LONGLONG First, LONGLONG Second)
{
    ZeroMemory(&Raw[Index], sizeof(Raw[Index]));
    Raw[Index].CStatus = PDH_CSTATUS_VALID_DATA;
    Raw[Index].FirstValue = First;
    Raw[Index].SecondValue = Second;
    Raw[Index].MultiCount = 1;
}

static VOID SetRaws(DWORD Count, const LONGLONG *Values)
{
    DWORD i;

    for (i = 0; i < Count; i++)
        SetRaw(i, Values[2 * i], Values[2 * i + 1]);
}

static double ValueOf(DWORD Format, const PDH_FMT_COUNTERVALUE *Value)
{
    if (Format & PDH_FMT_LONG)
        return Value->longValue;
    if (Format & PDH_FMT_LARGE)
        return (double)Value->largeValue;
    return Value->doubleValue;
}

#define CheckStats(Counter, Format, First, Count, Values, Min, Max, Mean) \
    CheckStatsLine(__LINE__, Counter, Format, First, Count, Values, Min, Max, Mean)

static VOID CheckStatsLine(int Line, PDH_HCOUNTER Counter, DWORD Format, DWORD First, DWORD Count, DWORD Values,
                           double Min, double Max, double Mean)
{
    PDH_STATISTICS Stats;
    PDH_STATUS Status;

    memset(&Stats, 0xcc, sizeof(Stats));
    Status = PdhComputeCounterStatistics(Counter, Format, First, Count, Raw, &Stats);
    ok_(__FILE__, Line)(Status == ERROR_SUCCESS && Stats.dwFormat == Format && Stats.count == Values,
                        "status %lx format %lx count %lu\n", Status, Stats.dwFormat, Stats.count);
    if (!Values)
    {
        ok_(__FILE__, Line)(Stats.min.CStatus == PDH_CSTATUS_INVALID_DATA && Stats.max.CStatus == PDH_CSTATUS_INVALID_DATA &&
                            Stats.mean.CStatus == PDH_CSTATUS_INVALID_DATA && !Stats.min.largeValue &&
                            !Stats.max.largeValue && !Stats.mean.largeValue,
                            "no values: %lx %lx %lx\n", Stats.min.CStatus, Stats.max.CStatus, Stats.mean.CStatus);
        return;
    }
    ok_(__FILE__, Line)(Stats.min.CStatus == PDH_CSTATUS_VALID_DATA && Stats.max.CStatus == PDH_CSTATUS_VALID_DATA &&
                        Stats.mean.CStatus == PDH_CSTATUS_VALID_DATA,
                        "statuses %lx %lx %lx\n", Stats.min.CStatus, Stats.max.CStatus, Stats.mean.CStatus);
    ok_(__FILE__, Line)(fabs(ValueOf(Format, &Stats.min) - Min) < 1e-4 && fabs(ValueOf(Format, &Stats.max) - Max) < 1e-4 &&
                        fabs(ValueOf(Format, &Stats.mean) - Mean) < 1e-4,
                        "min %f max %f mean %f\n", ValueOf(Format, &Stats.min), ValueOf(Format, &Stats.max),
                        ValueOf(Format, &Stats.mean));
    if (Format & PDH_FMT_LONG)
        ok_(__FILE__, Line)(!(Stats.mean.largeValue >> 32), "mean high part %I64x\n", Stats.mean.largeValue);
}

static VOID CheckArgument(PDH_HCOUNTER Counter, DWORD Format, DWORD First, DWORD Count, PDH_STATUS Expected)
{
    PDH_STATISTICS Stats;
    PDH_STATUS Status;

    memset(&Stats, 0xcc, sizeof(Stats));
    Status = PdhComputeCounterStatistics(Counter, Format, First, Count, Raw, &Stats);
    ok(Status == Expected && !Stats.dwFormat && !Stats.count && !Stats.min.CStatus && !Stats.mean.largeValue,
       "%lx %lu %lu: %lx, format %lx count %lu\n", Format, First, Count, Status, Stats.dwFormat, Stats.count);
}

START_TEST(Statistics)
{
    static const LONGLONG Busy[] = { 0, 10000000, 5000000, 20000000, 7500000, 30000000, 15000000, 40000000,
                                     15000000, 50000000, 24000000, 60000000 };
    static const LONGLONG Uneven[] = { 0, 10000000, 5000000, 20000000, 8000000, 50000000, 13000000, 60000000 };
    static const LONGLONG Fallback[] = { 0, 10000000, 5000000, 20000000, 7000000, 30000000, 10000000, 60000000 };
    PDH_HQUERY Query;
    PDH_HCOUNTER Cpu, Frequency;
    PDH_STATISTICS Stats;

    ok(PdhOpenQueryW(NULL, 0, &Query) == ERROR_SUCCESS, "open query\n");
    ok(PdhAddCounterW(Query, L"\\Processor(_Total)\\% Processor Time", 0, &Cpu) == ERROR_SUCCESS, "add cpu\n");
    ok(PdhAddCounterW(Query, L"\\Processor Information(_Total)\\Processor Frequency", 0, &Frequency) == ERROR_SUCCESS,
       "add frequency\n");

    SetRaws(6, Busy);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 6, 5, 10.0, 100.0, 52.0);
    CheckStats(Cpu, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, 0, 6, 5, 10.0, 100.0, 52.0);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 2, 4, 2, 25.0, 50.0, 37.5);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 4, 6, 4, 10.0, 75.0, 40.0);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 1, 0, 0, 0, 0);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 2, 1, 50.0, 50.0, 50.0);
    Raw[2].CStatus = PDH_CSTATUS_INVALID_DATA;
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 6, 3, 10.0, 100.0, 52.0);

    SetRaws(4, Uneven);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 3, 50.0, 90.0, 74.0);
    CheckStats(Cpu, PDH_FMT_LONG, 0, 4, 3, 50.0, 90.0, 74.0);
    CheckStats(Cpu, PDH_FMT_LARGE, 0, 4, 3, 50.0, 90.0, 74.0);
    Raw[2].CStatus = PDH_CSTATUS_INVALID_DATA;
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 1, 50.0, 50.0, 74.0);
    Raw[2].CStatus = PDH_CSTATUS_NEW_DATA;
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 3, 50.0, 90.0, 74.0);
    Raw[2].CStatus = PDH_CSTATUS_NO_INSTANCE;
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 1, 50.0, 50.0, 74.0);
    Raw[2].CStatus = PDH_CSTATUS_VALID_DATA;
    Raw[0].CStatus = PDH_CSTATUS_INVALID_DATA;
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 2, 50.0, 90.0, 80.0);
    Raw[0].CStatus = PDH_CSTATUS_VALID_DATA;
    Raw[3].CStatus = PDH_CSTATUS_INVALID_DATA;
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 2, 50.0, 90.0, 80.0);
    Raw[3].CStatus = PDH_CSTATUS_VALID_DATA;
    SetRaw(2, 8000000, 15000000);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 2, 50.0, 800.0 / 9.0, 74.0);

    SetRaw(0, 0, 10000000); SetRaw(1, 3333333, 20000000); SetRaw(2, 6666666, 30000000);
    CheckStats(Cpu, PDH_FMT_LONG, 0, 3, 2, 66.0, 66.0, 66.0);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 3, 2, 66.66667, 66.66667, 66.66667);

    SetRaw(0, 0, 10000000); SetRaw(1, 5000000, 20000000); SetRaw(2, 2000000, 30000000); SetRaw(3, 7000000, 40000000);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 2, 50.0, 50.0, 230.0 / 3.0);
    SetRaw(2, 2000000, 15000000);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 2, 50.0, 80.0, 230.0 / 3.0);
    SetRaw(1, 9000000, 20000000); SetRaw(2, 9500000, 12000000); SetRaw(3, 12000000, 40000000);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 2, 10.0, 100.0 - 250.0 / 28.0, 60.0);
    SetRaw(0, 5000000, 20000000); SetRaw(1, 0, 10000000);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 2, 0, 0, 0, 0);
    SetRaw(0, 0, 20000000); SetRaw(1, 5000000, 10000000);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 2, 0, 0, 0, 0);
    SetRaw(0, 0, 10000000); SetRaw(1, 5000000, 20000000); SetRaw(2, 0, 30000000); SetRaw(3, 6000000, 40000000);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 4, 2, 40.0, 50.0, 80.0);
    SetRaw(0, 0, 10000000); SetRaw(1, 5000000, 10000000); SetRaw(2, 5000000, 30000000);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 3, 2, 0.0, 100.0, 75.0);
    SetRaw(0, 0, 10000000); SetRaw(1, 5000000, 20000000); SetRaw(2, 6000000, 30000000);
    Raw[1].CStatus = PDH_CSTATUS_INVALID_DATA;
    CheckStats(Cpu, PDH_FMT_DOUBLE, 0, 3, 0, 0, 0, 0);

    SetRaws(4, Fallback);
    CheckStats(Cpu, PDH_FMT_DOUBLE, 2, 4, 2, 50.0, 90.0, 70.0);
    CheckStats(Cpu, PDH_FMT_LONG, 2, 4, 2, 50.0, 90.0, 70.0);
    Raw[1].CStatus = PDH_CSTATUS_INVALID_DATA;
    CheckStats(Cpu, PDH_FMT_DOUBLE, 2, 4, 1, 90.0, 90.0, 90.0);

    SetRaw(0, 7, 0); SetRaw(1, 9, 0); SetRaw(2, 3, 0);
    CheckStats(Frequency, PDH_FMT_DOUBLE, 0, 3, 3, 3.0, 9.0, 19.0 / 3.0);
    CheckStats(Frequency, PDH_FMT_LONG, 0, 3, 3, 3.0, 9.0, 6.0);
    CheckStats(Frequency, PDH_FMT_DOUBLE, 0, 1, 1, 7.0, 7.0, 7.0);
    CheckStats(Frequency, PDH_FMT_DOUBLE, 1, 3, 3, 3.0, 9.0, 19.0 / 3.0);
    Raw[1].CStatus = PDH_CSTATUS_INVALID_DATA;
    CheckStats(Frequency, PDH_FMT_DOUBLE, 0, 3, 2, 3.0, 7.0, 5.0);
    Raw[0].CStatus = Raw[2].CStatus = PDH_CSTATUS_INVALID_DATA;
    CheckStats(Frequency, PDH_FMT_DOUBLE, 0, 3, 0, 0, 0, 0);

    SetRaws(4, Fallback);
    CheckArgument(Cpu, PDH_FMT_DOUBLE, 4, 4, PDH_INVALID_ARGUMENT);
    CheckArgument(Cpu, PDH_FMT_DOUBLE, 7, 6, PDH_INVALID_ARGUMENT);
    CheckArgument(Cpu, PDH_FMT_DOUBLE, 0, 0, PDH_INVALID_ARGUMENT);
    CheckArgument(Cpu, 0, 0, 4, PDH_INVALID_ARGUMENT);
    CheckArgument(Cpu, PDH_FMT_DOUBLE | PDH_FMT_LONG, 0, 4, PDH_INVALID_ARGUMENT);
    CheckArgument(NULL, PDH_FMT_DOUBLE, 0, 4, PDH_INVALID_HANDLE);
    memset(&Stats, 0xcc, sizeof(Stats));
    ok(PdhComputeCounterStatistics(Cpu, PDH_FMT_DOUBLE, 0, 4, NULL, &Stats) == PDH_INVALID_ARGUMENT &&
       Stats.dwFormat == 0xcccccccc && Stats.count == 0xcccccccc, "no raw values: format %lx\n", Stats.dwFormat);
    ok(PdhComputeCounterStatistics(NULL, PDH_FMT_DOUBLE, 0, 4, Raw, NULL) == PDH_INVALID_ARGUMENT, "no statistics\n");

    PdhCloseQuery(Query);
}
