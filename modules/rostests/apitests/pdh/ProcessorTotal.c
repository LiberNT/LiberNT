/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests how the _Total instance of the processor objects is made from the processors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <winperf.h>

#define MAX_COUNTERS 64

static BYTE *QueryObjects(const WCHAR *Objects)
{
    DWORD Capacity = 0x10000, Size, Type;
    BYTE *Data = NULL;
    LONG Error;

    do
    {
        free(Data);
        Capacity *= 2;
        Data = malloc(Capacity);
        Size = Capacity;
        Error = RegQueryValueExW(HKEY_PERFORMANCE_DATA, Objects, NULL, &Type, Data, &Size);
    } while (Error == ERROR_MORE_DATA && Capacity < 0x4000000);
    ok(Error == ERROR_SUCCESS, "%ls: %ld\n", Objects, Error);
    if (Error == ERROR_SUCCESS) return Data;
    free(Data);
    return NULL;
}

static void TestObject(DWORD Object)
{
    const PERF_COUNTER_DEFINITION *Counters[MAX_COUNTERS], *Counter;
    ULONGLONG Sum[MAX_COUNTERS] = { 0 }, Total[MAX_COUNTERS] = { 0 };
    const PERF_INSTANCE_DEFINITION *Instance;
    const PERF_OBJECT_TYPE *Type;
    const PERF_DATA_BLOCK *Block;
    BOOL FoundTotal = FALSE;
    DWORD i, Processors = 0, Count;
    WCHAR Name[16];
    LONG n;

    _snwprintf(Name, ARRAYSIZE(Name), L"%lu", Object);
    Block = (const PERF_DATA_BLOCK *)QueryObjects(Name);
    if (!Block) return;
    Type = (const PERF_OBJECT_TYPE *)((const BYTE *)Block + Block->HeaderLength);
    for (i = 0; i < Block->NumObjectTypes && Type->ObjectNameTitleIndex != Object; i++)
        Type = (const PERF_OBJECT_TYPE *)((const BYTE *)Type + Type->TotalByteLength);
    ok(i < Block->NumObjectTypes, "object %lu is missing\n", Object);
    if (i == Block->NumObjectTypes) return;

    Count = min(Type->NumCounters, MAX_COUNTERS);
    Counter = (const PERF_COUNTER_DEFINITION *)((const BYTE *)Type + Type->HeaderLength);
    for (i = 0; i < Count; i++)
    {
        Counters[i] = Counter;
        Counter = (const PERF_COUNTER_DEFINITION *)((const BYTE *)Counter + Counter->ByteLength);
    }

    Instance = (const PERF_INSTANCE_DEFINITION *)((const BYTE *)Type + Type->DefinitionLength);
    for (n = 0; n < Type->NumInstances; n++)
    {
        const WCHAR *InstanceName = (const WCHAR *)((const BYTE *)Instance + Instance->NameOffset);
        const BYTE *Values = (const BYTE *)Instance + Instance->ByteLength;
        BOOL IsTotal = !wcscmp(InstanceName, L"_Total");

        if (IsTotal) FoundTotal = TRUE;
        if (IsTotal || !wcsstr(InstanceName, L"_Total"))
        {
            if (!IsTotal) Processors++;
            for (i = 0; i < Count; i++)
            {
                ULONGLONG Value = Counters[i]->CounterSize == 8 ? *(const UNALIGNED ULONGLONG *)(Values + Counters[i]->CounterOffset)
                                                                : *(const UNALIGNED DWORD *)(Values + Counters[i]->CounterOffset);
                if (IsTotal) Total[i] = Value;
                else Sum[i] += Value;
            }
        }
        Instance = (const PERF_INSTANCE_DEFINITION *)(Values + ((const PERF_COUNTER_BLOCK *)Values)->ByteLength);
    }
    ok(FoundTotal, "object %lu has no _Total\n", Object);
    ok(Processors > 1, "the test needs two processors, found %lu\n", Processors);
    if (!Processors) return;

    for (i = 0; i < Count; i++)
    {
        ULONGLONG Mean = Sum[i] / Processors;

        trace("object %lu counter %lu type %08lx size %lu: total %I64u sum %I64u mean %I64u\n", Object,
              Counters[i]->CounterNameTitleIndex, Counters[i]->CounterType, Counters[i]->CounterSize, Total[i], Sum[i], Mean);
        if (Counters[i]->CounterType == PERF_100NSEC_TIMER || Counters[i]->CounterType == PERF_100NSEC_TIMER_INV)
            ok(Total[i] == Mean, "object %lu counter %lu: total %I64u, mean %I64u\n", Object,
               Counters[i]->CounterNameTitleIndex, Total[i], Mean);
        else if (Counters[i]->CounterType == PERF_COUNTER_COUNTER)
            ok((DWORD)Total[i] == (DWORD)Sum[i], "object %lu counter %lu: total %I64u, sum %I64u\n", Object,
               Counters[i]->CounterNameTitleIndex, Total[i], Sum[i]);
    }
}

START_TEST(ProcessorTotal)
{
    TestObject(238);
    RegCloseKey(HKEY_PERFORMANCE_DATA);
}
