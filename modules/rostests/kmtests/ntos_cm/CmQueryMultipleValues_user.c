/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NtQueryMultipleValueKey with a value list whose answer does not fit its length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ndk/cmfuncs.h>

#define VALUE_KEY L"SOFTWARE\\KmtQueryMultipleValues"
#define VALUE_NAME L"Value"
#define SMALL_VALUE_NAME L"SmallValue"
#define VALUE_SIZE 0x100000
#define VALUES_FILLING_A_ULONG (MAXULONG / VALUE_SIZE + 1)
#define BOTH_SIZE ((SIZE_T)2 * VALUE_SIZE)
#define DATA_BYTE(Offset) ((UCHAR)((Offset) * 37 + 11))

static
BOOLEAN
MatchesValue(
    _In_reads_bytes_(Length) const PUCHAR Data,
    _In_ ULONG Length)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (Data[Index] != DATA_BYTE(Index)) return FALSE;
    }

    return TRUE;
}

static
BOOLEAN
IsZero(
    _In_reads_bytes_(Length) const PUCHAR Data,
    _In_ ULONG Length)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (Data[Index] != 0) return FALSE;
    }

    return TRUE;
}

START_TEST(CmQueryMultipleValues)
{
    PKEY_VALUE_ENTRY Entries;
    PUCHAR Reserved;
    PUCHAR Answer;
    PUCHAR Both;
    PUCHAR Data;
    UNICODE_STRING Name;
    UNICODE_STRING SmallName;
    SIZE_T ReservedSize;
    ULONG BufferLength;
    ULONG Required;
    HKEY Key;
    LONG Error;
    ULONG Index;
    NTSTATUS Status;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                            VALUE_KEY,
                            0,
                            NULL,
                            REG_OPTION_VOLATILE,
                            KEY_ALL_ACCESS,
                            NULL,
                            &Key,
                            NULL);
    ok_eq_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        return;
    }

    Data = HeapAlloc(GetProcessHeap(), 0, VALUE_SIZE);
    Entries = HeapAlloc(GetProcessHeap(),
                        HEAP_ZERO_MEMORY,
                        VALUES_FILLING_A_ULONG * sizeof(*Entries));
    ok(Data != NULL && Entries != NULL, "no heap\n");
    if (Data == NULL || Entries == NULL)
    {
        RegCloseKey(Key);
        if (Data != NULL) HeapFree(GetProcessHeap(), 0, Data);
        if (Entries != NULL) HeapFree(GetProcessHeap(), 0, Entries);
        return;
    }

    for (Index = 0; Index < VALUE_SIZE; Index++)
    {
        Data[Index] = DATA_BYTE(Index);
    }

    RtlInitUnicodeString(&Name, VALUE_NAME);

    Status = NtSetValueKey(Key, &Name, 0, REG_BINARY, Data, VALUE_SIZE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    RtlInitUnicodeString(&SmallName, SMALL_VALUE_NAME);
    Status = NtSetValueKey(Key, &SmallName, 0, REG_BINARY, Data, 3);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        RegCloseKey(Key);
        HeapFree(GetProcessHeap(), 0, Entries);
        HeapFree(GetProcessHeap(), 0, Data);
        return;
    }

    for (Index = 0; Index < VALUES_FILLING_A_ULONG; Index++)
    {
        Entries[Index].ValueName = &Name;
    }

    /* A wrapped length puts the copy 4 GB less a value above the answer, or a value below it on a 32-bit kernel */
    ReservedSize = (sizeof(SIZE_T) == 4) ? BOTH_SIZE : 0x100000000ULL + BOTH_SIZE;
    Reserved = VirtualAlloc(NULL, ReservedSize, MEM_RESERVE, PAGE_NOACCESS);
    ok(Reserved != NULL, "VirtualAlloc failed with %lu\n", GetLastError());
    if (Reserved == NULL)
    {
        RegCloseKey(Key);
        HeapFree(GetProcessHeap(), 0, Entries);
        HeapFree(GetProcessHeap(), 0, Data);
        return;
    }

    Answer = Reserved + VALUE_SIZE;
    ok(VirtualAlloc(Answer, VALUE_SIZE, MEM_COMMIT, PAGE_READWRITE) == Answer,
       "VirtualAlloc failed with %lu\n", GetLastError());

    Entries[1].Type = 0xdeadbeef;
    Entries[1].DataLength = 0xdeadbeef;
    Entries[1].DataOffset = 0xdeadbeef;
    BufferLength = VALUE_SIZE;
    Required = 0;
    Status = NtQueryMultipleValueKey(Key,
                                     Entries,
                                     VALUES_FILLING_A_ULONG,
                                     Answer,
                                     &BufferLength,
                                     &Required);

    /* The list tells a wrapped length of nothing, copies the one value that fits and reports an overflow */
    ok_eq_hex(Status, STATUS_BUFFER_OVERFLOW);
    ok_eq_ulong(BufferLength, VALUE_SIZE);
    ok_eq_ulong(Required, 0);
    ok_eq_ulong(Entries[0].Type, REG_BINARY);
    ok_eq_ulong(Entries[0].DataLength, VALUE_SIZE);
    ok_eq_ulong(Entries[0].DataOffset, 0);
    ok_eq_ulong(Entries[1].Type, 0);
    ok_eq_ulong(Entries[1].DataLength, 0);
    ok_eq_ulong(Entries[1].DataOffset, 0);
    ok(MatchesValue(Answer, VALUE_SIZE), "the first value differs\n");

    /* Two values fit: the answer is both, one after the other */
    Both = VirtualAlloc(NULL, BOTH_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Both != NULL, "VirtualAlloc failed with %lu\n", GetLastError());
    if (Both == NULL)
    {
        VirtualFree(Reserved, 0, MEM_RELEASE);
        RegCloseKey(Key);
        HeapFree(GetProcessHeap(), 0, Entries);
        HeapFree(GetProcessHeap(), 0, Data);
        return;
    }

    RtlZeroMemory(Entries, 2 * sizeof(*Entries));
    Entries[0].ValueName = &Name;
    Entries[1].ValueName = &Name;
    BufferLength = 2 * VALUE_SIZE;
    Required = 0;
    Status = NtQueryMultipleValueKey(Key, Entries, 2, Both, &BufferLength, &Required);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(BufferLength, 2 * VALUE_SIZE);
    ok_eq_ulong(Required, 2 * VALUE_SIZE);
    ok_eq_ulong(Entries[0].Type, REG_BINARY);
    ok_eq_ulong(Entries[0].DataLength, VALUE_SIZE);
    ok_eq_ulong(Entries[0].DataOffset, 0);
    ok_eq_ulong(Entries[1].DataOffset, VALUE_SIZE);
    ok(MatchesValue(Both, VALUE_SIZE), "the first value differs\n");
    ok(MatchesValue(Both + VALUE_SIZE, VALUE_SIZE), "the second value differs\n");

    /* One value fits: the answer is that one, and the length the whole needs is told */
    RtlZeroMemory(Both, BOTH_SIZE);
    RtlZeroMemory(Entries, 2 * sizeof(*Entries));
    Entries[0].ValueName = &Name;
    Entries[1].ValueName = &Name;
    BufferLength = VALUE_SIZE;
    Required = 0;
    Status = NtQueryMultipleValueKey(Key, Entries, 2, Both, &BufferLength, &Required);
    ok_eq_hex(Status, STATUS_BUFFER_OVERFLOW);
    ok_eq_ulong(Required, 2 * VALUE_SIZE);
    ok(MatchesValue(Both, VALUE_SIZE), "the first value differs\n");
    ok(IsZero(Both + VALUE_SIZE, VALUE_SIZE), "the second value was written\n");

    /* The told length is what the answer used, not what the buffer was given */
    RtlZeroMemory(Both, BOTH_SIZE);
    RtlZeroMemory(Entries, 2 * sizeof(*Entries));
    Entries[0].ValueName = &Name;
    Entries[1].ValueName = &Name;
    BufferLength = VALUE_SIZE + 512;
    Required = 0;
    Status = NtQueryMultipleValueKey(Key, Entries, 2, Both, &BufferLength, &Required);
    ok_eq_hex(Status, STATUS_BUFFER_OVERFLOW);
    ok_eq_ulong(BufferLength, VALUE_SIZE);
    ok_eq_ulong(Required, 2 * VALUE_SIZE);

    /* The positions of an answer align to a ULONG, not wider */
    RtlZeroMemory(Both, BOTH_SIZE);
    RtlZeroMemory(Entries, 2 * sizeof(*Entries));
    Entries[0].ValueName = &SmallName;
    Entries[1].ValueName = &SmallName;
    BufferLength = 64;
    Required = 0;
    Status = NtQueryMultipleValueKey(Key, Entries, 2, Both, &BufferLength, &Required);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Entries[0].DataOffset, 0);
    ok_eq_ulong(Entries[0].DataLength, 3);
    ok_eq_ulong(Entries[1].DataOffset, 4);
    ok_eq_ulong(Required, 7);
    ok_eq_ulong(BufferLength, 7);

    VirtualFree(Both, 0, MEM_RELEASE);
    VirtualFree(Reserved, 0, MEM_RELEASE);
    HeapFree(GetProcessHeap(), 0, Entries);
    HeapFree(GetProcessHeap(), 0, Data);
    RegCloseKey(Key);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, VALUE_KEY);
}
