/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Interlocked bitmap run routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef struct _TEST_BITMAP_EX
{
    ULONG64 SizeOfBitMap;
    PULONG64 Buffer;
} TEST_BITMAP_EX, *PTEST_BITMAP_EX;

typedef VOID (NTAPI *PRUN)(PRTL_BITMAP, ULONG, ULONG);
typedef BOOLEAN (NTAPI *PSET_CLEAR)(PRTL_BITMAP, ULONG, ULONG);
typedef VOID (NTAPI *PRUN_EX)(PTEST_BITMAP_EX, ULONG64, ULONG64);

static PVOID Lookup(PCWSTR Routine)
{
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Routine);
    return MmGetSystemRoutineAddress(&Name);
}

START_TEST(RtlInterlockedBitRun)
{
    PRUN pSet = Lookup(L"RtlInterlockedSetBitRun");
    PRUN pClear = Lookup(L"RtlInterlockedClearBitRun");
    PSET_CLEAR pSetClear = Lookup(L"RtlInterlockedSetClearRun");
    PRUN_EX pSetEx = Lookup(L"RtlInterlockedSetBitRunEx");
    PRUN_EX pClearEx = Lookup(L"RtlInterlockedClearBitRunEx");
    ULONG64 Words[4];
    PULONG Buffer = (PULONG)Words;
    RTL_BITMAP BitMap;
    TEST_BITMAP_EX BitMapEx;

    if (!pSet || !pClear || !pSetClear || !pSetEx || !pClearEx)
    {
        skip(FALSE, "interlocked bit run routines missing\n");
        return;
    }

    RtlZeroMemory(Words, sizeof(Words));
    RtlInitializeBitMap(&BitMap, Buffer, 8 * 32);
    BitMapEx.SizeOfBitMap = 8 * 32;
    BitMapEx.Buffer = Words;

    pSet(&BitMap, 4, 8);
    ok_eq_hex(Buffer[0], 0x00000FF0UL);
    pSet(&BitMap, 28, 40);
    ok_eq_hex(Buffer[0], 0xF0000FF0UL);
    ok_eq_hex(Buffer[1], 0xFFFFFFFFUL);
    ok_eq_hex(Buffer[2], 0x0000000FUL);
    pSet(&BitMap, 96, 32);
    ok_eq_hex(Buffer[3], 0xFFFFFFFFUL);
    pSet(&BitMap, 200, 0);
    ok_eq_hex(Buffer[6], 0UL);

    pClear(&BitMap, 30, 36);
    ok_eq_hex(Buffer[0], 0x30000FF0UL);
    ok_eq_hex(Buffer[1], 0UL);
    ok_eq_hex(Buffer[2], 0x0000000CUL);
    pClear(&BitMap, 96, 32);
    ok_eq_hex(Buffer[3], 0UL);

    RtlZeroMemory(Words, sizeof(Words));
    ok_eq_uint(pSetClear(&BitMap, 40, 60), TRUE);
    ok_eq_hex(Buffer[1], 0xFFFFFF00UL);
    ok_eq_hex(Buffer[2], 0xFFFFFFFFUL);
    ok_eq_hex(Buffer[3], 0x0000000FUL);
    ok_eq_uint(pSetClear(&BitMap, 0, 0), TRUE);
    ok_eq_hex(Buffer[0], 0UL);

    Buffer[5] = 0x00000100;
    ok_eq_uint(pSetClear(&BitMap, 130, 60), FALSE);
    ok_eq_hex(Buffer[4], 0UL);
    ok_eq_hex(Buffer[5], 0x00000100UL);
    ok_eq_uint(pSetClear(&BitMap, 98, 4), FALSE);
    ok_eq_hex(Buffer[3], 0x0000000FUL);
    ok_eq_uint(pSetClear(&BitMap, 104, 8), TRUE);
    ok_eq_hex(Buffer[3], 0x0000FF0FUL);

    RtlZeroMemory(Words, sizeof(Words));
    pSetEx(&BitMapEx, 60, 72);
    ok_eq_hex(Buffer[1], 0xF0000000UL);
    ok_eq_hex(Buffer[2], 0xFFFFFFFFUL);
    ok_eq_hex(Buffer[3], 0xFFFFFFFFUL);
    ok_eq_hex(Buffer[4], 0x0000000FUL);
    pClearEx(&BitMapEx, 62, 68);
    ok_eq_hex(Buffer[1], 0x30000000UL);
    ok_eq_hex(Buffer[2], 0UL);
    ok_eq_hex(Buffer[3], 0UL);
    ok_eq_hex(Buffer[4], 0x0000000CUL);
}
