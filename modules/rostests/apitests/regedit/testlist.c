/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Regedit test list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_lineinfo_lifetime(void);
extern void func_requirements(void);

const struct test winetest_testlist[] =
{
    { "lineinfo_lifetime", func_lineinfo_lifetime },
    { "requirements", func_requirements },
    { 0, 0 }
};
