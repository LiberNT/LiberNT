/*
 * PROJECT:     LiberNT Performance Provider Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Writes performance objects in the layout the registry returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <windows.h>
#include <winperf.h>

#include <perfprov.h>

#define PERF_ALIGN(Length) (((Length) + 7) & ~(SIZE_T)7)

C_ASSERT(sizeof(PERF_OBJECT_TYPE) == PERF_ALIGN(sizeof(PERF_OBJECT_TYPE)));
C_ASSERT(sizeof(PERF_COUNTER_DEFINITION) == PERF_ALIGN(sizeof(PERF_COUNTER_DEFINITION)));
C_ASSERT(sizeof(PERF_INSTANCE_DEFINITION) == PERF_ALIGN(sizeof(PERF_INSTANCE_DEFINITION)));

static PVOID
Reserve(
    _Inout_ PPERF_WRITER Writer,
    _In_ SIZE_T Length)
{
    PBYTE Reserved = Writer->Next;

    assert(Length == PERF_ALIGN(Length));
    assert(Writer->Next <= Writer->End);
    if (Writer->Full || (SIZE_T)(Writer->End - Writer->Next) < Length)
    {
        Writer->Full = TRUE;
        return NULL;
    }
    ZeroMemory(Reserved, Length);
    Writer->Next += Length;
    return Reserved;
}

BOOL
PerfIsObjectWanted(
    _In_opt_ PCWSTR Query,
    _In_ DWORD Name)
{
    PWSTR End;
    DWORD Value;

    if (Query == NULL || *Query == UNICODE_NULL || _wcsicmp(Query, L"Global") == 0)
        return TRUE;
    for (;;)
    {
        Value = wcstoul(Query, &End, 10);
        if (End == Query)
            return FALSE;
        if (Value == Name)
            return TRUE;
        Query = End;
    }
}

VOID
PerfInitializeWriter(
    _Out_ PPERF_WRITER Writer,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ DWORD Length)
{
    assert(Buffer != NULL);
    ZeroMemory(Writer, sizeof(*Writer));
    Writer->Start = Buffer;
    Writer->Next = Buffer;
    Writer->End = Writer->Start + Length;
}

VOID
PerfBeginObject(
    _Inout_ PPERF_WRITER Writer,
    _In_ const PERF_OBJECT_LAYOUT *Layout,
    _In_ LONGLONG Time,
    _In_ LONGLONG Frequency)
{
    PERF_COUNTER_DEFINITION *Counter;
    PERF_OBJECT_TYPE *Object;
    SIZE_T Length;
    DWORD i;

    assert(Writer->Object == NULL);
    assert(Layout->BlockSize == PERF_ALIGN(Layout->BlockSize));
    assert(Layout->DefaultCounter < (LONG)Layout->CounterCount);
    Length = sizeof(*Object) + Layout->CounterCount * sizeof(*Counter);
    Object = Reserve(Writer, Length);
    if (Object == NULL)
        return;
    Object->DefinitionLength = (DWORD)Length;
    Object->HeaderLength = sizeof(*Object);
    Object->ObjectNameTitleIndex = Layout->Name;
    Object->ObjectHelpTitleIndex = Layout->Help;
    Object->DetailLevel = Layout->Detail;
    Object->NumCounters = Layout->CounterCount;
    Object->DefaultCounter = Layout->DefaultCounter;
    Object->PerfTime.QuadPart = Time;
    Object->PerfFreq.QuadPart = Frequency;
    Counter = (PERF_COUNTER_DEFINITION *)(Object + 1);
    for (i = 0; i < Layout->CounterCount; i++)
    {
        const PERF_COUNTER_LAYOUT *Source = &Layout->Counters[i];

        assert(Source->Size == sizeof(DWORD) || Source->Size == sizeof(ULONGLONG));
        assert(Source->Offset >= sizeof(PERF_COUNTER_BLOCK));
        assert(Source->Offset % Source->Size == 0);
        assert(Source->Offset + Source->Size <= Layout->BlockSize);
        Counter[i].ByteLength = sizeof(*Counter);
        Counter[i].CounterNameTitleIndex = Source->Name;
        Counter[i].CounterHelpTitleIndex = Source->Help;
        Counter[i].DefaultScale = Source->Scale;
        Counter[i].DetailLevel = Source->Detail;
        Counter[i].CounterType = Source->Type;
        Counter[i].CounterSize = Source->Size;
        Counter[i].CounterOffset = Source->Offset;
    }
    Writer->Object = Object;
    Writer->Layout = Layout;
}

VOID
PerfWriteInstance(
    _Inout_ PPERF_WRITER Writer,
    _In_reads_(NameLength) PCWSTR Name,
    _In_ SIZE_T NameLength,
    _In_ DWORD ParentObject,
    _In_ DWORD ParentInstance,
    _In_ const ULONGLONG *Values)
{
    const PERF_OBJECT_LAYOUT *Layout = Writer->Layout;
    const SIZE_T Length = sizeof(PERF_INSTANCE_DEFINITION) + PERF_ALIGN((NameLength + 1) * sizeof(WCHAR));
    PERF_INSTANCE_DEFINITION *Instance;
    PERF_COUNTER_BLOCK *Block;
    DWORD Value, i;

    if (Writer->Full)
        return;
    assert(Writer->Object != NULL);
    Instance = Reserve(Writer, Length);
    if (Instance == NULL)
        return;
    Block = Reserve(Writer, Layout->BlockSize);
    if (Block == NULL)
        return;
    Instance->ByteLength = (DWORD)Length;
    Instance->ParentObjectTitleIndex = ParentObject;
    Instance->ParentObjectInstance = ParentInstance;
    Instance->UniqueID = PERF_NO_UNIQUE_ID;
    Instance->NameOffset = sizeof(*Instance);
    Instance->NameLength = (DWORD)((NameLength + 1) * sizeof(WCHAR));
    CopyMemory(Instance + 1, Name, NameLength * sizeof(WCHAR));
    Block->ByteLength = Layout->BlockSize;
    for (i = 0; i < Layout->CounterCount; i++)
    {
        PBYTE Target = (PBYTE)Block + Layout->Counters[i].Offset;

        if (Layout->Counters[i].Size == sizeof(DWORD))
        {
            Value = (DWORD)Values[i];
            CopyMemory(Target, &Value, sizeof(Value));
        }
        else
        {
            CopyMemory(Target, &Values[i], sizeof(Values[i]));
        }
    }
    Writer->Object->NumInstances++;
}

VOID
PerfEndObject(
    _Inout_ PPERF_WRITER Writer)
{
    if (Writer->Full)
        return;
    assert(Writer->Object != NULL);
    Writer->Object->TotalByteLength = (DWORD)(Writer->Next - (PBYTE)Writer->Object);
    Writer->Object = NULL;
    Writer->ObjectCount++;
}

DWORD
PerfFinishWriter(
    _In_ const PERF_WRITER *Writer,
    _Out_ PVOID *Data,
    _Out_ PDWORD TotalBytes,
    _Out_ PDWORD ObjectCount)
{
    if (Writer->Full)
    {
        *TotalBytes = 0;
        *ObjectCount = 0;
        return ERROR_MORE_DATA;
    }
    assert(Writer->Object == NULL);
    *Data = Writer->Next;
    *TotalBytes = (DWORD)(Writer->Next - Writer->Start);
    *ObjectCount = Writer->ObjectCount;
    return ERROR_SUCCESS;
}
