/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _byteswap_ulong
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>

typedef unsigned long (__cdecl *PFN_SWAP32)(unsigned long);

static void TestValue(PFN_SWAP32 Swap, unsigned long Value, unsigned long Expected)
{
    unsigned long Result;
    int Error;

    errno = 7;
    Result = Swap(Value);
    Error = errno;
    ok(Result == Expected, "_byteswap_ulong(0x%08lx) returned 0x%08lx, expected 0x%08lx\n",
       Value, Result, Expected);
    ok(Error == 7, "_byteswap_ulong(0x%08lx) changed errno to %d\n", Value, Error);
}

START_TEST(byteswap_ulong)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_SWAP32 Swap;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Swap = (PFN_SWAP32)GetProcAddress(Ucrtbase, "_byteswap_ulong");
    ok(Swap != NULL, "_byteswap_ulong is not exported\n");
    if (Swap == NULL)
        return;

    TestValue(Swap, 0x00000000, 0x00000000);
    TestValue(Swap, 0x00000001, 0x01000000);
    TestValue(Swap, 0x00000100, 0x00010000);
    TestValue(Swap, 0x00010000, 0x00000100);
    TestValue(Swap, 0x01000000, 0x00000001);
    TestValue(Swap, 0x12345678, 0x78563412);
    TestValue(Swap, 0x78563412, 0x12345678);
    TestValue(Swap, 0x000000ff, 0xff000000);
    TestValue(Swap, 0xff000000, 0x000000ff);
    TestValue(Swap, 0xdeadbeef, 0xefbeadde);
    TestValue(Swap, 0xefbeadde, 0xdeadbeef);
    TestValue(Swap, 0xaaaaaaaa, 0xaaaaaaaa);
    TestValue(Swap, 0x55555555, 0x55555555);
    TestValue(Swap, 0x80000000, 0x00000080);
    TestValue(Swap, 0x00000080, 0x80000000);
    TestValue(Swap, 0x7fffffff, 0xffffff7f);
    TestValue(Swap, 0xffffff7f, 0x7fffffff);
    TestValue(Swap, 0xffffffff, 0xffffffff);
    ok(Swap(Swap(0xc001d00d)) == 0xc001d00d, "double _byteswap_ulong did not round-trip 0xc001d00d\n");
}
