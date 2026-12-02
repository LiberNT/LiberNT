/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _cabs
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>

typedef struct _TEST_COMPLEX {
    double x;
    double y;
} TEST_COMPLEX;

typedef double (CDECL *PFN_CABS)(TEST_COMPLEX);

typedef struct _CABS_CASE {
    const char *Name;
    unsigned __int64 XBits;
    unsigned __int64 YBits;
    unsigned __int64 ExpectedBits;
} CABS_CASE;

static const CABS_CASE Cases[] =
{
    { "three-four", 0x4008000000000000, 0x4010000000000000, 0x4014000000000000 },
    { "neg-three-four", 0xc008000000000000, 0x4010000000000000, 0x4014000000000000 },
    { "zeros", 0x0000000000000000, 0x0000000000000000, 0x0000000000000000 },
    { "negzeros", 0x8000000000000000, 0x8000000000000000, 0x0000000000000000 },
    { "max-zero", 0x7fefffffffffffff, 0x0000000000000000, 0x7fefffffffffffff },
    { "zero-max", 0x0000000000000000, 0x7fefffffffffffff, 0x7fefffffffffffff },
    { "large70", 0x7fe6666666666665, 0x7fe6666666666665, 0x7fefadaa8f7eed4f },
    { "small34", 0x00000000000017b8, 0x0000000000001fa0, 0x0000000000002788 },
    { "minsub", 0x0000000000000001, 0x0000000000000001, 0x0000000000000001 },
    { "pow500", 0x5f30000000000000, 0x5f30000000000000, 0x5f36a09e667f3bcd },
    { "inf-zero", 0x7ff0000000000000, 0x0000000000000000, 0x7ff0000000000000 },
    { "neginf-nan", 0xfff0000000000000, 0x7ff8000000000000, 0x7ff0000000000000 },
};

static double bits64(unsigned __int64 bits)
{
    union { unsigned __int64 bits; double value; } u;
    u.bits = bits;
    return u.value;
}

START_TEST(_cabs)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    PFN_CABS pfn;
    unsigned int i;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;
    pfn = (PFN_CABS)GetProcAddress(dll, "_cabs");
    ok(pfn != NULL, "missing _cabs\n");
    if (!pfn)
        return;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        TEST_COMPLEX input;
        union { unsigned __int64 bits; double value; } result;

        input.x = bits64(Cases[i].XBits);
        input.y = bits64(Cases[i].YBits);
        result.value = pfn(input);
        ok(result.bits == Cases[i].ExpectedBits,
           "%s: got bits %I64x, expected %I64x\n",
           Cases[i].Name, result.bits, Cases[i].ExpectedBits);
    }
}
