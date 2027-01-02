/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Radix conversion for counted and terminated text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

static BOOLEAN
RtlpValidRadix(ULONG Radix)
{
    return Radix == 2 || Radix == 8 || Radix == 10 || Radix == 16;
}

static WCHAR
RtlpNumberCharacter(const VOID *Text, SIZE_T Index, BOOLEAN Wide)
{
    return Wide ? ((PCWSTR)Text)[Index] : ((const UCHAR *)Text)[Index];
}

static NTSTATUS
RtlpParseNumber(const VOID *Text, SIZE_T Count, BOOLEAN Wide, ULONG Base, PULONG Result)
{
    SIZE_T Index = 0;
    ULONG Value = 0;
    BOOLEAN Negative = FALSE;

    if (Base && !RtlpValidRadix(Base))
        return STATUS_INVALID_PARAMETER;
    if (!Result)
        return STATUS_ACCESS_VIOLATION;
    if (Wide && !Count)
    {
        NTSTATUS Status = RtlpSafeCopyMemory(Result, &Value, sizeof(Value));

        return NT_SUCCESS(Status) ? STATUS_INVALID_PARAMETER : Status;
    }
    while (Index < Count && RtlpNumberCharacter(Text, Index, Wide) <= L' ')
        ++Index;
    if (Index < Count)
    {
        WCHAR Sign = RtlpNumberCharacter(Text, Index, Wide);

        Negative = Sign == L'-';
        if (Negative || Sign == L'+')
            ++Index;
    }
    if (!Base)
    {
        if (Count - Index >= 2 && RtlpNumberCharacter(Text, Index, Wide) == L'0')
        {
            switch (RtlpNumberCharacter(Text, Index + 1, Wide))
            {
                case L'x': Base = 16; break;
                case L'b': Base = 2; break;
                case L'o': Base = 8; break;
                default: break;
            }
        }
        if (Base)
            Index += 2;
        else
            Base = 10;
    }
    ASSERT(RtlpValidRadix(Base));
    for (; Index < Count; ++Index)
    {
        WCHAR Ch = RtlpNumberCharacter(Text, Index, Wide);
        ULONG Digit;

        if (Ch >= L'0' && Ch <= L'9')
            Digit = Ch - L'0';
        else if (Ch >= L'a' && Ch <= L'f')
            Digit = Ch - L'a' + 10;
        else if (Ch >= L'A' && Ch <= L'F')
            Digit = Ch - L'A' + 10;
        else
            break;
        if (Digit >= Base)
            break;
        Value = Value * Base + Digit;
    }
    if (Negative)
        Value = 0UL - Value;
    return RtlpSafeCopyMemory(Result, &Value, sizeof(Value));
}

NTSTATUS
NTAPI
RtlCharToInteger(PCSZ Text, ULONG Base, PULONG Value)
{
    if (!Text)
        return STATUS_ACCESS_VIOLATION;
    return RtlpParseNumber(Text, strlen(Text), FALSE, Base, Value);
}

NTSTATUS
NTAPI
RtlUnicodeStringToInteger(PCUNICODE_STRING Text, ULONG Base, PULONG Value)
{
    if (!Text || (Text->Length && !Text->Buffer))
        return STATUS_ACCESS_VIOLATION;
    return RtlpParseNumber(Text->Buffer, Text->Length / sizeof(WCHAR), TRUE, Base, Value);
}

#define RTL_INTEGER_CAPACITY (sizeof(ULONGLONG) * 8 + 1)

static NTSTATUS
RtlpFormatNumber(ULONGLONG Value, ULONG Base, ULONG Capacity, PVOID Output, BOOLEAN Wide, PUSHORT Length)
{
    static const CHAR Digits[] = "0123456789ABCDEF";
    union
    {
        CHAR Narrow[RTL_INTEGER_CAPACITY];
        WCHAR Wide[RTL_INTEGER_CAPACITY];
    } Text;
    ULONG Start = RTL_INTEGER_CAPACITY - 1, Count;
    PVOID First;
    NTSTATUS Status;

    if (!Base)
        Base = 10;
    if (!RtlpValidRadix(Base))
        return STATUS_INVALID_PARAMETER;

    if (Wide)
        Text.Wide[Start] = UNICODE_NULL;
    else
        Text.Narrow[Start] = ANSI_NULL;
    do
    {
        ULONGLONG Next = Value / Base;
        CHAR Digit = Digits[Value - Next * Base];

        ASSERT(Start > 0);
        --Start;
        if (Wide)
            Text.Wide[Start] = (UCHAR)Digit;
        else
            Text.Narrow[Start] = Digit;
        Value = Next;
    } while (Value);

    Count = RTL_INTEGER_CAPACITY - 1 - Start;
    if (Count > Capacity || (Length && Count == Capacity))
        return STATUS_BUFFER_OVERFLOW;
    if (!Output)
        return STATUS_ACCESS_VIOLATION;
    First = Wide ? (PVOID)&Text.Wide[Start] : (PVOID)&Text.Narrow[Start];
    Status = RtlpSafeCopyMemory(Output, First, (Count + (Count < Capacity)) * (Wide ? sizeof(WCHAR) : 1));
    if (NT_SUCCESS(Status) && Length)
        *Length = (USHORT)(Count * sizeof(WCHAR));
    return Status;
}

NTSTATUS
NTAPI
RtlIntegerToChar(ULONG Value, ULONG Base, ULONG Capacity, PCHAR Text)
{
    return RtlpFormatNumber(Value, Base, Capacity, Text, FALSE, NULL);
}

NTSTATUS
NTAPI
RtlLargeIntegerToChar(PLARGE_INTEGER Value, ULONG Base, ULONG Capacity, PCHAR Text)
{
    if (!Value)
        return STATUS_ACCESS_VIOLATION;
    return RtlpFormatNumber((ULONGLONG)Value->QuadPart, Base, Capacity, Text, FALSE, NULL);
}

NTSTATUS
NTAPI
RtlIntegerToUnicode(ULONG Value, ULONG Base, ULONG Capacity, LPWSTR Text)
{
    return RtlpFormatNumber(Value, Base, Capacity, Text, TRUE, NULL);
}

NTSTATUS
NTAPI
RtlInt64ToUnicodeString(ULONGLONG Value, ULONG Base, PUNICODE_STRING Text)
{
    return RtlpFormatNumber(Value,
                            Base,
                            Text->MaximumLength / sizeof(WCHAR),
                            Text->Buffer,
                            TRUE,
                            &Text->Length);
}

NTSTATUS
NTAPI
RtlIntegerToUnicodeString(ULONG Value, ULONG Base, PUNICODE_STRING Text)
{
    return RtlInt64ToUnicodeString(Value, Base, Text);
}
