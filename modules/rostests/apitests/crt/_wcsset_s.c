/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _wcsset_s and _wcsnset_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>

typedef int (CDECL *PFN_wcsset_s)(wchar_t *, size_t, wchar_t);
typedef int (CDECL *PFN_wcsnset_s)(wchar_t *, size_t, wchar_t, size_t);

static PFN_wcsset_s pfn_set;
static PFN_wcsnset_s pfn_nset;

static void probe_set_buf(const char *name, const wchar_t *initial, size_t initial_len, size_t size,
                          wchar_t c, int expected_ret, const wchar_t *expected)
{
    wchar_t buf[8];
    int ret, i;

    memset(buf, 0xcc, sizeof(buf));
    memcpy(buf, initial, initial_len * sizeof(initial[0]));
    *_errno() = 0;
    ret = pfn_set(buf, size, c);
    ok(ret == expected_ret, "%s: got ret %d, expected %d\n", name, ret, expected_ret);
    ok(*_errno() == expected_ret, "%s: got errno %d, expected %d\n", name, *_errno(), expected_ret);
    for (i = 0; i < 6; i++)
        ok(buf[i] == expected[i], "%s: char %d is 0x%04x, expected 0x%04x\n",
           name, i, buf[i], expected[i]);
}

static void probe_set_null(const char *name, size_t size)
{
    int ret;

    *_errno() = 0;
    ret = pfn_set(NULL, size, L'a');
    ok(ret == 22, "%s: got ret %d, expected 22\n", name, ret);
    ok(*_errno() == 22, "%s: got errno %d, expected 22\n", name, *_errno());
}

static void probe_nset_buf(const char *name, const wchar_t *initial, size_t initial_len, size_t size,
                           size_t count, int expected_ret, const wchar_t *expected)
{
    wchar_t buf[8];
    int ret, i;

    memset(buf, 0xcc, sizeof(buf));
    memcpy(buf, initial, initial_len * sizeof(initial[0]));
    *_errno() = 0;
    ret = pfn_nset(buf, size, L'a', count);
    ok(ret == expected_ret, "%s: got ret %d, expected %d\n", name, ret, expected_ret);
    ok(*_errno() == expected_ret, "%s: got errno %d, expected %d\n", name, *_errno(), expected_ret);
    for (i = 0; i < 6; i++)
        ok(buf[i] == expected[i], "%s: char %d is 0x%04x, expected 0x%04x\n",
           name, i, buf[i], expected[i]);
}

static void probe_nset_null(const char *name, size_t size, size_t count, int expected)
{
    int ret;

    *_errno() = 0;
    ret = pfn_nset(NULL, size, L'a', count);
    ok(ret == expected, "%s: got ret %d, expected %d\n", name, ret, expected);
    ok(*_errno() == expected, "%s: got errno %d, expected %d\n", name, *_errno(), expected);
}

START_TEST(_wcsset_s)
{
    static const wchar_t bb0[] = { L'b', L'b', 0 };
    static const wchar_t bbbb0[] = { L'b', L'b', L'b', L'b', 0 };
    static const wchar_t bbbb[] = { L'b', L'b', L'b', L'b' };
    static const wchar_t empty0[] = { 0 };
    static const wchar_t aa_exp[6] = { L'a', L'a', 0, 0xcccc, 0xcccc, 0xcccc };
    static const wchar_t invalid_exp[6] = { 0, L'b', 0, 0xcccc, 0xcccc, 0xcccc };
    static const wchar_t empty_exp[6] = { 0, 0xcccc, 0xcccc, 0xcccc, 0xcccc, 0xcccc };
    static const wchar_t unchanged_exp[6] = { L'b', L'b', 0, 0xcccc, 0xcccc, 0xcccc };
    static const wchar_t euro_exp[6] = { 0x20ac, 0x20ac, 0, 0xcccc, 0xcccc, 0xcccc };
    static const wchar_t zero_exp[6] = { 0, 0, 0, 0xcccc, 0xcccc, 0xcccc };
    static const wchar_t nset_normal_exp[6] = { L'a', L'a', 0, 0xcccc, 0xcccc, 0xcccc };
    static const wchar_t nset_partial_exp[6] = { L'a', L'a', L'b', L'b', 0, 0xcccc };
    static const wchar_t nset_full_exp[6] = { L'a', L'a', L'a', L'a', 0, 0xcccc };
    static const wchar_t nset_nonull2_exp[6] = { 0, L'a', L'b', L'b', 0xcccc, 0xcccc };
    static const wchar_t nset_nonull4_exp[6] = { 0, L'a', L'a', L'b', 0xcccc, 0xcccc };
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;
    pfn_set = (PFN_wcsset_s)GetProcAddress(dll, "_wcsset_s");
    pfn_nset = (PFN_wcsnset_s)GetProcAddress(dll, "_wcsnset_s");
    ok(pfn_set != NULL, "missing _wcsset_s\n");
    ok(pfn_nset != NULL, "missing _wcsnset_s\n");
    if (!pfn_set || !pfn_nset)
        return;

    probe_set_null("set-null-0", 0);
    probe_set_null("set-null-1", 1);
    probe_set_buf("set-normal", bb0, 3, 4, L'a', 0, aa_exp);
    probe_set_buf("set-exact", bb0, 3, 3, L'a', 0, aa_exp);
    probe_set_buf("set-toosmall", bb0, 3, 2, L'a', 22, invalid_exp);
    probe_set_buf("set-size1nonempty", bb0, 3, 1, L'a', 22, invalid_exp);
    probe_set_buf("set-empty-size1", empty0, 1, 1, L'a', 0, empty_exp);
    probe_set_buf("set-empty-size2", empty0, 1, 2, L'a', 0, empty_exp);
    probe_set_buf("set-size0", bb0, 3, 0, L'a', 22, unchanged_exp);
    probe_set_buf("set-euro", bb0, 3, 4, 0x20ac, 0, euro_exp);
    probe_set_buf("set-zerochar", bb0, 3, 4, 0, 0, zero_exp);

    probe_nset_null("nset-null-0-0", 0, 0, 0);
    probe_nset_null("nset-null-0-1", 0, 1, 22);
    probe_nset_null("nset-null-1-0", 1, 0, 22);
    probe_nset_buf("nset-normal", bb0, 3, 5, 2, 0, nset_normal_exp);
    probe_nset_buf("nset-count0", bb0, 3, 5, 0, 0, unchanged_exp);
    probe_nset_buf("nset-partial", bbbb0, 5, 5, 2, 0, nset_partial_exp);
    probe_nset_buf("nset-exactfill", bbbb0, 5, 5, 4, 0, nset_full_exp);
    probe_nset_buf("nset-counteq", bbbb0, 5, 5, 5, 0, nset_full_exp);
    probe_nset_buf("nset-countgt", bbbb0, 5, 5, 6, 0, nset_full_exp);
    probe_nset_buf("nset-nonull-count2", bbbb, 4, 4, 2, 22, nset_nonull2_exp);
    probe_nset_buf("nset-nonull-count4", bbbb, 4, 4, 4, 22, nset_nonull4_exp);
    probe_nset_buf("nset-size0count0", bb0, 3, 0, 0, 22, unchanged_exp);
}
