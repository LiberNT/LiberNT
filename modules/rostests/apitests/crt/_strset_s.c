/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _strset_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>

typedef int (CDECL *PFN_strset_s)(char *, size_t, int);

static PFN_strset_s pfn;

static void probe_buf(const char *name, const char *initial, size_t initial_len, size_t size, int c,
                      int expected_ret, const unsigned char *expected)
{
    char buf[8];
    int ret, i;

    memset(buf, 0xcc, sizeof(buf));
    memcpy(buf, initial, initial_len);
    *_errno() = 0;
    ret = pfn(buf, size, c);
    ok(ret == expected_ret, "%s: got ret %d, expected %d\n", name, ret, expected_ret);
    ok(*_errno() == expected_ret, "%s: got errno %d, expected %d\n", name, *_errno(), expected_ret);
    for (i = 0; i < 6; i++)
        ok((unsigned char)buf[i] == expected[i], "%s: byte %d is 0x%02x, expected 0x%02x\n",
           name, i, (unsigned char)buf[i], expected[i]);
}

static void probe_null(const char *name, size_t size)
{
    int ret;
    *_errno() = 0;
    ret = pfn(NULL, size, 'a');
    ok(ret == 22, "%s: got ret %d, expected 22\n", name, ret);
    ok(*_errno() == 22, "%s: got errno %d, expected 22\n", name, *_errno());
}

START_TEST(_strset_s)
{
    static const char bb0[] = { 'b','b',0 };
    static const char bbbb0[] = { 'b','b','b','b',0 };
    static const char empty0[] = { 0 };
    static const unsigned char aa_exp[6] = { 0x61,0x61,0x00,0xcc,0xcc,0xcc };
    static const unsigned char invalid_exp[6] = { 0x00,0x62,0x00,0xcc,0xcc,0xcc };
    static const unsigned char empty_exp[6] = { 0x00,0xcc,0xcc,0xcc,0xcc,0xcc };
    static const unsigned char unchanged_exp[6] = { 0x62,0x62,0x00,0xcc,0xcc,0xcc };
    static const unsigned char wide_exp[6] = { 0x41,0x41,0x00,0xcc,0xcc,0xcc };
    static const unsigned char high_exp[6] = { 0xe0,0xe0,0xe0,0xe0,0x00,0xcc };
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;
    pfn = (PFN_strset_s)GetProcAddress(dll, "_strset_s");
    ok(pfn != NULL, "missing _strset_s\n");
    if (!pfn)
        return;

    probe_null("null-0", 0);
    probe_null("null-1", 1);
    probe_buf("normal", bb0, sizeof(bb0), 4, 'a', 0, aa_exp);
    probe_buf("exact", bb0, sizeof(bb0), 3, 'a', 0, aa_exp);
    probe_buf("toosmall", bb0, sizeof(bb0), 2, 'a', 22, invalid_exp);
    probe_buf("size1nonempty", bb0, sizeof(bb0), 1, 'a', 22, invalid_exp);
    probe_buf("empty-size1", empty0, sizeof(empty0), 1, 'a', 0, empty_exp);
    probe_buf("empty-size2", empty0, sizeof(empty0), 2, 'a', 0, empty_exp);
    probe_buf("size0", bb0, sizeof(bb0), 0, 'a', 22, unchanged_exp);
    probe_buf("widechar", bb0, sizeof(bb0), 4, 0x141, 0, wide_exp);
    probe_buf("highchar", bbbb0, sizeof(bbbb0), 5, 0xe0, 0, high_exp);
}
