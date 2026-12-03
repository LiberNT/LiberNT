/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Locate the configured or default kernel diagnostic log
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

static
NTSTATUS
KmtGetDefaultBootLogName(
    _Out_ PUNICODE_STRING Name,
    _In_ BOOLEAN BootVolume,
    _In_ ULONG Tag)
{
    UNICODE_STRING SystemRoot = RTL_CONSTANT_STRING(L"\\SystemRoot");
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Target;
    HANDLE Link;
    NTSTATUS Status;
    USHORT Index;

    if (!BootVolume)
    {
        UNICODE_STRING Default = RTL_CONSTANT_STRING(L"\\SystemRoot\\Logs\\lastboot.log");

        Name->Length = Default.Length;
        Name->MaximumLength = Default.MaximumLength;
        Name->Buffer = ExAllocatePoolWithTag(PagedPool, Name->MaximumLength, Tag);
        if (Name->Buffer == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        RtlCopyMemory(Name->Buffer, Default.Buffer, Name->MaximumLength);
        return STATUS_SUCCESS;
    }

    InitializeObjectAttributes(&ObjectAttributes, &SystemRoot,
                               OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return Status;

    Name->MaximumLength = 512 * sizeof(WCHAR);
    Name->Length = 0;
    Name->Buffer = ExAllocatePoolWithTag(PagedPool, Name->MaximumLength, Tag);
    if (Name->Buffer == NULL)
    {
        ZwClose(Link);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Target = *Name;
    Target.MaximumLength -= 32 * sizeof(WCHAR);
    Status = ZwQuerySymbolicLinkObject(Link, &Target, NULL);
    ZwClose(Link);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Name->Buffer, Tag);
        return Status;
    }

    for (Index = Target.Length / sizeof(WCHAR); Index > 0; Index--)
    {
        if (Target.Buffer[Index - 1] == L'\\') break;
    }

    Name->Length = Index * sizeof(WCHAR);
    return RtlAppendUnicodeToString(Name, L"lastboot.log");
}

static
NTSTATUS
KmtGetConfiguredBootLogName(
    _Out_ PUNICODE_STRING Name,
    _Out_ PBOOLEAN LiveBoot,
    _In_ ULONG Tag)
{
    static const WCHAR Option[] = L"DEBUGPORT=FILE:";
    static const WCHAR LiveOption[] = L"MININT";
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control");
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"SystemStartOptions");
    ULONG OptionLength = RTL_NUMBER_OF(Option) - 1;
    ULONG LiveLength = RTL_NUMBER_OF(LiveOption) - 1;
    PKEY_VALUE_PARTIAL_INFORMATION Value;
    OBJECT_ATTRIBUTES ObjectAttributes;
    PCWSTR Options, Path;
    ULONG Size, Count, Index, Length;
    HANDLE Key;
    NTSTATUS Status;

    *LiveBoot = FALSE;
    InitializeObjectAttributes(&ObjectAttributes, &KeyName,
                               OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return Status;

    Size = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + 1024 * sizeof(WCHAR);
    Value = ExAllocatePoolWithTag(PagedPool, Size, Tag);
    if (Value == NULL)
    {
        ZwClose(Key);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Value, Size, &Size);
    ZwClose(Key);
    if (NT_SUCCESS(Status) && Value->Type != REG_SZ) Status = STATUS_OBJECT_TYPE_MISMATCH;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Value, Tag);
        return Status;
    }

    Options = (PCWSTR)Value->Data;
    Count = Value->DataLength / sizeof(WCHAR);
    for (Index = 0; Index + LiveLength <= Count; Index++)
    {
        if (Index != 0 && Options[Index - 1] != L' ' && Options[Index - 1] != L'/') continue;
        if (_wcsnicmp(&Options[Index], LiveOption, LiveLength) != 0) continue;
        *LiveBoot = TRUE;
        break;
    }

    Status = STATUS_NOT_FOUND;
    for (Index = 0; Index + OptionLength <= Count; Index++)
    {
        if (Index != 0 && Options[Index - 1] != L' ' && Options[Index - 1] != L'/') continue;
        if (_wcsnicmp(&Options[Index], Option, OptionLength) != 0) continue;

        Path = &Options[Index + OptionLength];
        for (Length = 0; Index + OptionLength + Length < Count; Length++)
        {
            if (Path[Length] == UNICODE_NULL || Path[Length] == L' ' || Path[Length] == L',' || Path[Length] == L'\t')
                break;
        }

        if (Length == 0 || (Length >= 4 && _wcsnicmp(Path, L"GPT{", 4) == 0))
        {
            Status = STATUS_NOT_SUPPORTED;
            break;
        }

        Name->Length = (USHORT)(Length * sizeof(WCHAR));
        Name->MaximumLength = Name->Length + sizeof(WCHAR);
        Name->Buffer = ExAllocatePoolWithTag(PagedPool, Name->MaximumLength, Tag);
        if (Name->Buffer == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }

        RtlCopyMemory(Name->Buffer, Path, Name->Length);
        Name->Buffer[Length] = UNICODE_NULL;
        Status = STATUS_SUCCESS;
        break;
    }

    ExFreePoolWithTag(Value, Tag);
    return Status;
}
