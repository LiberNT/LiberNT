/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registry keys by well-known root, current user and unnamed values
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <ndk/cmfuncs.h>

#define NDEBUG
#include <debug.h>

#define TAG_REGISTRY_PATH 'pRtR'
#define SID_TEXT_MAX_CHARS (sizeof("S-1-0x112233445566") + SID_MAX_SUB_AUTHORITIES * 11)

static const UNICODE_STRING RegistryUserPrefix = RTL_CONSTANT_STRING(L"\\REGISTRY\\USER\\");

static
ULONG
RtlpRegistryAttributes(VOID)
{
    return OBJ_CASE_INSENSITIVE | (RtlpGetMode() == KernelMode ? OBJ_KERNEL_HANDLE : 0);
}

static
NTSTATUS
RtlpOpenEffectiveToken(
    _Out_ PHANDLE Token)
{
    ULONG Attributes = RtlpGetMode() == KernelMode ? OBJ_KERNEL_HANDLE : 0;
    NTSTATUS Status;

    Status = ZwOpenThreadTokenEx(NtCurrentThread(), TOKEN_QUERY, TRUE, Attributes, Token);
    if (Status == STATUS_NO_TOKEN)
        Status = ZwOpenProcessTokenEx(NtCurrentProcess(), TOKEN_QUERY, Attributes, Token);
    return Status;
}

