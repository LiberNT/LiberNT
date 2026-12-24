/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for counters read from the published performance data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winperf.h>
#include <pdh.h>
#include <pdhmsg.h>

#define UNTOUCHED 0xCCCCCCCC

static BYTE Buffer[256 * 1024];
static WCHAR ComputerName[MAX_COMPUTERNAME_LENGTH + 3];

static PDH_HCOUNTER
AddCounter(
    _In_ PDH_HQUERY Query,
    _In_ PCWSTR Path)
{
    PDH_HCOUNTER Counter = NULL;
    PDH_STATUS Status;

    Status = PdhAddCounterW(Query, Path, 7, &Counter);
    ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
    ok(Counter != NULL, "%ls: no counter\n", Path);
    return Counter;
}

static VOID
TestPaths(VOID)
{
    static const struct
    {
        PCWSTR Path;
        PDH_STATUS Add;
        PDH_STATUS English;
        PDH_STATUS Validate;
    } Rows[] =
    {
        { L"\\System\\Processes", 0, 0, 0 },
        { L"\\system\\PROCESSES", 0, 0, 0 },
        { L"\\System\\Context Switches/sec", 0, 0, 0 },
        { L"\\System\\% Registry Quota In Use", 0, 0, 0 },
        { L"\\Memory\\Available MBytes", 0, 0, 0 },
        { L"\\Memory\\Cache Faults/sec", 0, 0, 0 },
        { L"\\Memory\\% Committed Bytes In Use", 0, 0, 0 },
        { L"\\Processor(0)\\% Processor Time", 0, 0, 0 },
        { L"\\Processor(_total)\\% processor time", 0, 0, 0 },
        { L"\\Processor(_Total#0)\\% Processor Time", 0, 0, 0 },
        { L"\\Processor(*)\\% Processor Time", 0, 0, 0 },
        { L"\\Processor Information(0,0)\\% Processor Time", 0, 0, 0 },
        { L"\\Processor(_Total#1)\\% Processor Time", 0, 0, PDH_CSTATUS_NO_INSTANCE },
        { L"\\Processor(77)\\% Processor Time", 0, 0, PDH_CSTATUS_NO_INSTANCE },
        { L"\\Processor(_T*)\\% Processor Time", 0, 0, PDH_CSTATUS_NO_INSTANCE },
        { L"\\System(x)\\Processes", 0, 0, PDH_CSTATUS_NO_INSTANCE },
        { L"\\Processor(0)\\*", 0, 0, PDH_CSTATUS_NO_COUNTER },
        { L"\\Processor\\% Processor Time", PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME,
          PDH_CSTATUS_NO_INSTANCE },
        { L"\\Processor()\\% Processor Time", PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME,
          PDH_CSTATUS_NO_INSTANCE },
        { L"System", PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME },
        { L"System\\Processes", PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME,
          PDH_CSTATUS_BAD_COUNTERNAME },
        { L"\\System", PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME },
        { L"\\\\Processes", PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME },
        { L"\\", PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME, PDH_CSTATUS_BAD_COUNTERNAME },
        { L"\\System\\", PDH_CSTATUS_NO_COUNTER, PDH_CSTATUS_NO_COUNTER, PDH_CSTATUS_NO_COUNTER },
        { L"\\System\\Nope", PDH_CSTATUS_NO_COUNTER, PDH_CSTATUS_NO_COUNTER, PDH_CSTATUS_NO_COUNTER },
        { L"\\System\\Processes ", PDH_CSTATUS_NO_COUNTER, PDH_CSTATUS_NO_COUNTER, PDH_CSTATUS_NO_COUNTER },
        { L"\\ System\\Processes", PDH_CSTATUS_NO_OBJECT, PDH_CSTATUS_NO_OBJECT, PDH_CSTATUS_NO_OBJECT },
        { L"\\Nope\\Processes", PDH_CSTATUS_NO_OBJECT, PDH_CSTATUS_NO_OBJECT, PDH_CSTATUS_NO_OBJECT },
        { L"\\*\\*", PDH_CSTATUS_NO_OBJECT, PDH_CSTATUS_NO_OBJECT, PDH_CSTATUS_NO_OBJECT },
        { L"\\Processor(0\\% Processor Time", PDH_CSTATUS_NO_OBJECT, PDH_CSTATUS_NO_OBJECT, PDH_CSTATUS_NO_OBJECT },
        { L"\\\\localhost\\System\\Processes", 0, PDH_CSTATUS_NO_MACHINE, PDH_CSTATUS_NO_MACHINE },
        { L"", PDH_INVALID_ARGUMENT, PDH_INVALID_ARGUMENT, PDH_INVALID_ARGUMENT },
    };
    PDH_HCOUNTER Counter;
    PDH_STATUS Status;
    PDH_HQUERY Query;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        Status = PdhOpenQueryW(NULL, 0, &Query);
        ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
        Status = PdhAddCounterW(Query, Rows[i].Path, 0, &Counter);
        ok(Status == Rows[i].Add, "%ls: add 0x%lx\n", Rows[i].Path, Status);
        Status = PdhAddEnglishCounterW(Query, Rows[i].Path, 0, &Counter);
        ok(Status == Rows[i].English, "%ls: english 0x%lx\n", Rows[i].Path, Status);
        Status = PdhValidatePathW(Rows[i].Path);
        ok(Status == Rows[i].Validate, "%ls: validate 0x%lx\n", Rows[i].Path, Status);
        Status = PdhValidatePathExW(NULL, Rows[i].Path);
        ok(Status == Rows[i].Validate, "%ls: validate ex 0x%lx\n", Rows[i].Path, Status);
        PdhCloseQuery(Query);
    }
}

