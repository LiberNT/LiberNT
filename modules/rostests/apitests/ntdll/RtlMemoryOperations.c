/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the exported RTL memory routines independently of SDK intrinsics
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef SIZE_T (NTAPI *COMPARE_BYTES)(const VOID *, const VOID *, SIZE_T);
typedef SIZE_T (NTAPI *COMPARE_WORDS)(PVOID, SIZE_T, ULONG);
typedef VOID (NTAPI *MOVE_BYTES)(PVOID, const VOID *, SIZE_T);
typedef VOID (NTAPI *FILL_BYTES)(PVOID, SIZE_T, UCHAR);
typedef VOID (NTAPI *ZERO_BYTES)(PVOID, SIZE_T);
typedef VOID (NTAPI *FILL_WORDS)(PVOID, SIZE_T, ULONG);
typedef VOID (NTAPI *FILL_QUADS)(PVOID, SIZE_T, ULONGLONG);
typedef USHORT (FASTCALL *SWAP_16)(USHORT);
typedef ULONG (FASTCALL *SWAP_32)(ULONG);
typedef ULONGLONG (FASTCALL *SWAP_64)(ULONGLONG);

static VOID
TestByteOperations(HMODULE Library)
{
    COMPARE_BYTES Compare = (COMPARE_BYTES)GetProcAddress(Library, "RtlCompareMemory");
    MOVE_BYTES Move = (MOVE_BYTES)GetProcAddress(Library, "RtlMoveMemory");
    FILL_BYTES Fill = (FILL_BYTES)GetProcAddress(Library, "RtlFillMemory");
    ZERO_BYTES Zero = (ZERO_BYTES)GetProcAddress(Library, "RtlZeroMemory");
    UCHAR Buffer[96], Expected[96], Original[96];
    ULONG Index, Length;

    ok(Compare && Move && Fill && Zero, "Missing byte exports\n");
    if (!Compare || !Move || !Fill || !Zero)
        return;

    for (Index = 0; Index < sizeof(Original); ++Index)
        Original[Index] = (UCHAR)(Index * 7);
    for (Length = 0; Length <= 80; ++Length)
    {
        memcpy(Buffer, Original, sizeof(Buffer));
        memcpy(Expected, Original, sizeof(Expected));
        memcpy(Expected + 5, Original + 2, Length);
        Move(Buffer + 5, Buffer + 2, Length);
        ok(!memcmp(Buffer, Expected, sizeof(Buffer)), "Right move %lu\n", Length);

        memcpy(Buffer, Original, sizeof(Buffer));
        memcpy(Expected, Original, sizeof(Expected));
        memcpy(Expected + 2, Original + 5, Length);
        Move(Buffer + 2, Buffer + 5, Length);
        ok(!memcmp(Buffer, Expected, sizeof(Buffer)), "Left move %lu\n", Length);

        Fill(Buffer + 3, Length, 0x7d);
        memset(Expected + 3, 0x7d, Length);
        ok(!memcmp(Buffer, Expected, sizeof(Buffer)), "Fill %lu\n", Length);
        Zero(Buffer + 3, Length);
        memset(Expected + 3, 0, Length);
        ok(!memcmp(Buffer, Expected, sizeof(Buffer)), "Zero %lu\n", Length);

        Expected[Length + 3] ^= 0xff;
        ok_eq_size(Compare(Buffer + 3, Expected + 3, Length), Length);
        ok_eq_size(Compare(Buffer + 3, Expected + 3, 88), Length);
    }
}

