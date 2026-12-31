/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Eras of the Japanese calendar
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "japanese.h"

#define NDEBUG
#include <debug.h>

#define JAPANESE_ERA_MAX 32

static RTL_RUN_ONCE EraOnce = RTL_RUN_ONCE_INIT;
static JAPANESE_ERA EraTable[JAPANESE_ERA_MAX];
static ULONG EraCount;
static BOOL EraFirstYearIsNumber;

static
ULONG
EraOrdinal(
    _In_ ULONG Year,
    _In_ ULONG Month,
    _In_ ULONG Day)
{
    return (Year << 9) | (Month << 5) | Day;
}

static
BOOL
EraTakeNumber(
    _Inout_ PCWSTR *Text,
    _Out_ PWORD Number)
{
    ULONG Value = 0;
    PCWSTR p = *Text;

    while (*p >= L'0' && *p <= L'9' && Value <= 9999)
        Value = Value * 10 + (*p++ - L'0');
    if (p == *Text || Value > 9999)
        return FALSE;
    while (*p == L' ')
        p++;
    *Text = p;
    *Number = (WORD)Value;
    return TRUE;
}

static
BOOL
EraTakeText(
    _Inout_ PCWSTR *Text,
    _Out_writes_(Size) PWSTR Target,
    _In_ ULONG Size)
{
    PCWSTR p = *Text;
    ULONG Length = 0;

    while (p[Length] && p[Length] != L'_')
        Length++;
    if (!Length || Length >= Size)
        return FALSE;
    RtlCopyMemory(Target, p, Length * sizeof(WCHAR));
    Target[Length] = UNICODE_NULL;
    *Text = p[Length] ? p + Length + 1 : p + Length;
    return TRUE;
}

static
BOOL
EraParse(
    _Out_ PJAPANESE_ERA Era,
    _In_ PCWSTR Date,
    _In_ PCWSTR Names)
{
    return EraTakeNumber(&Date, &Era->wYear) && EraTakeNumber(&Date, &Era->wMonth) && EraTakeNumber(&Date, &Era->wDay) &&
           !*Date && Era->wMonth >= 1 && Era->wMonth <= 12 && Era->wDay >= 1 && Era->wDay <= 31 &&
           EraTakeText(&Names, Era->szEraName, RTL_NUMBER_OF(Era->szEraName)) &&
           EraTakeText(&Names, Era->szEraAbbrev, RTL_NUMBER_OF(Era->szEraAbbrev)) &&
           EraTakeText(&Names, Era->szEnglishEraName, RTL_NUMBER_OF(Era->szEnglishEraName)) &&
           EraTakeText(&Names, Era->szEnglishEraAbbrev, RTL_NUMBER_OF(Era->szEnglishEraAbbrev));
}

static
VOID
EraInsert(
    _In_ PCJAPANESE_ERA Era)
{
    ULONG Ordinal = EraOrdinal(Era->wYear, Era->wMonth, Era->wDay), i = EraCount;

    ASSERT(EraCount < JAPANESE_ERA_MAX);
    while (i && EraOrdinal(EraTable[i - 1].wYear, EraTable[i - 1].wMonth, EraTable[i - 1].wDay) > Ordinal)
    {
        EraTable[i] = EraTable[i - 1];
        i--;
    }
    EraTable[i] = *Era;
    EraCount++;
}

static
HANDLE
EraOpenKey(
    _In_opt_ HANDLE Parent,
    _In_ PCWSTR Path)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    HANDLE Key;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, Parent, NULL);
    return NT_SUCCESS(NtOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)) ? Key : NULL;
}

static
ULONG
NTAPI
EraLoad(
    _Inout_ PRTL_RUN_ONCE Once,
    _Inout_opt_ PVOID Parameter,
    _Inout_opt_ PVOID *Context)
{
    static const UNICODE_STRING InitialYear = RTL_CONSTANT_STRING(L"InitialEraYear");
    HANDLE Calendar = EraOpenKey(NULL, L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Nls\\Calendars\\Japanese"), Eras;
    union
    {
        KEY_VALUE_FULL_INFORMATION Full;
        KEY_VALUE_PARTIAL_INFORMATION Partial;
        UCHAR Bytes[512];
    } Value;
    WCHAR Date[16], Names[128];
    JAPANESE_ERA Era;
    ULONG Index, Length;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Once);
    UNREFERENCED_PARAMETER(Parameter);
    UNREFERENCED_PARAMETER(Context);

    if (!Calendar)
        return TRUE;

    Status = NtQueryValueKey(Calendar, (PUNICODE_STRING)&InitialYear, KeyValuePartialInformation, &Value, sizeof(Value), &Length);
    if (NT_SUCCESS(Status) && Value.Partial.Type == REG_SZ && Value.Partial.DataLength >= sizeof(WCHAR))
        EraFirstYearIsNumber = *(PWCHAR)Value.Partial.Data == L'1';

    Eras = EraOpenKey(Calendar, L"Eras");
    for (Index = 0; Eras && EraCount < JAPANESE_ERA_MAX; Index++)
    {
        Status = NtEnumerateValueKey(Eras, Index, KeyValueFullInformation, &Value, sizeof(Value), &Length);
        if (Status == STATUS_BUFFER_OVERFLOW || Status == STATUS_BUFFER_TOO_SMALL)
            continue;
        if (!NT_SUCCESS(Status))
            break;
        if (Value.Full.Type != REG_SZ || Value.Full.NameLength >= sizeof(Date) || Value.Full.DataLength >= sizeof(Names))
            continue;

        RtlZeroMemory(Date, sizeof(Date));
        RtlZeroMemory(Names, sizeof(Names));
        RtlCopyMemory(Date, Value.Full.Name, Value.Full.NameLength);
        RtlCopyMemory(Names, (PUCHAR)&Value + Value.Full.DataOffset, Value.Full.DataLength);
        if (EraParse(&Era, Date, Names))
            EraInsert(&Era);
    }
    if (Eras)
        NtClose(Eras);
    NtClose(Calendar);
    return TRUE;
}

PCJAPANESE_ERA
JapaneseEra_GetTable(
    _Out_ PDWORD Count)
{
    RtlRunOnceExecuteOnce(&EraOnce, EraLoad, NULL, NULL);
    *Count = EraCount;
    return EraCount ? EraTable : NULL;
}

BOOL
JapaneseEra_IsFirstYearGannen(VOID)
{
    RtlRunOnceExecuteOnce(&EraOnce, EraLoad, NULL, NULL);
    return !EraFirstYearIsNumber;
}

PCJAPANESE_ERA
JapaneseEra_Find(
    _In_opt_ const SYSTEMTIME *Time)
{
    PCJAPANESE_ERA Table;
    SYSTEMTIME Now;
    ULONG Ordinal;
    DWORD Count;

    if (!Time)
    {
        GetLocalTime(&Now);
        Time = &Now;
    }
    Ordinal = EraOrdinal(Time->wYear, Time->wMonth, Time->wDay);
    Table = JapaneseEra_GetTable(&Count);
    while (Count--)
    {
        if (EraOrdinal(Table[Count].wYear, Table[Count].wMonth, Table[Count].wDay) <= Ordinal)
            return &Table[Count];
    }
    return NULL;
}
