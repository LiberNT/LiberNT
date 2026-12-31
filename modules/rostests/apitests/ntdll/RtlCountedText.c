/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counted strings at storage and representation boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

NTSTATUS NTAPI RtlMultiAppendUnicodeStringBuffer(PRTL_UNICODE_STRING_BUFFER, ULONG, PCUNICODE_STRING);
BOOLEAN NTAPI RtlEqualComputerName(PCUNICODE_STRING, PCUNICODE_STRING);
BOOLEAN NTAPI RtlEqualDomainName(PCUNICODE_STRING, PCUNICODE_STRING);
NTSTATUS NTAPI RtlDnsHostNameToComputerName(PUNICODE_STRING, PCUNICODE_STRING, BOOLEAN);

static void
TestLimits(void)
{
    static WCHAR Wide[32768];
    static CHAR Bytes[65536];
    UNICODE_STRING Unicode = RTL_CONSTANT_STRING(L"x");
    ANSI_STRING Ansi = RTL_CONSTANT_STRING("y");
    NTSTATUS Status;

    memset(Wide, 1, sizeof(Wide) - sizeof(WCHAR));
    memset(Bytes, 'a', sizeof(Bytes) - 1);
    Status = RtlInitUnicodeStringEx(&Unicode, Wide);
    ok_hex(Status, STATUS_NAME_TOO_LONG);
    ok_ptr(Unicode.Buffer, Wide);
    ok_int(Unicode.Length, 0);
    ok_int(Unicode.MaximumLength, 0);
    Status = RtlInitAnsiStringEx(&Ansi, Bytes);
    ok_hex(Status, STATUS_NAME_TOO_LONG);
    ok_ptr(Ansi.Buffer, Bytes);
    ok_int(Ansi.Length, 0);
    ok_int(Ansi.MaximumLength, 0);

    RtlInitUnicodeString(&Unicode, Wide);
    ok_int(Unicode.Length, 65532);
    ok_int(Unicode.MaximumLength, 65534);
    RtlInitAnsiString(&Ansi, Bytes);
    ok_int(Ansi.Length, 65534);
    ok_int(Ansi.MaximumLength, 65535);
}

static void
TestOutput(void)
{
    WCHAR Data[5] = L"-----";
    CHAR Bytes[4] = "XYZ";
    UNICODE_STRING Text = RTL_CONSTANT_STRING(L"abc");
    UNICODE_STRING Result = {0, 7, Data};
    OEM_STRING Oem = {0, 2, Bytes};
    ANSI_STRING Ansi = RTL_CONSTANT_STRING("abc");
    NTSTATUS Status;

    Status = RtlAppendUnicodeStringToString(&Result, &Text);
    ok_hex(Status, STATUS_SUCCESS);
    ok_int(Result.Length, 6);
    ok_int(memcmp(Data, L"abc--", sizeof(Data)), 0);
    Result.Length = 2;
    Result.MaximumLength = 6;
    Status = RtlIntegerToUnicodeString(123, 10, &Result);
    ok_hex(Status, STATUS_BUFFER_OVERFLOW);
    ok_int(Result.Length, 2);
    ok_int(memcmp(Data, L"abc--", sizeof(Data)), 0);
    Status = RtlAnsiStringToUnicodeString(&Result, &Ansi, FALSE);
    ok_hex(Status, STATUS_BUFFER_OVERFLOW);
    ok_int(Result.Length, 2);
    ok_int(memcmp(Data, L"abc--", sizeof(Data)), 0);

    Status = RtlUnicodeStringToCountedOemString(&Oem, &Text, FALSE);
    ok_hex(Status, STATUS_BUFFER_OVERFLOW);
    ok_int(Oem.Length, 0);
    ok_int(Oem.MaximumLength, 2);
    ok_ptr(Oem.Buffer, Bytes);
    ok_int(memcmp(Bytes, "XYZ", 4), 0);
    Status = RtlUnicodeStringToAnsiString(&Oem, &Text, FALSE);
    ok_hex(Status, STATUS_BUFFER_OVERFLOW);
    ok_int(Oem.Length, 1);
    ok_int(memcmp(Bytes, "a\0Z", 4), 0);
    Text.Length = 0;
    Status = RtlUpcaseUnicodeStringToCountedOemString(&Oem, &Text, FALSE);
    ok_hex(Status, STATUS_SUCCESS);
    ok_int(Oem.Length, 0);
    ok_int(Oem.MaximumLength, 0);
    ok_ptr(Oem.Buffer, NULL);
}

