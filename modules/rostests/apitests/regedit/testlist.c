/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Regedit test list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_lineinfo_lifetime(void);

const struct test winetest_testlist[] =
{
    { "lineinfo_lifetime", func_lineinfo_lifetime },
    { 0, 0 }
};
