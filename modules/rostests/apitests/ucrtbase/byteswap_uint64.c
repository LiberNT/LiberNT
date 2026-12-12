/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _byteswap_uint64
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>

typedef unsigned __int64 (__cdecl *PFN_SWAP64)(unsigned __int64);

static void TestValue(PFN_SWAP64 Swap, unsigned __int64 Value, unsigned __int64 Expected)
{
    unsigned __int64 Result;
    int Error;

    errno = 7;
    Result = Swap(Value);
    Error = errno;
    ok(Result == Expected,
       "_byteswap_uint64(0x%016llx) returned 0x%016llx, expected 0x%016llx\n",
       (unsigned long long)Value, (unsigned long long)Result,
       (unsigned long long)Expected);
    ok(Error == 7, "_byteswap_uint64(0x%016llx) changed errno to %d\n",
       (unsigned long long)Value, Error);
}

START_TEST(byteswap_uint64)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_SWAP64 Swap;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Swap = (PFN_SWAP64)GetProcAddress(Ucrtbase, "_byteswap_uint64");
    ok(Swap != NULL, "_byteswap_uint64 is not exported\n");
    if (Swap == NULL)
        return;

    TestValue(Swap, 0x0000000000000000ULL, 0x0000000000000000ULL);
    TestValue(Swap, 0x0000000000000001ULL, 0x0100000000000000ULL);
    TestValue(Swap, 0x0000000000000100ULL, 0x0001000000000000ULL);
    TestValue(Swap, 0x0000000000010000ULL, 0x0000010000000000ULL);
    TestValue(Swap, 0x0100000000000000ULL, 0x0000000000000001ULL);
    TestValue(Swap, 0x0123456789abcdefULL, 0xefcdab8967452301ULL);
    TestValue(Swap, 0xefcdab8967452301ULL, 0x0123456789abcdefULL);
    TestValue(Swap, 0x00000000000000ffULL, 0xff00000000000000ULL);
    TestValue(Swap, 0xff00000000000000ULL, 0x00000000000000ffULL);
    TestValue(Swap, 0x1122334455667788ULL, 0x8877665544332211ULL);
    TestValue(Swap, 0x8877665544332211ULL, 0x1122334455667788ULL);
    TestValue(Swap, 0xaaaaaaaaaaaaaaaaULL, 0xaaaaaaaaaaaaaaaaULL);
    TestValue(Swap, 0x5555555555555555ULL, 0x5555555555555555ULL);
    TestValue(Swap, 0x8000000000000000ULL, 0x0000000000000080ULL);
    TestValue(Swap, 0x0000000000000080ULL, 0x8000000000000000ULL);
    TestValue(Swap, 0x7fffffffffffffffULL, 0xffffffffffffff7fULL);
    TestValue(Swap, 0xffffffffffffff7fULL, 0x7fffffffffffffffULL);
    TestValue(Swap, 0xffffffffffffffffULL, 0xffffffffffffffffULL);
    ok(Swap(Swap(0xc001d00dbaadf00dULL)) == 0xc001d00dbaadf00dULL,
       "double _byteswap_uint64 did not round-trip 0xc001d00dbaadf00d\n");
}