static void
TestAppend(void)
{
    WCHAR Storage[3] = L"x";
    RTL_UNICODE_STRING_BUFFER Buffer = {0};
    UNICODE_STRING Parts[] = { RTL_CONSTANT_STRING(L"ab"), RTL_CONSTANT_STRING(L"\0c") };
    UNICODE_STRING Long = {65532, 65532, NULL};
    static WCHAR Data[32766];
    NTSTATUS Status;
    PWSTR Saved;

    Long.Buffer = Data;
    RtlInitBuffer(&Buffer.ByteBuffer, (PUCHAR)Storage, sizeof(Storage));
    Buffer.String.Buffer = Storage;
    Buffer.String.Length = 2;
    Buffer.String.MaximumLength = sizeof(Storage);
    Status = RtlMultiAppendUnicodeStringBuffer(&Buffer, 0, Parts);
    ok_hex(Status, STATUS_SUCCESS);
    ok_int(Buffer.String.MaximumLength, 4);
    ok_ptr(Buffer.String.Buffer, Storage);
    ok_int(Buffer.ByteBuffer.Size, sizeof(Storage));
    Status = RtlMultiAppendUnicodeStringBuffer(&Buffer, ARRAYSIZE(Parts), Parts);
    ok_hex(Status, STATUS_SUCCESS);
    ok_int(Buffer.String.Length, 10);
    ok_int(Buffer.String.MaximumLength, 12);
    ok_int(Buffer.ByteBuffer.Size, 12);
    ok_ptr(Buffer.ByteBuffer.Buffer, (PUCHAR)Buffer.String.Buffer);
    ok_ptr(Buffer.ByteBuffer.StaticBuffer, (PUCHAR)Storage);
    if (Buffer.String.Length == 10)
        ok_int(memcmp(Buffer.String.Buffer, L"xab\0c", 12), 0);
    Saved = Buffer.String.Buffer;
    Status = RtlMultiAppendUnicodeStringBuffer(&Buffer, 1, &Long);
    ok_hex(Status, STATUS_NAME_TOO_LONG);
    ok_ptr(Buffer.String.Buffer, Saved);
    ok_int(Buffer.String.Length, 10);
    ok_int(Buffer.String.MaximumLength, 12);
    if (Buffer.String.Length == 10)
        ok_int(memcmp(Buffer.String.Buffer, L"xab\0c", 12), 0);
    RtlFreeBuffer(&Buffer.ByteBuffer);
}

static void
TestNames(void)
{
    UNICODE_STRING Dot = RTL_CONSTANT_STRING(L"a\x3002" L"b");
    UNICODE_STRING Host = RTL_CONSTANT_STRING(L"A.B");
    UNICODE_STRING Empty = RTL_CONSTANT_STRING(L"");
    UNICODE_STRING Bad = RTL_CONSTANT_STRING(L"a..b");
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"abcdefghijklmnop.foo");
    WCHAR Text[17];
    UNICODE_STRING Out = {0, sizeof(Text), Text};
    NTSTATUS Status;

    ok_int(RtlEqualComputerName(&Empty, &Empty), FALSE);
    ok_int(RtlEqualDomainName(&Bad, &Bad), FALSE);
    ok_int(RtlEqualComputerName(&Dot, &Host), TRUE);
    ok_int(RtlEqualDomainName(&Host, &Dot), TRUE);
    Status = RtlDnsHostNameToComputerName(&Out, &Name, FALSE);
    ok_hex(Status, STATUS_SUCCESS);
    ok_int(Out.Length, 30);
    ok_int(memcmp(Text, L"ABCDEFGHIJKLMNO", 32), 0);
}

START_TEST(RtlCountedText)
{
    TestLimits();
    TestOutput();
    TestAppend();
    TestNames();
}
