/*
 * PROJECT:     LiberNT Performance Data Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counters read from the performance data the system publishes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <winperf.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <wine/list.h>

#include "pdh_private.h"

#define ALIGN_TEXT(Offset) (((Offset) + 3) & ~(SIZE_T)3)

typedef struct _TEXT_LIST
{
    PWSTR Text;
    SIZE_T Used;
    SIZE_T Allocated;
} TEXT_LIST, *PTEXT_LIST;

typedef struct _COUNTER_TARGET
{
    PERF_DATA_BLOCK *Data;
    const PERF_OBJECT_TYPE *Object;
    const PERF_COUNTER_DEFINITION *Counter;
    BOOL EveryCounter;
} COUNTER_TARGET, *PCOUNTER_TARGET;

static BOOL
IsEveryName(
    _In_reads_(Length) PCWSTR Name,
    _In_ SIZE_T Length)
{
    return Length == 1 && Name[0] == L'*';
}

static BOOL
AppendText(
    _Inout_ PTEXT_LIST List,
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length)
{
    SIZE_T Size;
    PWSTR Grown;

    assert(List->Used <= List->Allocated);
    if (List->Allocated - List->Used < Length)
    {
        Size = max(List->Allocated * 2, List->Used + Length + 256);
        Grown = realloc(List->Text, Size * sizeof(WCHAR));
        if (Grown == NULL)
            return FALSE;
        List->Text = Grown;
        List->Allocated = Size;
    }
    if (Length != 0)
        CopyMemory(List->Text + List->Used, Text, Length * sizeof(WCHAR));
    List->Used += Length;
    return TRUE;
}

static PDH_STATUS
CopyTextList(
    _In_ const TEXT_LIST *List,
    _Out_writes_opt_(*Size) PWSTR Buffer,
    _Inout_ PDWORD Size)
{
    const DWORD Available = *Size;

    *Size = (DWORD)List->Used;
    if (List->Used == 0)
        return ERROR_SUCCESS;
    if (Buffer == NULL || Available < List->Used)
    {
        if (Buffer != NULL && Available != 0)
            Buffer[0] = UNICODE_NULL;
        return PDH_MORE_DATA;
    }
    CopyMemory(Buffer, List->Text, List->Used * sizeof(WCHAR));
    return ERROR_SUCCESS;
}

static VOID
GetFilter(
    _In_ const struct parsed_counter_path *Path,
    _Out_ PPERF_INSTANCE_FILTER Filter)
{
    Filter->Name = Path->instance;
    Filter->NameLength = Path->instance_len;
    Filter->Parent = Path->parent;
    Filter->ParentLength = Path->parent_len;
    Filter->Index = Path->index;
}

static PDH_STATUS
OpenTarget(
    _In_ const struct parsed_counter_path *Path,
    _Out_ PCOUNTER_TARGET Target)
{
    PDH_STATUS Status;

    ZeroMemory(Target, sizeof(*Target));
    if (Path->machine != Path->local && !is_local_machine(Path->machine + 2, (DWORD)Path->machine_len - 2))
        return PDH_CSTATUS_NO_MACHINE;
    Status = PerfOpenObject(Path->object, Path->object_len, &Target->Data, &Target->Object);
    if (Status != ERROR_SUCCESS)
        return Status;
    Target->EveryCounter = IsEveryName(Path->counter, Path->counter_len);
    if (!Target->EveryCounter)
        Target->Counter = PerfFindCounter(Target->Object, Path->counter, Path->counter_len);
    if (!Target->EveryCounter && Target->Counter == NULL)
    {
        PerfFreeData(Target->Data);
        Target->Data = NULL;
        return PDH_CSTATUS_NO_COUNTER;
    }
    return ERROR_SUCCESS;
}

static PDH_STATUS
FindInstance(
    _In_ const COUNTER_TARGET *Target,
    _In_ const struct parsed_counter_path *Path)
{
    PERF_INSTANCE_FILTER Filter;
    PERF_SAMPLE_LIST Samples;
    PDH_STATUS Status;

    GetFilter(Path, &Filter);
    Status = PerfReadSamples(Target->Data, Target->Object, NULL, &Filter, &Samples);
    if (Status != ERROR_SUCCESS)
        return Status;
    Status = Samples.Count != 0 ? ERROR_SUCCESS : PDH_CSTATUS_NO_INSTANCE;
    PerfFreeSamples(&Samples);
    return Status;
}

static PDH_STATUS
ParsePath(
    _In_opt_ PCWSTR Path,
    _Out_ struct parsed_counter_path *Parsed)
{
    if (Path == NULL || *Path == UNICODE_NULL)
        return PDH_INVALID_ARGUMENT;
    if (parse_counter_path(Path, Parsed) != ERROR_SUCCESS)
        return PDH_CSTATUS_BAD_COUNTERNAME;
    return Parsed->counter_len != 0 ? ERROR_SUCCESS : PDH_CSTATUS_NO_COUNTER;
}

PDH_STATUS
PerfOpenCounter(
    _Inout_ struct counter *Counter,
    _In_ PCWSTR Path)
{
    COUNTER_TARGET Target;
    PDH_STATUS Status;

    assert(Counter->path == NULL);
    assert(Path != NULL);
    Counter->path = _wcsdup(Path);
    if (Counter->path == NULL)
        return PDH_MEMORY_ALLOCATION_FAILURE;
    Status = ParsePath(Counter->path, &Counter->parsed);
    if (Status != ERROR_SUCCESS)
        return Status;
    Status = OpenTarget(&Counter->parsed, &Target);
    if (Status != ERROR_SUCCESS)
        return Status;

    Counter->object_index = Target.Object->ObjectNameTitleIndex;
    Counter->every_counter = Target.EveryCounter;
    if (Target.Counter != NULL)
    {
        Counter->counter_index = Target.Counter->CounterNameTitleIndex;
        Counter->help_index = Target.Counter->CounterHelpTitleIndex;
        Counter->type = Target.Counter->CounterType;
        Counter->defaultscale = Target.Counter->DefaultScale;
        Counter->base = PerfGetFrequency(Target.Data, Target.Object, Counter->type);
    }
    if (PerfHasInstances(Target.Object))
    {
        if (Counter->parsed.instance == NULL)
            Status = PDH_CSTATUS_BAD_COUNTERNAME;
        else if (PerfHasWildcard(Counter->parsed.instance, Counter->parsed.instance_len))
            Counter->wildcard = TRUE;
        else
            Counter->status = FindInstance(&Target, &Counter->parsed);
    }
    PerfFreeData(Target.Data);
    return Status;
}

VOID
PerfCloseCounter(
    _Inout_ struct counter *Counter)
{
    PerfFreeSamples(&Counter->samples);
    PerfFreeSamples(&Counter->previous);
    free(Counter->path);
    Counter->path = NULL;
}

PDH_STATUS
PerfValidatePath(
    _In_opt_ PCWSTR Path)
{
    struct parsed_counter_path Parsed;
    COUNTER_TARGET Target;
    PDH_STATUS Status;

    Status = ParsePath(Path, &Parsed);
    if (Status != ERROR_SUCCESS)
        return Status;
    Status = OpenTarget(&Parsed, &Target);
    if (Status != ERROR_SUCCESS)
        return Status;
    if (Target.EveryCounter)
    {
        Status = PDH_CSTATUS_NO_COUNTER;
    }
    else if (PerfHasInstances(Target.Object) != (Parsed.instance != NULL))
    {
        Status = PDH_CSTATUS_NO_INSTANCE;
    }
    else if (Parsed.instance != NULL && !IsEveryName(Parsed.instance, Parsed.instance_len))
    {
        if (PerfHasWildcard(Parsed.instance, Parsed.instance_len) || PerfHasWildcard(Parsed.parent, Parsed.parent_len))
            Status = PDH_CSTATUS_NO_INSTANCE;
        else
            Status = FindInstance(&Target, &Parsed);
    }
    PerfFreeData(Target.Data);
    return Status;
}

static VOID
SampleCounter(
    _In_opt_ const PERF_DATA_BLOCK *Data,
    _Inout_ struct counter *Counter)
{
    const PERF_COUNTER_DEFINITION *Definition = NULL;
    const PERF_OBJECT_TYPE *Object;
    PERF_INSTANCE_FILTER Filter;
    PDH_STATUS Status;

    PerfFreeSamples(&Counter->previous);
    Counter->previous = Counter->samples;
    ZeroMemory(&Counter->samples, sizeof(Counter->samples));
    Counter->collected = TRUE;
    if (Counter->object_index == 0)
    {
        assert(Counter->status == PDH_CSTATUS_NO_MACHINE);
        return;
    }
    if (Counter->every_counter)
        return;
    Object = Data != NULL ? PerfFindObject(Data, Counter->object_index) : NULL;
    if (Object != NULL)
        Definition = PerfFindCounterByIndex(Object, Counter->counter_index);
    if (Definition == NULL)
    {
        Counter->status = Object == NULL ? PDH_CSTATUS_NO_OBJECT : PDH_CSTATUS_NO_COUNTER;
        return;
    }
    GetFilter(&Counter->parsed, &Filter);
    Status = PerfReadSamples(Data, Object, Definition, PerfHasInstances(Object) ? &Filter : NULL, &Counter->samples);
    if (Status == ERROR_SUCCESS && Counter->samples.Count == 0)
        Status = PDH_CSTATUS_NO_INSTANCE;
    if (Status == ERROR_SUCCESS && !Counter->wildcard)
        Status = Counter->samples.Items[0].Status;
    assert(Counter->wildcard || Counter->samples.Count <= 1);
    Counter->status = Status;
}

static BOOL
AppendObjectIndex(
    _In_ const struct list *Counters,
    _In_ const struct counter *Counter,
    _Inout_ PTEXT_LIST Query)
{
    const struct counter *Other;
    WCHAR Text[16];
    INT Length;

    if (Counter->object_index == 0)
        return TRUE;
    LIST_FOR_EACH_ENTRY(Other, Counters, const struct counter, entry)
    {
        if (Other == Counter)
            break;
        if (Other->object_index == Counter->object_index)
            return TRUE;
    }
    Length = _snwprintf(Text, ARRAYSIZE(Text), L"%lu ", Counter->object_index);
    assert(Length > 0);
    assert(Length < (INT)ARRAYSIZE(Text));
    return AppendText(Query, Text, Length);
}

PDH_STATUS
PerfSampleCounters(
    _In_ struct list *Counters)
{
    PDH_STATUS Status = PDH_NO_DATA;
    PERF_DATA_BLOCK *Data = NULL;
    struct counter *Counter;
    TEXT_LIST Query = { 0 };
    BOOL Complete = TRUE;
    SYSTEMTIME Time;
    FILETIME Stamp;

    LIST_FOR_EACH_ENTRY(Counter, Counters, struct counter, entry)
        Complete = Complete && AppendObjectIndex(Counters, Counter, &Query);
    Complete = Complete && AppendText(&Query, L"", 1);
    if (!Complete)
    {
        free(Query.Text);
        return PDH_MEMORY_ALLOCATION_FAILURE;
    }
    if (Query.Used > 1)
        PerfQueryData(Query.Text, &Data);
    free(Query.Text);

    GetLocalTime(&Time);
    SystemTimeToFileTime(&Time, &Stamp);
    LIST_FOR_EACH_ENTRY(Counter, Counters, struct counter, entry)
    {
        SampleCounter(Data, Counter);
        Counter->stamp = Stamp;
        if (Counter->status == ERROR_SUCCESS)
            Status = ERROR_SUCCESS;
    }
    PerfFreeData(Data);
    return Status;
}

static VOID
MakeRawValue(
    _In_ const struct counter *Counter,
    _In_opt_ const PERF_SAMPLE *Sample,
    _Out_ PDH_RAW_COUNTER *Value)
{
    ZeroMemory(Value, sizeof(*Value));
    Value->CStatus = Counter->status;
    Value->TimeStamp = Counter->stamp;
    Value->MultiCount = Counter->wildcard ? 0 : 1;
    if (Sample == NULL)
        return;
    Value->CStatus = Sample->Status;
    Value->FirstValue = Sample->First;
    Value->SecondValue = Sample->Second;
    if ((Counter->type & PERF_MULTI_COUNTER) != 0)
        Value->MultiCount = Sample->MultiCount;
}

static const PERF_SAMPLE *
FirstSample(
    _In_ const struct counter *Counter)
{
    return Counter->status == ERROR_SUCCESS && Counter->samples.Count != 0 ? &Counter->samples.Items[0] : NULL;
}

PDH_STATUS
PerfGetRawValue(
    _In_ const struct counter *Counter,
    _Out_ PDH_RAW_COUNTER *Value)
{
    ZeroMemory(Value, sizeof(*Value));
    if (Counter->every_counter)
        return PDH_INVALID_ARGUMENT;
    if (Counter->wildcard && !Counter->collected)
        return PDH_NO_DATA;
    MakeRawValue(Counter, FirstSample(Counter), Value);
    return ERROR_SUCCESS;
}

static PDH_STATUS
FormatSample(
    _Inout_ struct counter *Counter,
    _In_ DWORD Format,
    _In_opt_ const PERF_SAMPLE *Sample,
    _In_ DWORD Position,
    _Out_ PDH_FMT_COUNTERVALUE *Value)
{
    const PERF_SAMPLE *Earlier = NULL;
    PDH_RAW_COUNTER Current, Previous;
    PDH_STATUS Status;

    ZeroMemory(Value, sizeof(*Value));
    if (Counter->status != ERROR_SUCCESS)
    {
        Value->CStatus = Counter->status;
        return PDH_INVALID_DATA;
    }
    if (!Counter->collected && counter_needs_previous(Counter->type))
    {
        Value->CStatus = PDH_OS_EARLIER_VERSION;
        return PDH_INVALID_DATA;
    }
    MakeRawValue(Counter, Sample, &Current);
    if (Current.CStatus != ERROR_SUCCESS)
    {
        Value->CStatus = Current.CStatus;
        return PDH_INVALID_DATA;
    }
    if (Sample != NULL && Counter->previous.Count != 0)
        Earlier = Counter->wildcard ? PerfFindSample(&Counter->previous, Sample, Position) : &Counter->previous.Items[0];
    if (Earlier != NULL)
        MakeRawValue(Counter, Earlier, &Previous);
    Status = format_counter(Counter, Format, &Current, Earlier != NULL ? &Previous : NULL, Value);
    return Status == PDH_INVALID_DATA && Counter->wildcard ? Value->CStatus : Status;
}

PDH_STATUS
PerfGetFormattedValue(
    _Inout_ struct counter *Counter,
    _In_ DWORD Format,
    _Out_ PDH_FMT_COUNTERVALUE *Value)
{
    if ((Format & (PDH_FMT_LONG | PDH_FMT_LARGE | PDH_FMT_DOUBLE)) == 0)
        return PDH_INVALID_ARGUMENT;
    ZeroMemory(Value, sizeof(*Value));
    if (Counter->every_counter)
        return PDH_INVALID_ARGUMENT;
    if (Counter->wildcard && !Counter->collected)
        return PDH_NO_DATA;
    return FormatSample(Counter, Format, FirstSample(Counter), 0, Value);
}

static SIZE_T
TextSize(
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length,
    _In_ BOOL Ansi)
{
    if (!Ansi)
        return (Length + 1) * sizeof(WCHAR);
    if (Length == 0)
        return 1;
    return (SIZE_T)WideCharToMultiByte(CP_ACP, 0, Text, (INT)Length, NULL, 0, NULL, NULL) + 1;
}

static SIZE_T
WriteText(
    _Out_ PBYTE Target,
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length,
    _In_ BOOL Ansi)
{
    const SIZE_T Size = TextSize(Text, Length, Ansi);

    assert(Size != 0);
    if (!Ansi)
    {
        CopyMemory(Target, Text, Length * sizeof(WCHAR));
        ZeroMemory(Target + Length * sizeof(WCHAR), sizeof(WCHAR));
        return Size;
    }
    if (Length != 0)
        WideCharToMultiByte(CP_ACP, 0, Text, (INT)Length, (PSTR)Target, (INT)Size - 1, NULL, NULL);
    Target[Size - 1] = ANSI_NULL;
    return Size;
}

static VOID
GetGivenInstance(
    _In_ const struct parsed_counter_path *Path,
    _Out_ PCWSTR *Name,
    _Out_ PSIZE_T Length)
{
    *Name = L"";
    *Length = 0;
    if (Path->instance == NULL)
        return;
    *Name = Path->parent != NULL ? Path->parent : Path->instance;
    assert(Path->counter - 2 >= Path->instance + Path->instance_len);
    if (Path->index != 0)
        *Length = Path->counter - 2 - *Name;
    else
        *Length = Path->instance + Path->instance_len - *Name;
}

static VOID
GetSampleName(
    _In_ const struct counter *Counter,
    _In_ DWORD Position,
    _Out_ PCWSTR *Name,
    _Out_ PSIZE_T Length)
{
    if (!Counter->wildcard)
    {
        GetGivenInstance(&Counter->parsed, Name, Length);
        return;
    }
    assert(Position < Counter->samples.Count);
    *Name = Counter->samples.Items[Position].Name;
    *Length = wcslen(*Name);
}

PDH_STATUS
PerfGetValueArray(
    _Inout_ struct counter *Counter,
    _In_ BOOL Raw,
    _In_ DWORD Format,
    _In_ BOOL Ansi,
    _Inout_ PDWORD Size,
    _Out_ PDWORD Count,
    _Out_opt_ PVOID Buffer)
{
    const SIZE_T ItemSize = Raw ? sizeof(PDH_RAW_COUNTER_ITEM_W) : sizeof(PDH_FMT_COUNTERVALUE_ITEM_W);
    const DWORD Items = Counter->wildcard ? Counter->samples.Count : 1;
    PDH_STATUS Status, Failure = ERROR_SUCCESS;
    PDH_FMT_COUNTERVALUE_ITEM_W *Formatted = Buffer;
    PDH_RAW_COUNTER_ITEM_W *Raws = Buffer;
    PDH_FMT_COUNTERVALUE Value;
    SIZE_T Needed, Length;
    BOOL AnyValid = FALSE;
    PCWSTR Name;
    PBYTE Next;
    DWORD i;

    C_ASSERT(sizeof(PDH_RAW_COUNTER_ITEM_A) == sizeof(PDH_RAW_COUNTER_ITEM_W));
    C_ASSERT(sizeof(PDH_FMT_COUNTERVALUE_ITEM_A) == sizeof(PDH_FMT_COUNTERVALUE_ITEM_W));
    *Count = 0;
    if (Counter->every_counter)
        return PDH_INVALID_ARGUMENT;
    if (Counter->wildcard && !Counter->collected)
        return Buffer == NULL ? PDH_NO_DATA : PDH_CSTATUS_ITEM_NOT_VALIDATED;
    if (Items == 0)
    {
        *Size = 0;
        return ERROR_SUCCESS;
    }

    Needed = Items * ItemSize;
    for (i = 0; i < Items; i++)
    {
        GetSampleName(Counter, i, &Name, &Length);
        Needed += TextSize(Name, Length, Ansi);
    }
    if (Buffer == NULL || *Size < Needed)
    {
        *Size = (DWORD)Needed;
        *Count = Items;
        return PDH_MORE_DATA;
    }

    Next = (PBYTE)Buffer + Items * ItemSize;
    for (i = 0; i < Items; i++)
    {
        const PERF_SAMPLE *Sample = Counter->wildcard ? &Counter->samples.Items[i] : FirstSample(Counter);

        if (Raw)
        {
            Raws[i].szName = (PWSTR)Next;
            MakeRawValue(Counter, Sample, &Raws[i].RawValue);
            AnyValid = TRUE;
        }
        else
        {
            Status = FormatSample(Counter, Format, Sample, i, &Value);
            AnyValid = AnyValid || Status == ERROR_SUCCESS;
            if (Failure == ERROR_SUCCESS)
                Failure = Status;
            Formatted[i].szName = (PWSTR)Next;
            Formatted[i].FmtValue = Value;
        }
        GetSampleName(Counter, i, &Name, &Length);
        Next += WriteText(Next, Name, Length, Ansi);
    }
    assert(Next == (PBYTE)Buffer + Needed);
    if (!AnyValid)
        return Failure;
    *Size = (DWORD)Needed;
    *Count = Items;
    return ERROR_SUCCESS;
}

PDH_STATUS
PerfGetCounterInfo(
    _In_ const struct counter *Counter,
    _In_ BOOL Text,
    _In_ BOOL Ansi,
    _Inout_ PDWORD Size,
    _Out_opt_ PDH_COUNTER_INFO_W *Info)
{
    const struct parsed_counter_path *Path = &Counter->parsed;
    const PCWSTR Help = Text && Counter->help_index != 0 ? PerfGetText(Counter->help_index) : NULL;
    const struct
    {
        PCWSTR Text;
        SIZE_T Length;
        SIZE_T Target;
    } Texts[] =
    {
        { Counter->path, wcslen(Counter->path), FIELD_OFFSET(PDH_COUNTER_INFO_W, szFullPath) },
        { Path->machine, Path->machine_len, FIELD_OFFSET(PDH_COUNTER_INFO_W, szMachineName) },
        { Path->object, Path->object_len, FIELD_OFFSET(PDH_COUNTER_INFO_W, szObjectName) },
        { Path->instance, Path->instance_len, FIELD_OFFSET(PDH_COUNTER_INFO_W, szInstanceName) },
        { Path->parent, Path->parent_len, FIELD_OFFSET(PDH_COUNTER_INFO_W, szParentInstance) },
        { Path->counter, Path->counter_len, FIELD_OFFSET(PDH_COUNTER_INFO_W, szCounterName) },
        { Help, Help != NULL ? wcslen(Help) : 0, FIELD_OFFSET(PDH_COUNTER_INFO_W, szExplainText) },
    };
    SIZE_T Needed = sizeof(*Info) - sizeof(Info->DataBuffer), Offset;
    const BOOL FixedOnly = *Size == sizeof(*Info);
    PBYTE Buffer = (PBYTE)Info;
    DWORD i;

    C_ASSERT(FIELD_OFFSET(PDH_COUNTER_INFO_A, DataBuffer) == FIELD_OFFSET(PDH_COUNTER_INFO_W, DataBuffer));
    for (i = 0; i < ARRAYSIZE(Texts); i++)
    {
        if (Texts[i].Text != NULL)
            Needed += ALIGN_TEXT(TextSize(Texts[i].Text, Texts[i].Length, Ansi));
    }
    if (Info == NULL && *Size != 0)
        return PDH_INVALID_ARGUMENT;
    if (!FixedOnly && *Size < Needed)
    {
        *Size = (DWORD)Needed;
        return PDH_MORE_DATA;
    }

    assert(Info != NULL);
    ZeroMemory(Info, FixedOnly ? sizeof(*Info) : Needed);
    Info->dwType = Counter->type;
    if (!Counter->every_counter)
        Info->CVersion = MAKELONG(PERF_DATA_VERSION, PERF_DATA_REVISION);
    Info->CStatus = Counter->status;
    Info->lScale = Counter->scale;
    Info->lDefaultScale = Counter->defaultscale;
    Info->dwUserData = Counter->user;
    Info->dwQueryUserData = Counter->queryuser;
    if (FixedOnly)
        return ERROR_SUCCESS;
    if (Path->instance != NULL)
        Info->dwInstanceIndex = Path->index;
    Info->dwLength = (DWORD)Needed;
    Offset = FIELD_OFFSET(PDH_COUNTER_INFO_W, DataBuffer);
    for (i = 0; i < ARRAYSIZE(Texts); i++)
    {
        if (Texts[i].Text == NULL)
            continue;
        *(PVOID *)(Buffer + Texts[i].Target) = Buffer + Offset;
        Offset += ALIGN_TEXT(WriteText(Buffer + Offset, Texts[i].Text, Texts[i].Length, Ansi));
    }
    assert(Offset <= Needed);
    *Size = (DWORD)Needed;
    return ERROR_SUCCESS;
}

PDH_STATUS
PerfListObjects(
    _In_ DWORD Detail,
    _Out_writes_opt_(*Size) PWSTR Buffer,
    _Inout_ PDWORD Size)
{
    const PERF_OBJECT_TYPE *Object = NULL;
    TEXT_LIST List = { 0 };
    PERF_DATA_BLOCK *Data;
    BOOL Complete = TRUE;
    PDH_STATUS Status;
    PCWSTR Name;

    Status = PerfQueryData(L"Global", &Data);
    if (Status != ERROR_SUCCESS)
        return Status;
    while ((Object = PerfNextObject(Data, Object)) != NULL)
    {
        Name = PerfGetText(Object->ObjectNameTitleIndex);
        if (Name != NULL && Object->DetailLevel <= Detail)
            Complete = Complete && AppendText(&List, Name, wcslen(Name) + 1);
    }
    PerfFreeData(Data);
    Complete = Complete && AppendText(&List, L"", 1);
    Status = Complete ? CopyTextList(&List, Buffer, Size) : PDH_MEMORY_ALLOCATION_FAILURE;
    free(List.Text);
    return Status;
}

static PCWSTR
GetCounterName(
    _In_ const PERF_COUNTER_DEFINITION *Counter)
{
    return PerfIsBaseCounter(Counter->CounterType) ? NULL : PerfGetText(Counter->CounterNameTitleIndex);
}

static PDH_STATUS
ListCounters(
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_ DWORD Detail,
    _Inout_ PTEXT_LIST List)
{
    const PERF_COUNTER_DEFINITION *Counter = NULL;
    BOOL Complete = TRUE;
    PCWSTR Name;

    while ((Counter = PerfNextCounter(Object, Counter)) != NULL)
    {
        Name = GetCounterName(Counter);
        if (Name != NULL && Counter->DetailLevel <= Detail)
            Complete = Complete && AppendText(List, Name, wcslen(Name) + 1);
    }
    return Complete && AppendText(List, L"", 1) ? ERROR_SUCCESS : PDH_MEMORY_ALLOCATION_FAILURE;
}

static PDH_STATUS
ListInstances(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_ const PERF_OBJECT_TYPE *Object,
    _Inout_ PTEXT_LIST List)
{
    PERF_SAMPLE_LIST Samples;
    BOOL Complete = TRUE;
    PDH_STATUS Status;
    DWORD i;

    if (!PerfHasInstances(Object))
        return ERROR_SUCCESS;
    Status = PerfReadSamples(Data, Object, NULL, NULL, &Samples);
    if (Status != ERROR_SUCCESS)
        return Status;
    for (i = 0; i < Samples.Count; i++)
        Complete = Complete && AppendText(List, Samples.Items[i].Name, wcslen(Samples.Items[i].Name) + 1);
    if (Samples.Count == 0)
        Complete = AppendText(List, L"", 1);
    Complete = Complete && AppendText(List, L"", 1);
    PerfFreeSamples(&Samples);
    return Complete ? ERROR_SUCCESS : PDH_MEMORY_ALLOCATION_FAILURE;
}

PDH_STATUS
PerfListObjectItems(
    _In_ PCWSTR ObjectName,
    _In_ DWORD Detail,
    _Out_writes_opt_(*CountersSize) PWSTR Counters,
    _Inout_ PDWORD CountersSize,
    _Out_writes_opt_(*InstancesSize) PWSTR Instances,
    _Inout_ PDWORD InstancesSize)
{
    TEXT_LIST CounterList = { 0 }, InstanceList = { 0 };
    PDH_STATUS Status, InstanceStatus;
    const PERF_OBJECT_TYPE *Object;
    PERF_DATA_BLOCK *Data;

    Status = PerfOpenObject(ObjectName, wcslen(ObjectName), &Data, &Object);
    if (Status != ERROR_SUCCESS)
        return Status;
    Status = ListCounters(Object, Detail, &CounterList);
    if (Status == ERROR_SUCCESS)
        Status = ListInstances(Data, Object, &InstanceList);
    if (Status == ERROR_SUCCESS)
    {
        Status = CopyTextList(&CounterList, Counters, CountersSize);
        InstanceStatus = CopyTextList(&InstanceList, Instances, InstancesSize);
        if (Status == ERROR_SUCCESS)
            Status = InstanceStatus;
    }
    PerfFreeData(Data);
    free(CounterList.Text);
    free(InstanceList.Text);
    return Status;
}

static BOOL
AppendPath(
    _Inout_ PTEXT_LIST List,
    _In_ const struct parsed_counter_path *Path,
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_opt_ const PERF_SAMPLE *Instance,
    _In_reads_(CounterLength) PCWSTR Counter,
    _In_ SIZE_T CounterLength)
{
    PCWSTR ObjectName = Path->object;
    SIZE_T ObjectLength = Path->object_len;
    WCHAR Number[16] = L"";
    SIZE_T Length;
    PCWSTR Name;

    if (IsEveryName(ObjectName, ObjectLength))
    {
        ObjectName = PerfGetText(Object->ObjectNameTitleIndex);
        assert(ObjectName != NULL);
        ObjectLength = wcslen(ObjectName);
    }

    if (Instance != NULL)
    {
        Name = Instance->Name;
        Length = wcslen(Name);
        if (Instance->Index != 0)
            _snwprintf(Number, ARRAYSIZE(Number), L"#%lu", Instance->Index);
    }
    else
    {
        GetGivenInstance(Path, &Name, &Length);
    }
    if (!AppendText(List, Path->machine, Path->machine_len) || !AppendText(List, L"\\", 1) ||
        !AppendText(List, ObjectName, ObjectLength))
    {
        return FALSE;
    }
    if (Path->instance != NULL &&
        (!AppendText(List, L"(", 1) || !AppendText(List, Name, Length) ||
         !AppendText(List, Number, wcslen(Number)) || !AppendText(List, L")", 1)))
    {
        return FALSE;
    }
    return AppendText(List, L"\\", 1) && AppendText(List, Counter, CounterLength) && AppendText(List, L"", 1);
}

static BOOL
CounterMatches(
    _In_ const struct parsed_counter_path *Path,
    _In_ PCWSTR Name)
{
    return IsEveryName(Path->counter, Path->counter_len) ||
           (wcslen(Name) == Path->counter_len && _wcsnicmp(Name, Path->counter, Path->counter_len) == 0);
}

static PDH_STATUS
ExpandCounters(
    _Inout_ PTEXT_LIST List,
    _In_ const struct parsed_counter_path *Path,
    _In_ DWORD Flags,
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_opt_ const PERF_SAMPLE *Instance)
{
    const PERF_COUNTER_DEFINITION *Counter = NULL;
    BOOL Complete = TRUE;
    PCWSTR Name;

    if ((Flags & PDH_NOEXPANDCOUNTERS) != 0 || !IsEveryName(Path->counter, Path->counter_len))
        return AppendPath(List, Path, Object, Instance, Path->counter, Path->counter_len) ?
               ERROR_SUCCESS : PDH_MEMORY_ALLOCATION_FAILURE;
    while ((Counter = PerfNextCounter(Object, Counter)) != NULL)
    {
        Name = GetCounterName(Counter);
        if (Name != NULL)
            Complete = Complete && AppendPath(List, Path, Object, Instance, Name, wcslen(Name));
    }
    return Complete ? ERROR_SUCCESS : PDH_MEMORY_ALLOCATION_FAILURE;
}

static BOOL
AnyCounterMatches(
    _In_ const struct parsed_counter_path *Path,
    _In_ const PERF_OBJECT_TYPE *Object)
{
    const PERF_COUNTER_DEFINITION *Counter = NULL;
    PCWSTR Name;

    while ((Counter = PerfNextCounter(Object, Counter)) != NULL)
    {
        Name = GetCounterName(Counter);
        if (Name != NULL && CounterMatches(Path, Name))
            return TRUE;
    }
    return FALSE;
}

static PDH_STATUS
ExpandObject(
    _Inout_ PTEXT_LIST List,
    _In_ const struct parsed_counter_path *Path,
    _In_ DWORD Flags,
    _In_ const PERF_DATA_BLOCK *Data,
    _In_ const PERF_OBJECT_TYPE *Object)
{
    PERF_INSTANCE_FILTER Filter;
    PERF_SAMPLE_LIST Samples;
    PDH_STATUS Status;
    DWORD i;

    if (PerfHasInstances(Object) != (Path->instance != NULL))
        return PDH_INVALID_PATH;
    if ((Flags & PDH_NOEXPANDINSTANCES) != 0 || !PerfHasWildcard(Path->instance, Path->instance_len))
        return ExpandCounters(List, Path, Flags, Object, NULL);
    GetFilter(Path, &Filter);
    Status = PerfReadSamples(Data, Object, NULL, &Filter, &Samples);
    if (Status != ERROR_SUCCESS)
        return Status;
    for (i = 0; Status == ERROR_SUCCESS && i < Samples.Count; i++)
        Status = ExpandCounters(List, Path, Flags, Object, &Samples.Items[i]);
    PerfFreeSamples(&Samples);
    return Status;
}

static PDH_STATUS
ExpandEveryObject(
    _Inout_ PTEXT_LIST List,
    _In_ const struct parsed_counter_path *Path,
    _In_ DWORD Flags)
{
    const PERF_OBJECT_TYPE *Object = NULL;
    PERF_DATA_BLOCK *Data;
    BOOL Found = FALSE;
    PDH_STATUS Status;
    PCWSTR Name;

    Status = PerfQueryData(L"Global", &Data);
    if (Status != ERROR_SUCCESS)
        return Status;
    while (Status == ERROR_SUCCESS && (Object = PerfNextObject(Data, Object)) != NULL)
    {
        Name = PerfGetText(Object->ObjectNameTitleIndex);
        if (Name == NULL)
            continue;
        Found = TRUE;
        if (PerfHasInstances(Object) == (Path->instance != NULL))
            Status = ExpandObject(List, Path, Flags, Data, Object);
    }
    PerfFreeData(Data);
    return Status == ERROR_SUCCESS && !Found ? PDH_CSTATUS_NO_OBJECT : Status;
}

static PDH_STATUS
ExpandOneObject(
    _Inout_ PTEXT_LIST List,
    _In_ const struct parsed_counter_path *Path,
    _In_ DWORD Flags)
{
    const PERF_OBJECT_TYPE *Object;
    PERF_DATA_BLOCK *Data;
    PDH_STATUS Status;

    Status = PerfOpenObject(Path->object, Path->object_len, &Data, &Object);
    if (Status != ERROR_SUCCESS)
        return Status;
    if (PerfHasInstances(Object) == (Path->instance != NULL) && (Flags & PDH_NOEXPANDCOUNTERS) == 0 &&
        !AnyCounterMatches(Path, Object))
    {
        Status = PDH_CSTATUS_NO_COUNTER;
    }
    else
    {
        Status = ExpandObject(List, Path, Flags, Data, Object);
    }
    PerfFreeData(Data);
    return Status;
}

PDH_STATUS
PerfExpandPath(
    _In_ PCWSTR Path,
    _In_ DWORD Flags,
    _Out_ PWSTR *Expanded,
    _Out_ PSIZE_T Length)
{
    struct parsed_counter_path Parsed;
    TEXT_LIST List = { 0 };
    PDH_STATUS Status;

    *Expanded = NULL;
    *Length = 0;
    Status = parse_counter_path(Path, &Parsed);
    if (Status != ERROR_SUCCESS)
        return Status;
    if (Parsed.machine != Parsed.local && !is_local_machine(Parsed.machine + 2, (DWORD)Parsed.machine_len - 2))
        return PDH_CSTATUS_NO_OBJECT;
    if (IsEveryName(Parsed.object, Parsed.object_len))
        Status = ExpandEveryObject(&List, &Parsed, Flags);
    else
        Status = ExpandOneObject(&List, &Parsed, Flags);
    if (Status == ERROR_SUCCESS && List.Used != 0 && !AppendText(&List, L"", 1))
        Status = PDH_MEMORY_ALLOCATION_FAILURE;
    if (Status != ERROR_SUCCESS || List.Used == 0)
    {
        free(List.Text);
        return Status;
    }
    *Expanded = List.Text;
    *Length = List.Used;
    return ERROR_SUCCESS;
}

PDH_STATUS
PerfGetDefaultCounter(
    _In_ PCWSTR ObjectName,
    _Out_ PCWSTR *Name)
{
    const PERF_COUNTER_DEFINITION *Counter = NULL;
    const PERF_OBJECT_TYPE *Object;
    PERF_DATA_BLOCK *Data;
    PDH_STATUS Status;
    LONG i;

    *Name = NULL;
    Status = PerfOpenObject(ObjectName, wcslen(ObjectName), &Data, &Object);
    if (Status != ERROR_SUCCESS)
        return Status;
    for (i = 0; i <= Object->DefaultCounter; i++)
    {
        Counter = PerfNextCounter(Object, Counter);
        if (Counter == NULL)
            break;
    }
    if (Counter != NULL)
        *Name = GetCounterName(Counter);
    PerfFreeData(Data);
    return *Name != NULL ? ERROR_SUCCESS : PDH_CSTATUS_NO_COUNTER;
}
