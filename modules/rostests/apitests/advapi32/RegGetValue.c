/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the type restrictions of RegGetValueW
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/cmfuncs.h>

#define TEST_KEY L"Software\\LiberNTRegGetValueTest"

typedef struct _TYPE_CASE
{
    PCWSTR Name;
    DWORD Type;
    DWORD Size;
    DWORD QuerySize;
} TYPE_CASE;

static const TYPE_CASE TypeCases[] =
{
    { L"None", REG_NONE, 8, 8 },
    { L"Sz", REG_SZ, 8, 10 },
    { L"ExpandSz", REG_EXPAND_SZ, 8, 10 },
    { L"Binary", REG_BINARY, 8, 8 },
    { L"Dword", REG_DWORD, 4, 4 },
    { L"DwordBigEndian", REG_DWORD_BIG_ENDIAN, 4, 4 },
    { L"Link", REG_LINK, 8, 8 },
    { L"MultiSz", REG_MULTI_SZ, 8, 12 },
    { L"ResourceList", REG_RESOURCE_LIST, 8, 8 },
    { L"FullResourceDescriptor", REG_FULL_RESOURCE_DESCRIPTOR, 8, 8 },
    { L"ResourceRequirementsList", REG_RESOURCE_REQUIREMENTS_LIST, 8, 8 },
    { L"Qword", REG_QWORD, 8, 8 },
};

static const BYTE ValueData[8] = { 'A', 0, 'B', 0, 0, 0, 0, 0 };

typedef struct _STRING_CASE
{
    PCWSTR Name;
    DWORD Type;
    DWORD Size;
    DWORD ReadSize;
    DWORD QuerySize;
} STRING_CASE;

static const STRING_CASE StringCases[] =
{
    { L"SzUnterminated", REG_SZ, 4, 6, 6 },
    { L"SzEmpty", REG_SZ, 0, 2, 2 },
    { L"SzTerminated", REG_SZ, 6, 6, 8 },
    { L"ExpandSzTerminated", REG_EXPAND_SZ, 6, 6, 8 },
    { L"MultiSzUnterminated", REG_MULTI_SZ, 4, 8, 8 },
    { L"MultiSzOneNul", REG_MULTI_SZ, 6, 8, 10 },
    { L"MultiSzEmpty", REG_MULTI_SZ, 0, 4, 4 },
    { L"SzOdd3", REG_SZ, 3, 4, 5 },
    { L"SzOdd5", REG_SZ, 5, 6, 7 },
    { L"SzOdd7", REG_SZ, 7, 7, 9 },
    { L"MultiSzOdd5", REG_MULTI_SZ, 5, 8, 9 },
    { L"MultiSzOdd7", REG_MULTI_SZ, 7, 8, 11 },
};

static LONG SetRawValue(HKEY Key, PCWSTR Name, DWORD Type, const BYTE *Data, DWORD Size)
{
    UNICODE_STRING ValueName;

    RtlInitUnicodeString(&ValueName, Name);
    return RtlNtStatusToDosError(NtSetValueKey(Key, &ValueName, 0, Type, (PVOID)Data, Size));
}

static void TestStringSize(HKEY Key, const STRING_CASE *Case)
{
    BYTE Data[32];
    DWORD Type = 0xDEADBEEF;
    DWORD Size = sizeof(Data);
    LONG Status;

    Status = SetRawValue(Key, Case->Name, Case->Type, ValueData, Case->Size);
    ok(Status == ERROR_SUCCESS, "%ls: NtSetValueKey returned %ld\n", Case->Name, Status);

    memset(Data, 0xCC, sizeof(Data));
    Status = RegGetValueW(Key, NULL, Case->Name, RRF_RT_ANY | RRF_NOEXPAND, &Type, Data, &Size);
    ok(Status == ERROR_SUCCESS, "%ls: RegGetValueW returned %ld\n", Case->Name, Status);
    ok(Type == Case->Type, "%ls: got type %lu\n", Case->Name, Type);
    ok(Size == Case->ReadSize, "%ls: got size %lu\n", Case->Name, Size);
    ok(Size >= sizeof(WCHAR) && Size <= sizeof(Data) && *(WCHAR *)&Data[Size - sizeof(WCHAR)] == 0, "%ls: data is not terminated\n", Case->Name);

    Type = 0xDEADBEEF;
    Size = 0;
    Status = RegGetValueW(Key, NULL, Case->Name, RRF_RT_ANY | RRF_NOEXPAND, &Type, NULL, &Size);
    ok(Status == ERROR_SUCCESS, "%ls: size query returned %ld\n", Case->Name, Status);
    ok(Type == Case->Type, "%ls: size query got type %lu\n", Case->Name, Type);
    ok(Size == Case->QuerySize, "%ls: size query got size %lu\n", Case->Name, Size);

    Type = 0xDEADBEEF;
    Size = 1;
    Status = RegGetValueW(Key, NULL, Case->Name, RRF_RT_ANY | RRF_NOEXPAND, &Type, Data, &Size);
    ok(Status == ERROR_MORE_DATA, "%ls: short buffer returned %ld\n", Case->Name, Status);
    ok(Size == Case->QuerySize, "%ls: short buffer got size %lu\n", Case->Name, Size);
}