NTSTATUS
NTAPI
RtlFormatCurrentUserKeyPath(
    _Out_ PUNICODE_STRING KeyPath)
{
    union
    {
        TOKEN_USER User;
        UCHAR Bytes[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    } Info;
    UNICODE_STRING SidText;
    HANDLE Token;
    NTSTATUS Status;
    ULONG Length;

    Status = RtlpOpenEffectiveToken(&Token);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwQueryInformationToken(Token, TokenUser, &Info, sizeof(Info), &Length);
    ZwClose(Token);
    if (!NT_SUCCESS(Status))
        return Status;

    KeyPath->Length = 0;
    KeyPath->MaximumLength = RegistryUserPrefix.Length + SID_TEXT_MAX_CHARS * sizeof(WCHAR);
    KeyPath->Buffer = RtlpAllocateStringMemory(KeyPath->MaximumLength, TAG_USTR);
    if (KeyPath->Buffer == NULL)
        return STATUS_NO_MEMORY;

    Status = RtlAppendUnicodeStringToString(KeyPath, &RegistryUserPrefix);
    ASSERT(NT_SUCCESS(Status));

    SidText.Length = 0;
    SidText.MaximumLength = KeyPath->MaximumLength - KeyPath->Length;
    SidText.Buffer = KeyPath->Buffer + KeyPath->Length / sizeof(WCHAR);
    Status = RtlConvertSidToUnicodeString(&SidText, Info.User.User.Sid, FALSE);
    if (!NT_SUCCESS(Status))
    {
        RtlFreeUnicodeString(KeyPath);
        return Status;
    }

    KeyPath->Length += SidText.Length;
    ASSERT(KeyPath->Length < KeyPath->MaximumLength);
    KeyPath->Buffer[KeyPath->Length / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlOpenCurrentUser(
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE KeyHandle)
{
    UNICODE_STRING Path, Default = RTL_CONSTANT_STRING(L"\\REGISTRY\\USER\\.DEFAULT");
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    Status = RtlFormatCurrentUserKeyPath(&Path);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&Attributes, &Path, RtlpRegistryAttributes(), NULL, NULL);
        Status = ZwOpenKey(KeyHandle, DesiredAccess, &Attributes);
        RtlFreeUnicodeString(&Path);
        if (NT_SUCCESS(Status))
            return Status;
    }

    InitializeObjectAttributes(&Attributes, &Default, RtlpRegistryAttributes(), NULL, NULL);
    return ZwOpenKey(KeyHandle, DesiredAccess, &Attributes);
}

NTSTATUS
NTAPI
RtlpBuildRegistryPath(
    _In_ ULONG RelativeTo,
    _In_opt_ PCWSTR Path,
    _Out_ PUNICODE_STRING FullPath)
{
    static const UNICODE_STRING Roots[RTL_REGISTRY_MAXIMUM] =
    {
        [RTL_REGISTRY_SERVICES] = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services"),
        [RTL_REGISTRY_CONTROL] = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control"),
        [RTL_REGISTRY_WINDOWS_NT] =
            RTL_CONSTANT_STRING(L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion"),
        [RTL_REGISTRY_DEVICEMAP] = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\Hardware\\DeviceMap"),
    };
    ULONG Base = RelativeTo & ~(RTL_REGISTRY_OPTIONAL | RTL_REGISTRY_HANDLE);
    UNICODE_STRING Root = { 0 }, Relative = { 0 };
    NTSTATUS Status;
    SIZE_T Length;

    ASSERT(!(RelativeTo & RTL_REGISTRY_HANDLE));

    if (Base >= RTL_REGISTRY_MAXIMUM)
        return STATUS_INVALID_PARAMETER;

    if (Path != NULL)
    {
        Status = RtlInitUnicodeStringEx(&Relative, Path);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (Base == RTL_REGISTRY_USER)
    {
        Status = RtlFormatCurrentUserKeyPath(&Root);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    else
    {
        Root = Roots[Base];
    }

    Length = (SIZE_T)Root.Length + sizeof(WCHAR) + Relative.Length + sizeof(UNICODE_NULL);
    if (Length > UNICODE_STRING_MAX_BYTES)
    {
        Status = STATUS_NAME_TOO_LONG;
        goto Exit;
    }

    FullPath->Buffer = RtlpAllocateMemory(Length, TAG_REGISTRY_PATH);
    if (FullPath->Buffer == NULL)
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }

    FullPath->Length = 0;
    FullPath->MaximumLength = (USHORT)Length;
    RtlAppendUnicodeStringToString(FullPath, &Root);
    if (Relative.Length != 0)
    {
        if (Root.Length != 0 && Relative.Buffer[0] != OBJ_NAME_PATH_SEPARATOR)
            RtlAppendUnicodeToString(FullPath, L"\\");
        RtlAppendUnicodeStringToString(FullPath, &Relative);
    }
    ASSERT(FullPath->Length == Root.Length + Relative.Length ||
           FullPath->Length == Root.Length + sizeof(WCHAR) + Relative.Length);
    Status = STATUS_SUCCESS;

Exit:
    if (Base == RTL_REGISTRY_USER)
        RtlFreeUnicodeString(&Root);
    return Status;
}

VOID
NTAPI
RtlpFreeRegistryPath(
    _Inout_ PUNICODE_STRING FullPath)
{
    RtlpFreeMemory(FullPath->Buffer, TAG_REGISTRY_PATH);
    RtlInitEmptyUnicodeString(FullPath, NULL, 0);
}

static
NTSTATUS
RtlpOpenRegistryKey(
    _In_ ULONG RelativeTo,
    _In_opt_ PCWSTR Path,
    _In_ ACCESS_MASK Access,
    _In_ BOOLEAN Create,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING FullPath;
    NTSTATUS Status;

    if (RelativeTo & RTL_REGISTRY_HANDLE)
    {
        *Key = (HANDLE)Path;
        return STATUS_SUCCESS;
    }

    Status = RtlpBuildRegistryPath(RelativeTo, Path, &FullPath);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&Attributes, &FullPath, RtlpRegistryAttributes(), NULL, NULL);
    if (Create)
        Status = ZwCreateKey(Key, Access, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    else
        Status = ZwOpenKey(Key, Access, &Attributes);
    RtlpFreeRegistryPath(&FullPath);
    return Status;
}

static
VOID
RtlpCloseRegistryKey(
    _In_ ULONG RelativeTo,
    _In_ HANDLE Key)
{
    if (!(RelativeTo & RTL_REGISTRY_HANDLE))
        ZwClose(Key);
}

NTSTATUS
NTAPI
RtlCheckRegistryKey(
    _In_ ULONG RelativeTo,
    _In_ PWSTR Path)
{
    HANDLE Key;
    NTSTATUS Status;

    Status = RtlpOpenRegistryKey(RelativeTo, Path, KEY_READ, FALSE, &Key);
    if (NT_SUCCESS(Status))
        RtlpCloseRegistryKey(RelativeTo, Key);
    return Status;
}

NTSTATUS
NTAPI
RtlCreateRegistryKey(
    _In_ ULONG RelativeTo,
    _In_ PWSTR Path)
{
    HANDLE Key;
    NTSTATUS Status;

    Status = RtlpOpenRegistryKey(RelativeTo, Path, KEY_READ | KEY_WRITE, TRUE, &Key);
    if (NT_SUCCESS(Status))
        RtlpCloseRegistryKey(RelativeTo, Key);
    return Status;
}

/* Writing a value creates its key, deleting one does not */
static
NTSTATUS
RtlpChangeRegistryValue(
    _In_ ULONG RelativeTo,
    _In_ PCWSTR Path,
    _In_z_ PCWSTR ValueName,
    _In_ BOOLEAN Write,
    _In_ ULONG Type,
    _In_reads_bytes_opt_(Length) PVOID Data,
    _In_ ULONG Length)
{
    UNICODE_STRING Name;
    HANDLE Key;
    NTSTATUS Status = RtlpOpenRegistryKey(RelativeTo, Path, KEY_SET_VALUE, Write, &Key);

    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(&Name, ValueName);
        Status = Write ? ZwSetValueKey(Key, &Name, 0, Type, Data, Length) : ZwDeleteValueKey(Key, &Name);
        RtlpCloseRegistryKey(RelativeTo, Key);
    }
    return Status;
}

NTSTATUS
NTAPI
RtlWriteRegistryValue(
    _In_ ULONG RelativeTo,
    _In_ PCWSTR Path,
    _In_z_ PCWSTR ValueName,
    _In_ ULONG ValueType,
    _In_reads_bytes_opt_(ValueLength) PVOID ValueData,
    _In_ ULONG ValueLength)
{
    return RtlpChangeRegistryValue(RelativeTo, Path, ValueName, TRUE, ValueType, ValueData, ValueLength);
}

NTSTATUS
NTAPI
RtlDeleteRegistryValue(
    _In_ ULONG RelativeTo,
    _In_ PCWSTR Path,
    _In_z_ PCWSTR ValueName)
{
    return RtlpChangeRegistryValue(RelativeTo, Path, ValueName, FALSE, REG_NONE, NULL, 0);
}

NTSTATUS
NTAPI
RtlCheckPortableOperatingSystem(
    _Out_ PBOOLEAN IsPortable)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"PortableOperatingSystem");
    struct
    {
        KEY_VALUE_PARTIAL_INFORMATION Header;
        ULONG Extra;
    } Info;
    HANDLE Key;
    ULONG Length, Value = 0;
    NTSTATUS Status;

    if (NT_SUCCESS(RtlCheckRegistryKey(RTL_REGISTRY_CONTROL, L"MiniNT")))
    {
        *IsPortable = FALSE;
        return STATUS_SUCCESS;
    }

    Status = RtlpOpenRegistryKey(RTL_REGISTRY_CONTROL, NULL, KEY_QUERY_VALUE, FALSE, &Key);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, &Info, sizeof(Info), &Length);
    ZwClose(Key);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
        return STATUS_NOT_FOUND;
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW)
        return Status;
    if (Info.Header.Type != REG_DWORD)
        return STATUS_OBJECT_TYPE_MISMATCH;

    RtlCopyMemory(&Value, Info.Header.Data, min(Info.Header.DataLength, sizeof(Value)));
    *IsPortable = Value != 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlSetPortableOperatingSystem(
    _In_ BOOLEAN IsPortable)
{
    ULONG Value = IsPortable != FALSE;

    return RtlWriteRegistryValue(RTL_REGISTRY_CONTROL,
                                 NULL,
                                 L"PortableOperatingSystem",
                                 REG_DWORD,
                                 &Value,
                                 sizeof(Value));
}

