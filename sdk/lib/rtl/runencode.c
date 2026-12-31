/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reversible string obfuscation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

#define RTLP_RUN_FIRST_BYTE 0x43

static UCHAR
RtlpChooseRunSeed(VOID)
{
    LARGE_INTEGER Time;
    ULONG Shift;
    UCHAR Seed;

    if (NT_SUCCESS(NtQuerySystemTime(&Time)))
    {
        for (Shift = 8; Shift < 64; Shift += 8)
        {
            Seed = (UCHAR)((ULONGLONG)Time.QuadPart >> Shift);
            if (Seed)
                return Seed;
        }
    }

    return 1;
}

VOID
NTAPI
RtlRunEncodeUnicodeString(PUCHAR Hash, PUNICODE_STRING String)
{
    PUCHAR Bytes = (PUCHAR)String->Buffer;
    USHORT Index;
    UCHAR Seed;

    ASSERT(String->Length <= String->MaximumLength);
    if (!*Hash)
        *Hash = RtlpChooseRunSeed();

    Seed = *Hash;
    ASSERT(Seed != 0);
    if (!String->Length)
        return;

    Bytes[0] ^= Seed | RTLP_RUN_FIRST_BYTE;
    for (Index = 1; Index < String->Length; ++Index)
        Bytes[Index] ^= Bytes[Index - 1] ^ Seed;
}

VOID
NTAPI
RtlRunDecodeUnicodeString(UCHAR Hash, PUNICODE_STRING String)
{
    PUCHAR Bytes = (PUCHAR)String->Buffer;
    USHORT Index;

    ASSERT(String->Length <= String->MaximumLength);
    if (!String->Length)
        return;

    for (Index = String->Length - 1; Index; --Index)
        Bytes[Index] ^= Bytes[Index - 1] ^ Hash;

    Bytes[0] ^= Hash | RTLP_RUN_FIRST_BYTE;
}
