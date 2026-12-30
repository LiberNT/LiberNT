/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _mbslwr and _mbsupr
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef unsigned char *(CDECL *PFN_mbslwr)(unsigned char *);
typedef unsigned char *(CDECL *PFN_mbsupr)(unsigned char *);
typedef int (CDECL *PFN_mbslwr_s)(unsigned char *, size_t);
typedef int (CDECL *PFN_mbsupr_s)(unsigned char *, size_t);

static const unsigned char input_bytes[] =
{
    'A', 'a', 'Z', 'z', '0', '_', 0x80, 0x81, 0x8a, 0x9a,
    0xbf, 0xc0, 0xdf, 0xe0, 0xfe, 0xff, 0
};

static const unsigned char lower_expected[] =
{
    0x61, 0x61, 0x7a, 0x7a, 0x30, 0x5f, 0x80, 0x81, 0x9a, 0x9a,
    0xbf, 0xe0, 0xdf, 0xe0, 0xfe, 0xff, 0
};

static const unsigned char upper_expected[] =
{
    0x41, 0x41, 0x5a, 0x5a, 0x30, 0x5f, 0x80, 0x81, 0x8a, 0x8a,
    0xbf, 0xc0, 0xdf, 0xc0, 0xde, 0x9f, 0
};

static void check_bytes(const char *name, const unsigned char *ret, const unsigned char *buf,
                        const unsigned char *expected)
{
    ok(ret == buf, "%s returned %p, expected %p\n", name, ret, buf);
    ok(!memcmp(buf, expected, sizeof(input_bytes)), "%s converted incorrect bytes\n", name);
}

START_TEST(_mbslwrupr)
{
    unsigned char buf[sizeof(input_bytes)];
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    PFN_mbslwr pmbslwr;
    PFN_mbsupr pmbsupr;
    PFN_mbslwr_s pmbslwr_s;
    PFN_mbsupr_s pmbsupr_s;
    unsigned char *ret;
    int error;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;

    pmbslwr = (PFN_mbslwr)GetProcAddress(dll, "_mbslwr");
    pmbsupr = (PFN_mbsupr)GetProcAddress(dll, "_mbsupr");
    pmbslwr_s = (PFN_mbslwr_s)GetProcAddress(dll, "_mbslwr_s");
    pmbsupr_s = (PFN_mbsupr_s)GetProcAddress(dll, "_mbsupr_s");
    ok(pmbslwr != NULL, "GetProcAddress(%s, _mbslwr) failed\n", TEST_DLL_NAME);
    ok(pmbsupr != NULL, "GetProcAddress(%s, _mbsupr) failed\n", TEST_DLL_NAME);
    ok(pmbslwr_s != NULL, "GetProcAddress(%s, _mbslwr_s) failed\n", TEST_DLL_NAME);
    ok(pmbsupr_s != NULL, "GetProcAddress(%s, _mbsupr_s) failed\n", TEST_DLL_NAME);
    if (!pmbslwr || !pmbsupr || !pmbslwr_s || !pmbsupr_s)
        return;

    memcpy(buf, input_bytes, sizeof(buf));
    ret = pmbslwr(buf);
    check_bytes("lower", ret, buf, lower_expected);

    memcpy(buf, input_bytes, sizeof(buf));
    ret = pmbsupr(buf);
    check_bytes("upper", ret, buf, upper_expected);

    memcpy(buf, input_bytes, sizeof(buf));
    error = pmbslwr_s(buf, sizeof(buf));
    ok(error == 0, "lower_s returned %d\n", error);
    ok(!memcmp(buf, lower_expected, sizeof(input_bytes)), "lower_s converted incorrect bytes\n");

    memcpy(buf, input_bytes, sizeof(buf));
    error = pmbsupr_s(buf, sizeof(buf));
    ok(error == 0, "upper_s returned %d\n", error);
    ok(!memcmp(buf, upper_expected, sizeof(input_bytes)), "upper_s converted incorrect bytes\n");
}
