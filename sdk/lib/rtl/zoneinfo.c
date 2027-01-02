/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Time zone settings in the registry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

#define ZONE_NAME_LENGTH RTL_NUMBER_OF_FIELD(RTL_TIME_ZONE_INFORMATION, StandardName)

/* A direct binary query takes the negative buffer size here and replaces it with the data. */
typedef union _RTLP_ZONE_DATE
{
    LONG Size;
    TIME_FIELDS Fields;
} RTLP_ZONE_DATE, *PRTLP_ZONE_DATE;

C_ASSERT(sizeof(RTLP_ZONE_DATE) == sizeof(TIME_FIELDS));

/* The dynamic structure starts with the fields of the plain one. */
C_ASSERT(FIELD_OFFSET(RTL_DYNAMIC_TIME_ZONE_INFORMATION, StandardName) == FIELD_OFFSET(RTL_TIME_ZONE_INFORMATION, StandardName));
C_ASSERT(FIELD_OFFSET(RTL_DYNAMIC_TIME_ZONE_INFORMATION, StandardDate) == FIELD_OFFSET(RTL_TIME_ZONE_INFORMATION, StandardDate));
C_ASSERT(FIELD_OFFSET(RTL_DYNAMIC_TIME_ZONE_INFORMATION, DaylightName) == FIELD_OFFSET(RTL_TIME_ZONE_INFORMATION, DaylightName));
C_ASSERT(FIELD_OFFSET(RTL_DYNAMIC_TIME_ZONE_INFORMATION, DaylightBias) == FIELD_OFFSET(RTL_TIME_ZONE_INFORMATION, DaylightBias));
C_ASSERT(FIELD_OFFSET(RTL_DYNAMIC_TIME_ZONE_INFORMATION, TimeZoneKeyName) == sizeof(RTL_TIME_ZONE_INFORMATION));

static VOID
RtlpAddZoneQuery(PRTL_QUERY_REGISTRY_TABLE Entry, PWSTR Name, ULONG Type, PVOID Data)
{
    Entry->Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
    Entry->Name = Name;
    Entry->EntryContext = Data;
    Entry->DefaultType = Type << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT;
}

static VOID
RtlpTakeZoneDate(PRTLP_ZONE_DATE Date, PTIME_FIELDS Fields)
{
    if (Date->Size == -(LONG)sizeof(*Date))
        RtlZeroMemory(Fields, sizeof(*Fields));
    else
        *Fields = Date->Fields;
}

/* Absent values leave zeroes and empty names. */
static NTSTATUS
RtlpReadZone(PRTL_TIME_ZONE_INFORMATION Zone, PRTL_DYNAMIC_TIME_ZONE_INFORMATION Dynamic)
{
    RTL_QUERY_REGISTRY_TABLE Table[10];
    RTLP_ZONE_DATE Standard = { 0 }, Daylight = { 0 };
    UNICODE_STRING StandardName, DaylightName, KeyName;
    ULONG Disabled = 0;
    NTSTATUS Status;

    RtlZeroMemory(Table, sizeof(Table));
    if (Dynamic)
        RtlZeroMemory(Dynamic, sizeof(*Dynamic));
    else
        RtlZeroMemory(Zone, sizeof(*Zone));

    Standard.Size = -(LONG)sizeof(Standard);
    Daylight.Size = -(LONG)sizeof(Daylight);
    RtlInitEmptyUnicodeString(&StandardName, Zone->StandardName, sizeof(Zone->StandardName));
    RtlInitEmptyUnicodeString(&DaylightName, Zone->DaylightName, sizeof(Zone->DaylightName));

    RtlpAddZoneQuery(&Table[0], L"Bias", REG_DWORD, &Zone->Bias);
    RtlpAddZoneQuery(&Table[1], L"StandardName", REG_SZ, &StandardName);
    RtlpAddZoneQuery(&Table[2], L"StandardBias", REG_DWORD, &Zone->StandardBias);
    RtlpAddZoneQuery(&Table[3], L"StandardStart", REG_BINARY, &Standard);
    RtlpAddZoneQuery(&Table[4], L"DaylightName", REG_SZ, &DaylightName);
    RtlpAddZoneQuery(&Table[5], L"DaylightBias", REG_DWORD, &Zone->DaylightBias);
    RtlpAddZoneQuery(&Table[6], L"DaylightStart", REG_BINARY, &Daylight);

    if (Dynamic)
    {
        RtlInitEmptyUnicodeString(&KeyName, Dynamic->TimeZoneKeyName, sizeof(Dynamic->TimeZoneKeyName));
        RtlpAddZoneQuery(&Table[7], L"TimeZoneKeyName", REG_SZ, &KeyName);
        RtlpAddZoneQuery(&Table[8], L"DynamicDaylightTimeDisabled", REG_DWORD, &Disabled);
    }

    Status = RtlQueryRegistryValues(RTL_REGISTRY_CONTROL, L"TimeZoneInformation", Table, NULL, NULL);
    RtlpTakeZoneDate(&Standard, &Zone->StandardDate);
    RtlpTakeZoneDate(&Daylight, &Zone->DaylightDate);
    if (Dynamic)
        Dynamic->DynamicDaylightTimeDisabled = Disabled != 0;

    return Status;
}

