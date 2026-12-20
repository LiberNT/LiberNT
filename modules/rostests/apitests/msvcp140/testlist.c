/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     msvcp140 test list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_LocaleIds(void);

const struct test winetest_testlist[] =
{
    { "LocaleIds", func_LocaleIds },
    { 0, 0 }
};