static VOID
CheckInfoText(
    _In_ PCWSTR Path,
    _In_ PCSTR Part,
    _In_opt_ PCWSTR Text,
    _In_opt_ PCWSTR Expected,
    _Inout_ PDWORD Offset)
{
    if (Expected == NULL)
    {
        ok(Text == NULL, "%ls: %s is %p\n", Path, Part, Text);
        return;
    }
    ok((PBYTE)Text == Buffer + *Offset, "%ls: %s at %p, expected %p\n", Path, Part, Text, Buffer + *Offset);
    if ((PBYTE)Text == Buffer + *Offset)
        ok(wcscmp(Text, Expected) == 0, "%ls: %s is '%ls'\n", Path, Part, Text);
    *Offset += (((DWORD)wcslen(Expected) + 1) * sizeof(WCHAR) + 3) & ~3;
}

static VOID
TestInfo(VOID)
{
    static const struct
    {
        PCWSTR Path;
        PCWSTR Object;
        PCWSTR Instance;
        PCWSTR Counter;
        DWORD Index;
        DWORD Version;
        DWORD Type;
        DWORD Status;
    } Rows[] =
    {
        { L"\\System\\Processes", L"System", NULL, L"Processes", 0, 0x10001, PERF_COUNTER_RAWCOUNT, 0 },
        { L"\\system\\PROCESSES", L"system", NULL, L"PROCESSES", 0, 0x10001, PERF_COUNTER_RAWCOUNT, 0 },
        { L"\\System\\*", L"System", NULL, L"*", 0, 0, 0, 0 },
        { L"\\Memory\\% Committed Bytes In Use", L"Memory", NULL, L"% Committed Bytes In Use", 0, 0x10001,
          PERF_RAW_FRACTION, 0 },
        { L"\\Processor(_Total)\\% Processor Time", L"Processor", L"_Total", L"% Processor Time", 0, 0x10001,
          PERF_100NSEC_TIMER_INV, 0 },
        { L"\\Processor(*)\\% Processor Time", L"Processor", L"*", L"% Processor Time", 0, 0x10001,
          PERF_100NSEC_TIMER_INV, 0 },
        { L"\\Processor(_Total#3)\\% Processor Time", L"Processor", L"_Total", L"% Processor Time", 3, 0x10001,
          PERF_100NSEC_TIMER_INV, PDH_CSTATUS_NO_INSTANCE },
    };
    PDH_COUNTER_INFO_W *Info = (PDH_COUNTER_INFO_W *)Buffer;
    DWORD Size, Needed, Offset, i;
    PDH_HCOUNTER Counter;
    PDH_STATUS Status;
    PDH_HQUERY Query;

    Status = PdhOpenQueryW(NULL, 5, &Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        PCWSTR Path = Rows[i].Path;

        Counter = AddCounter(Query, Path);
        Needed = 0;
        Status = PdhGetCounterInfoW(Counter, FALSE, &Needed, NULL);
        ok(Status == PDH_MORE_DATA, "%ls: status 0x%lx\n", Path, Status);
        Size = Needed - 1;
        Status = PdhGetCounterInfoW(Counter, FALSE, &Size, Info);
        ok(Status == PDH_MORE_DATA, "%ls: status 0x%lx\n", Path, Status);
        ok(Size == Needed, "%ls: size %lu, expected %lu\n", Path, Size, Needed);
        Size = sizeof(Buffer);
        memset(Buffer, 0xCC, 1024);
        Status = PdhGetCounterInfoW(Counter, FALSE, &Size, Info);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        ok(Size == Needed, "%ls: size %lu, expected %lu\n", Path, Size, Needed);
        ok(Info->dwLength == Needed, "%ls: length %lu, expected %lu\n", Path, Info->dwLength, Needed);
        ok(Info->dwType == Rows[i].Type, "%ls: type 0x%lx\n", Path, Info->dwType);
        ok(Info->CVersion == Rows[i].Version, "%ls: version 0x%lx\n", Path, Info->CVersion);
        ok(Info->CStatus == Rows[i].Status, "%ls: counter status 0x%lx\n", Path, Info->CStatus);
        ok(Info->dwUserData == 7, "%ls: user data %lu\n", Path, (ULONG)Info->dwUserData);
        ok(Info->dwQueryUserData == 5, "%ls: query user data %lu\n", Path, (ULONG)Info->dwQueryUserData);
        ok(Info->dwInstanceIndex == Rows[i].Index, "%ls: index %lu\n", Path, Info->dwInstanceIndex);
        ok(Info->szExplainText == NULL, "%ls: explain text %p\n", Path, Info->szExplainText);
        Offset = FIELD_OFFSET(PDH_COUNTER_INFO_W, DataBuffer);
        ok(Info->szFullPath == (PWSTR)(Buffer + Offset), "%ls: path at %p\n", Path, Info->szFullPath);
        if (Info->szFullPath == (PWSTR)(Buffer + Offset))
            Offset += (((DWORD)wcslen(Info->szFullPath) + 1) * sizeof(WCHAR) + 3) & ~3;
        CheckInfoText(Path, "machine", Info->szMachineName, ComputerName, &Offset);
        CheckInfoText(Path, "object", Info->szObjectName, Rows[i].Object, &Offset);
        CheckInfoText(Path, "instance", Info->szInstanceName, Rows[i].Instance, &Offset);
        CheckInfoText(Path, "parent", Info->szParentInstance, NULL, &Offset);
        CheckInfoText(Path, "counter", Info->szCounterName, Rows[i].Counter, &Offset);
        Offset += sizeof(*Info) - sizeof(Info->DataBuffer) - FIELD_OFFSET(PDH_COUNTER_INFO_W, DataBuffer);
        ok(Offset == Needed, "%ls: size %lu, expected %lu\n", Path, Needed, Offset);

        Size = sizeof(Buffer);
        Status = PdhGetCounterInfoW(Counter, TRUE, &Size, Info);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        if (Rows[i].Version == 0)
        {
            ok(Info->szExplainText == NULL, "%ls: explain text %p\n", Path, Info->szExplainText);
        }
        else
        {
            ok((PBYTE)Info->szExplainText > (PBYTE)Info->szCounterName, "%ls: explain at %p\n", Path, Info->szExplainText);
            ok(Size > Needed, "%ls: size %lu with text, %lu without\n", Path, Size, Needed);
        }
        PdhRemoveCounter(Counter);
    }
    PdhCloseQuery(Query);
}