static VOID
TestWordOperations(HMODULE Library, BOOL Arm64)
{
    COMPARE_WORDS Compare = (COMPARE_WORDS)GetProcAddress(Library, "RtlCompareMemoryUlong");
    FILL_WORDS Fill = (FILL_WORDS)GetProcAddress(Library, "RtlFillMemoryUlong");
    FILL_QUADS Fill64 = (FILL_QUADS)GetProcAddress(Library, "RtlFillMemoryUlonglong");
    ULONGLONG Storage[24], Pattern = 0x1234567887654321ULL;
    UCHAR *Bytes = (UCHAR *)Storage;
    ULONG Word = (ULONG)Pattern;
    ULONG Index, Offset, Length;
    UCHAR Expected[sizeof(Storage)];

    ok(Compare != NULL, "Missing RtlCompareMemoryUlong\n");
    if (Arm64)
    {
        ok(Fill != NULL, "Missing RtlFillMemoryUlong\n");
        ok(Fill64 != NULL, "Missing RtlFillMemoryUlonglong\n");
    }

    for (Offset = 0; Offset < 8; ++Offset)
    {
        for (Length = 0; Length <= 128; Length += 4)
        {
            memset(Bytes, 0x44, sizeof(Storage));
            if (Compare)
            {
                ULONG Match = Arm64 && Offset % sizeof(ULONG) ? 0 : Length;
                ok_eq_size(Compare(Bytes + Offset, Length, 0x44444444), Match);
                if (Length && !Offset)
                {
                    Bytes[Length - 1] = 0;
                    ok_eq_size(Compare(Bytes, Length, 0x44444444), Length - sizeof(ULONG));
                }
            }

            /* Unlike the comparison, each pattern fill requires a naturally aligned destination. */
            if (Fill)
            {
                memset(Bytes, 0xcc, sizeof(Storage));
                memset(Expected, 0xcc, sizeof(Expected));
                for (Index = 0; Index < Length; Index += 4)
                    memcpy(Expected + Offset * sizeof(ULONG) + Index, &Word, sizeof(Word));
                Fill(Bytes + Offset * sizeof(ULONG), Length, Word);
                ok(!memcmp(Bytes, Expected, sizeof(Storage)), "Word fill at %lu, length %lu\n", Offset, Length);
            }
            if (Fill64 && !(Length % sizeof(Pattern)))
            {
                memset(Bytes, 0xcc, sizeof(Storage));
                memset(Expected, 0xcc, sizeof(Expected));
                for (Index = 0; Index < Length; Index += sizeof(Pattern))
                    memcpy(Expected + Offset * sizeof(Pattern) + Index, &Pattern, sizeof(Pattern));
                Fill64(Bytes + Offset * sizeof(Pattern), Length, Pattern);
                ok(!memcmp(Bytes, Expected, sizeof(Storage)), "Quad fill at %lu, length %lu\n", Offset, Length);
            }
        }
    }
    if (Compare && Arm64)
    {
        memset(Bytes, 0x44, sizeof(Storage));
        ok_eq_size(Compare(Bytes, 5, 0x44444444), 0);
    }
}

START_TEST(RtlMemoryOperations)
{
    HMODULE Library = GetModuleHandleW(L"ntdll.dll");
    SWAP_16 Swap16 = (SWAP_16)GetProcAddress(Library, "RtlUshortByteSwap");
    SWAP_32 Swap32 = (SWAP_32)GetProcAddress(Library, "RtlUlongByteSwap");
    SWAP_64 Swap64 = (SWAP_64)GetProcAddress(Library, "RtlUlonglongByteSwap");
    SYSTEM_INFO System;
    BOOL Arm64;

    GetSystemInfo(&System);
    Arm64 = System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64;
    if (Arm64 || System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL)
    {
        ok(Swap16 != NULL, "Missing RtlUshortByteSwap\n");
        ok(Swap32 != NULL, "Missing RtlUlongByteSwap\n");
        ok(Swap64 != NULL, "Missing RtlUlonglongByteSwap\n");
    }
    if (Swap16)
        ok_eq_hex(Swap16(0xab30), 0x30ab);
    if (Swap32)
        ok_eq_hex(Swap32(0xbc010820), 0x200801bc);
    if (Swap64)
        ok_eq_longlong(Swap64(0x0123456789abcdefULL), 0xefcdab8967452301ULL);

    TestByteOperations(Library);
    TestWordOperations(Library, Arm64);
}
