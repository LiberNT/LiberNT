/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A stand-in RtlQueryRegistryValues that holds one stored value, for the input driver registry checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * It follows the rules that the Microsoft Learn page "RtlQueryRegistryValues function (wdm.h)" gives for
 * RTL_QUERY_REGISTRY_DIRECT and RTL_QUERY_REGISTRY_TYPECHECK.
 */

static PCWSTR StoredName;
static ULONG StoredType, StoredLength;
static UCHAR StoredData[16];

static NTSTATUS Store(PRTL_QUERY_REGISTRY_TABLE Entry, ULONG Type, const void *Data, ULONG Length)
{
    if (Type == REG_SZ)
    {
        PUNICODE_STRING String = Entry->EntryContext;
        if (!Length)
            Length = (ULONG)((wcslen(Data) + 1) * sizeof(WCHAR));
        if (!String->Buffer)
        {
            String->Buffer = malloc(Length);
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
    memcpy(Entry->EntryContext, Data, Length);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context,
                                      PVOID Environment)
{
    NTSTATUS Status;

    for (; Table->QueryRoutine || Table->Name; Table++)
    {
        if (!(Table->Flags & RTL_QUERY_REGISTRY_DIRECT))
            continue;
        if (wcscmp(Table->Name, StoredName))
            Status = Store(Table, Table->DefaultType & 0xff, Table->DefaultData, Table->DefaultLength);
        else if ((Table->Flags & RTL_QUERY_REGISTRY_TYPECHECK) &&
                 (Table->DefaultType >> RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) != StoredType)
            return STATUS_OBJECT_TYPE_MISMATCH;
        else
            Status = Store(Table, StoredType, StoredData, StoredLength);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}
