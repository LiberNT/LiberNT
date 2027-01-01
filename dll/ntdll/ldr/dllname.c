/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Module names of any length, their full paths and their native names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrname.h>

#define NDEBUG
#include <debug.h>

#define LDRP_NAME_GRANULARITY 64
#define LDRP_MAX_NAME_LENGTH  (UNICODE_STRING_MAX_BYTES - sizeof(UNICODE_NULL))

VOID
LdrpInitializeNameBuffer(
    _Out_ PLDRP_NAME_BUFFER Buffer)
{
    RtlInitEmptyUnicodeString(&Buffer->Name, Buffer->Inline, sizeof(Buffer->Inline));
    Buffer->Inline[0] = UNICODE_NULL;
}

VOID
LdrpFreeNameBuffer(
    _Inout_ PLDRP_NAME_BUFFER Buffer)
{
    if (Buffer->Name.Buffer != Buffer->Inline)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer->Name.Buffer);
    LdrpInitializeNameBuffer(Buffer);
}

/* Makes room for a name of this length and keeps the name that is there */
NTSTATUS
LdrpReserveName(
    _Inout_ PLDRP_NAME_BUFFER Buffer,
    _In_ SIZE_T Length)
{
    SIZE_T Size;
    PWSTR Larger;

    if (Length > LDRP_MAX_NAME_LENGTH)
        return STATUS_NAME_TOO_LONG;
    if (Length + sizeof(UNICODE_NULL) <= Buffer->Name.MaximumLength)
        return STATUS_SUCCESS;

    Size = min(ALIGN_UP_BY(Length + sizeof(UNICODE_NULL), LDRP_NAME_GRANULARITY), UNICODE_STRING_MAX_BYTES);
    Larger = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    if (Larger == NULL)
        return STATUS_NO_MEMORY;

    RtlCopyMemory(Larger, Buffer->Name.Buffer, Buffer->Name.Length);
    Larger[Buffer->Name.Length / sizeof(WCHAR)] = UNICODE_NULL;
    if (Buffer->Name.Buffer != Buffer->Inline)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer->Name.Buffer);
    Buffer->Name.Buffer = Larger;
    Buffer->Name.MaximumLength = (USHORT)Size;
    return STATUS_SUCCESS;
}

NTSTATUS
LdrpAppendName(
    _Inout_ PLDRP_NAME_BUFFER Buffer,
    _In_reads_bytes_(Length) PCWSTR Text,
    _In_ SIZE_T Length)
{
    NTSTATUS Status;

    if (Length > LDRP_MAX_NAME_LENGTH)
        return STATUS_NAME_TOO_LONG;
    Status = LdrpReserveName(Buffer, Buffer->Name.Length + Length);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlCopyMemory((PUCHAR)Buffer->Name.Buffer + Buffer->Name.Length, Text, Length);
    Buffer->Name.Length += (USHORT)Length;
    Buffer->Name.Buffer[Buffer->Name.Length / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

/* The space a path needs is known before its "." and ".." are taken out, so it can be more than the result has */
NTSTATUS
LdrpGetFullDllPath(
    _In_z_ PCWSTR Path,
    _Inout_ PLDRP_NAME_BUFFER FullPath)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Length, Space;

    FullPath->Name.Length = 0;
    do
    {
        Space = FullPath->Name.MaximumLength - sizeof(UNICODE_NULL);
        FullPath->Name.Buffer[Space / sizeof(WCHAR)] = UNICODE_NULL;
        Length = RtlGetFullPathName_U(Path, Space, FullPath->Name.Buffer, NULL);
        if (Length == 0)
            Status = STATUS_NAME_TOO_LONG;
        else if (Length > Space)
            Status = LdrpReserveName(FullPath, Length);
    } while (NT_SUCCESS(Status) && Length > Space);

    if (NT_SUCCESS(Status))
        FullPath->Name.Length = (USHORT)Length;
    FullPath->Name.Buffer[FullPath->Name.Length / sizeof(WCHAR)] = UNICODE_NULL;
    return Status;
}

/* Takes a full path as it is, so the length of the path has no other limit than that of a string */
NTSTATUS
LdrpGetNativeName(
    _In_ PCUNICODE_STRING FullPath,
    _Inout_ PLDRP_NAME_BUFFER NativeName)
{
    static const UNICODE_STRING Devices = RTL_CONSTANT_STRING(L"\\??\\"), Shares = RTL_CONSTANT_STRING(L"\\??\\UNC\\");
    PCUNICODE_STRING Prefix = &Devices;
    PCWSTR Text = FullPath->Buffer;
    ULONG Length = FullPath->Length / sizeof(WCHAR), Skip = 0;
    NTSTATUS Status;

    if (Length >= 4 && Text[0] == L'\\' && (Text[1] == L'\\' || Text[1] == L'?') && (Text[2] == L'?' || Text[2] == L'.') &&
        Text[3] == L'\\')
    {
        Skip = 4;
    }
    else if (Length >= 2 && Text[0] == L'\\' && Text[1] == L'\\')
    {
        Prefix = &Shares;
        Skip = 2;
    }

    NativeName->Name.Length = 0;
    Status = LdrpAppendName(NativeName, Prefix->Buffer, Prefix->Length);
    if (NT_SUCCESS(Status))
        Status = LdrpAppendName(NativeName, Text + Skip, (Length - Skip) * sizeof(WCHAR));
    return Status;
}

NTSTATUS
LdrpQueryDllFile(
    _In_ PCUNICODE_STRING FullPath)
{
    FILE_BASIC_INFORMATION Information;
    OBJECT_ATTRIBUTES ObjectAttributes;
    LDRP_NAME_BUFFER NativeName;
    NTSTATUS Status;

    LdrpInitializeNameBuffer(&NativeName);
    Status = LdrpGetNativeName(FullPath, &NativeName);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&ObjectAttributes, &NativeName.Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtQueryAttributesFile(&ObjectAttributes, &Information);
    }
    LdrpFreeNameBuffer(&NativeName);
    return Status;
}
