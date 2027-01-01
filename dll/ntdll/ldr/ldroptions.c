/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Options for an image in the Image File Execution Options key
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

#define LDRP_OPTIONS_ACCESS (KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS)
#define LDRP_VERIFIER_FLAGS (FLG_APPLICATION_VERIFIER | FLG_HEAP_PAGE_ALLOCS)

extern ULONG RtlpDisableHeapLookaside;

/* Opened once and kept until the process ends */
static HANDLE LdrpOptionsRootKey;

static
NTSTATUS
LdrpOpenOptionsRootKey(
    _Out_ PHANDLE RootKey)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options");
    OBJECT_ATTRIBUTES ObjectAttributes = RTL_CONSTANT_OBJECT_ATTRIBUTES(&Name, OBJ_CASE_INSENSITIVE);
    HANDLE Key, Other;
    NTSTATUS Status;

    *RootKey = LdrpOptionsRootKey;
    if (*RootKey != NULL)
        return STATUS_SUCCESS;

    Status = NtOpenKey(&Key, LDRP_OPTIONS_ACCESS, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return Status;
    Other = InterlockedCompareExchangePointer(&LdrpOptionsRootKey, Key, NULL);
    if (Other != NULL)
        NtClose(Key);
    *RootKey = Other != NULL ? Other : Key;
    return STATUS_SUCCESS;
}

/* The key has the name of the file without its path. Both kinds of processes share it, so Wow64 changes nothing. */
/* TODO: UseFilter and FilterFullPath, which choose a key by the full path of the image */
NTSTATUS
NTAPI
LdrOpenImageFileOptionsKey(
    _In_ PUNICODE_STRING SubKey,
    _In_ BOOLEAN Wow64,
    _Out_ PHANDLE NewKeyHandle)
{
    USHORT Start = SubKey->Length / sizeof(WCHAR);
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;
    HANDLE RootKey;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Wow64);

    *NewKeyHandle = NULL;
    Status = LdrpOpenOptionsRootKey(&RootKey);
    if (!NT_SUCCESS(Status))
        return Status;

    while (Start > 0 && SubKey->Buffer[Start - 1] != L'\\')
        Start--;
    Name.Buffer = SubKey->Buffer + Start;
    Name.Length = SubKey->Length - Start * sizeof(WCHAR);
    Name.MaximumLength = Name.Length;
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, RootKey, NULL);
    return NtOpenKey(NewKeyHandle, LDRP_OPTIONS_ACCESS, &ObjectAttributes);
}

/* Copies a value whose size the caller has to know when the buffer is too small */
static
NTSTATUS
LdrpCopyOptionData(
    _In_ const KEY_VALUE_PARTIAL_INFORMATION *Value,
    _Out_writes_bytes_opt_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize)
{
    if (Buffer == NULL || Value->DataLength > BufferSize)
        return STATUS_BUFFER_OVERFLOW;
    RtlCopyMemory(Buffer, Value->Data, Value->DataLength);
    return STATUS_SUCCESS;
}

static
NTSTATUS
LdrpCopyOptionNumber(
    _In_ const KEY_VALUE_PARTIAL_INFORMATION *Value,
    _In_ ULONG NumberSize,
    _Out_writes_bytes_opt_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize)
{
    if (BufferSize != NumberSize || Value->DataLength != NumberSize)
        return STATUS_INFO_LENGTH_MISMATCH;
    return LdrpCopyOptionData(Value, Buffer, BufferSize);
}

static
NTSTATUS
LdrpParseOptionNumber(
    _In_ const KEY_VALUE_PARTIAL_INFORMATION *Value,
    _Out_writes_bytes_opt_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize)
{
    UNICODE_STRING Text;

    if (BufferSize != sizeof(ULONG))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Buffer == NULL)
        return STATUS_BUFFER_OVERFLOW;
    if ((ULONG_PTR)Buffer % sizeof(ULONG) != 0)
        return STATUS_DATATYPE_MISALIGNMENT;

    *(PULONG)Buffer = 0;
    if (Value->DataLength == 0 || Value->DataLength % sizeof(WCHAR) != 0)
        return STATUS_INVALID_PARAMETER;
    Text.Buffer = (PWSTR)Value->Data;
    Text.Length = (USHORT)min(Value->DataLength, UNICODE_STRING_MAX_BYTES);
    Text.MaximumLength = Text.Length;
    return RtlUnicodeStringToInteger(&Text, 0, Buffer);
}

static
NTSTATUS
LdrpConvertOption(
    _In_ const KEY_VALUE_PARTIAL_INFORMATION *Value,
    _In_ ULONG Type,
    _Out_writes_bytes_opt_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize,
    _Out_ PULONG Length)
{
    *Length = Value->DataLength;
    if (Type == REG_NONE)
        return LdrpCopyOptionData(Value, Buffer, BufferSize);
    if (Value->Type == REG_SZ && Type == REG_DWORD)
    {
        *Length = sizeof(ULONG);
        return LdrpParseOptionNumber(Value, Buffer, BufferSize);
    }
    if (Value->Type == REG_SZ)
        return LdrpCopyOptionData(Value, Buffer, BufferSize);
    if (Value->Type != Type)
        return STATUS_OBJECT_TYPE_MISMATCH;

    switch (Type)
    {
        case REG_BINARY:
        case REG_MULTI_SZ:
            return LdrpCopyOptionData(Value, Buffer, BufferSize);
        case REG_DWORD:
            return LdrpCopyOptionNumber(Value, sizeof(ULONG), Buffer, BufferSize);
        case REG_QWORD:
            return LdrpCopyOptionNumber(Value, sizeof(ULONGLONG), Buffer, BufferSize);
        default:
            return STATUS_OBJECT_TYPE_MISMATCH;
    }
}

