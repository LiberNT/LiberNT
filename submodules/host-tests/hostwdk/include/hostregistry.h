/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A stand-in RtlQueryRegistryValues that holds a few values and counts the writes that would overrun their variable
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * It follows the Microsoft Learn page "RtlQueryRegistryValues function (wdm.h)" for RTL_QUERY_REGISTRY_DIRECT and
 * RTL_QUERY_REGISTRY_TYPECHECK, and hands a named value, or the default of an entry without one, to the QueryRoutine of
 * an entry that is not DIRECT: a string goes into the UNICODE_STRING that EntryContext points at, a value of at most
 * four bytes is copied to EntryContext, and a longer one goes into a buffer whose size the first LONG at EntryContext
 * gives, negative for the data alone or positive for the data after its length and type. An entry whose value is not
 * stored fails with RTL_QUERY_REGISTRY_REQUIRED, and otherwise takes its default unless that is REG_NONE. The check
 * gives the size of the variable that each stored value's entry points at, or HostRegistrySizeOf gives it from the
 * entry's EntryContext; a write past it is counted in HostRegistryOverruns instead of made.
 */

#ifndef _HOSTREGISTRY_H
#define _HOSTREGISTRY_H

#include <string.h>

typedef struct _HOST_REGISTRY_VALUE
{
    PCWSTR Name;
    ULONG Type;
    ULONG Length;
    ULONG Target;
    UCHAR Data[256];
} HOST_REGISTRY_VALUE;

static HOST_REGISTRY_VALUE HostRegistryValues[4];
static ULONG HostRegistryOverruns;
static ULONG (*HostRegistrySizeOf)(PVOID EntryContext, ULONG TargetSize);

static VOID HostRegistryClear(VOID)
{
    memset(HostRegistryValues, 0, sizeof(HostRegistryValues));
    HostRegistryOverruns = 0;
}

static VOID HostRegistryAdd(PCWSTR Name, ULONG Type, const VOID *Data, ULONG Length, ULONG TargetSize)
{
    ULONG Index;

    for (Index = 0; HostRegistryValues[Index].Name; Index++)
        ;
    HostRegistryValues[Index].Name = Name;
    HostRegistryValues[Index].Type = Type;
    HostRegistryValues[Index].Length = Length;
    HostRegistryValues[Index].Target = TargetSize;
    memcpy(HostRegistryValues[Index].Data, Data, Length);
}

static VOID HostRegistrySet(PCWSTR Name, ULONG Type, const VOID *Data, ULONG Length, ULONG TargetSize)
{
    HostRegistryClear();
    HostRegistryAdd(Name, Type, Data, Length, TargetSize);
}

static NTSTATUS HostRegistryStore(PRTL_QUERY_REGISTRY_TABLE Entry, ULONG Type, const VOID *Data, ULONG Length, ULONG Target)
{
    ULONG Written;
    LONG Size = -1;

    if (Type == REG_SZ || Type == REG_EXPAND_SZ || Type == REG_MULTI_SZ)
    {
        PUNICODE_STRING String = Entry->EntryContext;

        if (Target < sizeof(UNICODE_STRING))
        {
            HostRegistryOverruns++;
            return STATUS_SUCCESS;
        }
        if (!Length)
            Length = (ULONG)((wcslen(Data) + 1) * sizeof(WCHAR));
        if (!String->Buffer)
        {
            String->Buffer = ExAllocatePoolWithTag(PagedPool, Length, 'gRtH');
            String->MaximumLength = (USHORT)Length;
        }
        else if (Length > String->MaximumLength)
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
        memcpy(String->Buffer, Data, Length);
        String->Length = (USHORT)(Length - sizeof(WCHAR));
        return STATUS_SUCCESS;
    }

    if (Length <= sizeof(ULONG))
    {
        Written = Length;
    }
    else
    {
        memcpy(&Size, Entry->EntryContext, sizeof(Size));
        if (Size < 0 && (ULONG)-Size < Length)
            return STATUS_BUFFER_TOO_SMALL;
        if (Size >= 0 && (ULONG)Size < Length + 2 * sizeof(ULONG))
            return STATUS_BUFFER_TOO_SMALL;
        Written = Size < 0 ? Length : Length + 2 * sizeof(ULONG);
    }
    if (Written > Target)
    {
        HostRegistryOverruns++;
        return STATUS_SUCCESS;
    }
    if (Written == Length)
    {
        memcpy(Entry->EntryContext, Data, Length);
    }
    else
    {
        ((PULONG)Entry->EntryContext)[0] = Length;
        ((PULONG)Entry->EntryContext)[1] = Type;
        memcpy((PULONG)Entry->EntryContext + 2, Data, Length);
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context,
                                      PVOID Environment)
{
    HOST_REGISTRY_VALUE *Value;
    NTSTATUS Status;

    for (; Table->QueryRoutine || Table->Name; Table++)
    {
        if (!(Table->Flags & RTL_QUERY_REGISTRY_DIRECT) && (!Table->QueryRoutine || !Table->Name))
            continue;
        for (Value = HostRegistryValues; Value->Name && wcscmp(Table->Name, Value->Name); Value++)
            ;
        if (!(Table->Flags & RTL_QUERY_REGISTRY_DIRECT))
        {
            if (Value->Name)
                Status = Table->QueryRoutine((PWSTR)Table->Name, Value->Type, Value->Data, Value->Length, Context,
                                             Table->EntryContext);
            else if (Table->Flags & RTL_QUERY_REGISTRY_REQUIRED)
                return STATUS_OBJECT_NAME_NOT_FOUND;
            else if ((Table->DefaultType & 0xff) != REG_NONE)
                Status = Table->QueryRoutine((PWSTR)Table->Name, Table->DefaultType & 0xff, Table->DefaultData,
                                             Table->DefaultLength, Context, Table->EntryContext);
            else
                continue;
            if (!NT_SUCCESS(Status))
                return Status;
            continue;
        }
        if (!Value->Name)
        {
            if (Table->Flags & RTL_QUERY_REGISTRY_REQUIRED)
                return STATUS_OBJECT_NAME_NOT_FOUND;
            if ((Table->DefaultType & 0xff) == REG_NONE)
                continue;
            Status = HostRegistryStore(Table, Table->DefaultType & 0xff, Table->DefaultData, Table->DefaultLength, MAXULONG);
        }
        else if ((Table->Flags & RTL_QUERY_REGISTRY_TYPECHECK) &&
                 (Table->DefaultType >> RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) != Value->Type)
        {
            return STATUS_OBJECT_TYPE_MISMATCH;
        }
        else
        {
            Status = HostRegistryStore(Table, Value->Type, Value->Data, Value->Length,
                                       HostRegistrySizeOf ? HostRegistrySizeOf(Table->EntryContext, Value->Target)
                                                          : Value->Target);
        }
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

#endif
