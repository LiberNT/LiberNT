/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Test for RtlUnicodeStringToCountedOemString
 * COPYRIGHT:   Copyright 2021 Jérôme Gardou <jerome.gardou@reactos.org>
 */

#include "precomp.h"

static void
TestOemConversion(ULONG AnsiCp, ULONG OemCp)
{
    static const UNICODE_STRING Text = RTL_CONSTANT_STRING(L"\u30c7\u30b9\u30af\u30c8\u30c3\u30d7");
    static const OEM_STRING Japanese = RTL_CONSTANT_STRING("\x83\x66\x83\x58\x83\x4e\x83\x67\x83\x62\x83\x76");
    static const OEM_STRING Default = RTL_CONSTANT_STRING("??????");
    WCHAR Decoded[2] = {0};
    CHAR Data[13];
    OEM_STRING Result = {0};
    PCOEM_STRING Expected;
    ULONG Length;
    NTSTATUS Status;
    BOOLEAN IsJapanese;

    SetupLocale(AnsiCp, OemCp, -1);
    Status = RtlOemToUnicodeN(Decoded, sizeof(Decoded), &Length, Japanese.Buffer, 2);
    ok_ntstatus(Status, STATUS_SUCCESS);
    IsJapanese = Length == sizeof(WCHAR) && Decoded[0] == Text.Buffer[0];
    Expected = IsJapanese ? &Japanese : &Default;
    trace("Requested %lu/%lu, active OEM mapping of 8366 is %04x (%lu bytes)\n",
          AnsiCp, OemCp, Decoded[0], Length);

    Status = RtlUnicodeStringToCountedOemString(&Result, &Text, FALSE);
    ok_ntstatus(Status, STATUS_BUFFER_OVERFLOW);
    ok_int(Result.Length, 0);
    ok_int(Result.MaximumLength, 0);
    ok_ptr(Result.Buffer, NULL);

    memset(Data, 0x55, sizeof(Data));
    Result.Buffer = Data;
    Result.MaximumLength = Expected->Length - 1;
    Status = RtlUnicodeStringToCountedOemString(&Result, &Text, FALSE);
    ok_ntstatus(Status, STATUS_BUFFER_OVERFLOW);
    ok_int(Result.Length, 0);
    ok_int(Result.MaximumLength, Expected->Length - 1);
    ok_ptr(Result.Buffer, Data);
    for (ULONG Index = 0; Index < sizeof(Data); ++Index)
        ok_int(Data[Index], 0x55);

    Result.MaximumLength = Expected->Length;
    Status = RtlUnicodeStringToCountedOemString(&Result, &Text, FALSE);
    ok_ntstatus(Status, IsJapanese ? STATUS_SUCCESS : STATUS_UNMAPPABLE_CHARACTER);
    ok_int(Result.Length, Expected->Length);
    ok_int(Result.MaximumLength, Expected->Length);
    ok_ptr(Result.Buffer, Data);
    ok_int(memcmp(Data, Expected->Buffer, Expected->Length), 0);
    ok_int(Data[Expected->Length], 0x55);
}

START_TEST(RtlUnicodeStringToCountedOemString)
{
    WCHAR BufferU[10];
    CHAR BufferOem[10];
    UNICODE_STRING StringU;
    OEM_STRING StringOem;
    NTSTATUS Status;
    int i;

    memset(BufferU, 0xAA, sizeof(BufferU));
    memset(BufferOem, 0xAA, sizeof(BufferOem));

    BufferU[0] = L'A';
    BufferU[1] = UNICODE_NULL;

    StringU.Buffer = BufferU;
    StringU.MaximumLength = 10 * sizeof(WCHAR);

    RtlInitUnicodeString(&StringU, BufferU);
    ok(StringU.Length == 1 * sizeof(WCHAR), "Invalid size: %d\n", StringU.Length);
    ok(StringU.MaximumLength == 2 * sizeof(WCHAR), "Invalid size: %d\n", StringU.MaximumLength);
    ok(StringU.Buffer == BufferU, "Invalid buffer: %p\n", StringU.Buffer);

    StringOem.Buffer = BufferOem;
    StringOem.Length = 0;
    StringOem.MaximumLength = 10 * sizeof(CHAR);

    Status = RtlUnicodeStringToCountedOemString(&StringOem, &StringU, FALSE);
    ok(NT_SUCCESS(Status), "RtlUnicodeStringToCountedOemString failed: %lx\n", Status);
    ok(StringOem.Length == 1 * sizeof(CHAR), "Invalid size: %d\n", StringOem.Length);
    ok(StringOem.MaximumLength == 10 * sizeof(CHAR), "Invalid size: %d\n", StringOem.MaximumLength);
    ok(StringOem.Buffer == BufferOem, "Invalid buffer: %p\n", StringOem.Buffer);

    ok(BufferOem[0] == 'A', "Unexpected first char 0x%02x for OEM string.\n", BufferOem[0]);
    for (i = 1; i < 10; ++i)
    {
        ok(BufferOem[i] == (CHAR)0xAA, "Unexpected char 0x%02x at position %d.\n", BufferOem[i], i);
    }

    ok(i == 10, "String was not null terminated!\n");

    /* Test buffer overflow */
    wcsncpy(BufferU, L"Test", _countof(BufferU));
    RtlInitUnicodeString(&StringU, BufferU);
    StringU.MaximumLength = sizeof(BufferU);
    StringOem.Buffer = BufferOem;
    StringOem.MaximumLength = 1 * sizeof(CHAR);
    StringOem.Length = 0;
    memset(BufferOem, 0xAA, sizeof(BufferOem));

    Status = RtlUnicodeStringToCountedOemString(&StringOem, &StringU, FALSE);
    ok_ntstatus(Status, STATUS_BUFFER_OVERFLOW);
    ok(StringOem.Length == 0, "Invalid size: %d\n", StringOem.Length);
    ok(StringOem.MaximumLength == 1 * sizeof(CHAR), "Invalid size: %d\n", StringOem.MaximumLength);
    ok(StringOem.Buffer == BufferOem, "Invalid buffer: %p\n", StringOem.Buffer);

    for (i = 0; i < 10; ++i)
    {
        ok(BufferOem[i] == (CHAR)0xAA, "Unexpected char 0x%02x at position %d.\n", BufferOem[i], i);
    }

    TestOemConversion(1252, 932);
    TestOemConversion(932, 1252);
    TestOemConversion(932, 932);
    TestOemConversion(1252, 1252);
}
