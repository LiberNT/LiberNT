/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Computer names and DNS host labels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

#define RTL_COMPUTER_NAME_BYTES 15
#define RTL_DNS_NAME_CAPACITY 256

NTSTATUS NTAPI RtlIdnToAscii(ULONG, PCWSTR, LONG, PWSTR, PLONG);

static BOOLEAN
RtlpCanonicalHost(PCUNICODE_STRING Name, PWSTR Ascii, PLONG Length)
{
    LONG Index, Label = 0;
    NTSTATUS Status;

    if (!Name || !Name->Length || (Name->Length & 1))
        return FALSE;
    *Length = RTL_DNS_NAME_CAPACITY;
    Status = RtlIdnToAscii(0, Name->Buffer, Name->Length / sizeof(WCHAR), Ascii, Length);
    if (!NT_SUCCESS(Status) || *Length <= 0 || *Length >= RTL_DNS_NAME_CAPACITY)
        return FALSE;
    for (Index = 0; Index < *Length; ++Index)
    {
        if (Ascii[Index] == L'.')
        {
            if (!Label)
                return FALSE;
            Label = 0;
        }
        else if (Ascii[Index] < L' ' || ++Label > 63)
        {
            return FALSE;
        }
    }
    return TRUE;
}

BOOLEAN
NTAPI
RtlEqualComputerName(PCUNICODE_STRING Left, PCUNICODE_STRING Right)
{
    WCHAR First[RTL_DNS_NAME_CAPACITY], Second[RTL_DNS_NAME_CAPACITY];
    LONG FirstLength, SecondLength;

    if (!RtlpCanonicalHost(Left, First, &FirstLength) || !RtlpCanonicalHost(Right, Second, &SecondLength))
        return FALSE;
    return FirstLength == SecondLength &&
           RtlCompareUnicodeStrings(First, FirstLength, Second, SecondLength, TRUE) == 0;
}

BOOLEAN
NTAPI
RtlEqualDomainName(PCUNICODE_STRING Left, PCUNICODE_STRING Right)
{
    return RtlEqualComputerName(Left, Right);
}

NTSTATUS
NTAPI
RtlDnsHostNameToComputerName(PUNICODE_STRING Destination, PCUNICODE_STRING Host, BOOLEAN Allocate)
{
    CHAR Bytes[RTL_COMPUTER_NAME_BYTES];
    OEM_STRING Name = {0, sizeof(Bytes), Bytes};
    UNICODE_STRING Label;
    ULONG Count = 0;
    NTSTATUS Status;

    while (Count < Host->Length / sizeof(WCHAR) && Count < RTL_COMPUTER_NAME_BYTES &&
           Host->Buffer[Count] != L'.')
        ++Count;
    if (!Count)
        return STATUS_INVALID_COMPUTER_NAME;
    Label.Buffer = Host->Buffer;
    Label.Length = Label.MaximumLength = (USHORT)(Count * sizeof(WCHAR));
    Status = RtlUpcaseUnicodeStringToCountedOemString(&Name, &Label, FALSE);
    if (!NT_SUCCESS(Status))
        return STATUS_INVALID_COMPUTER_NAME;
    return RtlOemStringToUnicodeString(Destination, &Name, Allocate);
}
