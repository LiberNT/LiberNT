/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for PdhEnumObjectItemsA against PdhEnumObjectItemsW
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <pdh.h>
#include <pdhmsg.h>

static WCHAR CountersW[16384], InstancesW[16384];
static CHAR CountersA[16384], InstancesA[16384], Converted[16384];

static VOID CheckObject(PCSTR ObjectA, PCWSTR ObjectW, BOOL HasInstances)
{
    DWORD CounterSizeW = 0, InstanceSizeW = 0, CounterSizeA = 0, InstanceSizeA = 0;
    DWORD CounterLengthW, InstanceLengthW, CounterLengthA, InstanceLengthA;
    PDH_STATUS StatusW, StatusA;
    int Length;

    StatusW = PdhEnumObjectItemsW(NULL, NULL, ObjectW, NULL, &CounterSizeW, NULL, &InstanceSizeW, PERF_DETAIL_WIZARD, 0);
    StatusA = PdhEnumObjectItemsA(NULL, NULL, ObjectA, NULL, &CounterSizeA, NULL, &InstanceSizeA, PERF_DETAIL_WIZARD, 0);
    ok(StatusW == PDH_MORE_DATA, "%s: W size query 0x%lx\n", ObjectA, StatusW);
    ok(StatusA == PDH_MORE_DATA, "%s: A size query 0x%lx\n", ObjectA, StatusA);
    ok(CounterSizeA == CounterSizeW, "%s: A counter size %lu, W %lu\n", ObjectA, CounterSizeA, CounterSizeW);
    ok(InstanceSizeA == InstanceSizeW, "%s: A instance size %lu, W %lu\n", ObjectA, InstanceSizeA, InstanceSizeW);

    CounterLengthW = ARRAYSIZE(CountersW);
    InstanceLengthW = ARRAYSIZE(InstancesW);
    StatusW = PdhEnumObjectItemsW(NULL, NULL, ObjectW, CountersW, &CounterLengthW, InstancesW, &InstanceLengthW,
                                  PERF_DETAIL_WIZARD, 0);
    ok(StatusW == ERROR_SUCCESS, "%s: W 0x%lx\n", ObjectA, StatusW);

    CounterLengthA = ARRAYSIZE(CountersA);
    InstanceLengthA = ARRAYSIZE(InstancesA);
    memset(CountersA, 'x', sizeof(CountersA));
    memset(InstancesA, 'x', sizeof(InstancesA));
    StatusA = PdhEnumObjectItemsA(NULL, NULL, ObjectA, CountersA, &CounterLengthA, InstancesA, &InstanceLengthA,
                                  PERF_DETAIL_WIZARD, 0);
    ok(StatusA == ERROR_SUCCESS, "%s: A 0x%lx\n", ObjectA, StatusA);
    if (!HasInstances)
    {
        ok(InstanceSizeW == 0, "%s: W instance size %lu\n", ObjectA, InstanceSizeW);
        ok(InstanceLengthW == 0, "%s: W instance length %lu\n", ObjectA, InstanceLengthW);
    }
    if (StatusW != ERROR_SUCCESS || StatusA != ERROR_SUCCESS)
        return;

    ok(CounterLengthA == CounterLengthW, "%s: A counter length %lu, W %lu\n", ObjectA, CounterLengthA, CounterLengthW);
    ok(InstanceLengthA == InstanceLengthW, "%s: A instance length %lu, W %lu\n", ObjectA, InstanceLengthA,
       InstanceLengthW);
    if (CounterLengthW)
    {
        Length = WideCharToMultiByte(CP_ACP, 0, CountersW, CounterLengthW, Converted, sizeof(Converted), NULL, NULL);
        ok(Length == (int)CounterLengthW, "%s: counter conversion %d\n", ObjectA, Length);
        ok(!memcmp(CountersA, Converted, CounterLengthW), "%s: counters differ [%s]\n", ObjectA, CountersA);
    }
    if (InstanceLengthW)
    {
        Length = WideCharToMultiByte(CP_ACP, 0, InstancesW, InstanceLengthW, Converted, sizeof(Converted), NULL, NULL);
        ok(Length == (int)InstanceLengthW, "%s: instance conversion %d\n", ObjectA, Length);
        ok(!memcmp(InstancesA, Converted, InstanceLengthW), "%s: instances differ [%s]\n", ObjectA, InstancesA);
    }
}

