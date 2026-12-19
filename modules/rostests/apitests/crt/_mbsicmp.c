/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _mbsicmp and _mbsnicmp
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef int (CDECL *PFN_mbsicmp)(const unsigned char *, const unsigned char *);
typedef int (CDECL *PFN_mbsnicmp)(const unsigned char *, const unsigned char *, size_t);

static void probe_pair(PFN_mbsicmp fn, const char *name, unsigned char c1, unsigned char c2, int expected)
{
    unsigned char s1[2] = { c1, 0 };
    unsigned char s2[2] = { c2, 0 };
    int ret = fn(s1, s2);
#ifdef _M_IX86
    expected = (expected > 0) - (expected < 0);
#endif
    ok(ret == expected, "%s: got %d, expected %d\n", name, ret, expected);
}

static void probe_npair(PFN_mbsnicmp fn, const char *name, unsigned char c1, unsigned char c2, size_t len, int expected)
{
    unsigned char s1[2] = { c1, 0 };
    unsigned char s2[2] = { c2, 0 };
    int ret = fn(s1, s2, len);
#ifdef _M_IX86
    expected = (expected > 0) - (expected < 0);
#endif
    ok(ret == expected, "%s: got %d, expected %d\n", name, ret, expected);
}

START_TEST(_mbsicmp)
{
    static const unsigned char az[] = { 'a', 'Z', 0 };
    static const unsigned char a[] = { 'a', 0 };
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    PFN_mbsicmp pmbsicmp;
    PFN_mbsnicmp pmbsnicmp;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;

    pmbsicmp = (PFN_mbsicmp)GetProcAddress(dll, "_mbsicmp");
    pmbsnicmp = (PFN_mbsnicmp)GetProcAddress(dll, "_mbsnicmp");
    ok(pmbsicmp != NULL, "GetProcAddress(%s, _mbsicmp) failed\n", TEST_DLL_NAME);
    ok(pmbsnicmp != NULL, "GetProcAddress(%s, _mbsnicmp) failed\n", TEST_DLL_NAME);
    if (!pmbsicmp || !pmbsnicmp)
        return;

    probe_pair(pmbsicmp, "icmp-A-a", 'A', 'a', 0);
    probe_pair(pmbsicmp, "icmp-a-Z", 'a', 'Z', -25);
    probe_pair(pmbsicmp, "icmp-Z-a", 'Z', 'a', 25);
    probe_pair(pmbsicmp, "icmp-8a-9a", 0x8a, 0x9a, -16);
    probe_pair(pmbsicmp, "icmp-9a-8a", 0x9a, 0x8a, 16);
    probe_pair(pmbsicmp, "icmp-c0-e0", 0xc0, 0xe0, -32);
    probe_pair(pmbsicmp, "icmp-e0-c0", 0xe0, 0xc0, 32);
    probe_pair(pmbsicmp, "icmp-de-fe", 0xde, 0xfe, -32);
    probe_pair(pmbsicmp, "icmp-fe-de", 0xfe, 0xde, 32);
    probe_pair(pmbsicmp, "icmp-9f-ff", 0x9f, 0xff, -96);
    probe_pair(pmbsicmp, "icmp-ff-9f", 0xff, 0x9f, 96);
    probe_pair(pmbsicmp, "icmp-80-81", 0x80, 0x81, -1);
    probe_pair(pmbsicmp, "icmp-81-80", 0x81, 0x80, 1);
    probe_npair(pmbsnicmp, "nicmp-8a-9a-1", 0x8a, 0x9a, 1, -16);
    probe_npair(pmbsnicmp, "nicmp-c0-e0-1", 0xc0, 0xe0, 1, -32);
    probe_npair(pmbsnicmp, "nicmp-ff-9f-1", 0xff, 0x9f, 1, 96);
    probe_npair(pmbsnicmp, "nicmp-A-a-0", 'A', 'a', 0, 0);
    ok(pmbsnicmp(az, a, 1) == 0, "nicmp-az-a-1 mismatch\n");
#ifdef _M_IX86
    ok(pmbsnicmp(az, a, 2) == 1, "nicmp-az-a-2 mismatch\n");
#else
    ok(pmbsnicmp(az, a, 2) == 122, "nicmp-az-a-2 mismatch\n");
#endif
}