static VOID
TestFixedInfo(VOID)
{
    static const PCWSTR Paths[] =
    {
        L"\\System\\System Up Time",
        L"\\Processor(_Total)\\% Processor Time",
        L"\\Processor(_Total#3)\\% Processor Time",
    };
    typedef PDH_STATUS (WINAPI *PFN_GET_INFO)(PDH_HCOUNTER, BOOLEAN, LPDWORD, PPDH_COUNTER_INFO_W);
    static const PFN_GET_INFO GetInfo[] = { PdhGetCounterInfoW, (PFN_GET_INFO)PdhGetCounterInfoA };
    PDH_COUNTER_INFO_W *Info = (PDH_COUNTER_INFO_W *)Buffer;
    const DWORD Fixed = sizeof(*Info);
    DWORD Size, Needed, Flags, i;
    PDH_HCOUNTER Counter;
    PDH_STATUS Status;
    PDH_HQUERY Query;

    Status = PdhOpenQueryW(NULL, 5, &Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    for (i = 0; i < ARRAYSIZE(Paths); i++)
    {
        Counter = AddCounter(Query, Paths[i]);
        for (Flags = 0; Flags < 4; Flags++)
        {
            const PFN_GET_INFO Get = GetInfo[Flags & 1];
            const BOOLEAN Text = (Flags & 2) != 0;
            const DWORD Refused[] = { 1, Fixed - 1, Fixed, Fixed + 1, sizeof(Buffer) };
            const DWORD Small[] = { 0, 1, Fixed - 1, Fixed + 1 };
            DWORD j;

            Needed = 0;
            Status = Get(Counter, Text, &Needed, NULL);
            ok(Status == PDH_MORE_DATA, "%ls, flags %lu: status 0x%lx\n", Paths[i], Flags, Status);
            ok(Needed > Fixed + 1, "%ls, flags %lu: size %lu\n", Paths[i], Flags, Needed);
            for (j = 0; j < ARRAYSIZE(Refused); j++)
            {
                Size = Refused[j];
                Status = Get(Counter, Text, &Size, NULL);
                ok(Status == PDH_INVALID_ARGUMENT, "%ls, flags %lu, size %lu: status 0x%lx\n", Paths[i], Flags,
                   Refused[j], Status);
                ok(Size == Refused[j], "%ls, flags %lu, size %lu: returned %lu\n", Paths[i], Flags, Refused[j], Size);
            }
            for (j = 0; j < ARRAYSIZE(Small); j++)
            {
                Size = Small[j];
                Status = Get(Counter, Text, &Size, Info);
                ok(Status == PDH_MORE_DATA, "%ls, flags %lu, size %lu: status 0x%lx\n", Paths[i], Flags, Small[j], Status);
                ok(Size == Needed, "%ls, flags %lu, size %lu: returned %lu\n", Paths[i], Flags, Small[j], Size);
            }
            Size = Fixed;
            memset(Buffer, 0xCC, 1024);
            Status = Get(Counter, Text, &Size, Info);
            ok(Status == ERROR_SUCCESS, "%ls, flags %lu: status 0x%lx\n", Paths[i], Flags, Status);
            ok(Size == Fixed, "%ls, flags %lu: size %lu\n", Paths[i], Flags, Size);
            ok(Buffer[Fixed] == 0xCC, "%ls, flags %lu: the end was overwritten\n", Paths[i], Flags);
            if (Status != ERROR_SUCCESS)
                continue;
            ok(Info->dwLength == 0, "%ls, flags %lu: length %lu\n", Paths[i], Flags, Info->dwLength);
            ok(Info->dwType != 0, "%ls, flags %lu: no type\n", Paths[i], Flags);
            ok(Info->CVersion == 0x10001, "%ls, flags %lu: version 0x%lx\n", Paths[i], Flags, Info->CVersion);
            ok(Info->dwUserData == 7, "%ls, flags %lu: user data %lu\n", Paths[i], Flags, (ULONG)Info->dwUserData);
            ok(Info->dwQueryUserData == 5, "%ls, flags %lu: query user data %lu\n", Paths[i], Flags,
               (ULONG)Info->dwQueryUserData);
            ok(Info->dwInstanceIndex == 0, "%ls, flags %lu: index %lu\n", Paths[i], Flags, Info->dwInstanceIndex);
            ok(Info->szFullPath == NULL, "%ls, flags %lu: path %p\n", Paths[i], Flags, Info->szFullPath);
            ok(Info->szMachineName == NULL, "%ls, flags %lu: machine %p\n", Paths[i], Flags, Info->szMachineName);
            ok(Info->szObjectName == NULL, "%ls, flags %lu: object %p\n", Paths[i], Flags, Info->szObjectName);
            ok(Info->szInstanceName == NULL, "%ls, flags %lu: instance %p\n", Paths[i], Flags, Info->szInstanceName);
            ok(Info->szParentInstance == NULL, "%ls, flags %lu: parent %p\n", Paths[i], Flags, Info->szParentInstance);
            ok(Info->szCounterName == NULL, "%ls, flags %lu: counter %p\n", Paths[i], Flags, Info->szCounterName);
            ok(Info->szExplainText == NULL, "%ls, flags %lu: explain text %p\n", Paths[i], Flags, Info->szExplainText);
        }
        PdhRemoveCounter(Counter);
    }
    PdhCloseQuery(Query);
}

static VOID
CheckRaw(
    _In_ PDH_HCOUNTER Counter,
    _In_ PCWSTR Path,
    _In_ PDH_STATUS Expected,
    _In_ DWORD ExpectedStatus,
    _In_ DWORD ExpectedMultiple,
    _Out_ PDH_RAW_COUNTER *Raw)
{
    PDH_STATUS Status;

    memset(Raw, 0xCC, sizeof(*Raw));
    Status = PdhGetRawCounterValue(Counter, NULL, Raw);
    ok(Status == Expected, "%ls: status 0x%lx\n", Path, Status);
    ok(Raw->CStatus == ExpectedStatus, "%ls: counter status 0x%lx\n", Path, Raw->CStatus);
    ok(Raw->MultiCount == ExpectedMultiple, "%ls: multiple count %lu\n", Path, Raw->MultiCount);
}

static VOID
CheckFormatted(
    _In_ PDH_HCOUNTER Counter,
    _In_ PCWSTR Path,
    _In_ PDH_STATUS Expected,
    _In_ DWORD ExpectedStatus,
    _Out_ PDH_FMT_COUNTERVALUE *Value)
{
    PDH_STATUS Status;

    memset(Value, 0xCC, sizeof(*Value));
    Status = PdhGetFormattedCounterValue(Counter, PDH_FMT_DOUBLE, NULL, Value);
    ok(Status == Expected, "%ls: status 0x%lx\n", Path, Status);
    if (Status != PDH_NO_DATA)
        ok(Value->CStatus == ExpectedStatus, "%ls: counter status 0x%lx\n", Path, Value->CStatus);
}

static VOID
TestValues(VOID)
{
    static const WCHAR Processes[] = L"\\System\\Processes";
    static const WCHAR Switches[] = L"\\System\\Context Switches/sec";
    static const WCHAR Committed[] = L"\\Memory\\% Committed Bytes In Use";
    static const WCHAR Missing[] = L"\\Processor(77)\\% Processor Time";
    static const WCHAR Every[] = L"\\Processor(*)\\Interrupts/sec";
    PDH_HCOUNTER Single, Rate, Fraction, Absent, Wildcard;
    PDH_RAW_COUNTER Raw, Earlier;
    PDH_FMT_COUNTERVALUE Value;
    PDH_STATUS Status;
    PDH_HQUERY Query;

    Status = PdhOpenQueryW(NULL, 0, &Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    Absent = AddCounter(Query, Missing);
    Status = PdhCollectQueryData(Query);
    ok(Status == PDH_NO_DATA, "only a missing instance: status 0x%lx\n", Status);
    CheckRaw(Absent, Missing, ERROR_SUCCESS, PDH_CSTATUS_NO_INSTANCE, 1, &Raw);
    ok(Raw.FirstValue == 0, "first value %I64d\n", Raw.FirstValue);
    ok(Raw.SecondValue == 0, "second value %I64d\n", Raw.SecondValue);
    CheckFormatted(Absent, Missing, PDH_INVALID_DATA, PDH_CSTATUS_NO_INSTANCE, &Value);

    Single = AddCounter(Query, Processes);
    Rate = AddCounter(Query, Switches);
    Fraction = AddCounter(Query, Committed);
    Wildcard = AddCounter(Query, Every);
    CheckRaw(Single, Processes, ERROR_SUCCESS, ERROR_SUCCESS, 1, &Raw);
    ok(Raw.FirstValue == 0, "first value %I64d\n", Raw.FirstValue);
    CheckRaw(Wildcard, Every, PDH_NO_DATA, ERROR_SUCCESS, 0, &Raw);
    CheckFormatted(Single, Processes, ERROR_SUCCESS, ERROR_SUCCESS, &Value);
    CheckFormatted(Rate, Switches, PDH_INVALID_DATA, PDH_OS_EARLIER_VERSION, &Value);
    CheckFormatted(Wildcard, Every, PDH_NO_DATA, ERROR_SUCCESS, &Value);

    Status = PdhCollectQueryData(Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    CheckRaw(Single, Processes, ERROR_SUCCESS, ERROR_SUCCESS, 1, &Raw);
    ok(Raw.FirstValue > 1, "%I64d processes\n", Raw.FirstValue);
    ok(Raw.SecondValue == 0, "second value %I64d\n", Raw.SecondValue);
    CheckFormatted(Single, Processes, ERROR_SUCCESS, ERROR_SUCCESS, &Value);
    ok(Value.doubleValue == (double)Raw.FirstValue, "%f processes, raw %I64d\n", Value.doubleValue, Raw.FirstValue);
    CheckRaw(Fraction, Committed, ERROR_SUCCESS, ERROR_SUCCESS, 1, &Raw);
    ok(Raw.FirstValue > 0, "first value %I64d\n", Raw.FirstValue);
    ok(Raw.SecondValue >= Raw.FirstValue, "%I64d of %I64d\n", Raw.FirstValue, Raw.SecondValue);
    CheckFormatted(Fraction, Committed, ERROR_SUCCESS, ERROR_SUCCESS, &Value);
    ok(Value.doubleValue > 0 && Value.doubleValue <= 100, "%f percent\n", Value.doubleValue);
    CheckRaw(Rate, Switches, ERROR_SUCCESS, ERROR_SUCCESS, 1, &Earlier);
    ok(Earlier.SecondValue != 0, "no time\n");
    CheckFormatted(Rate, Switches, PDH_INVALID_DATA, PDH_CSTATUS_INVALID_DATA, &Value);
    CheckRaw(Wildcard, Every, ERROR_SUCCESS, ERROR_SUCCESS, 0, &Raw);
    ok(Raw.SecondValue == Earlier.SecondValue, "time %I64d, other counter %I64d\n", Raw.SecondValue, Earlier.SecondValue);
    CheckFormatted(Wildcard, Every, PDH_CSTATUS_INVALID_DATA, PDH_CSTATUS_INVALID_DATA, &Value);

    Status = PdhCollectQueryData(Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    CheckRaw(Rate, Switches, ERROR_SUCCESS, ERROR_SUCCESS, 1, &Raw);
    ok(Raw.SecondValue > Earlier.SecondValue, "time went from %I64d to %I64d\n", Earlier.SecondValue, Raw.SecondValue);
    CheckFormatted(Rate, Switches, ERROR_SUCCESS, ERROR_SUCCESS, &Value);
    ok(Value.doubleValue >= 0, "%f switches\n", Value.doubleValue);
    CheckFormatted(Wildcard, Every, ERROR_SUCCESS, ERROR_SUCCESS, &Value);
    PdhCloseQuery(Query);
}

static VOID
TestArrays(VOID)
{
    static const struct
    {
        PCWSTR Path;
        PCWSTR Name;
    } Singles[] =
    {
        { L"\\System\\Processes", L"" },
        { L"\\System(x)\\Processes", L"x" },
        { L"\\Processor(_total)\\DPC Rate", L"_total" },
        { L"\\Processor(_Total#0)\\DPC Rate", L"_Total" },
    };
    PDH_RAW_COUNTER_ITEM_W *Raw = (PDH_RAW_COUNTER_ITEM_W *)Buffer;
    PDH_FMT_COUNTERVALUE_ITEM_W *Formatted = (PDH_FMT_COUNTERVALUE_ITEM_W *)Buffer;
    DWORD Size, Needed, Count, Length, i;
    PDH_HCOUNTER Counter;
    PDH_STATUS Status;
    SYSTEM_INFO System;
    PDH_HQUERY Query;
    PBYTE Next;

    for (i = 0; i < ARRAYSIZE(Singles); i++)
    {
        PCWSTR Path = Singles[i].Path;

        PdhOpenQueryW(NULL, 0, &Query);
        Counter = AddCounter(Query, Path);
        Status = PdhCollectQueryData(Query);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        Length = (DWORD)wcslen(Singles[i].Name) + 1;
        Size = 0;
        Count = UNTOUCHED;
        Status = PdhGetRawCounterArrayW(Counter, &Size, &Count, NULL);
        ok(Status == PDH_MORE_DATA, "%ls: status 0x%lx\n", Path, Status);
        ok(Size == sizeof(*Raw) + Length * sizeof(WCHAR), "%ls: size %lu\n", Path, Size);
        ok(Count == 1, "%ls: count %lu\n", Path, Count);
        Size = 0;
        Status = PdhGetRawCounterArrayA(Counter, &Size, &Count, NULL);
        ok(Status == PDH_MORE_DATA, "%ls: status 0x%lx\n", Path, Status);
        ok(Size >= sizeof(*Raw) + Length, "%ls: size %lu\n", Path, Size);
        Size = sizeof(Buffer);
        Count = UNTOUCHED;
        Status = PdhGetRawCounterArrayW(Counter, &Size, &Count, Raw);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        if (Status == ERROR_SUCCESS)
        {
            ok(Raw->szName == (PWSTR)(Raw + 1), "%ls: name at %p\n", Path, Raw->szName);
            ok(wcscmp(Raw->szName, Singles[i].Name) == 0, "%ls: name '%ls'\n", Path, Raw->szName);
            ok(Raw->RawValue.MultiCount == 1, "%ls: multiple count %lu\n", Path, Raw->RawValue.MultiCount);
        }
        PdhCloseQuery(Query);
    }

    GetNativeSystemInfo(&System);
    PdhOpenQueryW(NULL, 0, &Query);
    Counter = AddCounter(Query, L"\\Processor(*)\\DPC Rate");
    Size = 0;
    Count = UNTOUCHED;
    Status = PdhGetRawCounterArrayW(Counter, &Size, &Count, NULL);
    ok(Status == PDH_NO_DATA, "status 0x%lx\n", Status);
    ok(Size == 0, "size %lu\n", Size);
    ok(Count == 0, "count %lu\n", Count);
    Size = sizeof(Buffer);
    Count = UNTOUCHED;
    Status = PdhGetFormattedCounterArrayW(Counter, PDH_FMT_LARGE, &Size, &Count, Formatted);
    ok(Status == PDH_CSTATUS_ITEM_NOT_VALIDATED, "status 0x%lx\n", Status);
    ok(Size == sizeof(Buffer), "size %lu\n", Size);
    ok(Count == 0, "count %lu\n", Count);

    Status = PdhCollectQueryData(Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    Needed = 0;
    Status = PdhGetRawCounterArrayW(Counter, &Needed, &Count, NULL);
    ok(Status == PDH_MORE_DATA, "status 0x%lx\n", Status);
    ok(Count == System.dwNumberOfProcessors + 1, "count %lu\n", Count);
    Size = Needed - 1;
    Status = PdhGetRawCounterArrayW(Counter, &Size, &Count, Raw);
    ok(Status == PDH_MORE_DATA, "status 0x%lx\n", Status);
    ok(Size == Needed, "size %lu, expected %lu\n", Size, Needed);
    Status = PdhGetRawCounterArrayW(Counter, &Size, &Count, Raw);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    ok(Count == System.dwNumberOfProcessors + 1, "count %lu\n", Count);
    Next = (PBYTE)(Raw + Count);
    for (i = 0; Status == ERROR_SUCCESS && i < Count; i++)
    {
        WCHAR Name[16];

        swprintf(Name, ARRAYSIZE(Name), i + 1 == Count ? L"_Total" : L"%lu", i);
        ok((PBYTE)Raw[i].szName == Next, "%lu: name at %p, expected %p\n", i, Raw[i].szName, Next);
        ok(wcscmp(Raw[i].szName, Name) == 0, "%lu: name '%ls'\n", i, Raw[i].szName);
        ok(Raw[i].RawValue.CStatus == ERROR_SUCCESS, "%lu: status 0x%lx\n", i, Raw[i].RawValue.CStatus);
        ok(Raw[i].RawValue.MultiCount == 0, "%lu: multiple count %lu\n", i, Raw[i].RawValue.MultiCount);
        Next += (wcslen(Name) + 1) * sizeof(WCHAR);
    }
    ok(Next == Buffer + Needed, "names end at %p, expected %p\n", Next, Buffer + Needed);
    Size = sizeof(Buffer);
    Status = PdhGetFormattedCounterArrayW(Counter, PDH_FMT_LARGE, &Size, &Count, Formatted);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    ok(Count == System.dwNumberOfProcessors + 1, "count %lu\n", Count);
    PdhCloseQuery(Query);

    PdhOpenQueryW(NULL, 0, &Query);
    Counter = AddCounter(Query, L"\\Processor(*)\\Interrupts/sec");
    Status = PdhCollectQueryData(Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    Size = sizeof(Buffer);
    Count = UNTOUCHED;
    Status = PdhGetFormattedCounterArrayW(Counter, PDH_FMT_LARGE, &Size, &Count, Formatted);
    ok(Status == PDH_CSTATUS_INVALID_DATA, "one sample: status 0x%lx\n", Status);
    ok(Size == sizeof(Buffer), "one sample: size %lu\n", Size);
    ok(Count == 0, "one sample: count %lu\n", Count);
    Status = PdhCollectQueryData(Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    Status = PdhGetFormattedCounterArrayW(Counter, PDH_FMT_LARGE, &Size, &Count, Formatted);
    ok(Status == ERROR_SUCCESS, "two samples: status 0x%lx\n", Status);
    ok(Count == System.dwNumberOfProcessors + 1, "two samples: count %lu\n", Count);
    PdhCloseQuery(Query);
}

static BOOL
ListContains(
    _In_ PCWSTR List,
    _In_ PCWSTR Text)
{
    while (*List != UNICODE_NULL)
    {
        if (wcscmp(List, Text) == 0)
            return TRUE;
        List += wcslen(List) + 1;
    }
    return FALSE;
}

static VOID
TestLists(VOID)
{
    static const PCWSTR Counters[] =
    {
        L"System", L"File Read Operations/sec", L"File Read Bytes/sec", L"Context Switches/sec", L"System Calls/sec",
        L"System Up Time", L"Processor Queue Length", L"Processes", L"Threads", L"Alignment Fixups/sec",
        L"Exception Dispatches/sec", L"% Registry Quota In Use",
    };
    PWSTR List = (PWSTR)Buffer;
    DWORD Size, InstanceSize, Needed, i;
    WCHAR Instances[2048];
    PDH_STATUS Status;

    Needed = 0;
    Status = PdhEnumObjectsW(NULL, NULL, NULL, &Needed, PERF_DETAIL_WIZARD, TRUE);
    ok(Status == PDH_MORE_DATA, "status 0x%lx\n", Status);
    Size = 1;
    List[0] = L'x';
    Status = PdhEnumObjectsW(NULL, NULL, List, &Size, PERF_DETAIL_WIZARD, FALSE);
    ok(Status == PDH_MORE_DATA, "status 0x%lx\n", Status);
    ok(Size == Needed, "size %lu, expected %lu\n", Size, Needed);
    ok(List[0] == UNICODE_NULL, "list not cleared\n");
    Size = sizeof(Buffer) / sizeof(WCHAR);
    Status = PdhEnumObjectsW(NULL, NULL, List, &Size, PERF_DETAIL_WIZARD, FALSE);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    ok(ListContains(List, L"System"), "System not listed\n");
    ok(ListContains(List, L"Memory"), "Memory not listed\n");
    ok(ListContains(List, L"Processor"), "Processor not listed\n");
    ok(ListContains(List, L"Processor Information"), "Processor Information not listed\n");

    Size = sizeof(Buffer) / sizeof(WCHAR);
    InstanceSize = ARRAYSIZE(Instances);
    Status = PdhEnumObjectItemsW(NULL, NULL, Counters[0], List, &Size, Instances, &InstanceSize, PERF_DETAIL_WIZARD, 0);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    ok(Size == 357, "size %lu\n", Size);
    ok(InstanceSize == 0, "instance size %lu\n", InstanceSize);
    for (i = 1; i < ARRAYSIZE(Counters); i++)
        ok(ListContains(List, Counters[i]), "%ls not listed\n", Counters[i]);
    Size = 0;
    InstanceSize = 0;
    Status = PdhEnumObjectItemsW(NULL, NULL, Counters[0], NULL, &Size, NULL, &InstanceSize, PERF_DETAIL_NOVICE, 0);
    ok(Status == PDH_MORE_DATA, "status 0x%lx\n", Status);
    ok(Size == 92, "size %lu\n", Size);

    Size = 0;
    InstanceSize = 0;
    Status = PdhEnumObjectItemsW(NULL, NULL, L"Processor", NULL, &Size, NULL, &InstanceSize, PERF_DETAIL_WIZARD, 0);
    ok(Status == PDH_MORE_DATA, "status 0x%lx\n", Status);
    ok(Size == 215, "size %lu\n", Size);
    ok(InstanceSize >= 10, "instance size %lu\n", InstanceSize);
    InstanceSize = 0;
    Status = PdhEnumObjectItemsW(NULL, NULL, L"Processor", List, &Size, NULL, &InstanceSize, PERF_DETAIL_WIZARD, 0);
    ok(Status == PDH_MORE_DATA, "status 0x%lx\n", Status);
    ok(ListContains(List, L"% Processor Time"), "%% Processor Time not listed\n");
    Status = PdhEnumObjectItemsW(NULL, NULL, L"Processor", List, &Size, Instances, &InstanceSize, PERF_DETAIL_WIZARD, 0);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    ok(ListContains(Instances, L"0"), "processor 0 not listed\n");
    ok(ListContains(Instances, L"_Total"), "_Total not listed\n");

    Size = 0;
    InstanceSize = 0;
    Status = PdhEnumObjectItemsW(NULL, NULL, L"Nope", NULL, &Size, NULL, &InstanceSize, PERF_DETAIL_WIZARD, 0);
    ok(Status == PDH_CSTATUS_NO_OBJECT, "status 0x%lx\n", Status);
    Status = PdhEnumObjectItemsW(NULL, NULL, L"", NULL, &Size, NULL, &InstanceSize, PERF_DETAIL_WIZARD, 0);
    ok(Status == PDH_INVALID_ARGUMENT, "status 0x%lx\n", Status);
}

static VOID
TestNames(VOID)
{
    static const struct
    {
        DWORD Index;
        PCWSTR Name;
    } Rows[] =
    {
        { 1, L"1847" }, { 2, L"System" }, { 4, L"Memory" }, { 6, L"% Processor Time" }, { 238, L"Processor" },
    };
    WCHAR Name[64];
    DWORD Size, Index, i;
    PDH_STATUS Status;

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        const DWORD Length = (DWORD)wcslen(Rows[i].Name) + 1;

        Size = 3;
        Name[0] = L'z';
        Status = PdhLookupPerfNameByIndexW(NULL, Rows[i].Index, Name, &Size);
        ok(Status == PDH_MORE_DATA, "%lu: status 0x%lx\n", Rows[i].Index, Status);
        ok(Size == Length, "%lu: size %lu\n", Rows[i].Index, Size);
        ok(Name[0] == UNICODE_NULL, "%lu: name not cleared\n", Rows[i].Index);
        Size = ARRAYSIZE(Name);
        Status = PdhLookupPerfNameByIndexW(NULL, Rows[i].Index, Name, &Size);
        ok(Status == ERROR_SUCCESS, "%lu: status 0x%lx\n", Rows[i].Index, Status);
        ok(Size == Length, "%lu: size %lu\n", Rows[i].Index, Size);
        ok(wcscmp(Name, Rows[i].Name) == 0, "%lu: name '%ls'\n", Rows[i].Index, Name);
        if (Rows[i].Index == 1)
            continue;
        Index = 0;
        Status = PdhLookupPerfIndexByNameW(NULL, Rows[i].Name, &Index);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Rows[i].Name, Status);
        ok(Index == Rows[i].Index, "%ls: index %lu\n", Rows[i].Name, Index);
    }
    Status = PdhLookupPerfIndexByNameW(NULL, L"pRoCeSsOr", &Index);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    ok(Index == 238, "index %lu\n", Index);
    Status = PdhLookupPerfIndexByNameW(NULL, L"No such counter", &Index);
    ok(Status == PDH_STRING_NOT_FOUND, "status 0x%lx\n", Status);
    Status = PdhLookupPerfIndexByNameW(NULL, L"", &Index);
    ok(Status == PDH_INVALID_ARGUMENT, "status 0x%lx\n", Status);
    Size = 3;
    Status = PdhLookupPerfNameByIndexW(NULL, 0, Name, &Size);
    ok(Status == PDH_INVALID_ARGUMENT, "status 0x%lx\n", Status);
    ok(Size == 3, "size %lu\n", Size);
    Status = PdhLookupPerfNameByIndexW(NULL, 99999, Name, &Size);
    ok(Status == PDH_INVALID_ARGUMENT, "status 0x%lx\n", Status);
    ok(Size == 3, "size %lu\n", Size);
}

static VOID
TestWildcards(VOID)
{
    static const struct
    {
        PCWSTR Path;
        PDH_STATUS Status;
        PCWSTR Expected[2];
    } Rows[] =
    {
        { L"\\System\\Proc*", PDH_CSTATUS_NO_COUNTER, { NULL } },
        { L"\\System\\Processe?", PDH_CSTATUS_NO_COUNTER, { NULL } },
        { L"\\System\\*", ERROR_SUCCESS, { L"\\System\\Processor Queue Length", L"\\System\\Processes" } },
        { L"\\system\\processes", ERROR_SUCCESS, { L"\\system\\processes" } },
        { L"\\system\\*", ERROR_SUCCESS, { L"\\system\\Processor Queue Length", L"\\system\\Processes" } },
        { L"\\PROCESSOR(*)\\dpc rate", ERROR_SUCCESS,
          { L"\\PROCESSOR(0)\\dpc rate", L"\\PROCESSOR(_Total)\\dpc rate" } },
        { L"\\PROCESSOR(_total)\\dpc rate", ERROR_SUCCESS, { L"\\PROCESSOR(_total)\\dpc rate" } },
        { L"\\Sys*\\Processes", PDH_CSTATUS_NO_OBJECT, { NULL } },
        { L"\\Processor(_Tota?)\\DPC Rate", ERROR_SUCCESS, { L"\\Processor(_Total)\\DPC Rate" } },
        { L"\\Processor(_T*)\\*", ERROR_SUCCESS,
          { L"\\Processor(_Total)\\DPCs Queued/sec", L"\\Processor(_Total)\\DPC Rate" } },
        { L"\\Processor(*)\\DPC Rate", ERROR_SUCCESS,
          { L"\\Processor(0)\\DPC Rate", L"\\Processor(_Total)\\DPC Rate" } },
        { L"\\Processor(zz)\\DPC Rate", ERROR_SUCCESS, { L"\\Processor(zz)\\DPC Rate" } },
        { L"\\Processor(zz*)\\DPC Rate", ERROR_SUCCESS, { NULL } },
        { L"\\Nope\\*", PDH_CSTATUS_NO_OBJECT, { NULL } },
        { L"\\Processor(*)\\Nope", PDH_CSTATUS_NO_COUNTER, { NULL } },
        { L"\\Processor\\*", PDH_INVALID_PATH, { NULL } },
    };
    PWSTR List = (PWSTR)Buffer;
    WCHAR Path[256];
    PDH_STATUS Status;
    DWORD Size, i, j;

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        Size = sizeof(Buffer) / sizeof(WCHAR);
        List[0] = UNICODE_NULL;
        List[1] = UNICODE_NULL;
        Status = PdhExpandWildCardPathW(NULL, Rows[i].Path, List, &Size, 0);
        ok(Status == Rows[i].Status, "%ls: status 0x%lx\n", Rows[i].Path, Status);
        if (Status != ERROR_SUCCESS)
        {
            trace("%ls: size %lu\n", Rows[i].Path, Size);
            continue;
        }
        if (Rows[i].Expected[0] == NULL)
            ok(Size == 0, "%ls: size %lu\n", Rows[i].Path, Size);
        for (j = 0; j < ARRAYSIZE(Rows[i].Expected) && Rows[i].Expected[j] != NULL; j++)
        {
            swprintf(Path, ARRAYSIZE(Path), L"%ls%ls", ComputerName, Rows[i].Expected[j]);
            ok(ListContains(List, Path), "%ls: %ls not listed, first %ls\n", Rows[i].Path, Path, List);
        }
    }
}

START_TEST(CounterData)
{
    DWORD Size = MAX_COMPUTERNAME_LENGTH + 1;

    wcscpy(ComputerName, L"\\\\");
    ok(GetComputerNameW(ComputerName + 2, &Size), "error %lu\n", GetLastError());
    TestPaths();
    TestInfo();
    TestFixedInfo();
    TestValues();
    TestArrays();
    TestLists();
    TestNames();
    TestWildcards();
}
