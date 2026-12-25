/*
 * PROJECT:     LiberNT Performance Data Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to the performance data the system publishes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <winperf.h>
#include <pdh.h>
#include <pdhmsg.h>

#include "perfdata.h"

#define PERF_FIRST_QUERY_SIZE (64 * 1024)
#define PERF_LARGEST_QUERY_SIZE (64 * 1024 * 1024)
#define PERF_LARGEST_TEXT_INDEX 0xFFFF
#define PERF_SIZE_MASK 0x00000300
#define PERF_TYPE_MASK 0x00000C00
#define PERF_SUBTYPE_MASK 0x00070000
#define PERF_TIMER_MASK 0x00300000

static INIT_ONCE TextOnce = INIT_ONCE_STATIC_INIT;
static PWSTR TextStorage[2];
static PCWSTR *Texts;
static DWORD TextCount;

static DWORD
ReadPerformanceValue(
    _In_ PCWSTR Name,
    _Out_ PVOID *Buffer,
    _Out_ PDWORD Length)
{
    DWORD Size, Used, Type, Error;
    PVOID Data;

    *Buffer = NULL;
    *Length = 0;
    for (Size = PERF_FIRST_QUERY_SIZE; Size <= PERF_LARGEST_QUERY_SIZE; Size *= 2)
    {
        Data = malloc(Size);
        if (Data == NULL)
            return ERROR_NOT_ENOUGH_MEMORY;
        Used = Size;
        Error = RegQueryValueExW(HKEY_PERFORMANCE_DATA, Name, NULL, &Type, Data, &Used);
        if (Error == ERROR_SUCCESS)
        {
            assert(Used <= Size);
            *Buffer = Data;
            *Length = Used;
            return ERROR_SUCCESS;
        }
        free(Data);
        if (Error != ERROR_MORE_DATA)
            return Error;
    }
    return ERROR_MORE_DATA;
}

static DWORD
WalkTexts(
    _In_ PCWSTR Storage,
    _Out_writes_opt_(Count) PCWSTR *Table,
    _In_ DWORD Count)
{
    DWORD Index, Largest = 0;
    PCWSTR Text;

    while (*Storage != UNICODE_NULL)
    {
        Text = Storage + wcslen(Storage) + 1;
        if (*Text == UNICODE_NULL)
            break;
        Index = wcstoul(Storage, NULL, 10);
        if (Index != 0 && Index <= PERF_LARGEST_TEXT_INDEX)
        {
            Largest = max(Largest, Index);
            if (Table != NULL)
            {
                assert(Index < Count);
                Table[Index] = Text;
            }
        }
        Storage = Text + wcslen(Text) + 1;
    }
    return Largest;
}

static BOOL
CALLBACK
LoadTexts(
    _Inout_ PINIT_ONCE Once,
    _Inout_opt_ PVOID Parameter,
    _Out_opt_ PVOID *Context)
{
    static const PCWSTR Values[] = { L"Counter 009", L"Help 009" };
    DWORD Length, Largest = 0, i;
    PVOID Data;

    C_ASSERT(ARRAYSIZE(Values) == ARRAYSIZE(TextStorage));
    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        assert(TextStorage[i] == NULL);
        if (ReadPerformanceValue(Values[i], &Data, &Length) != ERROR_SUCCESS)
            continue;
        Length /= sizeof(WCHAR);
        TextStorage[i] = calloc(Length + 2, sizeof(WCHAR));
        if (TextStorage[i] != NULL)
        {
            CopyMemory(TextStorage[i], Data, Length * sizeof(WCHAR));
            Largest = max(Largest, WalkTexts(TextStorage[i], NULL, 0));
        }
        free(Data);
    }
    Texts = calloc(Largest + 1, sizeof(*Texts));
    if (Texts == NULL)
        return TRUE;
    TextCount = Largest + 1;
    for (i = 0; i < ARRAYSIZE(TextStorage); i++)
    {
        if (TextStorage[i] != NULL)
            WalkTexts(TextStorage[i], Texts, TextCount);
    }
    return TRUE;
}

PCWSTR
PerfGetText(
    _In_ DWORD Index)
{
    InitOnceExecuteOnce(&TextOnce, LoadTexts, NULL, NULL);
    return Index < TextCount ? Texts[Index] : NULL;
}

static BOOL
SameText(
    _In_opt_ PCWSTR Text,
    _In_reads_(Length) PCWSTR Other,
    _In_ SIZE_T Length)
{
    return Text != NULL && wcslen(Text) == Length && _wcsnicmp(Text, Other, Length) == 0;
}

DWORD
PerfFindText(
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length,
    _In_ DWORD Previous)
{
    DWORD Index;

    assert(Text != NULL);
    InitOnceExecuteOnce(&TextOnce, LoadTexts, NULL, NULL);
    for (Index = Previous + 1; Index < TextCount; Index++)
    {
        if (SameText(Texts[Index], Text, Length))
            return Index;
    }
    return 0;
}

static BOOL
CounterBlockFits(
    _In_ const PERF_COUNTER_BLOCK *Block,
    _In_ DWORD Available)
{
    return Available >= sizeof(*Block) && Block->ByteLength >= sizeof(*Block) && Block->ByteLength <= Available;
}

static BOOL
InstanceFits(
    _In_ const PERF_INSTANCE_DEFINITION *Instance,
    _In_ DWORD Available)
{
    return Available >= sizeof(*Instance) && Instance->ByteLength >= sizeof(*Instance) &&
           Instance->ByteLength <= Available && Instance->NameOffset <= Instance->ByteLength &&
           Instance->NameLength <= Instance->ByteLength - Instance->NameOffset;
}

static BOOL
ObjectIsValid(
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_ DWORD Available)
{
    const BYTE *Start = (const BYTE *)Object;
    const PERF_COUNTER_DEFINITION *Counter;
    const PERF_INSTANCE_DEFINITION *Instance;
    const PERF_COUNTER_BLOCK *Block;
    DWORD Offset, i;

    if (Available < sizeof(*Object) || Object->TotalByteLength > Available ||
        Object->DefinitionLength > Object->TotalByteLength || Object->HeaderLength > Object->DefinitionLength ||
        Object->HeaderLength < sizeof(*Object))
    {
        return FALSE;
    }

    Offset = Object->HeaderLength;
    for (i = 0; i < Object->NumCounters; i++)
    {
        Counter = (const PERF_COUNTER_DEFINITION *)(Start + Offset);
        if (Object->DefinitionLength - Offset < sizeof(*Counter) || Counter->ByteLength < sizeof(*Counter) ||
            Counter->ByteLength > Object->DefinitionLength - Offset)
        {
            return FALSE;
        }
        Offset += Counter->ByteLength;
    }

    Offset = Object->DefinitionLength;
    if (!PerfHasInstances(Object))
        return CounterBlockFits((const PERF_COUNTER_BLOCK *)(Start + Offset), Object->TotalByteLength - Offset);
    if (Object->NumInstances < 0)
        return FALSE;
    for (i = 0; i < (DWORD)Object->NumInstances; i++)
    {
        Instance = (const PERF_INSTANCE_DEFINITION *)(Start + Offset);
        if (!InstanceFits(Instance, Object->TotalByteLength - Offset))
            return FALSE;
        Offset += Instance->ByteLength;
        Block = (const PERF_COUNTER_BLOCK *)(Start + Offset);
        if (!CounterBlockFits(Block, Object->TotalByteLength - Offset))
            return FALSE;
        Offset += Block->ByteLength;
    }
    assert(Offset <= Object->TotalByteLength);
    return TRUE;
}

static BOOL
DataIsValid(
    _Inout_ PERF_DATA_BLOCK *Data,
    _In_ DWORD Length)
{
    const PERF_OBJECT_TYPE *Object;
    DWORD Offset, i;

    if (Length < sizeof(*Data) || memcmp(Data->Signature, L"PERF", sizeof(Data->Signature)) != 0 ||
        Data->TotalByteLength > Length || Data->HeaderLength > Data->TotalByteLength ||
        Data->HeaderLength < sizeof(*Data))
    {
        return FALSE;
    }
    Offset = Data->HeaderLength;
    for (i = 0; i < Data->NumObjectTypes; i++)
    {
        Object = (const PERF_OBJECT_TYPE *)((const BYTE *)Data + Offset);
        if (!ObjectIsValid(Object, Data->TotalByteLength - Offset))
            return FALSE;
        Offset += Object->TotalByteLength;
    }
    assert(Offset <= Data->TotalByteLength);
    return TRUE;
}

PDH_STATUS
PerfQueryData(
    _In_ PCWSTR Objects,
    _Out_ PERF_DATA_BLOCK **Data)
{
    DWORD Length, Error;
    PVOID Buffer;

    assert(Objects != NULL);
    *Data = NULL;
    Error = ReadPerformanceValue(Objects, &Buffer, &Length);
    if (Error == ERROR_NOT_ENOUGH_MEMORY)
        return PDH_MEMORY_ALLOCATION_FAILURE;
    if (Error != ERROR_SUCCESS)
        return PDH_CSTATUS_NO_MACHINE;
    if (!DataIsValid(Buffer, Length))
    {
        free(Buffer);
        return PDH_INVALID_DATA;
    }
    *Data = Buffer;
    return ERROR_SUCCESS;
}

VOID
PerfFreeData(
    _In_opt_ PERF_DATA_BLOCK *Data)
{
    free(Data);
}

const PERF_OBJECT_TYPE *
PerfNextObject(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_opt_ const PERF_OBJECT_TYPE *Previous)
{
    const BYTE *Next = (const BYTE *)Data + Data->HeaderLength;
    DWORD i;

    for (i = 0; i < Data->NumObjectTypes; i++)
    {
        const PERF_OBJECT_TYPE *Object = (const PERF_OBJECT_TYPE *)Next;

        if (Previous == NULL)
            return Object;
        if (Object == Previous)
            Previous = NULL;
        Next += Object->TotalByteLength;
        assert(Next <= (const BYTE *)Data + Data->TotalByteLength);
    }
    return NULL;
}

const PERF_OBJECT_TYPE *
PerfFindObject(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_ DWORD NameIndex)
{
    const PERF_OBJECT_TYPE *Object = NULL;

    while ((Object = PerfNextObject(Data, Object)) != NULL)
    {
        if (Object->ObjectNameTitleIndex == NameIndex)
            return Object;
    }
    return NULL;
}

PDH_STATUS
PerfOpenObject(
    _In_reads_(Length) PCWSTR Name,
    _In_ SIZE_T Length,
    _Out_ PERF_DATA_BLOCK **Data,
    _Out_ const PERF_OBJECT_TYPE **Object)
{
    PDH_STATUS Status;
    WCHAR Query[16];
    DWORD Index;

    *Data = NULL;
    *Object = NULL;
    for (Index = PerfFindText(Name, Length, 0); Index != 0; Index = PerfFindText(Name, Length, Index))
    {
        _snwprintf(Query, ARRAYSIZE(Query), L"%lu", Index);
        Status = PerfQueryData(Query, Data);
        if (Status != ERROR_SUCCESS)
            return Status;
        *Object = PerfFindObject(*Data, Index);
        if (*Object != NULL)
            return ERROR_SUCCESS;
        PerfFreeData(*Data);
        *Data = NULL;
    }
    return PDH_CSTATUS_NO_OBJECT;
}

const PERF_COUNTER_DEFINITION *
PerfNextCounter(
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_opt_ const PERF_COUNTER_DEFINITION *Previous)
{
    const BYTE *Next = (const BYTE *)Object + Object->HeaderLength;
    DWORD i;

    for (i = 0; i < Object->NumCounters; i++)
    {
        const PERF_COUNTER_DEFINITION *Counter = (const PERF_COUNTER_DEFINITION *)Next;

        if (Previous == NULL)
            return Counter;
        if (Counter == Previous)
            Previous = NULL;
        Next += Counter->ByteLength;
        assert(Next <= (const BYTE *)Object + Object->DefinitionLength);
    }
    return NULL;
}

BOOL
PerfIsBaseCounter(
    _In_ DWORD Type)
{
    return (Type & PERF_TYPE_MASK) == PERF_TYPE_COUNTER && (Type & PERF_SUBTYPE_MASK) == PERF_COUNTER_BASE;
}

const PERF_COUNTER_DEFINITION *
PerfFindCounter(
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_reads_(Length) PCWSTR Name,
    _In_ SIZE_T Length)
{
    const PERF_COUNTER_DEFINITION *Counter = NULL;

    while ((Counter = PerfNextCounter(Object, Counter)) != NULL)
    {
        if (!PerfIsBaseCounter(Counter->CounterType) &&
            SameText(PerfGetText(Counter->CounterNameTitleIndex), Name, Length))
        {
            return Counter;
        }
    }
    return NULL;
}

const PERF_COUNTER_DEFINITION *
PerfFindCounterByIndex(
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_ DWORD NameIndex)
{
    const PERF_COUNTER_DEFINITION *Counter = NULL;

    while ((Counter = PerfNextCounter(Object, Counter)) != NULL)
    {
        if (!PerfIsBaseCounter(Counter->CounterType) && Counter->CounterNameTitleIndex == NameIndex)
            return Counter;
    }
    return NULL;
}

BOOL
PerfHasInstances(
    _In_ const PERF_OBJECT_TYPE *Object)
{
    return Object->NumInstances != PERF_NO_INSTANCES;
}

LONGLONG
PerfGetFrequency(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_ DWORD Type)
{
    switch (Type & PERF_TIMER_MASK)
    {
        case PERF_TIMER_100NS:
            return 10000000;
        case PERF_OBJECT_TIMER:
            return Object->PerfFreq.QuadPart;
        default:
            return Data->PerfFreq.QuadPart;
    }
}

BOOL
PerfMatchWildcard(
    _In_reads_(PatternLength) PCWSTR Pattern,
    _In_ SIZE_T PatternLength,
    _In_ PCWSTR Text)
{
    const WCHAR *Retry = NULL;
    SIZE_T Position = 0, Star = 0;

    while (*Text != UNICODE_NULL)
    {
        if (Position < PatternLength && Pattern[Position] == L'*')
        {
            Star = ++Position;
            Retry = Text;
        }
        else if (Position < PatternLength &&
                 (Pattern[Position] == L'?' || towupper(Pattern[Position]) == towupper(*Text)))
        {
            Position++;
            Text++;
        }
        else if (Retry != NULL)
        {
            Position = Star;
            Text = ++Retry;
        }
        else
        {
            return FALSE;
        }
    }
    while (Position < PatternLength && Pattern[Position] == L'*')
        Position++;
    return Position == PatternLength;
}

BOOL
PerfHasWildcard(
    _In_reads_opt_(Length) PCWSTR Text,
    _In_ SIZE_T Length)
{
    SIZE_T i;

    for (i = 0; i < Length; i++)
    {
        if (Text[i] == L'*' || Text[i] == L'?')
            return TRUE;
    }
    return FALSE;
}

static PWSTR
CopyInstanceName(
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_ const PERF_INSTANCE_DEFINITION *Instance)
{
    const BYTE *Source = (const BYTE *)Instance + Instance->NameOffset;
    SIZE_T Length;
    PWSTR Name;

    if (Instance->UniqueID != PERF_NO_UNIQUE_ID)
    {
        Name = calloc(12, sizeof(WCHAR));
        if (Name != NULL)
            _snwprintf(Name, 12, L"%ld", Instance->UniqueID);
        return Name;
    }
    if (Object->CodePage == 0)
    {
        Length = wcsnlen((PCWSTR)Source, Instance->NameLength / sizeof(WCHAR));
        Name = calloc(Length + 1, sizeof(WCHAR));
        if (Name != NULL)
            CopyMemory(Name, Source, Length * sizeof(WCHAR));
        return Name;
    }
    Length = strnlen((PCSTR)Source, Instance->NameLength);
    Name = calloc(Length + 1, sizeof(WCHAR));
    if (Name != NULL && Length != 0)
        MultiByteToWideChar(Object->CodePage, 0, (PCSTR)Source, (INT)Length, Name, (INT)Length);
    return Name;
}

static const PERF_INSTANCE_DEFINITION *
NextInstance(
    _In_ const PERF_INSTANCE_DEFINITION *Instance)
{
    const PERF_COUNTER_BLOCK *Block = (const PERF_COUNTER_BLOCK *)((const BYTE *)Instance + Instance->ByteLength);

    return (const PERF_INSTANCE_DEFINITION *)((const BYTE *)Block + Block->ByteLength);
}

static PWSTR
CopyParentName(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_ const PERF_INSTANCE_DEFINITION *Instance)
{
    const PERF_INSTANCE_DEFINITION *Parent;
    const PERF_OBJECT_TYPE *Object;
    DWORD i;

    if (Instance->ParentObjectTitleIndex == 0)
        return NULL;
    Object = PerfFindObject(Data, Instance->ParentObjectTitleIndex);
    if (Object == NULL || !PerfHasInstances(Object) ||
        Instance->ParentObjectInstance >= (DWORD)Object->NumInstances)
    {
        return NULL;
    }
    Parent = (const PERF_INSTANCE_DEFINITION *)((const BYTE *)Object + Object->DefinitionLength);
    for (i = 0; i < Instance->ParentObjectInstance; i++)
        Parent = NextInstance(Parent);
    return CopyInstanceName(Object, Parent);
}

static BOOL
ReadCounterValue(
    _In_ const PERF_COUNTER_BLOCK *Block,
    _In_ const PERF_COUNTER_DEFINITION *Counter,
    _Out_ PLONGLONG Value)
{
    const BYTE *Source = (const BYTE *)Block + Counter->CounterOffset;
    DWORD Size, Small;

    *Value = 0;
    switch (Counter->CounterType & PERF_SIZE_MASK)
    {
        case PERF_SIZE_DWORD:
            Size = sizeof(DWORD);
            break;
        case PERF_SIZE_LARGE:
            Size = sizeof(LONGLONG);
            break;
        default:
            return FALSE;
    }
    if (Counter->CounterOffset > Block->ByteLength || Block->ByteLength - Counter->CounterOffset < Size)
        return FALSE;
    if (Size == sizeof(DWORD))
    {
        CopyMemory(&Small, Source, sizeof(Small));
        *Value = Small;
    }
    else
    {
        CopyMemory(Value, Source, sizeof(*Value));
    }
    return TRUE;
}

static BOOL
ReadBaseValue(
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_ const PERF_COUNTER_DEFINITION *Counter,
    _In_ const PERF_COUNTER_BLOCK *Block,
    _Out_ PLONGLONG Value)
{
    const PERF_COUNTER_DEFINITION *Base = PerfNextCounter(Object, Counter);

    *Value = 0;
    return Base != NULL && PerfIsBaseCounter(Base->CounterType) && ReadCounterValue(Block, Base, Value);
}

static VOID
ReadSampleValue(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_ const PERF_COUNTER_DEFINITION *Counter,
    _In_ const PERF_COUNTER_BLOCK *Block,
    _Inout_ PPERF_SAMPLE Sample)
{
    const DWORD Type = Counter->CounterType;
    LONGLONG Multiple;

    Sample->Status = PDH_CSTATUS_INVALID_DATA;
    if (!ReadCounterValue(Block, Counter, &Sample->First))
        return;
    if ((Type & PERF_TYPE_MASK) == PERF_TYPE_COUNTER)
    {
        switch (Type & PERF_SUBTYPE_MASK)
        {
            case PERF_COUNTER_FRACTION:
            case PERF_COUNTER_PRECISION:
                if (!ReadBaseValue(Object, Counter, Block, &Sample->Second))
                    return;
                break;
            case PERF_COUNTER_RATE:
            case PERF_COUNTER_QUEUELEN:
            case PERF_COUNTER_ELAPSED:
                if ((Type & PERF_TIMER_MASK) == PERF_TIMER_100NS)
                    Sample->Second = Data->PerfTime100nSec.QuadPart;
                else if ((Type & PERF_TIMER_MASK) == PERF_OBJECT_TIMER)
                    Sample->Second = Object->PerfTime.QuadPart;
                else
                    Sample->Second = Data->PerfTime.QuadPart;
                if ((Type & PERF_MULTI_COUNTER) != 0)
                {
                    if (!ReadBaseValue(Object, Counter, Block, &Multiple))
                        return;
                    Sample->MultiCount = (DWORD)Multiple;
                }
                break;
        }
    }
    Sample->Status = ERROR_SUCCESS;
}

static BOOL
FilterAccepts(
    _In_opt_ const PERF_INSTANCE_FILTER *Filter,
    _In_ PCWSTR Name,
    _In_opt_ PCWSTR Parent)
{
    if (Filter == NULL || (Filter->NameLength == 1 && Filter->Name[0] == L'*'))
        return TRUE;
    if (Filter->Parent != NULL &&
        (Parent == NULL || !PerfMatchWildcard(Filter->Parent, Filter->ParentLength, Parent)))
    {
        return FALSE;
    }
    return PerfMatchWildcard(Filter->Name, Filter->NameLength, Name);
}

static PWSTR
JoinNames(
    _In_opt_ PWSTR Parent,
    _In_ PWSTR Name)
{
    SIZE_T ParentLength, NameLength;
    PWSTR Joined;

    if (Parent == NULL)
        return Name;
    ParentLength = wcslen(Parent);
    NameLength = wcslen(Name);
    Joined = calloc(ParentLength + NameLength + 2, sizeof(WCHAR));
    if (Joined != NULL)
    {
        CopyMemory(Joined, Parent, ParentLength * sizeof(WCHAR));
        Joined[ParentLength] = L'/';
        CopyMemory(Joined + ParentLength + 1, Name, NameLength * sizeof(WCHAR));
    }
    free(Name);
    return Joined;
}

typedef struct _PERF_SAMPLE_ORDER
{
    const PERF_SAMPLE *Items;
    DWORD Position;
} PERF_SAMPLE_ORDER;

static INT
__cdecl
CompareSampleOrder(
    _In_ const void *First,
    _In_ const void *Second)
{
    const PERF_SAMPLE_ORDER *Left = First, *Right = Second;
    INT Result = _wcsicmp(Left->Items[Left->Position].Name, Right->Items[Right->Position].Name);

    if (Result != 0)
        return Result;
    return Left->Position < Right->Position ? -1 : Left->Position > Right->Position;
}

static BOOL
NumberSamples(
    _Inout_ PPERF_SAMPLE_LIST Samples)
{
    PERF_SAMPLE_ORDER *Order;
    PPERF_SAMPLE Items = Samples->Items;
    DWORD i;

    if (Samples->Count < 2)
        return TRUE;
    Order = calloc(Samples->Count, sizeof(*Order));
    if (Order == NULL)
        return FALSE;
    for (i = 0; i < Samples->Count; i++)
    {
        Order[i].Items = Items;
        Order[i].Position = i;
    }
    qsort(Order, Samples->Count, sizeof(*Order), CompareSampleOrder);
    for (i = 1; i < Samples->Count; i++)
    {
        if (_wcsicmp(Items[Order[i].Position].Name, Items[Order[i - 1].Position].Name) == 0)
            Items[Order[i].Position].Index = Items[Order[i - 1].Position].Index + 1;
    }
    free(Order);
    return TRUE;
}

static VOID
KeepSample(
    _Inout_ PPERF_SAMPLE_LIST Samples,
    _In_ DWORD Index)
{
    DWORD i;

    for (i = 0; i < Samples->Count; i++)
    {
        if (i != Index)
        {
            free(Samples->Items[i].Name);
            Samples->Items[i].Name = NULL;
        }
    }
    if (Index < Samples->Count)
    {
        Samples->Items[0] = Samples->Items[Index];
        Samples->Count = 1;
    }
    else
    {
        Samples->Count = 0;
    }
}

PDH_STATUS
PerfReadSamples(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_opt_ const PERF_COUNTER_DEFINITION *Counter,
    _In_opt_ const PERF_INSTANCE_FILTER *Filter,
    _Out_ PPERF_SAMPLE_LIST Samples)
{
    const BYTE *Next = (const BYTE *)Object + Object->DefinitionLength;
    const DWORD Count = PerfHasInstances(Object) ? (DWORD)Object->NumInstances : 1;
    const PERF_COUNTER_BLOCK *Block;
    PPERF_SAMPLE Sample;
    PWSTR Name, Parent;
    BOOL Accepted;
    DWORD i;

    Samples->Count = 0;
    Samples->Items = calloc(max(Count, 1), sizeof(*Samples->Items));
    if (Samples->Items == NULL)
        return PDH_MEMORY_ALLOCATION_FAILURE;
    for (i = 0; i < Count; i++)
    {
        const PERF_INSTANCE_DEFINITION *Instance = (const PERF_INSTANCE_DEFINITION *)Next;

        assert(Next < (const BYTE *)Object + Object->TotalByteLength);
        Parent = NULL;
        Accepted = TRUE;
        if (PerfHasInstances(Object))
        {
            Name = CopyInstanceName(Object, Instance);
            Parent = CopyParentName(Data, Instance);
            Accepted = Name != NULL && FilterAccepts(Filter, Name, Parent);
            Next += Instance->ByteLength;
        }
        else
        {
            Name = calloc(1, sizeof(WCHAR));
        }
        if (Accepted && Name != NULL)
            Name = JoinNames(Parent, Name);
        free(Parent);
        if (Name == NULL)
        {
            PerfFreeSamples(Samples);
            return PDH_MEMORY_ALLOCATION_FAILURE;
        }
        Block = (const PERF_COUNTER_BLOCK *)Next;
        Next += Block->ByteLength;
        if (!Accepted)
        {
            free(Name);
            continue;
        }
        assert(Samples->Count < Count);
        Sample = &Samples->Items[Samples->Count++];
        Sample->Name = Name;
        if (Counter != NULL)
            ReadSampleValue(Data, Object, Counter, Block, Sample);
    }
    if (!NumberSamples(Samples))
    {
        PerfFreeSamples(Samples);
        return PDH_MEMORY_ALLOCATION_FAILURE;
    }
    if (Filter != NULL && !PerfHasWildcard(Filter->Name, Filter->NameLength) && PerfHasInstances(Object))
        KeepSample(Samples, Filter->Index);
    return ERROR_SUCCESS;
}

VOID
PerfFreeSamples(
    _Inout_ PPERF_SAMPLE_LIST Samples)
{
    DWORD i;

    for (i = 0; i < Samples->Count; i++)
        free(Samples->Items[i].Name);
    free(Samples->Items);
    Samples->Items = NULL;
    Samples->Count = 0;
}

const PERF_SAMPLE *
PerfFindSample(
    _In_ const PERF_SAMPLE_LIST *Samples,
    _In_ const PERF_SAMPLE *Wanted,
    _In_ DWORD Hint)
{
    DWORD i, Position;

    for (i = 0; i < Samples->Count; i++)
    {
        Position = (Hint + i) % Samples->Count;
        if (Samples->Items[Position].Index == Wanted->Index &&
            _wcsicmp(Samples->Items[Position].Name, Wanted->Name) == 0)
        {
            return &Samples->Items[Position];
        }
    }
    return NULL;
}
