/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for RtlComputeCrc32, RtlCrc32 and RtlCrc64
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef ULONG (NTAPI *PFN_CRC32)(const VOID *Buffer, SIZE_T Size, ULONG InitialCrc);
typedef ULONGLONG (NTAPI *PFN_CRC64)(const VOID *Buffer, SIZE_T Size, ULONGLONG InitialCrc);

static
ULONGLONG
Remainder(const UCHAR *Buffer, SIZE_T Size, ULONGLONG Crc, ULONGLONG Polynomial, ULONGLONG Mask)
{
    ULONG Bit;

    Crc ^= Mask;
    while (Size-- != 0)
    {
        Crc ^= *Buffer++;
        for (Bit = 0; Bit < 8; Bit++)
            Crc = (Crc >> 1) ^ ((Crc & 1) ? Polynomial : 0);
    }

    return Crc ^ Mask;
}

START_TEST(RtlChecksum)
{
    static const UCHAR Digits[] = "123456789";
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    PFN_CRC32 pRtlCrc32 = (PFN_CRC32)GetProcAddress(Ntdll, "RtlCrc32");
    PFN_CRC64 pRtlCrc64 = (PFN_CRC64)GetProcAddress(Ntdll, "RtlCrc64");
    UCHAR Data[300];
    ULONG Size;
    ULONG Start;
    ULONG i;

    for (i = 0; i < sizeof(Data); i++)
        Data[i] = (UCHAR)(i * 167 + (i >> 8) + 13);

    ok(RtlComputeCrc32(0, Digits, 9) == 0xcbf43926, "got 0x%lx\n", RtlComputeCrc32(0, Digits, 9));
    ok(RtlComputeCrc32(0x12345678, Data, 0) == 0x12345678, "got 0x%lx\n", RtlComputeCrc32(0x12345678, Data, 0));
    ok(RtlComputeCrc32(0x12345678, NULL, 0) == 0, "got 0x%lx\n", RtlComputeCrc32(0x12345678, NULL, 0));
    StartSeh()
        ok(RtlComputeCrc32(0x12345678, NULL, 5) == 0, "A missing buffer has a checksum\n");
    EndSeh(STATUS_SUCCESS);
    for (Size = 0; Size < 260; Size += 13)
    {
        Start = Size * 0x01234567;
        ok(RtlComputeCrc32(Start, Data + Size % 8, Size) ==
           (ULONG)Remainder(Data + Size % 8, Size, Start, 0xEDB88320, MAXULONG), "Size %lu\n", Size);
    }

    ok(pRtlCrc32 != NULL, "RtlCrc32 is not exported\n");
    ok(pRtlCrc64 != NULL, "RtlCrc64 is not exported\n");
    if (!pRtlCrc32 || !pRtlCrc64)
        return;

    ok(pRtlCrc32(Digits, 9, 0) == 0xe3069283, "got 0x%lx\n", pRtlCrc32(Digits, 9, 0));
    ok(pRtlCrc32(NULL, 0, 5) == 5, "got 0x%lx\n", pRtlCrc32(NULL, 0, 5));
    ok(pRtlCrc64(Digits, 9, 0) == 0xae8b14860a799888ULL, "got 0x%I64x\n", pRtlCrc64(Digits, 9, 0));
    ok(pRtlCrc64(NULL, 0, 5) == 5, "got 0x%I64x\n", pRtlCrc64(NULL, 0, 5));
    for (Size = 0; Size < 260; Size += 13)
    {
        Start = Size * 0x01234567;
        ok(pRtlCrc32(Data + Size % 8, Size, Start) ==
           (ULONG)Remainder(Data + Size % 8, Size, Start, 0x82F63B78, MAXULONG), "Size %lu\n", Size);
        ok(pRtlCrc64(Data + Size % 8, Size, Start) ==
           Remainder(Data + Size % 8, Size, Start, 0x9A6C9329AC4BC9B5ULL, MAXULONGLONG), "Size %lu\n", Size);
    }
}
