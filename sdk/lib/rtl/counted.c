/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counted string storage, assignment and concatenation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

NTSTATUS
NTAPI
RtlInitAnsiStringEx(PANSI_STRING String, PCSZ Text)
{
    SIZE_T Count;

    String->Buffer = (PCHAR)Text;
    String->Length = String->MaximumLength = 0;
    if (!Text)
        return STATUS_SUCCESS;
    Count = strlen(Text);
    if (Count >= MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    String->Length = (USHORT)Count;
    String->MaximumLength = (USHORT)(Count + 1);
    return STATUS_SUCCESS;
}

VOID
NTAPI
RtlInitAnsiString(PANSI_STRING String, PCSZ Text)
{
    if (!NT_SUCCESS(RtlInitAnsiStringEx(String, Text)))
    {
        String->Length = MAXUSHORT - 1;
        String->MaximumLength = MAXUSHORT;
    }
}

VOID
NTAPI
RtlInitString(PSTRING String, PCSTR Text)
{
    RtlInitAnsiString(String, Text);
}

NTSTATUS
NTAPI
RtlInitUnicodeStringEx(PUNICODE_STRING String, PCWSTR Text)
{
    SIZE_T Count;

    String->Buffer = (PWSTR)Text;
    String->Length = String->MaximumLength = 0;
    if (!Text)
        return STATUS_SUCCESS;
    Count = wcslen(Text);
    if (Count >= MAXUSHORT / sizeof(WCHAR))
        return STATUS_NAME_TOO_LONG;
    String->Length = (USHORT)(Count * sizeof(WCHAR));
    String->MaximumLength = String->Length + sizeof(WCHAR);
    return STATUS_SUCCESS;
}

VOID
NTAPI
RtlInitUnicodeString(PUNICODE_STRING String, PCWSTR Text)
{
    if (!NT_SUCCESS(RtlInitUnicodeStringEx(String, Text)))
    {
        String->MaximumLength = MAXUSHORT - 1;
        String->Length = String->MaximumLength - sizeof(WCHAR);
    }
}

NTSTATUS
NTAPI
RtlValidateUnicodeString(ULONG Flags, PCUNICODE_STRING String)
{
    if (Flags)
        return STATUS_INVALID_PARAMETER;
    if (!String)
        return STATUS_SUCCESS;
    if ((String->Length | String->MaximumLength) & 1 ||
        String->Length > String->MaximumLength ||
        (String->MaximumLength && !String->Buffer))
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlDuplicateUnicodeString(ULONG Flags, PCUNICODE_STRING Source, PUNICODE_STRING Destination)
{
    UNICODE_STRING Copy = {0};
    ULONG Bytes;

    if (!Source || !Destination || (Flags != 0 && Flags != 1 && Flags != 3) ||
        !NT_SUCCESS(RtlValidateUnicodeString(0, Source)))
        return STATUS_INVALID_PARAMETER;

    if (Source->Length || (Flags & RTL_DUPLICATE_UNICODE_STRING_ALLOCATE_NULL_STRING))
    {
        Bytes = Source->Length;
        if (Flags & RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE)
            Bytes += sizeof(WCHAR);
        if (Bytes > MAXUSHORT)
            return STATUS_NAME_TOO_LONG;
        Copy.Buffer = RtlpAllocateStringMemory(Bytes, TAG_USTR);
        if (!Copy.Buffer)
            return STATUS_NO_MEMORY;
        Copy.MaximumLength = (USHORT)Bytes;
        RtlCopyUnicodeString(&Copy, Source);
        ASSERT(Copy.Length == Source->Length);
    }
    *Destination = Copy;
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
RtlCreateUnicodeString(PUNICODE_STRING Destination, PCWSTR Text)
{
    UNICODE_STRING Source;

    if (!NT_SUCCESS(RtlInitUnicodeStringEx(&Source, Text)))
        return FALSE;
    return NT_SUCCESS(RtlDuplicateUnicodeString(RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE |
                                                RTL_DUPLICATE_UNICODE_STRING_ALLOCATE_NULL_STRING,
                                                &Source,
                                                Destination));
}

BOOLEAN
NTAPI
RtlCreateUnicodeStringFromAsciiz(PUNICODE_STRING Destination, PCSZ Text)
{
    ANSI_STRING Source;

    return NT_SUCCESS(RtlInitAnsiStringEx(&Source, Text)) &&
           NT_SUCCESS(RtlAnsiStringToUnicodeString(Destination, &Source, TRUE));
}

VOID
NTAPI
RtlFreeUnicodeString(PUNICODE_STRING String)
{
    if (String->Buffer)
    {
        RtlpFreeStringMemory(String->Buffer, TAG_USTR);
        RtlZeroMemory(String, sizeof(*String));
    }
}

static VOID
RtlpReleaseBytes(PSTRING String, ULONG Tag)
{
    if (String->Buffer)
    {
        RtlpFreeStringMemory(String->Buffer, Tag);
        RtlZeroMemory(String, sizeof(*String));
    }
}

VOID
NTAPI
RtlFreeOemString(POEM_STRING String)
{
    RtlpReleaseBytes(String, TAG_OSTR);
}

VOID
NTAPI
RtlFreeAnsiString(PANSI_STRING String)
{
    RtlpReleaseBytes(String, TAG_ASTR);
}

VOID
NTAPI
RtlEraseUnicodeString(PUNICODE_STRING String)
{
    if (String->Buffer)
        RtlZeroMemory(String->Buffer, String->MaximumLength);
    String->Length = 0;
}

VOID
NTAPI
RtlCopyString(PSTRING Destination, const STRING *Source)
{
    USHORT Bytes = Source ? min(Destination->MaximumLength, Source->Length) : 0;

    if (Bytes)
        RtlMoveMemory(Destination->Buffer, Source->Buffer, Bytes);
    Destination->Length = Bytes;
}

static VOID
RtlpEndUnicodeString(PUNICODE_STRING String)
{
    ASSERT(String->Length <= String->MaximumLength);
    if (String->Length + sizeof(WCHAR) <= String->MaximumLength)
        RtlZeroMemory((PUCHAR)String->Buffer + String->Length, sizeof(WCHAR));
}

VOID
NTAPI
RtlCopyUnicodeString(PUNICODE_STRING Destination, PCUNICODE_STRING Source)
{
    USHORT Bytes = Source ? min(Destination->MaximumLength, Source->Length) : 0;

    if (Bytes)
        RtlMoveMemory(Destination->Buffer, Source->Buffer, Bytes);
    Destination->Length = Bytes;
    if (Source)
        RtlpEndUnicodeString(Destination);
}

NTSTATUS
NTAPI
RtlAppendStringToString(PSTRING Destination, const STRING *Source)
{
    if (!Source->Length)
        return STATUS_SUCCESS;
    if (Destination->Length + Source->Length > Destination->MaximumLength)
        return STATUS_BUFFER_TOO_SMALL;
    RtlMoveMemory(Destination->Buffer + Destination->Length, Source->Buffer, Source->Length);
    Destination->Length += Source->Length;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlAppendAsciizToString(PSTRING Destination, PCSTR Text)
{
    STRING Source;

    if (!NT_SUCCESS(RtlInitAnsiStringEx(&Source, Text)))
        return STATUS_BUFFER_TOO_SMALL;
    return RtlAppendStringToString(Destination, &Source);
}

NTSTATUS
NTAPI
RtlAppendUnicodeStringToString(PUNICODE_STRING Destination, PCUNICODE_STRING Source)
{
    if (!Source->Length)
        return STATUS_SUCCESS;
    if (Destination->Length + Source->Length > Destination->MaximumLength)
        return STATUS_BUFFER_TOO_SMALL;
    RtlMoveMemory((PUCHAR)Destination->Buffer + Destination->Length, Source->Buffer, Source->Length);
    Destination->Length += Source->Length;
    RtlpEndUnicodeString(Destination);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlAppendUnicodeToString(PUNICODE_STRING Destination, PCWSTR Text)
{
    UNICODE_STRING Source;

    if (!Text)
        return STATUS_SUCCESS;
    if (!NT_SUCCESS(RtlInitUnicodeStringEx(&Source, Text)))
        return STATUS_BUFFER_TOO_SMALL;
    if (!Source.Length && Destination->Length <= Destination->MaximumLength)
        RtlpEndUnicodeString(Destination);
    return RtlAppendUnicodeStringToString(Destination, &Source);
}