NTSTATUS
NTAPI
LdrQueryImageFileKeyOption(
    _In_ HANDLE KeyHandle,
    _In_ PCWSTR ValueName,
    _In_ ULONG Type,
    _Out_ PVOID Buffer,
    _In_ ULONG BufferSize,
    _Out_opt_ PULONG ReturnedLength)
{
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Information;
        UCHAR Bytes[256];
    } Local;
    PKEY_VALUE_PARTIAL_INFORMATION Value = &Local.Information;
    ULONG Size = sizeof(Local), Needed = 0, Length;
    UNICODE_STRING Name;
    NTSTATUS Status;

    Status = RtlInitUnicodeStringEx(&Name, ValueName);
    if (!NT_SUCCESS(Status))
        return Status;

    /* The value can grow between two queries */
    for (;;)
    {
        Status = NtQueryValueKey(KeyHandle, &Name, KeyValuePartialInformation, Value, Size, &Needed);
        if ((Status != STATUS_BUFFER_OVERFLOW && Status != STATUS_BUFFER_TOO_SMALL) || Needed <= Size)
            break;
        if (Value != &Local.Information)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Value);
        Size = Needed;
        Value = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (Value == NULL)
            return STATUS_NO_MEMORY;
    }

    if (NT_SUCCESS(Status))
    {
        Status = LdrpConvertOption(Value, Type, Buffer, BufferSize, &Length);
        if (ReturnedLength != NULL && (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW))
            *ReturnedLength = Length;
    }
    if (Value != &Local.Information)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Value);
    return Status;
}

/* Without a name the value is one of the options for all images */
NTSTATUS
NTAPI
LdrQueryImageFileExecutionOptionsEx(
    _In_ PUNICODE_STRING SubKey,
    _In_ PCWSTR ValueName,
    _In_ ULONG Type,
    _Out_ PVOID Buffer,
    _In_ ULONG BufferSize,
    _Out_opt_ PULONG ReturnedLength,
    _In_ BOOLEAN Wow64)
{
    HANDLE Key;
    NTSTATUS Status;

    Status = SubKey != NULL ? LdrOpenImageFileOptionsKey(SubKey, Wow64, &Key) : LdrpOpenOptionsRootKey(&Key);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = LdrQueryImageFileKeyOption(Key, ValueName, Type, Buffer, BufferSize, ReturnedLength);
    if (SubKey != NULL)
        NtClose(Key);
    return Status;
}

NTSTATUS
NTAPI
LdrQueryImageFileExecutionOptions(
    _In_ PUNICODE_STRING SubKey,
    _In_ PCWSTR ValueName,
    _In_ ULONG Type,
    _Out_ PVOID Buffer,
    _In_ ULONG BufferSize,
    _Out_opt_ PULONG ReturnedLength)
{
    return LdrQueryImageFileExecutionOptionsEx(SubKey, ValueName, Type, Buffer, BufferSize, ReturnedLength, FALSE);
}

static
VOID
LdrpReadNumberOption(
    _In_ HANDLE Key,
    _In_z_ PCWSTR Name,
    _Inout_ PULONG Number)
{
    ULONG Value;

    if (NT_SUCCESS(LdrQueryImageFileKeyOption(Key, Name, REG_DWORD, &Value, sizeof(Value), NULL)))
        *Number = Value;
}

/* TODO: ExecuteOptions, ShutdownFlags, UseLargePages, MaxLoaderThreads, TracingFlags and CFGOptions */
static
VOID
LdrpReadExecutionOptions(
    _In_ HANDLE Key,
    _Inout_ PPEB Peb)
{
    ULONG StackCommit = 0;

    LdrpReadNumberOption(Key, L"DisableHeapLookaside", &RtlpDisableHeapLookaside);
    LdrpReadNumberOption(Key, L"MinimumStackCommitInBytes", &StackCommit);
    if (Peb->MinimumStackCommit < StackCommit)
        Peb->MinimumStackCommit = StackCommit;
    LdrpReadNumberOption(Key, L"GlobalFlag", &Peb->NtGlobalFlag);
}

/* OptionsKey is NULL when the image has no options; the caller closes it */
/* TODO: heap checks for a debugged process without options, unless _NO_DEBUG_HEAP is set */
NTSTATUS
LdrpInitializeExecutionOptions(
    _In_ PUNICODE_STRING ImagePathName,
    _In_ PPEB Peb,
    _Out_ PHANDLE OptionsKey)
{
    HANDLE Key = NULL;
    NTSTATUS Status;

    *OptionsKey = NULL;
    if (!(Peb->ProcessParameters->Flags & RTL_USER_PROCESS_PARAMETERS_IMAGE_KEY_MISSING) &&
        !NT_SUCCESS(LdrOpenImageFileOptionsKey(ImagePathName, FALSE, &Key)))
    {
        Key = NULL;
    }
    if (Key != NULL)
        LdrpReadExecutionOptions(Key, Peb);

    if (Peb->NtGlobalFlag & LDRP_VERIFIER_FLAGS)
    {
        Status = LdrpInitializeApplicationVerifierPackage(Key, Peb, Key == NULL, FALSE);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("LDR: The verifier package failed to start, status 0x%08lx\n", Status);
            if (Key != NULL)
                NtClose(Key);
            return Status;
        }
    }

    *OptionsKey = Key;
    return STATUS_SUCCESS;
}
