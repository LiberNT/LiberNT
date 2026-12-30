/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _atoldbl
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef int (__cdecl *PFN_ATOLDBL)(unsigned char *, const char *);

static const unsigned char Bytes0[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
static const unsigned char Bytes1[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80 };
static const unsigned char Bytes2[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0xff, 0x3f };
static const unsigned char Bytes3[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0xff, 0xbf };
static const unsigned char Bytes4[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x40 };
static const unsigned char Bytes5[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0xfe, 0x3f };
static const unsigned char Bytes6[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0xfe, 0xbf };
static const unsigned char Bytes7[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc0, 0xff, 0x3f };
static const unsigned char Bytes8[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xa0, 0xff, 0x3f };
static const unsigned char Bytes9[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xaa, 0x04, 0x40 };
static const unsigned char Bytes10[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
static const unsigned char Bytes11[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0xff, 0x7f };
static const unsigned char Bytes12[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0xff, 0xff };
static const unsigned char Bytes13[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
static const unsigned char Bytes14[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80 };
static const unsigned char Bytes15[10] = { 0xf0, 0x57, 0x93, 0xf2, 0xc8, 0x47, 0x12, 0x26, 0x00, 0x00 };
static const unsigned char Bytes16[10] = { 0x8b, 0x73, 0xa2, 0x3b, 0x0c, 0xbf, 0x09, 0x00, 0x00, 0x00 };
static const unsigned char Bytes17[10] = { 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
static const unsigned char Bytes18[10] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

typedef struct _ATOLDBL_CASE {
    const char *Input;
    int Status;
    const unsigned char *Expected;
} ATOLDBL_CASE;

static const ATOLDBL_CASE Cases[] =
{
    { "0", 0, Bytes0 },
    { "-0", 0, Bytes1 },
    { "1", 0, Bytes2 },
    { "-1", 0, Bytes3 },
    { " \t\r\n2", 0, Bytes4 },
    { ".5", 0, Bytes5 },
    { " -0.5x", 0, Bytes6 },
    { "1.5", 0, Bytes7 },
    { "1.25", 0, Bytes8 },
    { "42.5", 0, Bytes9 },
    { "abc", 0, Bytes10 },
    { "1e5000", 3, Bytes11 },
    { "-1e5000", 3, Bytes12 },
    { "1e-5000", 0, Bytes13 },
    { "-1e-5000", 0, Bytes14 },
    { "1e-4932", 0, Bytes15 },
    { "1e-4935", 0, Bytes16 },
    { "1e-4950", 0, Bytes17 },
    { "1e-4951", 0, Bytes18 }
};

START_TEST(_atoldbl)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_ATOLDBL p_atoldbl = (PFN_ATOLDBL)GetProcAddress(Msvcrt, "_atoldbl");

    ok(p_atoldbl != NULL, "_atoldbl is not exported\n");
    if (!p_atoldbl)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        unsigned char Result[10];
        int Status;

        memset(Result, 0xa5, sizeof(Result));
        Status = p_atoldbl(Result, (char *)Cases[i].Input);
        ok(Status == Cases[i].Status,
           "case %u status %d, expected %d\n", i + 1, Status, Cases[i].Status);
        ok(memcmp(Result, Cases[i].Expected, sizeof(Result)) == 0,
           "case %u bytes %02x%02x%02x%02x%02x%02x%02x%02x%02x%02x\n", i + 1,
           Result[0], Result[1], Result[2], Result[3], Result[4],
           Result[5], Result[6], Result[7], Result[8], Result[9]);
    }
}
