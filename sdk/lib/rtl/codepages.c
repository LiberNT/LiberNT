/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counted string conversion through the active ANSI and OEM tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

extern PUSHORT NlsLeadByteInfo;
extern PUSHORT NLS_OEM_LEAD_BYTE_INFO;
extern PUSHORT NlsUnicodeToMbOemTable;
extern USHORT NlsOemDefaultChar;
extern WCHAR NlsUnicodeDefaultChar;

WCHAR
NTAPI
RtlAnsiCharToUnicodeChar(PUCHAR *Source)
{
    PUCHAR Input = *Source;
    ULONG Length = NLS_MB_CODE_PAGE_TAG && NlsLeadByteInfo[*Input] ? 2 : 1;
    WCHAR Ch = 0;

    RtlMultiByteToUnicodeN(&Ch, sizeof(Ch), NULL, (PCCH)Input, Length);
    *Source = Input + Length;
    return Ch;
}

static ULONG
RtlpAnsiUnicodeBytes(const STRING *String)
{
    ULONG Bytes = 0;

    if (String->Length)
        RtlMultiByteToUnicodeSize(&Bytes, String->Buffer, String->Length);
    return Bytes + sizeof(WCHAR);
}

ULONG
NTAPI
RtlxAnsiStringToUnicodeSize(PCANSI_STRING String)
{
    return RtlpAnsiUnicodeBytes(String);
}

ULONG
NTAPI
RtlxOemStringToUnicodeSize(PCOEM_STRING String)
{
    ULONG Count = String->Length;
    ULONG Index;

    if (NLS_MB_OEM_CODE_PAGE_TAG)
    {
        for (Index = 0; Index + 1 < String->Length; ++Index)
        {
            if (NLS_OEM_LEAD_BYTE_INFO[(UCHAR)String->Buffer[Index]])
            {
                ++Index;
                --Count;
            }
        }
    }
    return (Count + 1) * sizeof(WCHAR);
}

ULONG
NTAPI
RtlxUnicodeStringToAnsiSize(PCUNICODE_STRING String)
{
    ULONG Bytes = 0;

    if (String->Length)
        RtlUnicodeToMultiByteSize(&Bytes, String->Buffer, String->Length);
    return Bytes + 1;
}

ULONG
NTAPI
RtlxUnicodeStringToOemSize(PCUNICODE_STRING String)
{
    ULONG Index, Count = String->Length / sizeof(WCHAR);
    ULONG Bytes = Count;

    if (NLS_MB_OEM_CODE_PAGE_TAG)
    {
        for (Index = 0; Index < Count; ++Index)
        {
            if (NlsUnicodeToMbOemTable[String->Buffer[Index]] > MAXUCHAR)
                ++Bytes;
        }
    }
    return Bytes + 1;
}

