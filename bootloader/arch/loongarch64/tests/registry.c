/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Verify the native process reads Winload's SYSTEM hive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define NTOS_MODE_USER
#include <windef.h>
#include <winreg.h>
#include <ndk/cmfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <string.h>

typedef union _REG_VALUE_BUFFER
{
    KEY_VALUE_BASIC_INFORMATION Basic;
    KEY_VALUE_PARTIAL_INFORMATION Partial;
    KEY_VALUE_PARTIAL_INFORMATION_ALIGN64 Aligned;
    KEY_VALUE_FULL_INFORMATION Full;
    ULONG64 Storage[32];
} REG_VALUE_BUFFER;

static NTSTATUS
CheckCodePage(HANDLE Key)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"acp");
    UNICODE_STRING Missing = RTL_CONSTANT_STRING(L"LiberNTMissingValue");
    const WCHAR Expected[] = L"1252";
    const ULONG Header = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);
    const ULONG Bytes = Header + sizeof(Expected);
    REG_VALUE_BUFFER Value;
    ULONG Needed, Size;
    NTSTATUS Status;

    if (NtQueryValueKey(Key, &Missing, KeyValuePartialInformation, &Value, sizeof(Value), &Needed) !=
        STATUS_OBJECT_NAME_NOT_FOUND)
    {
        return STATUS_OBJECT_NAME_COLLISION;
    }
    memset(&Value, 0x55, sizeof(Value));
    Status = NtQueryValueKey(Key, &Name, KeyValuePartialInformation, NULL, 0, &Needed);
    if (Status != STATUS_BUFFER_TOO_SMALL || Needed != Bytes)
        return STATUS_INFO_LENGTH_MISMATCH;
    for (Size = 0; Size <= Bytes; ++Size)
    {
        NTSTATUS ExpectedStatus = Size < Header ? STATUS_BUFFER_TOO_SMALL :
                                  Size < Bytes ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
        ULONG Written = Size < Header ? 0 : Size;

        Status = NtQueryValueKey(Key, &Name, KeyValuePartialInformation, &Value, Size, &Needed);
        if (Status != ExpectedStatus || Needed != Bytes || ((PUCHAR)&Value)[Written] != 0x55)
            return STATUS_INVALID_BUFFER_SIZE;
        if (Written && (Value.Partial.Type != REG_SZ || Value.Partial.DataLength != sizeof(Expected) ||
                        memcmp(Value.Partial.Data, Expected, Written - Header) != 0))
        {
            return STATUS_DATA_ERROR;
        }
    }

    Status = NtQueryValueKey(Key, &Name, KeyValuePartialInformationAlign64, &Value, sizeof(Value), &Needed);
    if (!NT_SUCCESS(Status) || Needed != FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION_ALIGN64, Data) + sizeof(Expected) ||
        Value.Aligned.Type != REG_SZ || Value.Aligned.DataLength != sizeof(Expected) ||
        memcmp(Value.Aligned.Data, Expected, sizeof(Expected)) != 0)
    {
        return STATUS_DATATYPE_MISALIGNMENT;
    }
    Status = NtQueryValueKey(Key, &Name, KeyValueFullInformationAlign64, &Value, sizeof(Value), &Needed);
    if (!NT_SUCCESS(Status) || Needed > sizeof(Value) || Value.Full.Type != REG_SZ ||
        Value.Full.NameLength != Name.Length || memcmp(Value.Full.Name, L"ACP", Name.Length) != 0 ||
        (Value.Full.DataOffset & 7) || Value.Full.DataLength != sizeof(Expected) ||
        Value.Full.DataOffset != Needed - sizeof(Expected) ||
        memcmp((PUCHAR)&Value + Value.Full.DataOffset, Expected, sizeof(Expected)) != 0)
    {
        return STATUS_REGISTRY_CORRUPT;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
CheckSelectValues(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\Select");
    OBJECT_ATTRIBUTES Attributes;
    REG_VALUE_BUFFER Value;
    HANDLE Key;
    ULONG Index, Needed;
    BOOLEAN Found = FALSE;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;
    for (Index = 0;; ++Index)
    {
        Status = NtEnumerateValueKey(Key, Index, KeyValueBasicInformation, &Value, sizeof(Value), &Needed);
        if (Status == STATUS_NO_MORE_ENTRIES)
        {
            Status = Found ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
            break;
        }
        if (!NT_SUCCESS(Status))
            break;
        if (Needed != FIELD_OFFSET(KEY_VALUE_BASIC_INFORMATION, Name) + Value.Basic.NameLength ||
            Needed > sizeof(Value))
        {
            Status = STATUS_INFO_LENGTH_MISMATCH;
            break;
        }
        if (Value.Basic.NameLength == sizeof(L"Current") - sizeof(WCHAR) &&
            memcmp(Value.Basic.Name, L"Current", Value.Basic.NameLength) == 0)
        {
            Found = Value.Basic.Type == REG_DWORD;
        }
    }
    if (!NT_SUCCESS(NtClose(Key)) || NtClose(Key) != STATUS_INVALID_HANDLE)
        return STATUS_INVALID_HANDLE;
    return Status;
}

NTSTATUS
CheckBootRegistry(VOID)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage");
    UNICODE_STRING Expected = RTL_CONSTANT_STRING(L"437");
    WCHAR Text[16];
    UNICODE_STRING Page = {0, sizeof(Text), Text};
    RTL_QUERY_REGISTRY_TABLE Query[3] = {0};
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key = NULL;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (NtOpenKey(&Key, KEY_SET_VALUE, &Attributes) != STATUS_ACCESS_DENIED || Key ||
        NtOpenKey((PHANDLE)0x1000, KEY_READ, &Attributes) != STATUS_ACCESS_VIOLATION)
    {
        return STATUS_ACCESS_DENIED;
    }
    Status = NtOpenKey(&Key, KEY_READ, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = CheckCodePage(Key);
    if (!NT_SUCCESS(NtClose(Key)))
        return STATUS_HANDLE_NOT_CLOSABLE;
    if (!NT_SUCCESS(Status))
        return Status;
    Status = CheckSelectValues();
    if (!NT_SUCCESS(Status))
        return Status;

    Query[0].Name = L"CodePage";
    Query[0].Flags = RTL_QUERY_REGISTRY_SUBKEY;
    Query[1].Name = L"OEMCP";
    Query[1].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_REQUIRED;
    Query[1].EntryContext = &Page;
    Status = RtlQueryRegistryValues(RTL_REGISTRY_CONTROL, L"Nls", Query, NULL, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    return RtlEqualUnicodeString(&Page, &Expected, FALSE) && !Text[Page.Length / sizeof(WCHAR)] ?
           STATUS_SUCCESS : STATUS_DATA_ERROR;
}