NTSTATUS
NTAPI
RtlQueryTimeZoneInformation(PRTL_TIME_ZONE_INFORMATION Zone)
{
    PAGED_CODE_RTL();

    return RtlpReadZone(Zone, NULL);
}

NTSTATUS
NTAPI
RtlQueryDynamicTimeZoneInformation(PRTL_DYNAMIC_TIME_ZONE_INFORMATION Zone)
{
    PAGED_CODE_RTL();

    return RtlpReadZone((PRTL_TIME_ZONE_INFORMATION)Zone, Zone);
}

static NTSTATUS
RtlpWriteZoneName(PCWSTR ValueName, PCWSTR Name)
{
    ULONG Size = (ULONG)(wcslen(Name) + 1) * sizeof(WCHAR);

    return RtlWriteRegistryValue(RTL_REGISTRY_CONTROL, L"TimeZoneInformation", ValueName, REG_SZ, (PVOID)Name, Size);
}

static NTSTATUS
RtlpWriteZone(PRTL_TIME_ZONE_INFORMATION Zone, PCWSTR KeyName, ULONG Disabled)
{
    static const struct
    {
        PCWSTR Name;
        ULONG Type;
        ULONG Offset;
        ULONG Size;
    } Values[] =
    {
        { L"Bias", REG_DWORD, FIELD_OFFSET(RTL_TIME_ZONE_INFORMATION, Bias), sizeof(LONG) },
        { L"StandardBias", REG_DWORD, FIELD_OFFSET(RTL_TIME_ZONE_INFORMATION, StandardBias), sizeof(LONG) },
        { L"StandardStart", REG_BINARY, FIELD_OFFSET(RTL_TIME_ZONE_INFORMATION, StandardDate), sizeof(TIME_FIELDS) },
        { L"DaylightBias", REG_DWORD, FIELD_OFFSET(RTL_TIME_ZONE_INFORMATION, DaylightBias), sizeof(LONG) },
        { L"DaylightStart", REG_BINARY, FIELD_OFFSET(RTL_TIME_ZONE_INFORMATION, DaylightDate), sizeof(TIME_FIELDS) },
    };
    NTSTATUS Status;
    ULONG Index;

    if (wcsnlen(Zone->StandardName, ZONE_NAME_LENGTH) == ZONE_NAME_LENGTH ||
        wcsnlen(Zone->DaylightName, ZONE_NAME_LENGTH) == ZONE_NAME_LENGTH)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = RtlpWriteZoneName(L"StandardName", Zone->StandardName);
    if (NT_SUCCESS(Status))
        Status = RtlpWriteZoneName(L"DaylightName", Zone->DaylightName);

    for (Index = 0; NT_SUCCESS(Status) && Index < RTL_NUMBER_OF(Values); ++Index)
    {
        Status = RtlWriteRegistryValue(RTL_REGISTRY_CONTROL, L"TimeZoneInformation", Values[Index].Name, Values[Index].Type,
                                       (PUCHAR)Zone + Values[Index].Offset, Values[Index].Size);
    }

    if (NT_SUCCESS(Status))
        Status = RtlpWriteZoneName(L"TimeZoneKeyName", KeyName);

    if (NT_SUCCESS(Status))
        Status = RtlWriteRegistryValue(RTL_REGISTRY_CONTROL, L"TimeZoneInformation", L"DynamicDaylightTimeDisabled", REG_DWORD, &Disabled, sizeof(Disabled));

    return Status;
}

/* A zone set through this call has no registry key of its own, so it cannot have dynamic daylight time either. */
NTSTATUS
NTAPI
RtlSetTimeZoneInformation(PRTL_TIME_ZONE_INFORMATION Zone)
{
    PAGED_CODE_RTL();

    return RtlpWriteZone(Zone, L"", TRUE);
}

NTSTATUS
NTAPI
RtlSetDynamicTimeZoneInformation(PRTL_DYNAMIC_TIME_ZONE_INFORMATION Zone)
{
    PAGED_CODE_RTL();

    if (wcsnlen(Zone->TimeZoneKeyName, RTL_NUMBER_OF(Zone->TimeZoneKeyName)) == RTL_NUMBER_OF(Zone->TimeZoneKeyName))
        return STATUS_INVALID_PARAMETER;

    return RtlpWriteZone((PRTL_TIME_ZONE_INFORMATION)Zone, Zone->TimeZoneKeyName, Zone->DynamicDaylightTimeDisabled);
}
