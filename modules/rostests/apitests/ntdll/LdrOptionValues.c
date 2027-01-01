/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which values of image file execution options are taken, and how they are converted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>

#define KEY_NAME  L"Software\\LdrOptionValues"
#define FILL      0xA5
#define NO_LENGTH 0x7777

static const ULONG Number = 0x12345678;
static const ULONG64 Large = 0x1122334455667788;
static const UCHAR Bytes[] = { 1, 2, 3, 4, 5, 6 };
static const WCHAR Text[] = L"abc", List[] = L"a\0b\0";

static
VOID
TestValues(
    _In_ HANDLE Key)
{
    static const struct
    {
        PCWSTR Name;
        ULONG Type, Size;
        BOOLEAN NoBuffer;
        NTSTATUS Status;
        ULONG Length;
        const VOID *Data;
        ULONG DataSize;
    } Cases[] =
    {
        { L"Number", REG_DWORD, 4, FALSE, STATUS_SUCCESS, 4, &Number, 4 },
        { L"Number", REG_DWORD, 4, TRUE, STATUS_BUFFER_OVERFLOW, 4 },
        { L"Number", REG_DWORD, 2, FALSE, STATUS_INFO_LENGTH_MISMATCH, NO_LENGTH },
        { L"Number", REG_DWORD, 8, FALSE, STATUS_INFO_LENGTH_MISMATCH, NO_LENGTH },
        { L"Number", REG_BINARY, 4, FALSE, STATUS_OBJECT_TYPE_MISMATCH, NO_LENGTH },
        { L"Number", REG_SZ, 4, FALSE, STATUS_OBJECT_TYPE_MISMATCH, NO_LENGTH },
        { L"Number", REG_NONE, 8, FALSE, STATUS_SUCCESS, 4, &Number, 4 },
        { L"Number", REG_NONE, 3, FALSE, STATUS_BUFFER_OVERFLOW, 4 },
        { L"Short", REG_DWORD, 4, FALSE, STATUS_INFO_LENGTH_MISMATCH, NO_LENGTH },
        { L"Large", REG_QWORD, 8, FALSE, STATUS_SUCCESS, 8, &Large, 8 },
        { L"Large", REG_QWORD, 8, TRUE, STATUS_BUFFER_OVERFLOW, 8 },
        { L"Large", REG_QWORD, 4, FALSE, STATUS_INFO_LENGTH_MISMATCH, NO_LENGTH },
        { L"Large", REG_DWORD, 4, FALSE, STATUS_OBJECT_TYPE_MISMATCH, NO_LENGTH },
        { L"Bytes", REG_BINARY, 6, FALSE, STATUS_SUCCESS, 6, Bytes, 6 },
        { L"Bytes", REG_BINARY, 16, FALSE, STATUS_SUCCESS, 6, Bytes, 6 },
        { L"Bytes", REG_BINARY, 5, FALSE, STATUS_BUFFER_OVERFLOW, 6 },
        { L"Bytes", REG_DWORD, 4, FALSE, STATUS_OBJECT_TYPE_MISMATCH, NO_LENGTH },
        { L"List", REG_MULTI_SZ, 32, FALSE, STATUS_SUCCESS, sizeof(List), List, sizeof(List) },
        { L"Text", REG_SZ, 8, FALSE, STATUS_SUCCESS, 8, Text, 8 },
        { L"Text", REG_SZ, 7, FALSE, STATUS_BUFFER_OVERFLOW, 8 },
        { L"Missing", REG_DWORD, 4, FALSE, STATUS_OBJECT_NAME_NOT_FOUND, NO_LENGTH },
    };
    UCHAR Buffer[64];
    ULONG Length, Wrong, i, j;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        RtlFillMemory(Buffer, sizeof(Buffer), FILL);
        Length = NO_LENGTH;
        Status = LdrQueryImageFileKeyOption(Key, Cases[i].Name, Cases[i].Type, Cases[i].NoBuffer ? NULL : Buffer, Cases[i].Size, &Length);
        ok(Status == Cases[i].Status, "Case %lu: returned 0x%08lx, expected 0x%08lx\n", i, Status, Cases[i].Status);
        ok(Length == Cases[i].Length, "Case %lu: the length is 0x%lx, expected 0x%lx\n", i, Length, Cases[i].Length);
        ok(Cases[i].DataSize == 0 || !memcmp(Buffer, Cases[i].Data, Cases[i].DataSize), "Case %lu: wrong data\n", i);
        for (Wrong = 0, j = Cases[i].DataSize; j < sizeof(Buffer); j++)
            Wrong += Buffer[j] != FILL;
        ok(Wrong == 0, "Case %lu: %lu bytes behind the data changed\n", i, Wrong);
    }
}

