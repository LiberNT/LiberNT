/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A Linkage key whose Export value the tests choose, read the way RtlQueryRegistryValues reads it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static ULONG StoredType, StoredLength;
static UCHAR StoredData[64];

/* Direct reads only: a typed read refuses another type, a string is returned in a buffer of its own */
NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context, PVOID Environment)
{
    PRTL_QUERY_REGISTRY_TABLE Table;

    (void)RelativeTo; (void)Path; (void)Context; (void)Environment;
    for (Table = QueryTable; Table->QueryRoutine || Table->Name; Table++)
    {
        BOOLEAN IsString = StoredType == REG_SZ || StoredType == REG_EXPAND_SZ || StoredType == REG_MULTI_SZ;

        if (!(Table->Flags & RTL_QUERY_REGISTRY_DIRECT))
            continue;
        if ((Table->Flags & RTL_QUERY_REGISTRY_TYPECHECK) && (Table->DefaultType >> RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) != StoredType)
            return STATUS_OBJECT_TYPE_MISMATCH;
        if (IsString)
        {
            PUNICODE_STRING String = Table->EntryContext;

            String->Buffer = ExAllocatePoolWithTag(PagedPool, StoredLength, 'tseT');
            RtlCopyMemory(String->Buffer, StoredData, StoredLength);
            String->Length = (USHORT)(StoredLength - sizeof(WCHAR));
            String->MaximumLength = (USHORT)StoredLength;
        }
        else if (StoredLength <= sizeof(ULONG))
        {
            RtlCopyMemory(Table->EntryContext, StoredData, StoredLength);
        }
        else
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT DeviceObject, DEVICE_REGISTRY_PROPERTY DeviceProperty, ULONG BufferLength,
                                   PVOID PropertyBuffer, PULONG ResultLength)
{
    static const WCHAR Key[] = L"{K}\\0001";

    (void)DeviceObject;
    HOST_CHECK(DeviceProperty == DevicePropertyDriverKeyName);
    *ResultLength = sizeof(Key);
    if (BufferLength < sizeof(Key))
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(PropertyBuffer, Key, sizeof(Key));
    return STATUS_SUCCESS;
}

static VOID StoreDword(VOID)
{
    StoredType = REG_DWORD;
    StoredLength = sizeof(ULONG);
    RtlFillMemory(StoredData, sizeof(ULONG), 0x41);
}
