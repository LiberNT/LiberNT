/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _strnset_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>

typedef int (CDECL *PFN_strnset_s)(char *, size_t, int, size_t);

static PFN_strnset_s pfn;
static void probe_buf(const char *name, const char *initial, size_t initial_len, size_t size, size_t count,
                      int expected_ret, const unsigned char *expected)
{
    char buf[8];
    int ret, i;

    memset(buf, 0xcc, sizeof(buf));
    memcpy(buf, initial, initial_len);
    *_errno() = 0;
    ret = pfn(buf, size, 'a', count);
    ok(ret == expected_ret, "%s: got ret %d, expected %d\n", name, ret, expected_ret);
    ok(*_errno() == expected_ret, "%s: got errno %d, expected %d\n", name, *_errno(), expected_ret);
    for (i = 0; i < 6; i++)
        ok((unsigned char)buf[i] == expected[i], "%s: byte %d is 0x%02x, expected 0x%02x\n",
           name, i, (unsigned char)buf[i], expected[i]);
}

static void probe_null(const char *name, size_t size, size_t count, int expected)
{
    int ret;
    *_errno() = 0;
    ret = pfn(NULL, size, 'a', count);
    ok(ret == expected, "%s: got ret %d, expected %d\n", name, ret, expected);
    ok(*_errno() == expected, "%s: got errno %d, expected %d\n", name, *_errno(), expected);
}

START_TEST(_strnset_s)
{
    static const char bb0[] = { 'b','b',0 };
    static const char bbbb0[] = { 'b','b','b','b',0 };
    static const char bbbb[] = { 'b','b','b','b' };
    static const unsigned char normal_exp[6] = { 0x61,0x61,0x00,0xcc,0xcc,0xcc };
    static const unsigned char count0_exp[6] = { 0x62,0x62,0x00,0xcc,0xcc,0xcc };
    static const unsigned char full_exp[6] = { 0x61,0x61,0x61,0x61,0x00,0xcc };
    static const unsigned char nonull2_exp[6] = { 0x00,0x61,0x62,0x62,0xcc,0xcc };
    static const unsigned char nonull4_exp[6] = { 0x00,0x61,0x61,0x62,0xcc,0xcc };
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;
    pfn = (PFN_strnset_s)GetProcAddress(dll, "_strnset_s");
    ok(pfn != NULL, "missing _strnset_s\n");
    if (!pfn)
        return;

    probe_null("null-0-0", 0, 0, 0);
    probe_null("null-0-1", 0, 1, 22);
    probe_buf("normal", bb0, sizeof(bb0), 5, 2, 0, normal_exp);
    probe_buf("count0", bb0, sizeof(bb0), 5, 0, 0, count0_exp);
    probe_buf("exactfill", bbbb0, sizeof(bbbb0), 5, 4, 0, full_exp);
    probe_buf("counteq", bbbb0, sizeof(bbbb0), 5, 5, 0, full_exp);
    probe_buf("countgt", bbbb0, sizeof(bbbb0), 5, 6, 0, full_exp);
    probe_buf("nonull-count2", bbbb, sizeof(bbbb), 4, 2, 22, nonull2_exp);
    probe_buf("nonull-count4", bbbb, sizeof(bbbb), 4, 4, 22, nonull4_exp);
    probe_buf("size0count0", bb0, sizeof(bb0), 0, 0, 22, count0_exp);
}
