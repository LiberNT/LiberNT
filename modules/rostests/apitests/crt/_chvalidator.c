/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test for _chvalidator
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <ctype.h>

typedef int (CDECL *PFN_chvalidator)(int, int);
typedef int (CDECL *PFN_chvalidator_l)(void *, int, int);

static PFN_chvalidator pfn;
static PFN_chvalidator_l pfn_l;

static void test_value(int c, int alpha, int digit, int space, int control,
                       int upper, int lower, int hex, int blank)
{
    *_errno() = 0;
    ok_int(pfn(c, _ALPHA), alpha);
    ok_int(pfn(c, _DIGIT), digit);
    ok_int(pfn(c, _SPACE), space);
    ok_int(pfn(c, _CONTROL), control);
    ok_int(pfn(c, _UPPER), upper);
    ok_int(pfn(c, _LOWER), lower);
    ok_int(pfn(c, _HEX), hex);
    ok_int(pfn(c, _BLANK), blank);
    ok_int(pfn(c, 0), 0);
    ok_int(*_errno(), 0);
}

START_TEST(_chvalidator)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;
    pfn = (PFN_chvalidator)GetProcAddress(dll, "_chvalidator");
    ok(pfn != NULL, "missing _chvalidator\n");
    pfn_l = (PFN_chvalidator_l)GetProcAddress(dll, "_chvalidator_l");
    ok(pfn_l != NULL, "missing _chvalidator_l\n");
    if (!pfn || !pfn_l)
        return;

    test_value(-256, 0, 0, 0, 0, 0, 0, 0, 0);
    test_value(-2, 0, 0, 0, 0, 0, 0, 0, 0);
    test_value(-1, 0, 0, 0, 0, 0, 0, 0, 0);
    test_value(0, 0, 0, 0, 0x20, 0, 0, 0, 0);
    test_value(9, 0, 0, 0x8, 0x20, 0, 0, 0, 0);
    test_value(32, 0, 0, 0x8, 0, 0, 0, 0, 0x40);
    test_value(48, 0, 0x4, 0, 0, 0, 0, 0x80, 0);
    test_value(65, 0x1, 0, 0, 0, 0x1, 0, 0x80, 0);
    test_value(97, 0x2, 0, 0, 0, 0, 0x2, 0x80, 0);
    test_value(127, 0, 0, 0, 0x20, 0, 0, 0, 0);
    test_value(128, 0, 0, 0, 0, 0, 0, 0, 0);
    test_value(200, 0, 0, 0, 0, 0, 0, 0, 0);
    test_value(255, 0, 0, 0, 0, 0, 0, 0, 0);
    test_value(256, 0, 0, 0, 0, 0, 0, 0, 0);
    test_value(4096, 0, 0, 0, 0, 0, 0, 0, 0);

    ok_int(pfn_l(NULL, 'A', _ALPHA), pfn('A', _ALPHA));
    ok_int(pfn_l(NULL, 256, _ALPHA), 0);
}