static NTSTATUS
RtlpDecodeString(PUNICODE_STRING Destination, const STRING *Source, BOOLEAN Allocate, BOOLEAN Oem, BOOLEAN Terminate)
{
    ULONG Required, Written = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    PWSTR Output;

    Required = Oem ? RtlxOemStringToUnicodeSize(Source) : RtlpAnsiUnicodeBytes(Source);
    if (!Terminate)
        Required -= sizeof(WCHAR);
    if (!Required)
    {
        RtlZeroMemory(Destination, sizeof(*Destination));
        return STATUS_SUCCESS;
    }
    if (Required > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;
    if (Allocate)
    {
        Output = RtlpAllocateStringMemory(Required, TAG_USTR);
        if (!Output)
            return STATUS_NO_MEMORY;
    }
    else
    {
        if (Required > Destination->MaximumLength)
            return STATUS_BUFFER_OVERFLOW;
        Output = Destination->Buffer;
    }

    if (Source->Length)
    {
        ULONG Capacity = Terminate ? Required - sizeof(WCHAR) : Required;

        if (Oem)
            Status = RtlOemToUnicodeN(Output, Capacity, &Written, Source->Buffer, Source->Length);
        else
            Status = RtlMultiByteToUnicodeN(Output, Capacity, &Written, Source->Buffer, Source->Length);
        if (!NT_SUCCESS(Status))
        {
            if (Allocate)
                RtlpFreeStringMemory(Output, TAG_USTR);
            return Status;
        }
        ASSERT(Written <= Capacity);
        ASSERT(!(Written & 1));
    }
    if (Terminate)
        Output[Written / sizeof(WCHAR)] = UNICODE_NULL;
    if (Allocate)
    {
        Destination->MaximumLength = (USHORT)Required;
        Destination->Buffer = Output;
    }
    Destination->Length = (USHORT)Written;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlAnsiStringToUnicodeString(PUNICODE_STRING Destination, PCANSI_STRING Source, BOOLEAN Allocate)
{
    return RtlpDecodeString(Destination, Source, Allocate, FALSE, TRUE);
}

NTSTATUS
NTAPI
RtlOemStringToUnicodeString(PUNICODE_STRING Destination, PCOEM_STRING Source, BOOLEAN Allocate)
{
    return RtlpDecodeString(Destination, Source, Allocate, TRUE, TRUE);
}

NTSTATUS
NTAPI
RtlOemStringToCountedUnicodeString(PUNICODE_STRING Destination, PCOEM_STRING Source, BOOLEAN Allocate)
{
    return RtlpDecodeString(Destination, Source, Allocate, TRUE, FALSE);
}

BOOLEAN
NTAPI
RtlpDidUnicodeToOemWork(PCUNICODE_STRING Source, PCOEM_STRING Result)
{
    ULONG Index = 0, Offset = 0;

    while (Offset < Result->Length && Index < Source->Length / sizeof(WCHAR))
    {
        USHORT Code = (UCHAR)Result->Buffer[Offset++];

        if (NLS_MB_OEM_CODE_PAGE_TAG && NLS_OEM_LEAD_BYTE_INFO[Code])
        {
            if (Offset == Result->Length)
                return FALSE;
            Code = (Code << 8) | (UCHAR)Result->Buffer[Offset++];
        }
        if (Code == NlsOemDefaultChar && Source->Buffer[Index] != NlsUnicodeDefaultChar)
            return FALSE;
        ++Index;
    }
    return Index == Source->Length / sizeof(WCHAR) && Offset == Result->Length;
}

BOOLEAN
NTAPI
RtlIsValidOemCharacter(PWCHAR Character)
{
    CHAR Bytes[2];
    ULONG Count, Written;
    WCHAR Mapped;
    NTSTATUS Status;

    Status = RtlUnicodeToOemN(Bytes, sizeof(Bytes), &Count, Character, sizeof(*Character));
    if (!NT_SUCCESS(Status) || !Count)
        return FALSE;
    ASSERT(Count <= sizeof(Bytes));
    Status = RtlOemToUnicodeN(&Mapped, sizeof(Mapped), &Written, Bytes, Count);
    if (!NT_SUCCESS(Status) || Written != sizeof(Mapped))
        return FALSE;
    if (Mapped == NlsUnicodeDefaultChar && Mapped != *Character)
        return FALSE;
    *Character = Mapped;
    return TRUE;
}

typedef enum
{
    RtlpAnsi,
    RtlpUpperAnsi,
    RtlpOem,
    RtlpUpperOem,
    RtlpCountedOem,
    RtlpUpperCountedOem
} RTL_BYTE_ENCODING;

static NTSTATUS
RtlpEncodeString(PSTRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate, RTL_BYTE_ENCODING Encoding)
{
    BOOLEAN Oem = Encoding != RtlpAnsi && Encoding != RtlpUpperAnsi;
    BOOLEAN Counted = Encoding == RtlpCountedOem || Encoding == RtlpUpperCountedOem;
    ULONG Tag = Oem ? TAG_OSTR : TAG_ASTR;
    ULONG Required, Written = 0, Capacity;
    STRING Result;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Partial = FALSE;

    Required = Oem ? RtlxUnicodeStringToOemSize(Source) : RtlxUnicodeStringToAnsiSize(Source);
    if (Counted)
        --Required;
    if (!Required)
    {
        RtlZeroMemory(Destination, sizeof(*Destination));
        return STATUS_SUCCESS;
    }
    if (Required > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;
    if (Allocate)
    {
        Result.MaximumLength = (USHORT)Required;
        Result.Buffer = RtlpAllocateStringMemory(Required, Tag);
        if (!Result.Buffer)
            return STATUS_NO_MEMORY;
    }
    else
    {
        Result = *Destination;
        if (Required > Result.MaximumLength)
        {
            if (Encoding != RtlpAnsi || !Result.MaximumLength)
                return STATUS_BUFFER_OVERFLOW;
            Partial = TRUE;
            Required = Result.MaximumLength;
        }
    }

    Capacity = Required - !Counted;
    if (Capacity)
    {
        switch (Encoding)
        {
            case RtlpAnsi:
                Status = RtlUnicodeToMultiByteN(Result.Buffer, Capacity, &Written, Source->Buffer, Source->Length);
                break;
            case RtlpUpperAnsi:
                Status = RtlUpcaseUnicodeToMultiByteN(Result.Buffer, Capacity, &Written, Source->Buffer, Source->Length);
                break;
            case RtlpOem:
            case RtlpCountedOem:
                Status = RtlUnicodeToOemN(Result.Buffer, Capacity, &Written, Source->Buffer, Source->Length);
                break;
            case RtlpUpperOem:
            case RtlpUpperCountedOem:
                Status = RtlUpcaseUnicodeToOemN(Result.Buffer, Capacity, &Written, Source->Buffer, Source->Length);
                break;
        }
    }
    if (!NT_SUCCESS(Status) && !(Partial && Status == STATUS_BUFFER_OVERFLOW))
    {
        if (Allocate)
            RtlpFreeStringMemory(Result.Buffer, Tag);
        return Status;
    }
    ASSERT(Written <= Capacity);
    Result.Length = (USHORT)Written;
    if (!Counted)
        Result.Buffer[Written] = ANSI_NULL;
    if ((Counted || Encoding == RtlpUpperOem) && !RtlpDidUnicodeToOemWork(Source, &Result))
    {
        Status = STATUS_UNMAPPABLE_CHARACTER;
        if (Allocate)
        {
            RtlpFreeStringMemory(Result.Buffer, Tag);
            Result.Buffer = NULL;
            Result.MaximumLength = 0;
        }
    }
    *Destination = Result;
    return Partial ? STATUS_BUFFER_OVERFLOW : Status;
}

NTSTATUS
NTAPI
RtlUnicodeStringToAnsiString(PANSI_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    return RtlpEncodeString(Destination, Source, Allocate, RtlpAnsi);
}

NTSTATUS
NTAPI
RtlUpcaseUnicodeStringToAnsiString(PANSI_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    return RtlpEncodeString(Destination, Source, Allocate, RtlpUpperAnsi);
}

NTSTATUS
NTAPI
RtlUnicodeStringToOemString(POEM_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    return RtlpEncodeString(Destination, Source, Allocate, RtlpOem);
}

NTSTATUS
NTAPI
RtlUpcaseUnicodeStringToOemString(POEM_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    return RtlpEncodeString(Destination, Source, Allocate, RtlpUpperOem);
}

NTSTATUS
NTAPI
RtlUnicodeStringToCountedOemString(POEM_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    return RtlpEncodeString(Destination, Source, Allocate, RtlpCountedOem);
}

NTSTATUS
NTAPI
RtlUpcaseUnicodeStringToCountedOemString(POEM_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    return RtlpEncodeString(Destination, Source, Allocate, RtlpUpperCountedOem);
}
