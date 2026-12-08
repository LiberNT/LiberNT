/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _byteswap_ushort
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>

typedef unsigned short (__cdecl *PFN_SWAP16)(unsigned short);

static void TestValue(PFN_SWAP16 Swap, unsigned short Value, unsigned short Expected)
{
    unsigned short Result;
    int Error;

    errno = 7;
    Result = Swap(Value);
    Error = errno;
    ok(Result == Expected, "_byteswap_ushort(0x%04x) returned 0x%04x, expected 0x%04x\n",
       Value, Result, Expected);
    ok(Error == 7, "_byteswap_ushort(0x%04x) changed errno to %d\n", Value, Error);
}

START_TEST(byteswap_ushort)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_SWAP16 Swap;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Swap = (PFN_SWAP16)GetProcAddress(Ucrtbase, "_byteswap_ushort");
    ok(Swap != NULL, "_byteswap_ushort is not exported\n");
    if (Swap == NULL)
        return;

    TestValue(Swap, 0x0000, 0x0000);
    TestValue(Swap, 0x0001, 0x0100);
    TestValue(Swap, 0x0010, 0x1000);
    TestValue(Swap, 0x0100, 0x0001);
    TestValue(Swap, 0x1000, 0x0010);
    TestValue(Swap, 0x1234, 0x3412);
    TestValue(Swap, 0x3412, 0x1234);
    TestValue(Swap, 0x00ff, 0xff00);
    TestValue(Swap, 0xff00, 0x00ff);
    TestValue(Swap, 0xaaaa, 0xaaaa);
    TestValue(Swap, 0x5555, 0x5555);
    TestValue(Swap, 0x8000, 0x0080);
    TestValue(Swap, 0x0080, 0x8000);
    TestValue(Swap, 0x7fff, 0xff7f);
    TestValue(Swap, 0xff7f, 0x7fff);
    TestValue(Swap, 0xffff, 0xffff);
    ok(Swap(Swap(0xbeef)) == 0xbeef, "double _byteswap_ushort did not round-trip 0xbeef\n");
}