static
POBJECT_ATTRIBUTES
RtlpDropKeyAttributes(
    _Inout_opt_ POBJECT_ATTRIBUTES ObjectAttributes)
{
    if (ObjectAttributes)
        ObjectAttributes->Attributes &= ~(OBJ_PERMANENT | OBJ_EXCLUSIVE);
    return ObjectAttributes;
}

NTSTATUS
NTAPI
RtlpNtCreateKey(
    _Out_ HANDLE KeyHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ULONG TitleIndex,
    _In_ PUNICODE_STRING Class,
    _Out_ PULONG Disposition)
{
    UNREFERENCED_PARAMETER(Class);
    UNREFERENCED_PARAMETER(TitleIndex);

    return ZwCreateKey(KeyHandle, DesiredAccess, RtlpDropKeyAttributes(ObjectAttributes), 0, NULL, REG_OPTION_NON_VOLATILE,
                       Disposition);
}

NTSTATUS
NTAPI
RtlpNtOpenKey(
    _Out_ HANDLE KeyHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ULONG Unused)
{
    UNREFERENCED_PARAMETER(Unused);

    return ZwOpenKey(KeyHandle, DesiredAccess, RtlpDropKeyAttributes(ObjectAttributes));
}

NTSTATUS
NTAPI
RtlpNtMakeTemporaryKey(
    _In_ HANDLE KeyHandle)
{
    return ZwDeleteKey(KeyHandle);
}

