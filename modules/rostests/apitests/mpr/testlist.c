/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for mpr.dll
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_WNetEnumError(void);

const struct test winetest_testlist[] =
{
    { "WNetEnumError", func_WNetEnumError },
    { 0, 0 }
};
