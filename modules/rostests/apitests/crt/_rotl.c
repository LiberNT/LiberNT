/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for bitwise rotation routines
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef unsigned int (__cdecl *PFN_ROT32)(unsigned int, int);
typedef unsigned __int64 (__cdecl *PFN_ROT64)(unsigned __int64, int);

static PFN_ROT32 p_rotl, p_rotr, p_lrotl, p_lrotr;
static PFN_ROT64 p_rotl64, p_rotr64;
static int TestCase;

typedef struct _ROT32_CASE {
    unsigned int Value;
    int Shift;
    unsigned int Expected;
} ROT32_CASE;

typedef struct _ROT64_CASE {
    unsigned __int64 Value;
    int Shift;
    unsigned __int64 Expected;
} ROT64_CASE;

static void
Check32(PFN_ROT32 Function, const char *Name, unsigned int Value, int Shift, unsigned int Expected)
{
    unsigned int Result;
    int CaseNo = ++TestCase;

    Result = Function(Value, Shift);
    trace("case %d %s value %x shift %d result %x\n", CaseNo, Name, Value, Shift, Result);
    ok(Result == Expected, "case %d %s value %x shift %d result %x, expected %x\n",
       CaseNo, Name, Value, Shift, Result, Expected);
}

static void
Check64(PFN_ROT64 Function, const char *Name, unsigned __int64 Value, int Shift, unsigned __int64 Expected)
{
    unsigned __int64 Result;
    int CaseNo = ++TestCase;

    Result = Function(Value, Shift);
    trace("case %d %s value %I64x shift %d result %I64x\n", CaseNo, Name, Value, Shift, Result);
    ok(Result == Expected, "case %d %s value %I64x shift %d result %I64x, expected %I64x\n",
       CaseNo, Name, Value, Shift, Result, Expected);
}

static const ROT32_CASE Cases32Left[] =
{
    { 0x00000000, 0, 0x00000000 },
    { 0x00000001, 0, 0x00000001 },
    { 0x12345678, 1, 0x2468acf0 },
    { 0x12345678, 4, 0x23456781 },
    { 0x12345678, 31, 0x091a2b3c },
    { 0x12345678, 32, 0x12345678 },
    { 0x12345678, 33, 0x2468acf0 },
    { 0x12345678, 63, 0x091a2b3c },
    { 0x12345678, 64, 0x12345678 },
    { 0x12345678, 65, 0x2468acf0 },
    { 0x12345678, -1, 0x091a2b3c },
    { 0x12345678, -31, 0x2468acf0 },
    { 0x12345678, -32, 0x12345678 },
    { 0x12345678, -33, 0x091a2b3c },
    { 0x80000000, 1, 0x00000001 },
    { 0xffffffff, 7, 0xffffffff },
    { 0x12345678, -2147483648, 0x12345678 },
};

static const ROT32_CASE Cases32Right[] =
{
    { 0x00000000, 0, 0x00000000 },
    { 0x00000001, 0, 0x00000001 },
    { 0x12345678, 1, 0x091a2b3c },
    { 0x12345678, 4, 0x81234567 },
    { 0x12345678, 31, 0x2468acf0 },
    { 0x12345678, 32, 0x12345678 },
    { 0x12345678, 33, 0x091a2b3c },
    { 0x12345678, 63, 0x2468acf0 },
    { 0x12345678, 64, 0x12345678 },
    { 0x12345678, 65, 0x091a2b3c },
    { 0x12345678, -1, 0x2468acf0 },
    { 0x12345678, -31, 0x091a2b3c },
    { 0x12345678, -32, 0x12345678 },
    { 0x12345678, -33, 0x2468acf0 },
    { 0x80000000, 1, 0x40000000 },
    { 0xffffffff, 7, 0xffffffff },
    { 0x12345678, -2147483648, 0x12345678 },
};

