/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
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
