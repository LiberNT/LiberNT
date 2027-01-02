/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GUID parsing and canonical formatting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

#define RTL_GUID_TEXT_LENGTH 38

static BOOLEAN
RtlpReadGuidField(PCWSTR Text, SIZE_T Count, ULONG Start, ULONG Width, PULONG Field)
{
    ULONG Index, Value = 0;

    ASSERT(Width <= 8);
    if (Start + Width > Count)
        return FALSE;
    for (Index = Start; Index < Start + Width; ++Index)
    {
        WCHAR Ch = Text[Index];

        Value <<= 4;
        if (Ch >= L'0' && Ch <= L'9')
            Value |= Ch - L'0';
        else if (Ch >= L'a' && Ch <= L'f')
            Value |= Ch - L'a' + 10;
        else if (Ch >= L'A' && Ch <= L'F')
            Value |= Ch - L'A' + 10;
        else
            return FALSE;
    }
    *Field = Value;
    return TRUE;
}

NTSTATUS
NTAPI
RtlGUIDFromString(PUNICODE_STRING String, GUID *Guid)
{
    PCWSTR Text = String->Buffer;
    SIZE_T Count = String->Length / sizeof(WCHAR);
    UCHAR Tail[8];
    ULONG Index, Value;

    if (!Count || Text[0] != L'{' || !RtlpReadGuidField(Text, Count, 1, 8, &Value))
        return STATUS_INVALID_PARAMETER;
    Guid->Data1 = Value;
    if (Count <= 9 || Text[9] != L'-' || !RtlpReadGuidField(Text, Count, 10, 4, &Value))
        return STATUS_INVALID_PARAMETER;
    Guid->Data2 = (USHORT)Value;
    if (Count <= 14 || Text[14] != L'-' || !RtlpReadGuidField(Text, Count, 15, 4, &Value))
        return STATUS_INVALID_PARAMETER;
    Guid->Data3 = (USHORT)Value;
    /* Only a terminator may follow */
    if (Count < RTL_GUID_TEXT_LENGTH || (Count > RTL_GUID_TEXT_LENGTH && Text[RTL_GUID_TEXT_LENGTH]) || Text[19] != L'-' || Text[24] != L'-' || Text[37] != L'}')
        return STATUS_INVALID_PARAMETER;

    for (Index = 0; Index < ARRAYSIZE(Tail); ++Index)
    {
        ULONG Start = 20 + 2 * Index + (Index >= 2);

        if (!RtlpReadGuidField(Text, Count, Start, 2, &Value))
            return STATUS_INVALID_PARAMETER;
        Tail[Index] = (UCHAR)Value;
    }
    RtlCopyMemory(Guid->Data4, Tail, sizeof(Tail));
    return STATUS_SUCCESS;
}

static PWSTR
RtlpWriteGuidField(PWSTR Text, ULONG Value, ULONG Width)
{
    static const WCHAR Hex[] = L"0123456789abcdef";
    ULONG Index;

    for (Index = Width; Index; --Index)
    {
        Text[Index - 1] = Hex[Value & 15];
        Value >>= 4;
    }
    ASSERT(!Value);
    return Text + Width;
}

NTSTATUS
NTAPI
RtlStringFromGUIDEx(REFGUID Guid, PUNICODE_STRING String, BOOLEAN Allocate)
{
    const USHORT Bytes = (RTL_GUID_TEXT_LENGTH + 1) * sizeof(WCHAR);
    PWSTR Cursor;
    ULONG Index;

    if (Allocate)
    {
        Cursor = RtlpAllocateStringMemory(Bytes, TAG_USTR);
        if (!Cursor)
            return STATUS_NO_MEMORY;
        String->Buffer = Cursor;
        String->MaximumLength = Bytes;
    }
    else
    {
        if (!String->Buffer || String->MaximumLength < Bytes)
            return STATUS_BUFFER_TOO_SMALL;
        Cursor = String->Buffer;
    }

    *Cursor++ = L'{';
    Cursor = RtlpWriteGuidField(Cursor, Guid->Data1, 8);
    *Cursor++ = L'-';
    Cursor = RtlpWriteGuidField(Cursor, Guid->Data2, 4);
    *Cursor++ = L'-';
    Cursor = RtlpWriteGuidField(Cursor, Guid->Data3, 4);
    for (Index = 0; Index < ARRAYSIZE(Guid->Data4); ++Index)
    {
        if (Index == 0 || Index == 2)
            *Cursor++ = L'-';
        Cursor = RtlpWriteGuidField(Cursor, Guid->Data4[Index], 2);
    }
    *Cursor++ = L'}';
    ASSERT(Cursor - String->Buffer == RTL_GUID_TEXT_LENGTH);
    ASSERT(String->MaximumLength >= Bytes);
    *Cursor = UNICODE_NULL;
    String->Buffer[String->MaximumLength / sizeof(WCHAR) - 1] = UNICODE_NULL;
    String->Length = Bytes - sizeof(WCHAR);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlStringFromGUID(REFGUID Guid, PUNICODE_STRING String)
{
    return RtlStringFromGUIDEx(Guid, String, TRUE);
}
