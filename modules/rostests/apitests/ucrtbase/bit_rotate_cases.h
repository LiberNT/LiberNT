/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared cases for bit rotation tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

typedef struct
{
    unsigned int Value;
    int Shift;
    unsigned int Expected;
} ROT32_CASE;

typedef struct
{
    unsigned __int64 Value;
    int Shift;
    unsigned __int64 Expected;
} ROT64_CASE;

#define ROT_INT_MIN (-2147483647 - 1)

static const ROT32_CASE Rotate32LeftCases[] =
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
    { 0x12345678, ROT_INT_MIN, 0x12345678 }
};

static const ROT32_CASE Rotate32RightCases[] =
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
    { 0x12345678, ROT_INT_MIN, 0x12345678 }
};

static const ROT64_CASE Rotate64LeftCases[] =
{
    { 0x0000000000000000ULL, 0, 0x0000000000000000ULL },
    { 0x0000000000000001ULL, 0, 0x0000000000000001ULL },
    { 0x123456789abcdef0ULL, 1, 0x2468acf13579bde0ULL },
    { 0x123456789abcdef0ULL, 4, 0x23456789abcdef01ULL },
    { 0x123456789abcdef0ULL, 63, 0x091a2b3c4d5e6f78ULL },
    { 0x123456789abcdef0ULL, 64, 0x123456789abcdef0ULL },
    { 0x123456789abcdef0ULL, 65, 0x2468acf13579bde0ULL },
    { 0x123456789abcdef0ULL, 127, 0x091a2b3c4d5e6f78ULL },
    { 0x123456789abcdef0ULL, 128, 0x123456789abcdef0ULL },
    { 0x123456789abcdef0ULL, 129, 0x2468acf13579bde0ULL },
    { 0x123456789abcdef0ULL, -1, 0x091a2b3c4d5e6f78ULL },
    { 0x123456789abcdef0ULL, -63, 0x2468acf13579bde0ULL },
    { 0x123456789abcdef0ULL, -64, 0x123456789abcdef0ULL },
    { 0x123456789abcdef0ULL, -65, 0x091a2b3c4d5e6f78ULL },
    { 0x8000000000000000ULL, 1, 0x0000000000000001ULL },
    { 0xffffffffffffffffULL, 7, 0xffffffffffffffffULL },
    { 0x123456789abcdef0ULL, ROT_INT_MIN, 0x123456789abcdef0ULL }
};

static const ROT64_CASE Rotate64RightCases[] =
{
    { 0x0000000000000000ULL, 0, 0x0000000000000000ULL },
    { 0x0000000000000001ULL, 0, 0x0000000000000001ULL },
    { 0x123456789abcdef0ULL, 1, 0x091a2b3c4d5e6f78ULL },
    { 0x123456789abcdef0ULL, 4, 0x0123456789abcdefULL },
    { 0x123456789abcdef0ULL, 63, 0x2468acf13579bde0ULL },
    { 0x123456789abcdef0ULL, 64, 0x123456789abcdef0ULL },
    { 0x123456789abcdef0ULL, 65, 0x091a2b3c4d5e6f78ULL },
    { 0x123456789abcdef0ULL, 127, 0x2468acf13579bde0ULL },
    { 0x123456789abcdef0ULL, 128, 0x123456789abcdef0ULL },
    { 0x123456789abcdef0ULL, 129, 0x091a2b3c4d5e6f78ULL },
    { 0x123456789abcdef0ULL, -1, 0x2468acf13579bde0ULL },
    { 0x123456789abcdef0ULL, -63, 0x091a2b3c4d5e6f78ULL },
    { 0x123456789abcdef0ULL, -64, 0x123456789abcdef0ULL },
    { 0x123456789abcdef0ULL, -65, 0x2468acf13579bde0ULL },
    { 0x8000000000000000ULL, 1, 0x4000000000000000ULL },
    { 0xffffffffffffffffULL, 7, 0xffffffffffffffffULL },
    { 0x123456789abcdef0ULL, ROT_INT_MIN, 0x123456789abcdef0ULL }
};