NTSTATUS
NTAPI
RtlpNtEnumerateSubKey(
    _In_ HANDLE KeyHandle,
    _Inout_ PUNICODE_STRING SubKeyName,
    _In_ ULONG Index,
    _In_ ULONG Unused)
{
    PKEY_BASIC_INFORMATION Info;
    ULONG Length, Needed;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Unused);

    Length = FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + SubKeyName->MaximumLength;
    Info = RtlpAllocateMemory(Length, TAG_REGISTRY_PATH);
    if (Info == NULL)
        return STATUS_NO_MEMORY;

    Status = ZwEnumerateKey(KeyHandle,
                            Index,
                            KeyBasicInformation,
                            Info,
                            SubKeyName->MaximumLength != 0 ? Length : 0,
                            &Needed);
    if (NT_SUCCESS(Status))
    {
        ASSERT(Info->NameLength <= SubKeyName->MaximumLength);
        SubKeyName->Length = (USHORT)Info->NameLength;
        RtlCopyMemory(SubKeyName->Buffer, Info->Name, Info->NameLength);
    }
    else if (Status == STATUS_BUFFER_OVERFLOW)
    {
        SubKeyName->Length = (USHORT)Info->NameLength;
    }

    RtlpFreeMemory(Info, TAG_REGISTRY_PATH);
    return Status;
}

NTSTATUS
NTAPI
RtlpNtQueryValueKey(
    _In_ HANDLE KeyHandle,
    _Out_opt_ PULONG Type,
    _Out_opt_ PVOID Data,
    _Inout_opt_ PULONG DataLength,
    _In_ ULONG Unused)
{
    UNICODE_STRING Unnamed = { 0 };
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    ULONG Capacity = DataLength != NULL ? *DataLength : 0, Length, Needed;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Unused);

    if (Capacity > MAXULONG - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data))
        return STATUS_NO_MEMORY;

    Length = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Capacity;
    Info = RtlpAllocateMemory(Length, TAG_REGISTRY_PATH);
    if (Info == NULL)
        return STATUS_NO_MEMORY;

    Status = ZwQueryValueKey(KeyHandle, &Unnamed, KeyValuePartialInformation, Info, Length, &Needed);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
    {
        Info->Type = REG_NONE;
        Info->DataLength = 0;
        Status = STATUS_SUCCESS;
    }

    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW)
    {
        if (DataLength != NULL)
            *DataLength = Info->DataLength;
        if (Type != NULL)
            *Type = Info->Type;
    }
    if (NT_SUCCESS(Status) && Data != NULL)
    {
        ASSERT(Info->DataLength <= Capacity);
        RtlCopyMemory(Data, Info->Data, Info->DataLength);
    }

    RtlpFreeMemory(Info, TAG_REGISTRY_PATH);
    return Status;
}

NTSTATUS
NTAPI
RtlpNtSetValueKey(
    _In_ HANDLE KeyHandle,
    _In_ ULONG Type,
    _In_ PVOID Data,
    _In_ ULONG DataLength)
{
    UNICODE_STRING Unnamed = { 0 };

    return ZwSetValueKey(KeyHandle, &Unnamed, 0, Type, Data, DataLength);
}