static const struct
{
    PCWSTR Name, Data;
    ULONG DataLength;
    NTSTATUS Status;
    ULONG Value;
} Texts[] =
{
    { L"Hex", L"0x1F", 10, STATUS_SUCCESS, 0x1F },
    { L"Decimal", L"25", 6, STATUS_SUCCESS, 25 },
    { L"Letters", L"abc", 8, STATUS_SUCCESS, 0 },
    { L"NoEnd", L"0x1F", 8, STATUS_SUCCESS, 0x1F },
    { L"Empty", L"", 0, STATUS_INVALID_PARAMETER, 0 },
    { L"Odd", L"0x1F", 5, STATUS_INVALID_PARAMETER, 0 },
};

static
VOID
TestNumbersInText(
    _In_ HANDLE Key)
{
    ULONG Values[2], Length, Expected, i;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Texts); i++)
    {
        Values[0] = Values[1] = 7;
        Length = NO_LENGTH;
        Status = LdrQueryImageFileKeyOption(Key, Texts[i].Name, REG_DWORD, Values, sizeof(Values), &Length);
        ok(Status == STATUS_INFO_LENGTH_MISMATCH && Length == NO_LENGTH, "%ls: returned 0x%08lx, length 0x%lx\n", Texts[i].Name, Status, Length);
        Status = LdrQueryImageFileKeyOption(Key, Texts[i].Name, REG_DWORD, (PUCHAR)Values + 1, sizeof(ULONG), NULL);
        ok(Status == STATUS_DATATYPE_MISALIGNMENT, "%ls: returned 0x%08lx\n", Texts[i].Name, Status);
        ok(Values[0] == 7 && Values[1] == 7, "%ls: the buffer changed\n", Texts[i].Name);
        Status = LdrQueryImageFileKeyOption(Key, Texts[i].Name, REG_DWORD, NULL, sizeof(ULONG), &Length);
        ok(Status == STATUS_BUFFER_OVERFLOW && Length == sizeof(ULONG), "%ls: returned 0x%08lx, length 0x%lx\n", Texts[i].Name, Status, Length);

        Length = NO_LENGTH;
        Expected = NT_SUCCESS(Texts[i].Status) ? sizeof(ULONG) : NO_LENGTH;
        Status = LdrQueryImageFileKeyOption(Key, Texts[i].Name, REG_DWORD, Values, sizeof(ULONG), &Length);
        ok(Status == Texts[i].Status, "%ls: returned 0x%08lx\n", Texts[i].Name, Status);
        ok(Values[0] == Texts[i].Value && Values[1] == 7, "%ls: the values are %lu and %lu\n", Texts[i].Name, Values[0], Values[1]);
        ok(Length == Expected, "%ls: the length is 0x%lx, expected 0x%lx\n", Texts[i].Name, Length, Expected);
    }
}

static
VOID
TestMissingKey(VOID)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"C:\\no such folder\\no such program.exe");
    HANDLE Key = (HANDLE)(ULONG_PTR)0x1234;
    ULONG Value = 1;
    NTSTATUS Status;

    Status = LdrOpenImageFileOptionsKey(&Path, FALSE, &Key);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "Returned 0x%08lx\n", Status);
    ok(Key == NULL, "The handle is %p\n", Key);
    Status = LdrQueryImageFileExecutionOptions(&Path, L"GlobalFlag", REG_DWORD, &Value, sizeof(Value), NULL);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND && Value == 1, "Returned 0x%08lx and %lu\n", Status, Value);
}

START_TEST(LdrOptionValues)
{
    LONG Error;
    ULONG i;
    HKEY Key;

    TestMissingKey();

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, KEY_NAME, 0, NULL, REG_OPTION_VOLATILE, KEY_READ | KEY_WRITE, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW failed: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = RegSetValueExW(Key, L"Number", 0, REG_DWORD, (const BYTE *)&Number, sizeof(Number));
    Error |= RegSetValueExW(Key, L"Short", 0, REG_DWORD, (const BYTE *)&Number, sizeof(USHORT));
    Error |= RegSetValueExW(Key, L"Large", 0, REG_QWORD, (const BYTE *)&Large, sizeof(Large));
    Error |= RegSetValueExW(Key, L"Bytes", 0, REG_BINARY, Bytes, sizeof(Bytes));
    Error |= RegSetValueExW(Key, L"List", 0, REG_MULTI_SZ, (const BYTE *)List, sizeof(List));
    Error |= RegSetValueExW(Key, L"Text", 0, REG_SZ, (const BYTE *)Text, sizeof(Text));
    for (i = 0; i < RTL_NUMBER_OF(Texts); i++)
        Error |= RegSetValueExW(Key, Texts[i].Name, 0, REG_SZ, (const BYTE *)Texts[i].Data, Texts[i].DataLength);
    ok(Error == ERROR_SUCCESS, "RegSetValueExW failed: %ld\n", Error);

    TestValues(Key);
    TestNumbersInText(Key);

    RegCloseKey(Key);
    Error = RegDeleteKeyW(HKEY_CURRENT_USER, KEY_NAME);
    ok(Error == ERROR_SUCCESS, "RegDeleteKeyW failed: %ld\n", Error);
}