static const ROT64_CASE Cases64Left[] =
{
    { 0x0000000000000000, 0, 0x0000000000000000 },
    { 0x0000000000000001, 0, 0x0000000000000001 },
    { 0x123456789abcdef0, 1, 0x2468acf13579bde0 },
    { 0x123456789abcdef0, 4, 0x23456789abcdef01 },
    { 0x123456789abcdef0, 63, 0x091a2b3c4d5e6f78 },
    { 0x123456789abcdef0, 64, 0x123456789abcdef0 },
    { 0x123456789abcdef0, 65, 0x2468acf13579bde0 },
    { 0x123456789abcdef0, 127, 0x091a2b3c4d5e6f78 },
    { 0x123456789abcdef0, 128, 0x123456789abcdef0 },
    { 0x123456789abcdef0, 129, 0x2468acf13579bde0 },
    { 0x123456789abcdef0, -1, 0x091a2b3c4d5e6f78 },
    { 0x123456789abcdef0, -63, 0x2468acf13579bde0 },
    { 0x123456789abcdef0, -64, 0x123456789abcdef0 },
    { 0x123456789abcdef0, -65, 0x091a2b3c4d5e6f78 },
    { 0x8000000000000000, 1, 0x0000000000000001 },
    { 0xffffffffffffffff, 7, 0xffffffffffffffff },
    { 0x123456789abcdef0, -2147483648, 0x123456789abcdef0 },
};

static const ROT64_CASE Cases64Right[] =
{
    { 0x0000000000000000, 0, 0x0000000000000000 },
    { 0x0000000000000001, 0, 0x0000000000000001 },
    { 0x123456789abcdef0, 1, 0x091a2b3c4d5e6f78 },
    { 0x123456789abcdef0, 4, 0x0123456789abcdef },
    { 0x123456789abcdef0, 63, 0x2468acf13579bde0 },
    { 0x123456789abcdef0, 64, 0x123456789abcdef0 },
    { 0x123456789abcdef0, 65, 0x091a2b3c4d5e6f78 },
    { 0x123456789abcdef0, 127, 0x2468acf13579bde0 },
    { 0x123456789abcdef0, 128, 0x123456789abcdef0 },
    { 0x123456789abcdef0, 129, 0x091a2b3c4d5e6f78 },
    { 0x123456789abcdef0, -1, 0x2468acf13579bde0 },
    { 0x123456789abcdef0, -63, 0x091a2b3c4d5e6f78 },
    { 0x123456789abcdef0, -64, 0x123456789abcdef0 },
    { 0x123456789abcdef0, -65, 0x2468acf13579bde0 },
    { 0x8000000000000000, 1, 0x4000000000000000 },
    { 0xffffffffffffffff, 7, 0xffffffffffffffff },
    { 0x123456789abcdef0, -2147483648, 0x123456789abcdef0 },
};

static void
Run32(PFN_ROT32 Function, const char *Name, const ROT32_CASE *Cases, unsigned int Count)
{
    unsigned int i;

    for (i = 0; i < Count; i++)
        Check32(Function, Name, Cases[i].Value, Cases[i].Shift, Cases[i].Expected);
}

static void
Run64(PFN_ROT64 Function, const char *Name, const ROT64_CASE *Cases, unsigned int Count)
{
    unsigned int i;

    for (i = 0; i < Count; i++)
        Check64(Function, Name, Cases[i].Value, Cases[i].Shift, Cases[i].Expected);
}

START_TEST(_rotl)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");

    p_rotl = (PFN_ROT32)GetProcAddress(Msvcrt, "_rotl");
    p_rotr = (PFN_ROT32)GetProcAddress(Msvcrt, "_rotr");
    p_lrotl = (PFN_ROT32)GetProcAddress(Msvcrt, "_lrotl");
    p_lrotr = (PFN_ROT32)GetProcAddress(Msvcrt, "_lrotr");
    p_rotl64 = (PFN_ROT64)GetProcAddress(Msvcrt, "_rotl64");
    p_rotr64 = (PFN_ROT64)GetProcAddress(Msvcrt, "_rotr64");
    ok(p_rotl && p_rotr && p_lrotl && p_lrotr && p_rotl64 && p_rotr64,
       "rotation exports missing: %p %p %p %p %p %p\n",
       p_rotl, p_rotr, p_lrotl, p_lrotr, p_rotl64, p_rotr64);
    if (!p_rotl || !p_rotr || !p_lrotl || !p_lrotr || !p_rotl64 || !p_rotr64)
        return;

    Run32(p_rotl, "_rotl", Cases32Left, ARRAY_SIZE(Cases32Left));
    Run32(p_rotr, "_rotr", Cases32Right, ARRAY_SIZE(Cases32Right));
    Run32(p_lrotl, "_lrotl", Cases32Left, ARRAY_SIZE(Cases32Left));
    Run32(p_lrotr, "_lrotr", Cases32Right, ARRAY_SIZE(Cases32Right));
    Run64(p_rotl64, "_rotl64", Cases64Left, ARRAY_SIZE(Cases64Left));
    Run64(p_rotr64, "_rotr64", Cases64Right, ARRAY_SIZE(Cases64Right));
}