static VOID CheckProcess(VOID)
{
    DWORD Counters = ARRAYSIZE(CountersW), Instances = ARRAYSIZE(InstancesW);
    WCHAR Image[MAX_PATH], Path[MAX_PATH + 64], *Base, *Extension, *Name;
    PDH_HQUERY Query;
    PDH_HCOUNTER Counter;
    PDH_RAW_COUNTER Raw;
    PDH_STATUS Status;
    BOOL Found = FALSE;
    DWORD Length;

    Length = GetModuleFileNameW(NULL, Image, ARRAYSIZE(Image));
    ok(Length && Length < ARRAYSIZE(Image), "module name length %lu\n", Length);
    if (!Length || Length >= ARRAYSIZE(Image)) return;
    Base = wcsrchr(Image, L'\\');
    Base = Base ? Base + 1 : Image;
    Extension = wcsrchr(Base, L'.');
    if (Extension && !_wcsicmp(Extension, L".exe")) *Extension = 0;
    Length = wcslen(Base);
    Status = PdhEnumObjectItemsW(NULL, NULL, L"Process", CountersW, &Counters, InstancesW, &Instances,
                                 PERF_DETAIL_WIZARD, 0);
    ok_long(Status, ERROR_SUCCESS);
    if (Status) return;
    for (Name = InstancesW; *Name; Name += wcslen(Name) + 1)
    {
        if (_wcsnicmp(Name, Base, Length) || (Name[Length] && Name[Length] != L'#')) continue;
        if (wcslen(Name) + 24 >= ARRAYSIZE(Path)) continue;
        _snwprintf(Path, ARRAYSIZE(Path), L"\\Process(%ls)\\ID Process", Name);
        Status = PdhOpenQueryW(NULL, 0, &Query);
        ok_long(Status, ERROR_SUCCESS);
        if (Status) break;
        Status = PdhAddEnglishCounterW(Query, Path, 0, &Counter);
        ok_long(Status, ERROR_SUCCESS);
        if (!Status)
        {
            Status = PdhCollectQueryData(Query);
            ok_long(Status, ERROR_SUCCESS);
            if (!Status)
            {
                Status = PdhGetRawCounterValue(Counter, NULL, &Raw);
                ok_long(Status, ERROR_SUCCESS);
                Found = !Status && (Raw.CStatus == PDH_CSTATUS_VALID_DATA || Raw.CStatus == PDH_CSTATUS_NEW_DATA)
                        && Raw.FirstValue == GetCurrentProcessId();
            }
        }
        ok_long(PdhCloseQuery(Query), ERROR_SUCCESS);
        if (Found) break;
    }
    ok(Found, "Process counter did not identify the current PID %lu\n", GetCurrentProcessId());
}

START_TEST(EnumObjectItems)
{
    DWORD CounterLength, InstanceLength;

    CheckProcess();
    CheckObject("Processor", L"Processor", TRUE);
    CheckObject("System", L"System", FALSE);

    CounterLength = ARRAYSIZE(CountersW);
    InstanceLength = 0;
    ok(PdhEnumObjectItemsW(NULL, NULL, L"System", CountersW, &CounterLength, NULL, &InstanceLength,
                           PERF_DETAIL_WIZARD, 0) == ERROR_SUCCESS, "W without an instance buffer\n");
    ok(InstanceLength == 0, "W instance length %lu\n", InstanceLength);
    CounterLength = ARRAYSIZE(CountersA);
    InstanceLength = 0;
    ok(PdhEnumObjectItemsA(NULL, NULL, "System", CountersA, &CounterLength, NULL, &InstanceLength,
                           PERF_DETAIL_WIZARD, 0) == ERROR_SUCCESS, "A without an instance buffer\n");
    ok(InstanceLength == 0, "A instance length %lu\n", InstanceLength);

    CounterLength = ARRAYSIZE(CountersA);
    InstanceLength = ARRAYSIZE(InstancesA);
    ok(PdhEnumObjectItemsA(NULL, NULL, "LiberNTNoSuchObject", CountersA, &CounterLength, InstancesA, &InstanceLength,
                           PERF_DETAIL_WIZARD, 0) == PDH_CSTATUS_NO_OBJECT, "unknown object\n");
    CounterLength = ARRAYSIZE(CountersA);
    InstanceLength = ARRAYSIZE(InstancesA);
    ok(PdhEnumObjectItemsA(NULL, NULL, NULL, CountersA, &CounterLength, InstancesA, &InstanceLength,
                           PERF_DETAIL_WIZARD, 0) == PDH_INVALID_ARGUMENT, "NULL object\n");
}