static void TestAnyType(HKEY Key, const TYPE_CASE *Case)
{
    BYTE Data[32];
    DWORD Type = 0xDEADBEEF;
    DWORD Size = sizeof(Data);
    LONG Status;

    Status = RegGetValueW(Key, NULL, Case->Name, RRF_RT_ANY | RRF_NOEXPAND, &Type, Data, &Size);
    ok(Status == ERROR_SUCCESS, "type %lu: RegGetValueW returned %ld\n", Case->Type, Status);
    ok(Type == Case->Type, "type %lu: got type %lu\n", Case->Type, Type);
    ok(Size == Case->Size, "type %lu: got size %lu\n", Case->Type, Size);
    ok(memcmp(Data, ValueData, Case->Size) == 0, "type %lu: data differs\n", Case->Type);

    Type = 0xDEADBEEF;
    Size = 0;
    Status = RegGetValueW(Key, NULL, Case->Name, RRF_RT_ANY | RRF_NOEXPAND, &Type, NULL, &Size);
    ok(Status == ERROR_SUCCESS, "type %lu: size query returned %ld\n", Case->Type, Status);
    ok(Type == Case->Type, "type %lu: size query got type %lu\n", Case->Type, Type);
    ok(Size == Case->QuerySize, "type %lu: size query got size %lu\n", Case->Type, Size);
}

typedef struct _BUFFER_CASE
{
    PCWSTR Name;
    DWORD Flags;
    DWORD BufferSize;
    LONG Status;
    DWORD Type;
    DWORD Size;
} BUFFER_CASE;

static const BUFFER_CASE BufferCases[] =
{
    { L"SzUnterminated", RRF_RT_ANY | RRF_NOEXPAND, 4, ERROR_MORE_DATA, REG_SZ, 6 },
    { L"SzUnterminated", RRF_RT_ANY | RRF_NOEXPAND, 6, ERROR_SUCCESS, REG_SZ, 6 },
    { L"SzTerminated", RRF_RT_REG_SZ, 0, ERROR_SUCCESS, REG_SZ, 8 },
    { L"MultiSzOneNul", RRF_RT_ANY | RRF_NOEXPAND, 6, ERROR_MORE_DATA, REG_MULTI_SZ, 8 },
    { L"MultiSzUnterminated", RRF_RT_ANY | RRF_NOEXPAND, 6, ERROR_MORE_DATA, REG_MULTI_SZ, 8 },
    { L"MultiSzUnterminated", RRF_RT_ANY | RRF_NOEXPAND, 4, ERROR_MORE_DATA, REG_MULTI_SZ, 8 },
    { L"MultiSz", RRF_RT_ANY | RRF_NOEXPAND, 8, ERROR_SUCCESS, REG_MULTI_SZ, 8 },
    { L"SzTerminated", RRF_RT_ANY | RRF_NOEXPAND, 6, ERROR_SUCCESS, REG_SZ, 6 },
    { L"SzTerminated", RRF_RT_ANY | RRF_NOEXPAND, 7, ERROR_SUCCESS, REG_SZ, 6 },
    { L"SzTerminated", RRF_RT_ANY | RRF_NOEXPAND, 8, ERROR_SUCCESS, REG_SZ, 6 },
    { L"Sz", RRF_RT_ANY | RRF_NOEXPAND, 8, ERROR_SUCCESS, REG_SZ, 8 },
    { L"ExpandSzTerminated", RRF_RT_ANY | RRF_NOEXPAND, 6, ERROR_SUCCESS, REG_EXPAND_SZ, 6 },
    { L"MultiSzOneNul", RRF_RT_REG_MULTI_SZ, 8, ERROR_SUCCESS, REG_MULTI_SZ, 8 },
    { L"ExpandSzTerminated", RRF_RT_ANY, 32, ERROR_SUCCESS, REG_SZ, 6 },
    { L"ExpandSzTerminated", RRF_RT_ANY, 0, ERROR_SUCCESS, REG_SZ, 6 },
    { L"SzOdd3", RRF_RT_ANY | RRF_NOEXPAND, 2, ERROR_MORE_DATA, REG_SZ, 5 },
    { L"SzOdd3", RRF_RT_ANY | RRF_NOEXPAND, 3, ERROR_MORE_DATA, REG_SZ, 4 },
    { L"SzOdd3", RRF_RT_ANY | RRF_NOEXPAND, 4, ERROR_SUCCESS, REG_SZ, 4 },
    { L"SzOdd5", RRF_RT_ANY | RRF_NOEXPAND, 5, ERROR_MORE_DATA, REG_SZ, 6 },
    { L"SzOdd5", RRF_RT_ANY | RRF_NOEXPAND, 6, ERROR_SUCCESS, REG_SZ, 6 },
    { L"SzOdd7", RRF_RT_ANY | RRF_NOEXPAND, 6, ERROR_MORE_DATA, REG_SZ, 9 },
    { L"SzOdd7", RRF_RT_ANY | RRF_NOEXPAND, 7, ERROR_SUCCESS, REG_SZ, 7 },
    { L"MultiSzOdd5", RRF_RT_ANY | RRF_NOEXPAND, 7, ERROR_MORE_DATA, REG_MULTI_SZ, 8 },
    { L"MultiSzOdd7", RRF_RT_ANY | RRF_NOEXPAND, 7, ERROR_MORE_DATA, REG_MULTI_SZ, 8 },
    { L"MultiSzOdd7", RRF_RT_ANY | RRF_NOEXPAND, 8, ERROR_SUCCESS, REG_MULTI_SZ, 8 },
};

