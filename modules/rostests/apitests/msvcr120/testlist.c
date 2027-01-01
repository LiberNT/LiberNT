/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     msvcr120 test list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_X64Exports(void);

const struct test winetest_testlist[] =
{
    { "X64Exports", func_X64Exports },
    { 0, 0 }
};