static void TestStringBuffer(HKEY Key, const BUFFER_CASE *Case)
{
    BYTE Data[32];
    DWORD Type = 0xDEADBEEF;
    DWORD Size = Case->BufferSize;
    LONG Status;

    memset(Data, 0xCC, sizeof(Data));
    Status = RegGetValueW(Key, NULL, Case->Name, Case->Flags, &Type, Case->BufferSize ? Data : NULL, &Size);
    ok(Status == Case->Status, "%ls/%lu: RegGetValueW returned %ld\n", Case->Name, Case->BufferSize, Status);
    ok(Type == Case->Type, "%ls/%lu: got type %lu\n", Case->Name, Case->BufferSize, Type);
    ok(Size == Case->Size, "%ls/%lu: got size %lu\n", Case->Name, Case->BufferSize, Size);
}

START_TEST(RegGetValue)
{
    BYTE Data[32];
    DWORD Type;
    DWORD Size;
    HKEY Key;
    LONG Status;
    ULONG Index;

    RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
    Status = RegCreateKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Status == ERROR_SUCCESS, "RegCreateKeyExW returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;

    for (Index = 0; Index < _countof(TypeCases); Index++)
    {
        Status = SetRawValue(Key, TypeCases[Index].Name, TypeCases[Index].Type, ValueData, TypeCases[Index].Size);
        ok(Status == ERROR_SUCCESS, "type %lu: NtSetValueKey returned %ld\n", TypeCases[Index].Type, Status);
    }

    for (Index = 0; Index < _countof(TypeCases); Index++)
        TestAnyType(Key, &TypeCases[Index]);

    for (Index = 0; Index < _countof(StringCases); Index++)
        TestStringSize(Key, &StringCases[Index]);

    for (Index = 0; Index < _countof(BufferCases); Index++)
        TestStringBuffer(Key, &BufferCases[Index]);

    Type = 0xDEADBEEF;
    Size = sizeof(Data);
    Status = RegGetValueW(Key, NULL, L"FullResourceDescriptor", RRF_RT_REG_BINARY, &Type, Data, &Size);
    ok(Status == ERROR_UNSUPPORTED_TYPE, "RRF_RT_REG_BINARY on a resource descriptor returned %ld\n", Status);
    ok(Type == REG_FULL_RESOURCE_DESCRIPTOR, "RRF_RT_REG_BINARY on a resource descriptor got type %lu\n", Type);

    Type = 0xDEADBEEF;
    Size = sizeof(Data);
    Status = RegGetValueW(Key, NULL, L"Binary", RRF_RT_REG_BINARY, &Type, Data, &Size);
    ok(Status == ERROR_SUCCESS, "RRF_RT_REG_BINARY on a binary value returned %ld\n", Status);
    ok(Type == REG_BINARY, "RRF_RT_REG_BINARY on a binary value got type %lu\n", Type);

    RegCloseKey(Key);
    Status = RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
    ok(Status == ERROR_SUCCESS, "RegDeleteKeyW returned %ld\n", Status);
}
